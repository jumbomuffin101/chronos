#include "chronos/journal/semantic_replay.hpp"
#include "golden_operations.hpp"

#include <gtest/gtest.h>
#include <map>
#include <string>
#include <unistd.h>

namespace ct = chronos::journal::canonical_transaction;
namespace ps = chronos::journal::posix_storage;
namespace sr = chronos::journal::semantic_replay;
using Replay = chronos::exchange::RestrictedReplay;

namespace {
// Parse only the independently specified CHRCST01 layout to locate fields;
// this helper does not reconstruct or supply state to the replay engine.
std::map<std::string, std::size_t> offsets(const ct::Bytes &bytes) {
    std::map<std::string, std::size_t> result;
    std::size_t pos = 0;
    const auto get = [&]() {
        std::uint64_t value = 0;
        for (int i = 0; i < 8; ++i)
            value = (value << 8) | bytes.at(pos++);
        return value;
    };
    const auto mark = [&](const std::string &name) {
        result.try_emplace(name, pos + 7);
        return get();
    };
    for (int i = 0; i < 6; ++i)
        (void)get();
    (void)mark("allocator high-water");
    for (int i = 0; i < 3; ++i)
        (void)get();
    const auto sessions = get();
    for (std::uint64_t s = 0; s < sessions; ++s) {
        (void)mark("session identity / report recipient");
        (void)mark("session lifecycle");
        (void)mark("risk limit");
        for (int i = 0; i < 5; ++i)
            (void)get();
        const auto allowed = get();
        for (std::uint64_t i = 0; i < allowed; ++i)
            (void)get();
        const auto requests = get();
        for (std::uint64_t i = 0; i < requests; ++i)
            (void)get();
        const auto positions = get();
        for (std::uint64_t i = 0; i < positions; ++i) {
            (void)get();
            (void)mark("position");
        }
        const auto reports = get();
        for (std::uint64_t i = 0; i < reports; ++i) {
            (void)mark("private report sequence");
            for (int j = 0; j < 6; ++j)
                (void)get();
            (void)mark("report price");
            (void)mark("report quantity");
            (void)mark("report remainder");
            (void)get();
        }
        (void)get();
    }
    const auto orders = get();
    for (std::uint64_t i = 0; i < orders; ++i) {
        (void)mark("order owner");
        for (int j = 0; j < 5; ++j)
            (void)get();
    }
    const auto trades = get();
    for (std::uint64_t i = 0; i < trades; ++i) {
        (void)get();
        (void)get();
        (void)mark("buyer / aggressor");
        (void)mark("seller / counterparty");
        (void)mark("buy order identity");
        (void)mark("sell order identity");
        (void)get();
        (void)mark("fill price");
        (void)mark("fill quantity");
    }
    const auto feeds = get();
    for (std::uint64_t i = 0; i < feeds * 2; ++i)
        (void)get();
    const auto engines = get();
    for (std::uint64_t i = 0; i < engines; ++i) {
        for (int j = 0; j < 6; ++j)
            (void)get();
        for (int side = 0; side < 2; ++side) {
            const auto levels = get();
            for (std::uint64_t l = 0; l < levels; ++l) {
                (void)mark("book price");
                (void)mark("book aggregate quantity");
                const auto count = get();
                for (std::uint64_t k = 0; k < count; ++k) {
                    (void)mark("FIFO order identity");
                    (void)mark("resting remainder");
                    (void)mark("FIFO sequence");
                }
            }
        }
    }
    if (pos != bytes.size())
        throw std::logic_error("canonical layout mismatch");
    return result;
}
struct Archive {
    char path[40] = "/tmp/chronos-semantic-XXXXXX";
    ct::Expected expected{};
    ps::Digest final{};
    explicit Archive(bool gated, int mutation = 0, const std::string &field = {}) {
        if (!::mkdtemp(path))
            throw std::runtime_error("mkdtemp failed");
        ps::Identity id{};
        id.context[0] = 1;
        id.epoch[0] = 2;
        Replay initial;
        id.initial_state = chronos::journal::sha256(initial.canonical_state());
        std::array<std::uint8_t, 40> config{};
        config[7] = 16;
        config[15] = config[23] = config[31] = config[39] = 128;
        id.configuration = chronos::journal::sha256(config);
        if (mutation == 3)
            id.initial_state[0] ^= 1;
        std::unique_ptr<Replay> owner;
        if (gated)
            owner = std::make_unique<Replay>(Replay::InMemoryAuthorization{}, id.context);
        else
            owner = std::make_unique<Replay>();
        ps::Boundary boundary{};
        ps::Digest prefix{};
        const auto operations = golden_operations::sequence();
        {
            ps::Writer writer(path, id);
            for (std::size_t i = 0; i < operations.size(); ++i) {
                if (!owner->apply(operations[i]).committed)
                    throw std::runtime_error("record failed");
                auto evidence = owner->recorded_evidence(i);
                if (i == 0 && mutation == 1) {
                    evidence.outcome = 2;
                    evidence.legacy_record[31] = 2;
                }
                if (i == 6 && mutation == 2)
                    evidence.canonical_state.back() ^= 1;
                if (i == 6 && mutation == 4)
                    evidence.legacy_record.back() ^= 1;
                if (i == 8 && mutation == 5) {
                    evidence.operation.args[1] = 2;
                    evidence.legacy_record[47] = 2;
                }
                if (i == 11 && mutation == 6) {
                    evidence.outcome = 16;
                    evidence.legacy_record[31] = 16;
                }
                if (i == 2 && mutation == 7) {
                    evidence.outcome = 2;
                    evidence.legacy_record[31] = 2;
                }
                if (!field.empty() &&
                    i == (field == "FIFO order identity" || field == "FIFO sequence" ? 5U : 6U))
                    evidence.canonical_state.at(offsets(evidence.canonical_state).at(field)) ^= 1;
                const auto payload = ct::encode(id, evidence);
                boundary = writer.append(payload, chronos::journal::sha256(payload),
                                         chronos::journal::sha256(evidence.canonical_state), false);
                prefix = evidence.authorization_prefix;
            }
        }
        expected = {id, boundary, 1, operations.size(), gated, {}, prefix};
        final = chronos::journal::sha256(owner->canonical_state());
    }
    ~Archive() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};
} // namespace

TEST(SemanticReplay, NamedCanonicalFieldsFailAfterStructuralVerification) {
    const std::array fields{"allocator high-water",
                            "session identity / report recipient",
                            "session lifecycle",
                            "risk limit",
                            "position",
                            "private report sequence",
                            "report price",
                            "report quantity",
                            "report remainder",
                            "order owner",
                            "buyer / aggressor",
                            "seller / counterparty",
                            "buy order identity",
                            "sell order identity",
                            "fill price",
                            "fill quantity",
                            "book price",
                            "book aggregate quantity",
                            "FIFO order identity",
                            "resting remainder",
                            "FIFO sequence"};
    for (const auto *field : fields) {
        SCOPED_TRACE(field);
        Archive archive(false, 0, field);
        ASSERT_EQ(ct::verify_files(archive.path, archive.expected).status,
                  ct::FileStatus::Verified);
        EXPECT_EQ(sr::verify(archive.path, archive.expected).status, sr::Status::StateMismatch);
    }
}

TEST(SemanticReplay, VerifiedGatedAndDirectIndependentRepeat) {
    for (bool gated : {false, true}) {
        SCOPED_TRACE(gated);
        Archive archive(gated);
        const auto first = sr::verify(archive.path, archive.expected);
        const auto second = sr::verify(archive.path, archive.expected);
        ASSERT_EQ(first.status, sr::Status::Verified);
        EXPECT_EQ(second.status, sr::Status::Verified);
        EXPECT_EQ(first.operations, 12U);
        EXPECT_EQ(first.terminal_sequence, 12U);
        EXPECT_EQ(first.terminal.lsn, 12U);
        EXPECT_EQ(first.final_state, archive.final);
        EXPECT_EQ(first.final_state, second.final_state);
        EXPECT_EQ(first.gated, gated);
    }
}

TEST(SemanticReplay, StructurallyValidWrongOutcomeAndCanonicalStateFailClosed) {
    for (int mutation : {1, 2, 4, 5, 6, 7}) {
        SCOPED_TRACE(mutation);
        Archive archive(false, mutation);
        ASSERT_EQ(ct::verify_files(archive.path, archive.expected).status,
                  ct::FileStatus::Verified);
        const auto result = sr::verify(archive.path, archive.expected);
        EXPECT_EQ(result.status, mutation == 2   ? sr::Status::StateMismatch
                                 : mutation == 4 ? sr::Status::LegacyMismatch
                                                 : sr::Status::OutcomeMismatch);
        EXPECT_EQ(result.operations, 0U);
        EXPECT_EQ(result.terminal.lsn, 0U);
    }
}

TEST(SemanticReplay, RejectsWrongInitialAndTerminal) {
    Archive wrong(false, 3);
    ASSERT_EQ(ct::verify_files(wrong.path, wrong.expected).status, ct::FileStatus::Verified);
    EXPECT_EQ(sr::verify(wrong.path, wrong.expected).status, sr::Status::InitialStateMismatch);
    auto terminal = wrong.expected;
    --terminal.terminal.offset;
    EXPECT_EQ(sr::verify(wrong.path, terminal).status, sr::Status::StorageFailure);
}

TEST(SemanticReplay, ReadFaultFailsClosedAndInterruptedReadRetries) {
    Archive archive(true);
    ps::set_reopen_read_fault_for_test(ps::ReopenReadFault::Error);
    EXPECT_EQ(sr::verify(archive.path, archive.expected).status, sr::Status::StorageFailure);
    ps::set_reopen_read_fault_for_test(ps::ReopenReadFault::InterruptOnce);
    EXPECT_EQ(sr::verify(archive.path, archive.expected).status, sr::Status::Verified);
    ps::set_reopen_read_fault_for_test(ps::ReopenReadFault::None);
}

TEST(SemanticReplay, DoesNotConsumeLiveOrOtherIsolatedOrderIds) {
    using namespace chronos;
    const auto live_order = [] {
        exchange::Exchange book;
        EXPECT_TRUE(book.open_session(1));
        EXPECT_EQ(book.submit(1, 1, 1, core::SymbolId{1}, core::Side::Buy, core::OrderType::Limit,
                              100, 1),
                  exchange::Result::Accepted);
        const auto report = book.front(1);
        EXPECT_TRUE(report.has_value());
        return report ? report->internal_order_id : 0;
    };
    Archive archive(true);
    auto other = exchange::Exchange::isolated();
    ASSERT_TRUE(other->open_session(1));
    const auto other_before = other->verification_state();
    const auto before = live_order();
    ASSERT_EQ(sr::verify(archive.path, archive.expected).status, sr::Status::Verified);
    EXPECT_EQ(other->verification_state(), other_before);
    EXPECT_EQ(live_order(), before + 1);
}
