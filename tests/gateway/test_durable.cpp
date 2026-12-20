#include "chronos/gateway/tcp.hpp"

#include "chronos/journal/inspection.hpp"
#include "chronos/journal/posix_storage.hpp"
#include <atomic>
#include <fstream>
#include <gtest/gtest.h>
#include <map>
#include <string_view>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

using namespace chronos::gateway;
namespace fs = std::filesystem;

namespace {
struct Fixture {
    char path[48] = "/tmp/chronos-live-XXXXXX";
    DurableConfig config;
    Fixture() {
        if (!::mkdtemp(path))
            throw std::runtime_error("mkdtemp failed");
        const fs::path root(path);
        config = {root / "journal", root / "trust", root / "credentials", true};
        fs::create_directory(config.directory);
        fs::create_directory(config.trust);
        std::ofstream(config.credentials)
            << "1 " << std::string(64, 'a') << "\n2 " << std::string(64, 'b') << '\n';
        if (::chmod(config.credentials.c_str(), 0600) != 0)
            throw std::runtime_error("chmod failed");
    }
    ~Fixture() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};
} // namespace

TEST(DurableGateway, ProtocolIsOptInAndRejectsCrossVersionHello) {
    Frame hello;
    std::vector<std::uint8_t> bytes;
    ASSERT_TRUE(encode_frame(hello, bytes));
    EXPECT_EQ(bytes[4], 3);
    FrameDecoder durable(WireMode::Durable);
    const auto unexpected = [](const Frame &) {
        ADD_FAILURE();
        return false;
    };
    EXPECT_EQ(durable.feed(bytes, unexpected), ProtocolError::UnsupportedVersion);
    EXPECT_FALSE(encode_frame(hello, bytes, WireMode::Durable));
    hello.payload_size = 56;
    ASSERT_TRUE(encode_frame(hello, bytes, WireMode::Durable));
    EXPECT_EQ(bytes[4], 4);
    FrameDecoder normal;
    EXPECT_EQ(normal.feed(bytes, unexpected), ProtocolError::UnsupportedVersion);
    hello.type = MessageType::ReportAck;
    hello.payload_size = 8;
    EXPECT_FALSE(encode_frame(hello, bytes));
    EXPECT_TRUE(encode_frame(hello, bytes, WireMode::Durable));
}

TEST(DurableGateway, StartupRequiresIndependentTrustCredentialsAndExclusiveOwnership) {
    Fixture fixture;
    auto config = fixture.config;
    config.create = false;
    EXPECT_THROW((void)Gateway(config, 0), std::exception);
    config.create = true;
    config.trust = config.directory;
    EXPECT_THROW((void)Gateway(config, 0), std::exception);
    config = fixture.config;
    config.credentials = config.trust / "absent";
    EXPECT_THROW((void)Gateway(config, 0), std::exception);
    EXPECT_TRUE(fs::is_empty(config.directory));
    {
        Gateway first(fixture.config, 0);
        EXPECT_TRUE(first.running());
        EXPECT_THROW((void)Gateway(fixture.config, 0), std::exception);
        EXPECT_THROW((void)Gateway(0), std::exception);
    }
    EXPECT_THROW((void)Gateway(fixture.config, 0), std::exception);
    fixture.config.create = false;
    Gateway resumed(fixture.config, 0);
    EXPECT_TRUE(resumed.running());
}

namespace {
using namespace std::chrono_literals;
using U = std::uint64_t;
U word(const Frame &f, size_t i = 0) {
    return read_u64(std::span<const std::uint8_t, 8>(f.payload.data() + i, 8));
}
void put(Frame &f, U v, size_t i = 0) {
    write_u64(std::span<std::uint8_t, 8>(f.payload.data() + i, 8), v);
}
Frame hello(const Gateway &g, U id = 1) {
    Frame f;
    f.payload_size = 56;
    put(f, id);
    auto epoch = g.epoch();
    std::copy(epoch.begin(), epoch.end(), f.payload.begin() + 8);
    std::fill_n(f.payload.begin() + 24, 32, id == 1 ? 0xaa : 0xbb);
    return f;
}
Frame order(U request = 1, bool sell = false) {
    Frame f;
    f.type = MessageType::SubmitOrder;
    f.request_id = request;
    f.payload_size = 30;
    put(f, request);
    f.payload[11] = 7;
    f.payload[12] = sell;
    put(f, 100, 14);
    put(f, 2, 22);
    return f;
}
Frame ack(const Frame &report) {
    Frame f;
    f.type = MessageType::ReportAck;
    f.payload_size = 8;
    put(f, word(report));
    return f;
}
struct Peer : Client {
    explicit Peer(Gateway &g) : Client(g.port(), 2s, {}, WireMode::Durable) {}
    Frame next(MessageType type) {
        Frame f;
        EXPECT_TRUE(receive(f));
        EXPECT_EQ(f.type, type);
        return f;
    }
    Frame ask(const Frame &frame, MessageType type) {
        EXPECT_TRUE(send(frame));
        return next(type);
    }
    void login(Gateway &g, U id = 1) {
        EXPECT_EQ(word(ask(hello(g, id), MessageType::HelloAck)), id);
    }
};
} // namespace
TEST(DurableGateway, AuthenticationAndSubscriptionSnapshot) {
    Fixture fixture;
    Gateway g(fixture.config);
    auto bad = hello(g);
    bad.payload[55] ^= 1;
    EXPECT_EQ(Peer(g).ask(bad, MessageType::Error).payload[1], 13);
    bad = hello(g);
    bad.payload[8] ^= 1;
    EXPECT_EQ(Peer(g).ask(bad, MessageType::Error).payload[1], 13);
    Peer p(g);
    p.login(g);
    EXPECT_EQ(Peer(g).ask(hello(g), MessageType::Error).payload[1], 13);
    Frame sub;
    sub.type = MessageType::Subscribe;
    sub.payload_size = 4;
    sub.payload[3] = 7;
    EXPECT_EQ(p.ask(sub, MessageType::MarketAck).payload[4], 0);
    auto snapshot = p.next(MessageType::MarketData);
    EXPECT_EQ(snapshot.payload[12], 0);
    EXPECT_EQ(p.ask(order(), MessageType::OrderAck).payload[8], 0);
    auto first = p.next(MessageType::Execution);
    auto book = p.next(MessageType::MarketData);
    EXPECT_EQ(word(book, 4), word(snapshot, 4) + 1);
    EXPECT_EQ(word(book, 13), 100);
    EXPECT_EQ(word(book, 21), 2);
    auto invalid = ack(first);
    put(invalid, word(first) + 1);
    EXPECT_EQ(p.ask(invalid, MessageType::Error).payload[1], 6);
    EXPECT_EQ(word(p.ask(ack(first), MessageType::ReportAck)), word(first));
    auto resting = p.next(MessageType::Execution);
    EXPECT_GT(word(resting), word(first));
    EXPECT_EQ(word(p.ask(ack(first), MessageType::ReportAck)), word(first));
    sub.type = MessageType::Unsubscribe;
    EXPECT_EQ(p.ask(sub, MessageType::MarketAck).payload[4], 0);
    g.stop();
    fixture.config.create = false;
    ASSERT_TRUE(g.pending_report(1));
    EXPECT_EQ(g.pending_report(1)->sequence, word(resting));
    auto info = inspect_durable(fixture.config);
    EXPECT_EQ(info.high_water, word(first, 24));
}
TEST(DurableGateway, RetryRejectMatchAndCancelAcrossRestart) {
    Fixture fixture;
    Frame report;
    {
        Gateway g(fixture.config);
        Peer p(g);
        p.login(g);
        ASSERT_TRUE(g.set_killed(1, true));
        auto reject = p.ask(order(2), MessageType::OrderAck);
        EXPECT_EQ(reject.payload[8], static_cast<unsigned>(chronos::exchange::Result::RiskKilled));
        ASSERT_TRUE(g.set_killed(1, false));
        EXPECT_EQ(p.ask(order(), MessageType::OrderAck).payload[8], 0);
        report = p.next(MessageType::Execution);
        EXPECT_GT(word(report, 24), 0);
        g.stop();
        ASSERT_TRUE(g.pending_report(1));
    }
    fixture.config.create = false;
    auto before = inspect_durable(fixture.config);
    {
        Gateway g(fixture.config);
        Peer p(g);
        p.login(g);
        EXPECT_EQ(p.next(MessageType::Execution).payload, report.payload);
        EXPECT_EQ(p.ask(order(), MessageType::OrderAck).payload[8], 0);
        EXPECT_EQ(p.ask(order(1, true), MessageType::Error).payload[1], 14);
        EXPECT_EQ(p.ask(order(2), MessageType::OrderAck).payload[8],
                  static_cast<unsigned>(chronos::exchange::Result::RiskKilled));
        Peer seller(g);
        seller.login(g, 2);
        EXPECT_EQ(seller.ask(order(1, true), MessageType::OrderAck).payload[8], 0);
        EXPECT_EQ(word(seller.next(MessageType::Execution), 24), before.high_water + 1);
        EXPECT_EQ(seller.ask(order(1, true), MessageType::OrderAck).payload[8], 0);
        EXPECT_EQ(p.ask(order(3), MessageType::OrderAck).payload[8], 0);
        auto cancel = order(4);
        cancel.type = MessageType::CancelOrder;
        cancel.payload_size = 8;
        put(cancel, 3);
        EXPECT_EQ(p.ask(cancel, MessageType::OrderAck).payload[8], 0);
        EXPECT_EQ(p.ask(cancel, MessageType::OrderAck).payload[8], 0);
        g.stop();
        EXPECT_EQ(g.trade_count(), 1);
        ASSERT_TRUE(g.trade(0));
        EXPECT_EQ(g.trade(0)->buy_internal_id, before.high_water);
    }
    auto after = inspect_durable(fixture.config);
    EXPECT_EQ(after.high_water, before.high_water + 2);
    EXPECT_EQ(after.trades, 1);
    {
        Gateway g(fixture.config);
        g.stop();
        EXPECT_EQ(g.trade_count(), 1);
    }
    EXPECT_EQ(inspect_durable(fixture.config).state, after.state);
}
TEST(DurableGateway, TrustRollbackAndChangedConfigurationRefused) {
    Fixture fixture;
    auto file = fixture.config.trust / "live.anchor";
    {
        Gateway g(fixture.config);
        fs::copy_file(file, fixture.config.trust / "old");
        Peer p(g);
        p.login(g);
        g.stop();
    }
    fixture.config.create = false;
    chronos::exchange::RiskLimits changed;
    changed.max_open_orders = 1;
    EXPECT_THROW((void)Gateway(fixture.config, 0, {}, changed), std::exception);
    fs::rename(fixture.config.trust / "old", file);
    EXPECT_THROW((void)Gateway(fixture.config), std::exception);
    EXPECT_THROW((void)inspect_durable(fixture.config), std::exception);
}
namespace ps = chronos::journal::posix_storage;
namespace {
struct Hook {
    explicit Hook(void (*fn)(DurableStage) noexcept) { detail::durable_hook = fn; }
    ~Hook() { detail::durable_hook = nullptr; }
};
} // namespace
TEST(DurableGateway, UncertainSyncSuppressesReplyAndStops) {
    Fixture fixture;
    Hook hook([](DurableStage s) noexcept {
        static thread_local int calls = 0;
        if (s == DurableStage::BeforeAppend && ++calls == 2)
            ps::set_fault_for_test(ps::FaultPoint::JournalSync, ps::FaultAction::Fail);
    });
    Gateway g(fixture.config);
    Peer p(g);
    p.login(g);
    ASSERT_TRUE(p.send(order()));
    Frame f;
    EXPECT_FALSE(p.receive(f));
    g.stop();
    EXPECT_FALSE(g.pending_report(1));
    fixture.config.create = false;
    EXPECT_THROW((void)Gateway(fixture.config), std::exception);
    EXPECT_THROW((void)inspect_durable(fixture.config), std::exception);
}
TEST(DurableGateway, ProcessExitBeforeReplyRecoversOneOrder) {
    Fixture fixture;
    ASSERT_EXIT(
        {
            Hook hook([](DurableStage s) noexcept {
                static thread_local int calls = 0;
                if (s == DurableStage::BeforeReply && ++calls == 2)
                    ::_exit(77);
            });
            Gateway g(fixture.config);
            Peer p(g);
            p.login(g);
            Frame f;
            (void)p.exchange(order(), f);
            ::_exit(1);
        },
        ::testing::ExitedWithCode(77), "");
    fixture.config.create = false;
    auto info = inspect_durable(fixture.config);
    EXPECT_EQ(info.lsn, 2);
    Gateway g(fixture.config);
    Peer p(g);
    p.login(g);
    EXPECT_EQ(word(p.next(MessageType::Execution), 24), info.high_water);
    EXPECT_EQ(p.ask(order(), MessageType::OrderAck).payload[8], 0);
    g.stop();
    EXPECT_EQ(inspect_durable(fixture.config).high_water, info.high_water);
}

TEST(DurableGateway, LostCheckpointAndUninstalledCommitAreDistinct) {
    for (auto stage : {DurableStage::AfterJournal, DurableStage::BeforeInstall}) {
        Fixture fixture;
        ASSERT_EXIT(
            {
                static DurableStage target = stage;
                Hook hook([](DurableStage s) noexcept {
                    static thread_local int calls = 0;
                    if (s == target && ++calls == 2)
                        ::_exit(76);
                });
                Gateway g(fixture.config);
                Peer p(g);
                p.login(g);
                Frame f;
                (void)p.exchange(order(), f);
                ::_exit(1);
            },
            ::testing::ExitedWithCode(76), "");
        fixture.config.create = false;
        if (stage == DurableStage::AfterJournal) {
            EXPECT_THROW((void)inspect_durable(fixture.config), std::exception);
            EXPECT_THROW((void)Gateway(fixture.config), std::exception);
        } else {
            auto info = inspect_durable(fixture.config);
            EXPECT_EQ(info.lsn, 2);
            Gateway g(fixture.config);
            Peer p(g);
            p.login(g);
            EXPECT_EQ(word(p.next(MessageType::Execution), 24), info.high_water);
            g.stop();
            EXPECT_FALSE(g.failed());
        }
    }
}
TEST(DurableGateway, ProcessHighWaterCannotMoveBackward) {
    Fixture fixture;
    {
        Gateway g(fixture.config);
        g.stop();
    }
    fixture.config.create = false;
    auto before = inspect_durable(fixture.config);
    {
        chronos::exchange::Exchange other;
        ASSERT_TRUE(other.open_session(1));
        ASSERT_EQ(other.submit(1, 1, 1, chronos::core::SymbolId{7}, chronos::core::Side::Buy,
                               chronos::core::OrderType::Limit, 100, 2),
                  chronos::exchange::Result::Accepted);
    }
    EXPECT_THROW((void)Gateway(fixture.config), std::exception);
    EXPECT_EQ(inspect_durable(fixture.config).state, before.state);
}
TEST(DurableGateway, ControlAndOverflowRejectionsSurviveReconnect) {
    Fixture fixture;
    {
        Gateway g(fixture.config);
        Peer p(g);
        p.login(g);
        chronos::exchange::RiskLimits limits;
        limits.allowed_symbols = {7, 8};
        limits.max_order_quantity = 3;
        ASSERT_TRUE(g.configure_risk(1, limits));
        auto overflow = order();
        put(overflow, INT64_MAX, 14);
        put(overflow, 3, 22);
        EXPECT_EQ(p.ask(overflow, MessageType::OrderAck).payload[8],
                  static_cast<unsigned>(chronos::exchange::Result::RiskOverflow));
        g.stop();
    }
    fixture.config.create = false;
    Gateway g(fixture.config);
    Peer p(g);
    p.login(g);
    auto big = order(2);
    put(big, 4, 22);
    EXPECT_EQ(p.ask(big, MessageType::OrderAck).payload[8],
              static_cast<unsigned>(chronos::exchange::Result::RiskQuantity));
    auto denied = order(3);
    denied.payload[11] = 9;
    EXPECT_EQ(p.ask(denied, MessageType::OrderAck).payload[8],
              static_cast<unsigned>(chronos::exchange::Result::RiskSymbol));
    g.stop();
    EXPECT_FALSE(g.failed());
    EXPECT_EQ(inspect_durable(fixture.config).trades, 0);
}
TEST(DurableGateway, BoundedJournalFencesFurtherRequests) {
    Fixture fixture;
    Gateway g(fixture.config);
    Peer p(g);
    p.login(g);
    for (U i = 1; i <= 127; ++i) {
        auto reject = order(i);
        put(reject, 0, 22);
        ASSERT_EQ(p.ask(reject, MessageType::OrderAck).payload[8],
                  static_cast<unsigned>(chronos::exchange::Result::RiskQuantity));
    }
    Frame f;
    EXPECT_FALSE(p.exchange(order(128), f));
    g.stop();
    EXPECT_TRUE(g.failed());
    EXPECT_FALSE(g.pending_report(1));
    fixture.config.create = false;
    EXPECT_EQ(inspect_durable(fixture.config).lsn, 128);
    EXPECT_THROW((void)Gateway(fixture.config), std::exception);
}
TEST(DurableGateway, SameEpochReconnectAndIndependentReplay) {
    Fixture fixture;
    Gateway g(fixture.config);
    Frame first;
    {
        Peer p(g);
        p.login(g);
        ASSERT_EQ(p.ask(order(), MessageType::OrderAck).payload[8], 0);
        first = p.next(MessageType::Execution);
    }
    std::unique_ptr<Peer> resumed;
    for (int i = 0; i < 50 && !resumed; ++i) {
        auto peer = std::make_unique<Peer>(g);
        Frame response;
        ASSERT_TRUE(peer->exchange(hello(g), response));
        if (response.type == MessageType::HelloAck)
            resumed = std::move(peer);
        else
            std::this_thread::sleep_for(10ms);
    }
    ASSERT_TRUE(resumed);
    EXPECT_EQ(resumed->next(MessageType::Execution).payload, first.payload);
    EXPECT_EQ(resumed->ask(order(), MessageType::OrderAck).payload[8], 0);
    Frame sub;
    sub.type = MessageType::Subscribe;
    sub.payload_size = 4;
    sub.payload[3] = 7;
    ASSERT_EQ(resumed->ask(sub, MessageType::MarketAck).payload[4], 0);
    auto data = resumed->next(MessageType::MarketData);
    auto oracle =
        chronos::exchange::Exchange::isolated(16, 1024, 128, 1024, 0, word(first, 24) - 1);
    ASSERT_TRUE(oracle->open_session(1));
    chronos::core::SymbolId symbol{7};
    ASSERT_EQ(oracle->submit(1, 1, 1, symbol, chronos::core::Side::Buy,
                             chronos::core::OrderType::Limit, 100, 2),
              chronos::exchange::Result::Accepted);
    ASSERT_TRUE(oracle->subscribe(1, symbol));
    auto expected = oracle->market_front(1);
    ASSERT_TRUE(expected);
    EXPECT_EQ(word(data, 4), expected->sequence);
    EXPECT_EQ(word(data, 13), static_cast<U>(expected->bid_price));
    EXPECT_EQ(word(data, 21), expected->bid_quantity);
    auto report = oracle->front(1);
    ASSERT_TRUE(report);
    EXPECT_EQ(word(first), report->sequence);
    EXPECT_EQ(word(first, 8), report->command_sequence);
    EXPECT_EQ(word(first, 24), report->internal_order_id);
    EXPECT_EQ(first.payload[44], static_cast<unsigned>(report->kind));
    g.stop();
    fixture.config.create = false;
    EXPECT_EQ(inspect_durable(fixture.config).high_water, report->internal_order_id);
}
TEST(DurableGateway, FeedGapRequiresFreshSnapshotAfterRestart) {
    Fixture fixture;
    {
        Gateway g(fixture.config);
        Peer p(g);
        p.login(g);
        for (U i = 1; i <= 33; i++) {
            ASSERT_EQ(p.ask(order(i), MessageType::OrderAck).payload[8], 0);
            if (i == 1)
                p.next(MessageType::Execution);
        }
        Peer seller(g);
        seller.login(g, 2);
        Frame sub;
        sub.type = MessageType::Subscribe;
        sub.payload_size = 4;
        sub.payload[3] = 7;
        ASSERT_EQ(p.ask(sub, MessageType::MarketAck).payload[4], 0);
        auto snapshot = p.next(MessageType::MarketData);
        EXPECT_EQ(word(snapshot, 21), 66);
        auto sell = order(1, true);
        put(sell, 66, 22);
        ASSERT_EQ(seller.ask(sell, MessageType::OrderAck).payload[8], 0);
        for (U i = 1; i <= 32; i++) {
            auto trade = p.next(MessageType::MarketData);
            ASSERT_EQ(trade.payload[12], 2);
            EXPECT_EQ(word(trade, 4), word(snapshot, 4) + i);
            EXPECT_EQ(word(trade, 45), 100);
            EXPECT_EQ(word(trade, 53), 2);
        }
        auto gap = p.next(MessageType::MarketData);
        EXPECT_EQ(gap.payload[12], 3);
        EXPECT_EQ(word(gap, 4), word(snapshot, 4) + 33);
        g.stop();
        ASSERT_FALSE(g.failed());
    }
    fixture.config.create = false;
    EXPECT_EQ(inspect_durable(fixture.config).trades, 33);
    Gateway g(fixture.config);
    Peer p(g);
    p.login(g);
    p.next(MessageType::Execution);
    Frame sub;
    sub.type = MessageType::Subscribe;
    sub.payload_size = 4;
    sub.payload[3] = 7;
    ASSERT_EQ(p.ask(sub, MessageType::MarketAck).payload[4], 0);
    auto book = p.next(MessageType::MarketData);
    EXPECT_EQ(book.payload[12], 0);
    EXPECT_EQ(word(book, 4), 67);
    EXPECT_EQ(word(book, 21), 0);
}
TEST(DurableGateway, CheckpointFailureAfterJournalSuppressesAllOutput) {
    Fixture fixture;
    static fs::path path;
    path = fixture.config.trust / "live.anchor.tmp";
    Hook hook([](DurableStage s) noexcept {
        static thread_local int calls = 0;
        if (s == DurableStage::AfterJournal && ++calls == 2)
            std::ofstream(path) << "stale";
    });
    Gateway g(fixture.config);
    Peer p(g);
    p.login(g);
    Frame f;
    EXPECT_FALSE(p.exchange(order(), f));
    g.stop();
    EXPECT_TRUE(g.failed());
    EXPECT_FALSE(g.pending_report(1));
    fixture.config.create = false;
    EXPECT_THROW((void)inspect_durable(fixture.config), std::exception);
    EXPECT_THROW((void)Gateway(fixture.config), std::exception);
    EXPECT_EQ(fs::file_size(path), 5);
}
// Construct a fresh disposable fixture independently of the live encoder.
// No process allocator test hook or existing history is used.
namespace {
void write_genesis(Fixture &fixture, U scope, U base) {
    constexpr U profile = 0x4348524c49563034ULL;
    using Buffer = std::vector<std::uint8_t>;
    auto push = [](Buffer &b, U value) {
        std::array<std::uint8_t, 8> field{};
        write_u64(field, value);
        b.insert(b.end(), field.begin(), field.end());
    };
    Buffer config;
    for (auto v : std::array<U, 14>{profile, scope, 16, 1024, 128, 1024, base, INT64_MAX,
                                    UINT64_MAX, UINT64_MAX, 1024, INT64_MAX, 1000000, 0})
        push(config, v);
    for (U i : {1U, 2U}) {
        push(config, i);
        ps::Digest secret{};
        secret.fill(i == 1 ? 0xaa : 0xbb);
        auto hash = chronos::journal::sha256(secret);
        config.insert(config.end(), hash.begin(), hash.end());
    }
    auto x = chronos::exchange::Exchange::isolated(16, 1024, 128, 1024, 0, base);
    auto words = x->isolated_continuation_state(1024);
    Buffer state;
    push(state, profile);
    push(state, words.size());
    for (auto w : words)
        push(state, w);
    push(state, 0);
    push(state, 0);
    ps::Identity id{{7}, {8}, chronos::journal::sha256(config), chronos::journal::sha256(state)};
    ps::Writer writer(fixture.config.directory, id);
    auto manifest = ps::encode_manifest({id, writer.boundary()});
    Buffer data;
    push(data, profile);
    push(data, base);
    data.insert(data.end(), manifest.begin(), manifest.end());
    auto path = fixture.config.trust / "live.anchor";
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char *>(data.data()),
               static_cast<std::streamsize>(data.size()));
    ASSERT_EQ(::chmod(path.c_str(), 0600), 0);
    fixture.config.create = false;
}
} // namespace
TEST(DurableGateway, IsolatedAllocatorScopeRefused) {
    Fixture fixture;
    write_genesis(fixture, 1, 0);
    EXPECT_THROW((void)inspect_durable(fixture.config), std::exception);
    EXPECT_THROW((void)Gateway(fixture.config), std::exception);
}
TEST(DurableGateway, LastProcessIdAndExhaustionSurviveRestart) {
    Fixture fixture;
    write_genesis(fixture, 2, UINT64_MAX - 1);
    ASSERT_EQ(inspect_durable(fixture.config).high_water, UINT64_MAX - 1);
    // Keep the exhausted process allocator confined even in an unfiltered run.
    ASSERT_EXIT(
        {
            {
                Gateway g(fixture.config);
                Peer p(g);
                p.login(g);
                if (p.ask(order(), MessageType::OrderAck).payload[8] != 0 ||
                    word(p.next(MessageType::Execution), 24) != UINT64_MAX)
                    ::_exit(2);
                g.stop();
                if (g.failed())
                    ::_exit(3);
            }
            Gateway g(fixture.config);
            Peer p(g);
            p.login(g);
            if (word(p.next(MessageType::Execution), 24) != UINT64_MAX)
                ::_exit(4);
            if (p.ask(order(2), MessageType::OrderAck).payload[8] !=
                static_cast<unsigned>(chronos::exchange::Result::CounterExhausted))
                ::_exit(5);
            g.stop();
            ::_exit(g.failed() || ::testing::Test::HasFailure() ? 6 : 0);
        },
        ::testing::ExitedWithCode(0), "");
    EXPECT_EQ(inspect_durable(fixture.config).high_water, UINT64_MAX);
}
TEST(DurableGateway, NoReplyWhileCheckpointConfirmedButNotInstalled) {
    static std::atomic_bool waiting{false}, release{false};
    waiting = false;
    release = false;
    Fixture fixture;
    Hook hook([](DurableStage stage) noexcept {
        static thread_local int count = 0;
        if (stage == DurableStage::BeforeInstall && ++count == 2) {
            waiting = true;
            auto until = std::chrono::steady_clock::now() + 3s;
            while (!release && std::chrono::steady_clock::now() < until)
                std::this_thread::sleep_for(1ms);
        }
    });
    Gateway g(fixture.config);
    Client p(g.port(), 300ms, {}, WireMode::Durable);
    Frame response;
    ASSERT_TRUE(p.exchange(hello(g), response));
    ASSERT_EQ(response.type, MessageType::HelloAck);
    ASSERT_TRUE(p.send(order()));
    for (int i = 0; i < 2000 && !waiting; ++i)
        std::this_thread::sleep_for(1ms);
    EXPECT_TRUE(waiting);
    EXPECT_FALSE(p.receive(response));
    release = true;
    ASSERT_TRUE(p.receive(response));
    EXPECT_EQ(response.type, MessageType::OrderAck);
    ASSERT_TRUE(p.receive(response));
    EXPECT_EQ(response.type, MessageType::Execution);
}
TEST(DurableGateway, PositionLimitsAndFifoSurviveTwoRestarts) {
    Fixture fixture;
    U first = 0;
    {
        Gateway g(fixture.config);
        Peer buyer(g);
        buyer.login(g);
        chronos::exchange::RiskLimits limits;
        limits.max_abs_position = 4;
        ASSERT_TRUE(g.configure_risk(1, limits));
        ASSERT_EQ(buyer.ask(order(), MessageType::OrderAck).payload[8], 0);
        first = word(buyer.next(MessageType::Execution), 24);
        ASSERT_EQ(buyer.ask(order(2), MessageType::OrderAck).payload[8], 0);
        g.stop();
        ASSERT_FALSE(g.failed());
    }
    fixture.config.create = false;
    for (U i = 0; i < 2; ++i) {
        Gateway g(fixture.config);
        Peer seller(g);
        seller.login(g, 2);
        if (i != 0) {
            auto replayed = seller.next(MessageType::Execution);
            EXPECT_EQ(word(replayed, 24), first + 2);
            EXPECT_EQ(replayed.request_id, 1);
        }
        ASSERT_EQ(seller.ask(order(i + 1, true), MessageType::OrderAck).payload[8], 0);
        if (i == 0)
            EXPECT_EQ(word(seller.next(MessageType::Execution), 24), first + 2);
        Peer buyer(g);
        buyer.login(g);
        EXPECT_EQ(word(buyer.next(MessageType::Execution), 24), first);
        // Filled position plus same-side resting reservations stays at four.
        EXPECT_EQ(buyer.ask(order(3 + i), MessageType::OrderAck).payload[8],
                  static_cast<unsigned>(chronos::exchange::Result::RiskPosition));
        g.stop();
        ASSERT_FALSE(g.failed());
        ASSERT_EQ(g.trade_count(), i + 1);
        auto trade = g.trade(i);
        ASSERT_TRUE(trade);
        EXPECT_EQ(trade->buy_internal_id, first + i);
        EXPECT_EQ(trade->sell_internal_id, first + 2 + i);
        EXPECT_EQ(inspect_durable(fixture.config).high_water, first + 2 + i);
    }
}
TEST(DurableGateway, CorruptionRefusesInspectionAndStartupWithoutWriting) {
    for (auto file : {"chronos-stor01.journal", "chronos-stor01.manifest", "live.anchor"}) {
        Fixture fixture;
        {
            Gateway g(fixture.config);
            Peer p(g);
            p.login(g);
            g.stop();
            ASSERT_FALSE(g.failed());
        }
        fixture.config.create = false;
        auto path = (std::string_view(file) == "live.anchor" ? fixture.config.trust
                                                             : fixture.config.directory) /
                    file;
        {
            std::fstream data(path, std::ios::binary | std::ios::out | std::ios::in);
            data.seekg(-1, std::ios::end);
            auto byte = data.get();
            data.seekp(-1, std::ios::end);
            data.put(static_cast<char>(byte ^ 1));
            ASSERT_TRUE(data);
        }
        auto snapshot = [&] {
            std::map<fs::path, std::string> result;
            for (const auto &dir : {fixture.config.trust, fixture.config.directory})
                for (const auto &entry : fs::directory_iterator(dir)) {
                    std::ifstream bytes(entry.path(), std::ios::binary);
                    result[entry.path()] = std::string(std::istreambuf_iterator<char>(bytes), {});
                }
            return result;
        };
        auto before = snapshot();
        EXPECT_THROW((void)inspect_durable(fixture.config), std::exception);
        EXPECT_THROW((void)Gateway(fixture.config), std::exception);
        EXPECT_EQ(snapshot(), before);
    }
}
