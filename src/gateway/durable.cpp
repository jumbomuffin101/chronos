#include "durable.hpp"
#include "chronos/journal/inspection.hpp"
#include <algorithm>
#include <bit>
#include <charconv>
#include <fcntl.h>
#include <sstream>
#include <sys/file.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace chronos::gateway {
namespace ps = journal::posix_storage;
namespace {
using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;
using U = std::uint64_t;
constexpr U magic = 0x4348524c49563034ULL; // CHRLIV04
constexpr auto anchor = "live.anchor";
constexpr auto temporary = "live.anchor.tmp";
using Anchor = std::array<std::uint8_t, 16 + ps::manifest_size>;
void check(bool ok) {
    if (!ok)
        throw std::runtime_error("durable gateway verification failed, inspect offline");
}
void add(Bytes &b, U value, size_t width = 8) {
    for (; width; --width)
        b.push_back(static_cast<std::uint8_t>(value >> ((width - 1) * 8)));
}
void append(Bytes &b, View v) { b.insert(b.end(), v.begin(), v.end()); }
struct Reader {
    View data;
    View take(size_t n) {
        check(data.size() >= n);
        auto v = data.first(n);
        data = data.subspan(n);
        return v;
    }
    U number(size_t n = 8) {
        U x = 0;
        for (auto c : take(n))
            x = (x << 8) | c;
        return x;
    }
    void expect(View bytes) { check(std::ranges::equal(take(bytes.size()), bytes)); }
    void end() { check(data.empty()); }
};
void limits(Bytes &b, const exchange::RiskLimits &r) {
    add(b, r.max_order_quantity);
    add(b, r.max_order_notional);
    add(b, r.max_open_notional);
    add(b, r.max_open_orders);
    add(b, r.max_abs_position);
    add(b, std::bit_cast<U>(r.max_market_price));
    add(b, r.allowed_symbols.size());
    for (auto s : r.allowed_symbols)
        add(b, s, 4);
}
bool same(const ps::Boundary &a, const ps::Boundary &b) noexcept {
    return a.offset == b.offset && a.lsn == b.lsn && a.generation == b.generation &&
           a.prefix == b.prefix;
}
struct File {
    int fd;
    explicit File(int f) : fd(f) { check(fd >= 0); }
    File(const File &) = delete;
    ~File() {
        if (fd >= 0)
            ::close(fd);
    }
    struct stat status() const {
        struct stat s {};
        check(::fstat(fd, &s) == 0);
        return s;
    }
    void read(std::span<std::uint8_t> bytes) const {
        auto s = status();
        check(S_ISREG(s.st_mode) && s.st_uid == ::geteuid() && s.st_nlink == 1 &&
              (s.st_mode & 0077) == 0 && s.st_size == static_cast<off_t>(bytes.size()));
        while (!bytes.empty()) {
            const auto n = ::read(fd, bytes.data(), bytes.size());
            if (n < 0 && errno == EINTR)
                continue;
            check(n > 0);
            bytes = bytes.subspan(static_cast<size_t>(n));
        }
    }
};
constexpr int flags = O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK;
bool absent(int dir, const char *name) {
    struct stat s {};
    return ::fstatat(dir, name, &s, AT_SYMLINK_NOFOLLOW) < 0 && errno == ENOENT;
}
bool matches(const struct stat &a, const struct stat &b) {
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}
using Principals = std::map<U, ps::Digest>;
Principals credentials(const DurableConfig &c) {
    File file(::open(c.credentials.c_str(), flags));
    auto n = file.status().st_size;
    check(n > 0 && n <= 2048);
    Bytes bytes(static_cast<size_t>(n));
    file.read(bytes);
    std::istringstream input(std::string(bytes.begin(), bytes.end()));
    Principals result;
    std::set<ps::Digest> seen;
    std::string line;
    while (std::getline(input, line)) {
        U id = 0;
        auto end = line.data() + line.size();
        auto parsed = std::from_chars(line.data(), end, id);
        check(parsed.ec == std::errc{} && id && end - parsed.ptr == 65 && *parsed.ptr == ' ');
        ps::Digest token{};
        auto p = parsed.ptr + 1;
        for (auto &byte : token) {
            auto value = std::from_chars(p, p + 2, byte, 16);
            check(value.ec == std::errc{} && value.ptr == p + 2);
            p += 2;
        }
        auto hash = journal::sha256(token);
        check(token != ps::Digest{} && seen.insert(hash).second &&
              result.emplace(id, hash).second && result.size() <= 16);
    }
    check(input.eof() && !result.empty());
    return result;
}
Anchor encode(const ps::Manifest &m, U genesis) {
    Anchor a{};
    write_u64(std::span(a).first<8>(), magic);
    write_u64(std::span(a).subspan<8, 8>(), genesis);
    auto manifest = ps::encode_manifest(m);
    std::copy(manifest.begin(), manifest.end(), a.begin() + 16);
    return a;
}
// Accessed only while holding the exclusive process allocator registration.
std::optional<Anchor> last_installed;
#ifdef CHRONOS_TEST_GATE_SEAM
void hook(DurableStage stage) {
    if (detail::durable_hook)
        detail::durable_hook(stage);
}
#endif
} // namespace
class LiveStore {
  public:
    DurableConfig config;
    File trust, directory;
    Principals principals;
    U genesis;
    ps::Manifest current{};
    std::unique_ptr<ps::Writer> writer;
    bool inspect;
    LiveStore(const DurableConfig &c, const exchange::RiskLimits &risk, U initial,
              bool reading = false)
        : config(c), trust(::open(c.trust.c_str(), flags | O_DIRECTORY)),
          directory(::open(c.directory.c_str(), flags | O_DIRECTORY)), principals(credentials(c)),
          genesis(initial), inspect(reading) {
        check(!matches(trust.status(), directory.status()) &&
              ::flock(trust.fd, (reading ? LOCK_SH : LOCK_EX) | LOCK_NB) == 0);
        if (reading)
            check(!c.create && ::flock(directory.fd, LOCK_SH | LOCK_NB) == 0);
        verify_paths();
        auto secret = std::filesystem::canonical(c.credentials);
        for (auto &path : {c.directory, c.trust}) {
            auto relative = secret.lexically_relative(std::filesystem::canonical(path));
            check(!relative.empty() && *relative.begin() == "..");
            auto peer = std::filesystem::canonical(path == c.directory ? c.trust : c.directory);
            auto other = peer.lexically_relative(std::filesystem::canonical(path));
            check(!other.empty() && *other.begin() == "..");
        }
        if (!c.create) {
            auto bytes = read_anchor();
            Reader r{bytes};
            check(r.number() == magic);
            genesis = r.number();
            auto decoded = ps::decode_manifest(r.data);
            check(decoded.has_value());
            current = *decoded;
        } else {
            check(absent(trust.fd, anchor));
            for (auto *id : {&current.identity.context, &current.identity.epoch})
                check(::getrandom(id->data(), id->size(), 0) == static_cast<ssize_t>(id->size()));
        }
        Bytes b;
        for (U v : std::array<U, 7>{magic, 2, 16, 1024, 128, 1024, genesis})
            add(b, v);
        limits(b, risk);
        for (auto &[id, h] : principals) {
            add(b, id);
            append(b, h);
        }
        auto digest = journal::sha256(b);
        if (c.create)
            current.identity.configuration = digest;
        else
            check(current.identity.configuration == digest);
    }
    void verify_paths() const {
        for (auto [fd, path] :
             {std::pair{&trust, &config.trust}, std::pair{&directory, &config.directory}}) {
            struct stat s {};
            check(::lstat(path->c_str(), &s) == 0 && matches(s, fd->status()) &&
                  s.st_uid == ::geteuid() && (s.st_mode & 0022) == 0);
        }
        check(absent(trust.fd, temporary));
    }
    Anchor read_anchor() const {
        Anchor a{};
        File(::openat(trust.fd, anchor, flags)).read(a);
        return a;
    }
    void publish(const Anchor &next, bool create) {
        verify_paths();
        check(create ? absent(trust.fd, anchor) : read_anchor() == encode(current, genesis));
        File tmp(::openat(trust.fd, temporary, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW,
                          0600));
        View bytes(next);
        while (!bytes.empty()) {
            auto n = ::write(tmp.fd, bytes.data(), bytes.size());
            if (n < 0 && errno == EINTR)
                continue;
            check(n > 0);
            bytes = bytes.subspan(static_cast<size_t>(n));
        }
        check(::fdatasync(tmp.fd) == 0);
        check(::close(std::exchange(tmp.fd, -1)) == 0);
        check(::renameat(trust.fd, temporary, trust.fd, anchor) == 0 && ::fsync(trust.fd) == 0);
        verify_paths();
        check(read_anchor() == next);
    }
    Bytes open(const ps::Digest &initial) {
        auto &id = current.identity;
        if (config.create) {
            id.initial_state = initial;
            writer = std::make_unique<ps::Writer>(config.directory, id);
            current.boundary = writer->boundary();
            publish(encode(current, genesis), true);
        } else {
            check(initial == id.initial_state);
            if (inspect) {
                auto info = ps::reopen_read_only(config.directory, &id);
                check(info.status == ps::ReopenStatus::Verified && !info.tail_bytes &&
                      same(info.boundary, current.boundary) &&
                      info.journal_bytes <= ps::max_storage_size);
                Bytes bytes(static_cast<size_t>(info.journal_bytes));
                File(::openat(directory.fd, "chronos-stor01.journal", flags)).read(bytes);
                return bytes;
            }
            writer = std::make_unique<ps::Writer>(config.directory, id,
                                                  ps::ContinueClean{current.boundary});
        }
        return writer->committed_copy();
    }
    void commit(View command, std::uint8_t result, const ps::Digest &state) {
        verify_paths();
        auto prior = encode(current, genesis);
        check(read_anchor() == prior && same(writer->boundary(), current.boundary) &&
              writer->identity() == current.identity);
        Bytes payload;
        append(payload, prior);
        append(payload, command);
        const View outcome(&result, 1);
        const auto expected = writer->preview_append(payload, outcome, state, false);
        const auto next = encode({current.identity, expected}, genesis);
#ifdef CHRONOS_TEST_GATE_SEAM
        hook(DurableStage::BeforeAppend);
#endif
        auto actual = writer->append(payload, outcome, state, false);
        check(same(actual, expected) && same(writer->boundary(), expected) &&
              writer->state() == ps::State::TerminalPublished &&
              writer->identity() == current.identity);
#ifdef CHRONOS_TEST_GATE_SEAM
        hook(DurableStage::AfterJournal);
#endif
        publish(next, false);
        current.boundary = expected;
#ifdef CHRONOS_TEST_GATE_SEAM
        hook(DurableStage::BeforeInstall);
#endif
        last_installed = next;
    }
};

ps::Digest DurableEngine::digest(const exchange::Exchange &x, const Metadata &m) {
    Bytes b;
    auto words = x.isolated_continuation_state(1024 * 1024);
    add(b, magic);
    add(b, words.size());
    for (auto v : words)
        add(b, v);
    add(b, m.known.size());
    for (auto id : m.known) {
        add(b, id);
        add(b, m.connected.contains(id));
        add(b, m.acknowledged.at(id));
    }
    add(b, m.retries.size());
    for (auto &[key, value] : m.retries) {
        add(b, key.first);
        add(b, key.second);
        add(b, value.command.size());
        append(b, value.command);
        add(b, value.result);
    }
    return journal::sha256(b);
}
std::uint8_t DurableEngine::execute(exchange::Exchange &x, Metadata &m, const Bytes &command,
                                    const exchange::RiskLimits &defaults) {
    Reader r{command};
    auto op = static_cast<Op>(r.number(1));
    auto id = r.number();
    std::uint8_t status = 0;
    if (op != Op::Connect && op != Op::Risk && op != Op::Kill)
        check(m.connected.contains(id));
    switch (op) {
    case Op::Connect:
        check(id != 0);
        if (m.known.insert(id).second) {
            check(x.open_session(id) && x.configure_risk(id, defaults));
            m.acknowledged.emplace(id, 0);
        } else
            x.clear_subscriptions(id);
        m.connected.insert(id);
        break;
    case Op::Disconnect:
        m.connected.erase(id);
        x.clear_subscriptions(id);
        break;
    case Op::Trade: {
        auto type = static_cast<MessageType>(r.number(1));
        auto request = r.number();
        auto client = r.number();
        check(request != 0);
        exchange::Result result;
        if (type == MessageType::CancelOrder)
            result = x.cancel(id, request, client);
        else {
            check(type == MessageType::SubmitOrder);
            core::SymbolId symbol{static_cast<std::uint32_t>(r.number(4))};
            auto side = static_cast<core::Side>(r.number(1));
            auto kind = static_cast<core::OrderType>(r.number(1));
            auto price = std::bit_cast<std::int64_t>(r.number());
            auto qty = r.number();
            result = x.submit(id, request, client, symbol, side, kind, price, qty);
        }
        status = static_cast<std::uint8_t>(result);
        check(m.retries.emplace(std::pair{id, request}, Retry{command, status}).second);
        break;
    }
    case Op::Ack: {
        auto seq = r.number();
        auto front = x.front(id);
        check(front && seq == front->sequence && seq > m.acknowledged.at(id));
        x.pop(id);
        m.acknowledged.at(id) = seq;
        break;
    }
    case Op::Feed: {
        auto type = static_cast<MessageType>(r.number(1));
        check(type == MessageType::Subscribe || type == MessageType::Unsubscribe);
        core::SymbolId symbol{static_cast<std::uint32_t>(r.number(4))};
        status =
            !(type == MessageType::Subscribe ? x.subscribe(id, symbol) : x.unsubscribe(id, symbol));
        break;
    }
    case Op::Delivered: {
        exchange::MarketEvent e{};
        e.symbol = static_cast<std::uint32_t>(r.number(4));
        e.sequence = r.number();
        e.generation = r.number();
        auto kind = r.number(1);
        check(kind <= 3);
        e.kind = static_cast<exchange::MarketKind>(kind);
        x.market_pop(id, e);
        break;
    }
    case Op::Risk: {
        exchange::RiskLimits v;
        v.max_order_quantity = r.number();
        v.max_order_notional = r.number();
        v.max_open_notional = r.number();
        v.max_open_orders = r.number();
        v.max_abs_position = r.number();
        v.max_market_price = std::bit_cast<std::int64_t>(r.number());
        auto n = r.number();
        check(n <= 1024);
        while (n--)
            v.allowed_symbols.push_back(static_cast<std::uint32_t>(r.number(4)));
        status = !x.configure_risk(id, v);
        break;
    }
    case Op::Kill: {
        auto killed = r.number(1);
        check(killed <= 1);
        status = !x.set_killed(id, killed != 0);
        break;
    }
    default:
        check(false);
    }
    r.end();
    return status;
}
DurableInspection DurableEngine::reconstruct(LiveStore &store, exchange::Exchange &x, Metadata &m,
                                             const exchange::RiskLimits &risk) {
    auto state = digest(x, m);
    auto bytes = store.open(state);
    auto expected = store.current;
    auto manifest = ps::encode_manifest(expected);
    auto info = ps::inspect_prefix(bytes, manifest);
    check(info.ok() && !info.tail_bytes);
    Reader r{bytes};
    r.expect(ps::encode_header(expected.identity));
    auto record = [&](ps::RecordKind kind, U lsn) {
        Reader length{r.data};
        auto rec = ps::decode_record(r.take(length.number(4)));
        check(rec && rec->kind == kind && rec->lsn == lsn);
        return std::move(rec->payload);
    };
    for (U i = 0; i < expected.boundary.lsn; ++i) {
        auto offset = bytes.size() - r.data.size();
        auto prior = encode(
            {expected.identity, {i, offset, i + 1, journal::sha256(View(bytes).first(offset))}},
            store.genesis);
        auto p = record(ps::RecordKind::Prepare, i + 1);
        Reader prep{p};
        auto n = prep.number(4);
        Reader payload{prep.take(n)};
        payload.expect(prior);
        Bytes cmd(payload.data.begin(), payload.data.end());
        Reader who{cmd};
        auto op = static_cast<Op>(who.number(1));
        if (op == Op::Connect)
            check(store.principals.contains(who.number()));
        auto result = execute(x, m, cmd, risk);
        state = digest(x, m);
        prep.expect(state);
        prep.end();
        auto terminal = record(ps::RecordKind::Commit, i + 1);
        check(terminal.size() == 37 && terminal.back() == result);
    }
    r.end();
    store.verify_paths();
    check(store.read_anchor() == encode(expected, store.genesis));
    return {expected.identity.epoch, expected.boundary.lsn, x.durable_high_water(), x.trade_count(),
            state};
}
DurableInspection inspect_durable(const DurableConfig &config, const exchange::RiskLimits &risk) {
    LiveStore store(config, risk, 0, true);
    auto x = exchange::Exchange::isolated(16, 1024, 128, 1024, 0, store.genesis);
    DurableEngine::Metadata m;
    return DurableEngine::reconstruct(store, *x, m, risk);
}
DurableEngine::DurableEngine(exchange::LiveExchangeOwner &owner, const DurableConfig &config,
                             const exchange::RiskLimits &risk)
    : owner_(owner), risk_(risk), metadata_(std::make_unique<Metadata>()) {
    owner_.dispatch_mutation([&] {
        auto &live = owner_.exchange_;
        auto previous = live.durable_high_water();
        store_ = std::make_unique<LiveStore>(config, risk, previous);
        auto candidate = exchange::Exchange::isolated(16, 1024, 128, 1024, 0, store_->genesis);
        auto info = reconstruct(*store_, *candidate, *metadata_, risk);
        // A full journal is inspectable, but can no longer record admission.
        check(info.lsn + metadata_->connected.size() < 128);
        const auto boundary = encode(store_->current, store_->genesis);
        check(info.high_water >= previous &&
              (previous <= store_->genesis || last_installed == boundary));
        if (last_installed) {
            auto previous_manifest = ps::decode_manifest(View(*last_installed).subspan(16));
            check(previous_manifest.has_value());
            if (previous_manifest->identity.epoch == info.epoch)
                check(last_installed == boundary);
        }
        live.install_durable(*candidate);
        last_installed = boundary;
    });
    // An unclean process exit leaves no surviving transport. Record the loss
    // before listening so prior subscriptions cannot consume feed capacity.
    while (!metadata_->connected.empty()) {
        Bytes cmd{static_cast<std::uint8_t>(Op::Disconnect)};
        add(cmd, *metadata_->connected.begin());
        apply(cmd);
    }
}
DurableEngine::~DurableEngine() = default;
ps::Identifier DurableEngine::epoch() const noexcept { return store_->current.identity.epoch; }
std::uint8_t DurableEngine::apply(const Bytes &command) {
    try {
        check(!failed_ && store_->current.boundary.lsn < 128);
        return owner_.dispatch_mutation([&] {
            auto &live = owner_.exchange_;
            auto candidate = live.stage_durable();
            auto next = std::make_unique<Metadata>(*metadata_);
            auto result = execute(*candidate, *next, command, risk_);
            store_->commit(command, result, digest(*candidate, *next));
            live.install_durable(*candidate);
            metadata_.swap(next);
#ifdef CHRONOS_TEST_GATE_SEAM
            hook(DurableStage::BeforeReply);
#endif
            return result;
        });
    } catch (...) {
        failed_ = true;
        throw;
    }
}
U DurableEngine::authenticate(const Frame &hello) {
    Reader r{View(hello.payload).first(hello.payload_size)};
    auto id = r.number();
    auto e = r.take(16);
    auto hash = journal::sha256(r.take(32));
    auto found = store_->principals.find(id);
    if (found == store_->principals.end() || !std::ranges::equal(e, epoch()) ||
        found->second != hash || !active_.insert(id).second)
        return 0;
    Bytes cmd{static_cast<std::uint8_t>(Op::Connect)};
    add(cmd, id);
    apply(cmd);
    return id;
}
void DurableEngine::disconnect(U id) {
    if (!active_.erase(id))
        return;
    Bytes cmd{static_cast<std::uint8_t>(Op::Disconnect)};
    add(cmd, id);
    apply(cmd);
}
void DurableEngine::delivered(U id, const exchange::MarketEvent &e) {
    Bytes cmd{static_cast<std::uint8_t>(Op::Delivered)};
    add(cmd, id);
    add(cmd, e.symbol, 4);
    add(cmd, e.sequence);
    add(cmd, e.generation);
    add(cmd, static_cast<U>(e.kind), 1);
    apply(cmd);
}
bool DurableEngine::control(U id, const exchange::RiskLimits *risk, bool killed) {
    Bytes cmd{static_cast<std::uint8_t>(risk ? Op::Risk : Op::Kill)};
    add(cmd, id);
    if (risk)
        limits(cmd, *risk);
    else
        add(cmd, killed, 1);
    return apply(cmd) == 0;
}
Frame DurableEngine::dispatch(U id, const Frame &frame, U &awaiting) {
    Frame reply;
    reply.request_id = frame.request_id;
    auto error = [&](ProtocolError code) {
        reply.type = MessageType::Error;
        reply.payload_size = 2;
        reply.payload[1] = static_cast<std::uint8_t>(code);
        return reply;
    };
    auto data = View(frame.payload).first(frame.payload_size);
    if (frame.type == MessageType::ReportAck) {
        Reader r{data};
        auto seq = r.number();
        if (!seq)
            return error(ProtocolError::InvalidPayload);
        if (seq != metadata_->acknowledged.at(id)) {
            if (seq != awaiting)
                return error(ProtocolError::InvalidPayload);
            Bytes cmd{static_cast<std::uint8_t>(Op::Ack)};
            add(cmd, id);
            add(cmd, seq);
            apply(cmd);
            awaiting = 0;
        }
        return frame;
    }
    bool feed = frame.type == MessageType::Subscribe || frame.type == MessageType::Unsubscribe;
    Bytes cmd{static_cast<std::uint8_t>(feed ? Op::Feed : Op::Trade)};
    add(cmd, id);
    add(cmd, static_cast<U>(frame.type), 1);
    if (!feed)
        add(cmd, frame.request_id);
    append(cmd, data);
    if (feed) {
        reply.type = MessageType::MarketAck;
        reply.payload_size = 5;
        std::copy_n(data.begin(), 4, reply.payload.begin());
        reply.payload[4] = apply(cmd);
    } else {
        if (frame.request_id == 0)
            return error(ProtocolError::InvalidPayload);
        auto it = metadata_->retries.find({id, frame.request_id});
        if (it != metadata_->retries.end() && it->second.command != cmd)
            return error(ProtocolError::ConflictingRetry);
        reply.type = MessageType::OrderAck;
        reply.payload_size = 17;
        std::copy_n(data.begin(), 8, reply.payload.begin());
        reply.payload[8] = it == metadata_->retries.end() ? apply(cmd) : it->second.result;
    }
    return reply;
}
} // namespace chronos::gateway
