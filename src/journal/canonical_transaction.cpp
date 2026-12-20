#include "chronos/journal/canonical_transaction.hpp"
#include "reopen_internal.hpp"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <stdexcept>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <type_traits>
#include <unistd.h>

namespace chronos::journal::canonical_transaction {
namespace {
constexpr std::array<std::uint8_t, 8> magic{'C', 'H', 'R', 'T', 'X', 'N', '0', '1'};
using Span = std::span<const std::uint8_t>;
#ifdef CHRONOS_STORAGE_TEST_SEAM
thread_local bool snapshot_fault_active = false;
thread_local std::uint64_t snapshot_fault_offset = 0;
thread_local SnapshotReadFault snapshot_fault = SnapshotReadFault::Error;
thread_local bool snapshot_fault_manifest = false;
thread_local void (*snapshot_hook)(void *) = nullptr;
thread_local void *snapshot_hook_context = nullptr;
thread_local bool timing_enabled = false;
thread_local VerificationTiming timings{};
std::uint64_t timestamp() noexcept {
    timespec value{};
    if (!timing_enabled || ::clock_gettime(CLOCK_MONOTONIC, &value) != 0)
        return 0;
    return static_cast<std::uint64_t>(value.tv_sec) * 1000000000ULL +
           static_cast<std::uint64_t>(value.tv_nsec);
}
struct Timer {
    std::uint64_t &destination;
    std::uint64_t start = timestamp();
    ~Timer() noexcept {
        const auto end = timestamp();
        if (start && end >= start)
            destination += end - start;
    }
};
#define PROFILE(field)                                                                             \
    Timer profile_##field { timings.field }
#else
#define PROFILE(field)                                                                             \
    do {                                                                                           \
    } while (false)
#endif
std::uint64_t get(Span bytes, std::size_t pos, std::size_t n) noexcept {
    std::uint64_t v = 0;
    for (std::size_t i = 0; i < n; ++i)
        v = (v << 8) | bytes[pos + i];
    return v;
}
void put(Bytes &bytes, std::size_t pos, std::uint64_t value, std::size_t n) noexcept {
    for (std::size_t i = 0; i < n; ++i)
        bytes[pos + n - 1 - i] = static_cast<std::uint8_t>(value >> (i * 8));
}
bool nonzero(Span b) noexcept {
    return std::any_of(b.begin(), b.end(), [](auto v) { return v != 0; });
}
bool equal(Span a, Span b) noexcept {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin());
}
} // namespace

#ifdef CHRONOS_STORAGE_TEST_SEAM
void set_snapshot_read_fault_for_test(std::uint64_t offset, SnapshotReadFault fault,
                                      bool manifest) noexcept {
    snapshot_fault_offset = offset;
    snapshot_fault = fault;
    snapshot_fault_manifest = manifest;
    snapshot_fault_active = true;
}
void set_snapshot_hook_for_test(void (*hook)(void *), void *context) noexcept {
    snapshot_hook = hook;
    snapshot_hook_context = context;
}
void enable_verification_timing_for_test(bool enabled) noexcept { timing_enabled = enabled; }
void reset_verification_timing_for_test() noexcept { timings = {}; }
VerificationTiming verification_timing_for_test() noexcept { return timings; }
#endif

Decoded decode(Span b) noexcept {
    Decoded result{};
    if (b.size() < header_size + 32 || b.size() > max_size ||
        !std::equal(magic.begin(), magic.end(), b.begin()))
        return result;
    if (get(b, 8, 4) != 1) {
        result.status = DecodeStatus::Unsupported;
        return result;
    }
    const auto record_len = get(b, 148, 4), state_len = get(b, 152, 4),
               request_len = get(b, 156, 4);
    if (get(b, 12, 4) != b.size() || get(b, 112, 8) != 1 || get(b, 120, 8) == 0 ||
        get(b, 120, 8) > 128 || get(b, 128, 8) < 1 || get(b, 128, 8) > 6 || get(b, 144, 4) > 1 ||
        record_len < 136 || record_len > 65672 || state_len == 0 || state_len > 65536 ||
        request_len > 140000 ||
        record_len + state_len + request_len != b.size() - header_size - 32 ||
        !nonzero(b.subspan(16, 16)) || !nonzero(b.subspan(32, 16)) || !nonzero(b.subspan(48, 32)) ||
        !nonzero(b.subspan(80, 32)))
        return result;
    const auto digest = sha256(b.first(b.size() - 32));
    if (!equal(digest, b.last(32)))
        return result;
    auto &v = result.value;
    std::copy_n(b.begin() + 16, 16, v.identity.context.begin());
    std::copy_n(b.begin() + 32, 16, v.identity.epoch.begin());
    std::copy_n(b.begin() + 48, 32, v.identity.configuration.begin());
    std::copy_n(b.begin() + 80, 32, v.identity.initial_state.begin());
    v.sequence = get(b, 120, 8);
    v.kind = get(b, 128, 8);
    v.outcome = get(b, 136, 8);
    if (((v.kind == 1 || v.kind == 2 || v.kind == 6) && (v.outcome < 1 || v.outcome > 2)) ||
        (v.kind == 5 && (v.outcome < 1 || v.outcome > 4)) ||
        ((v.kind == 3 || v.kind == 4) && (v.outcome < 16 || v.outcome > 32)))
        return result;
    v.gated = get(b, 144, 4) == 1;
    std::copy_n(b.begin() + 160, 32, v.previous_recorder_prefix.begin());
    std::copy_n(b.begin() + 192, 32, v.recorder_prefix.begin());
    v.legacy = b.subspan(header_size, static_cast<std::size_t>(record_len));
    v.canonical = b.subspan(header_size + record_len, static_cast<std::size_t>(state_len));
    v.request =
        b.subspan(header_size + record_len + state_len, static_cast<std::size_t>(request_len));
    if (get(v.legacy, 0, 8) != 0x4348524f50523031ULL || get(v.legacy, 8, 8) != v.sequence ||
        get(v.legacy, 16, 8) != v.kind || get(v.legacy, 24, 8) != v.outcome ||
        record_len % 8 != 0 || record_len == 136 || get(v.legacy, 128, 8) != (record_len - 136) / 8)
        return result;
    exchange::RestrictedReplay::Operation operation{
        static_cast<exchange::RestrictedReplay::Kind>(v.kind)};
    for (std::size_t i = 0; i < operation.args.size(); ++i)
        operation.args[i] = get(v.legacy, 32 + i * 8, 8);
    if (!exchange::RestrictedReplay::valid_operation(operation))
        return result;
    v.operation = operation;
    if (!v.gated) {
        if (request_len != 0 || nonzero(v.previous_recorder_prefix) || nonzero(v.recorder_prefix))
            return result;
    } else {
        const auto r = v.request;
        if (r.size() < 224 + record_len + 8 + state_len + 136 ||
            get(r, 0, 8) != 0x4348524155544833ULL || !equal(r.subspan(8, 16), v.identity.context) ||
            get(r, 24, 8) != 16 || get(r, 32, 8) != 128 || get(r, 40, 8) != 128 ||
            get(r, 48, 8) != 128 || get(r, 56, 8) == 0 || get(r, 56, 8) > 128 ||
            v.sequence > get(r, 56, 8) || sha256(r.subspan(24, 40)) != v.identity.configuration ||
            get(r, 64, 8) != v.sequence || !equal(r.subspan(72, 32), v.previous_recorder_prefix) ||
            get(r, 104, 8) != v.kind || !equal(r.subspan(112, 96), v.legacy.subspan(32, 96)) ||
            get(r, 208, 8) != v.outcome || get(r, 216, 8) != record_len ||
            !equal(r.subspan(224, record_len), v.legacy))
            return result;
        const auto state_pos = 224 + static_cast<std::size_t>(record_len);
        if (get(r, state_pos, 8) != state_len ||
            !equal(r.subspan(state_pos + 8, state_len), v.canonical))
            return result;
        const auto trailer = state_pos + 8 + static_cast<std::size_t>(state_len);
        if (r.size() != trailer + 136 || get(r, trailer, 8) != 1 ||
            !equal(r.subspan(trailer + 8, 32), v.identity.configuration) ||
            !equal(r.subspan(trailer + 40, 32), v.identity.initial_state) ||
            !equal(r.subspan(trailer + 72, 32), sha256(v.legacy)) ||
            !equal(r.subspan(trailer + 104, 32), sha256(v.canonical)) ||
            sha256(r) != v.recorder_prefix)
            return result;
    }
    result.status = DecodeStatus::Valid;
    return result;
}

Bytes encode(const Identity &id, const exchange::RestrictedReplay::RecordedEvidence &e) {
    if (e.legacy_record.size() > 65672 || e.canonical_state.size() > 65536 ||
        e.authorization_request.size() > 140000)
        throw std::length_error("canonical transaction size limit");
    const auto size = header_size + e.legacy_record.size() + e.canonical_state.size() +
                      e.authorization_request.size() + 32;
    if (size > max_size)
        throw std::length_error("canonical transaction size limit");
    Bytes out(size, 0);
    std::copy(magic.begin(), magic.end(), out.begin());
    put(out, 8, 1, 4);
    put(out, 12, size, 4);
    std::copy(id.context.begin(), id.context.end(), out.begin() + 16);
    std::copy(id.epoch.begin(), id.epoch.end(), out.begin() + 32);
    std::copy(id.configuration.begin(), id.configuration.end(), out.begin() + 48);
    std::copy(id.initial_state.begin(), id.initial_state.end(), out.begin() + 80);
    put(out, 112, 1, 8);
    put(out, 120, e.sequence, 8);
    put(out, 128, static_cast<std::uint64_t>(e.operation.kind), 8);
    put(out, 136, e.outcome, 8);
    put(out, 144, e.has_authorization_prefix ? 1 : 0, 4);
    put(out, 148, e.legacy_record.size(), 4);
    put(out, 152, e.canonical_state.size(), 4);
    put(out, 156, e.authorization_request.size(), 4);
    std::copy(e.previous_authorization_prefix.begin(), e.previous_authorization_prefix.end(),
              out.begin() + 160);
    std::copy(e.authorization_prefix.begin(), e.authorization_prefix.end(), out.begin() + 192);
    auto p = std::copy(e.legacy_record.begin(), e.legacy_record.end(), out.begin() + header_size);
    p = std::copy(e.canonical_state.begin(), e.canonical_state.end(), p);
    std::copy(e.authorization_request.begin(), e.authorization_request.end(), p);
    const auto hash = sha256(Span(out).first(size - 32));
    std::copy(hash.begin(), hash.end(), out.end() - 32);
    if (decode(out).status != DecodeStatus::Valid)
        throw std::invalid_argument("inconsistent canonical transaction evidence");
    for (std::size_t i = 0; i < e.operation.args.size(); ++i)
        if (get(e.legacy_record, 32 + i * 8, 8) != e.operation.args[i])
            throw std::invalid_argument("operation arguments differ from recorded evidence");
    return out;
}

static VerifiedPayloads verify_records(Span journal, Span manifest, const Expected &expected,
                                       std::vector<posix_storage::Boundary> *prior) {
    VerifiedPayloads result{};
    const auto inspected = [&] {
        PROFILE(buffer_scan_ns);
        return posix_storage::inspect_prefix(journal, manifest);
    }();
    const auto head = journal.size() >= posix_storage::header_size
                          ? posix_storage::decode_header(journal.first(posix_storage::header_size))
                          : std::nullopt;
    const auto &t = expected.terminal;
    if (!inspected.ok() || !head || head->context != expected.identity.context ||
        head->epoch != expected.identity.epoch ||
        head->configuration != expected.identity.configuration ||
        head->initial_state != expected.identity.initial_state || inspected.boundary.lsn != t.lsn ||
        inspected.boundary.offset != t.offset || inspected.boundary.generation != t.generation ||
        inspected.boundary.prefix != t.prefix || expected.transaction_count != t.lsn ||
        expected.transaction_count > 128 || expected.first_sequence == 0 ||
        expected.first_sequence > 128 || expected.transaction_count > 129 - expected.first_sequence)
        return result;
    if (!expected.gated &&
        (nonzero(expected.previous_recorder_prefix) || nonzero(expected.final_recorder_prefix)))
        return result;
    auto previous = expected.previous_recorder_prefix;
    PROFILE(envelope_verify_ns);
    std::size_t offset = posix_storage::header_size;
    std::vector<Bytes> staged;
    staged.reserve(static_cast<std::size_t>(expected.transaction_count));
    Sha256Stream prefix;
    std::size_t hashed = 0;
    for (std::uint64_t i = 0; i < expected.transaction_count; ++i) {
        if (prior) {
            if (!prefix.update(journal.subspan(hashed, offset - hashed)))
                return result;
            hashed = offset;
            prior->push_back({i, offset, i + 1, prefix.finish()});
        }
        const auto prepare_len = static_cast<std::size_t>(get(journal, offset, 4));
        const auto prepare = posix_storage::decode_record(journal.subspan(offset, prepare_len));
        offset += prepare_len;
        const auto terminal_len = static_cast<std::size_t>(get(journal, offset, 4));
        const auto terminal = posix_storage::decode_record(journal.subspan(offset, terminal_len));
        offset += terminal_len;
        if (!prepare || !terminal || prepare->lsn != i + 1 || terminal->lsn != i + 1 ||
            prepare->kind != posix_storage::RecordKind::Prepare ||
            terminal->kind != posix_storage::RecordKind::Commit)
            return result;
        const auto payload = Span(prepare->payload).subspan(4, prepare->payload.size() - 36);
        const auto decoded = decode(payload);
        if (decoded.status == DecodeStatus::Unsupported) {
            result.unsupported = true;
            return result;
        }
        if (decoded.status != DecodeStatus::Valid ||
            decoded.value.sequence != expected.first_sequence + i ||
            decoded.value.identity.context != expected.identity.context ||
            decoded.value.identity.epoch != expected.identity.epoch ||
            decoded.value.identity.configuration != expected.identity.configuration ||
            decoded.value.identity.initial_state != expected.identity.initial_state ||
            decoded.value.gated != expected.gated ||
            !equal(Span(prepare->payload).last(32), sha256(decoded.value.canonical)) ||
            terminal->payload.size() != 68 || get(terminal->payload, 32, 4) != 32 ||
            !equal(Span(terminal->payload).subspan(36, 32), sha256(payload)))
            return result;
        if (expected.gated) {
            if (decoded.value.previous_recorder_prefix != previous)
                return result;
            previous = decoded.value.recorder_prefix;
        }
        staged.emplace_back(payload.begin(), payload.end());
    }
    if (offset != t.offset || previous != expected.final_recorder_prefix)
        return result;
    result.valid = true;
    result.transactions = std::move(staged);
    return result;
}

VerifiedPayloads verify_committed(Span journal, Span manifest, const Expected &expected) {
    return verify_records(journal, manifest, expected, nullptr);
}

FileResult verify_files(const std::filesystem::path &path, const Expected &expected,
                        FilePolicy policy) {
    PROFILE(total_ns);
#ifdef CHRONOS_STORAGE_TEST_SEAM
    const auto open_start = timestamp();
#endif
    FileResult result{};
    struct Fd {
        int fd;
        ~Fd() {
            if (fd >= 0)
                (void)::close(fd);
        }
    } directory{::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW)};
    if (directory.fd < 0) {
        result.error_number = errno;
        return result;
    }
    if (::flock(directory.fd, LOCK_SH | LOCK_NB) < 0) {
        result.error_number = errno;
        result.status =
            (errno == EWOULDBLOCK || errno == EAGAIN) ? FileStatus::Conflict : FileStatus::IoError;
        return result;
    }
    Fd journal{::openat(directory.fd, "chronos-stor01.journal",
                        O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)};
    if (journal.fd < 0) {
        result.error_number = errno;
        return result;
    }
    Fd manifest{::openat(directory.fd, "chronos-stor01.manifest",
                         O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)};
    if (manifest.fd < 0) {
        result.error_number = errno;
        return result;
    }
    struct stat ds {
    }, js{}, ms{};
    if (::fstat(directory.fd, &ds) < 0 || ::fstat(journal.fd, &js) < 0 ||
        ::fstat(manifest.fd, &ms) < 0) {
        result.error_number = errno;
        return result;
    }
    if (policy != FilePolicy::ArchivePrefix) {
        if (ds.st_uid != ::geteuid() || (ds.st_mode & 0022) != 0) {
            result.status = FileStatus::Invalid;
            return result;
        }
        struct stat temporary {};
        if (::fstatat(directory.fd, "chronos-stor01.manifest.tmp", &temporary,
                      AT_SYMLINK_NOFOLLOW) == 0) {
            result.status = FileStatus::Ambiguous;
            return result;
        }
        if (errno != ENOENT) {
            result.error_number = errno;
            return result;
        }
    }
#ifdef CHRONOS_STORAGE_TEST_SEAM
    const auto open_end = timestamp();
    if (open_start && open_end >= open_start)
        timings.open_lock_ns += open_end - open_start;
#endif
    const auto same = [](const struct stat &a, const struct stat &b) {
        return a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_mode == b.st_mode &&
               a.st_size == b.st_size && a.st_mtim.tv_sec == b.st_mtim.tv_sec &&
               a.st_mtim.tv_nsec == b.st_mtim.tv_nsec && a.st_ctim.tv_sec == b.st_ctim.tv_sec &&
               a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
    };
    const auto stable = [&] {
        PROFILE(metadata_ns);
        struct stat d {
        }, dp{}, j{}, jp{}, m{}, mp{};
        return ::fstat(directory.fd, &d) == 0 &&
               ::fstatat(AT_FDCWD, path.c_str(), &dp, AT_SYMLINK_NOFOLLOW) == 0 &&
               ::fstat(journal.fd, &j) == 0 &&
               ::fstatat(directory.fd, "chronos-stor01.journal", &jp, AT_SYMLINK_NOFOLLOW) == 0 &&
               ::fstat(manifest.fd, &m) == 0 &&
               ::fstatat(directory.fd, "chronos-stor01.manifest", &mp, AT_SYMLINK_NOFOLLOW) == 0 &&
               same(ds, d) && same(ds, dp) && same(js, j) && same(js, jp) && same(ms, m) &&
               same(ms, mp);
    };
    const auto initial = [&] {
        PROFILE(reopen_scan_ns);
        return posix_storage::detail::verify_locked(directory.fd, path, &expected.identity);
    }();
    if (initial.status != posix_storage::ReopenStatus::Verified) {
        result.status =
            initial.status == posix_storage::ReopenStatus::Conflict      ? FileStatus::Conflict
            : initial.status == posix_storage::ReopenStatus::Unsupported ? FileStatus::Unsupported
            : initial.status == posix_storage::ReopenStatus::IoError     ? FileStatus::IoError
            : initial.status == posix_storage::ReopenStatus::IdentityMismatch
                ? FileStatus::IdentityMismatch
                : FileStatus::Invalid;
        result.error_number = initial.error_number;
        return result;
    }
    if (!stable()) {
        result.status = FileStatus::Conflict;
        return result;
    }
    if (policy != FilePolicy::ArchivePrefix && initial.tail_bytes != 0) {
        result.status = FileStatus::Ambiguous;
        return result;
    }
    const auto &t = expected.terminal;
    if (initial.boundary.lsn != t.lsn || initial.boundary.offset != t.offset ||
        initial.boundary.generation != t.generation || initial.boundary.prefix != t.prefix ||
        t.offset > posix_storage::max_storage_size) {
        result.status = FileStatus::TerminalMismatch;
        return result;
    }
#ifdef CHRONOS_STORAGE_TEST_SEAM
    if (snapshot_hook) {
        const auto hook = snapshot_hook;
        auto *context = snapshot_hook_context;
        snapshot_hook = nullptr;
        hook(context);
    }
#endif
    Bytes journal_bytes(static_cast<std::size_t>(t.offset));
    std::array<std::uint8_t, posix_storage::manifest_size> manifest_bytes{};
    const auto read_all = [&](int fd, std::span<std::uint8_t> bytes) {
        std::size_t pos = 0;
        while (pos < bytes.size()) {
            std::size_t amount = bytes.size() - pos;
#ifdef CHRONOS_STORAGE_TEST_SEAM
            if (fd == (snapshot_fault_manifest ? manifest.fd : journal.fd) &&
                snapshot_fault_active && snapshot_fault_offset >= pos &&
                snapshot_fault_offset - pos < amount) {
                if (snapshot_fault_offset > pos) {
                    amount = static_cast<std::size_t>(snapshot_fault_offset - pos);
                } else {
                    snapshot_fault_active = false;
                    if (snapshot_fault == SnapshotReadFault::Error) {
                        result.error_number = EIO;
                        return false;
                    }
                    if (snapshot_fault == SnapshotReadFault::InterruptOnce)
                        continue;
                    amount = 1;
                }
            }
#endif
            const auto n = ::pread(fd, bytes.data() + pos, amount, static_cast<off_t>(pos));
            if (n < 0 && errno == EINTR)
                continue;
            if (n <= 0) {
                result.error_number = n == 0 ? EIO : errno;
                return false;
            }
            pos += static_cast<std::size_t>(n);
        }
        return true;
    };
    const auto read_ok = [&] {
        PROFILE(snapshot_read_ns);
        return read_all(journal.fd, journal_bytes) && read_all(manifest.fd, manifest_bytes);
    }();
    if (!read_ok) {
        result.status = stable() ? FileStatus::IoError : FileStatus::Conflict;
        return result;
    }
    std::vector<posix_storage::Boundary> prior;
    auto verified = verify_records(journal_bytes, manifest_bytes, expected,
                                   policy == FilePolicy::Reconstruct ? &prior : nullptr);
    if (!stable()) {
        result.status = FileStatus::Conflict;
        return result;
    }
    if (!verified.valid) {
        result.status =
            verified.unsupported ? FileStatus::Unsupported : FileStatus::InvalidTransaction;
        return result;
    }
    static_assert(std::is_nothrow_move_assignable_v<std::vector<Bytes>>);
    result.transactions_ = std::move(verified.transactions);
    result.prior_ = std::move(prior);
    result.status = FileStatus::Verified;
    return result;
}
} // namespace chronos::journal::canonical_transaction
