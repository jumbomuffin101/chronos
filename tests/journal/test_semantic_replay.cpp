#include "chronos/journal/semantic_replay.hpp"
#include "chronos/exchange/prepared_handoff.hpp"
#include "golden_operations.hpp"

#include <gtest/gtest.h>
#include <fstream>
#include <map>
#include <random>
#include <string>
#include <sys/wait.h>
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
    explicit Archive(bool gated, int mutation = 0, const std::string &field = {},
                     std::size_t count = golden_operations::sequence().size()) {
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
            boundary = writer.boundary();
            for (std::size_t i = 0; i < count; ++i) {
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
                if (i + 1 == count && (mutation == 8 || mutation == 9)) {
                    // Keep the final gated request and hashes structurally consistent
                    // with a canonical state that execution cannot reproduce.
                    auto &request = evidence.authorization_request;
                    if (mutation == 8) {
                        evidence.canonical_state.back() ^= 1;
                        request.at(request.size() - 137) ^= 1;
                    } else {
                        const auto high = offsets(evidence.canonical_state).at("allocator high-water");
                        for (std::size_t j = high - 7; j <= high; ++j) {
                            evidence.canonical_state.at(j) = 0xff;
                            request.at(232 + evidence.legacy_record.size() + j) = 0xff;
                        }
                    }
                    const auto digest = chronos::journal::sha256(evidence.canonical_state);
                    std::copy(digest.begin(), digest.end(), request.end() - 32);
                    evidence.authorization_prefix = chronos::journal::sha256(request);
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
        expected = {id, boundary, 1, count, gated, {}, prefix};
        final = chronos::journal::sha256(owner->canonical_state());
    }
    ~Archive() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

auto file_hashes(const std::filesystem::path &path) {
    std::map<std::string, ps::Digest> hashes;
    for (const auto &entry : std::filesystem::directory_iterator(path)) {
        std::ifstream file(entry.path(), std::ios::binary);
        if (!file)
            throw std::runtime_error("fixture read failed");
        const ct::Bytes bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        hashes.emplace(entry.path().filename(), chronos::journal::sha256(bytes));
    }
    return hashes;
}

std::string hex_bytes(const auto &bytes) {
    std::string text;
    for (const auto byte : bytes) {
        text += "0123456789abcdef"[byte >> 4];
        text += "0123456789abcdef"[byte & 15];
    }
    return text;
}

void inspect(const Archive &archive, const ct::Expected &anchor, int expected_exit,
             const char *scope = "1") {
    const auto before = file_hashes(archive.path);
    const auto &id = anchor.identity;
    const auto &end = anchor.terminal;
    const std::array<std::string, 10> args{
        hex_bytes(id.context), hex_bytes(id.epoch), hex_bytes(id.configuration),
        hex_bytes(id.initial_state), scope, std::to_string(end.lsn), std::to_string(end.offset),
        std::to_string(end.generation), hex_bytes(end.prefix), hex_bytes(anchor.final_recorder_prefix)};
    const auto child = ::fork();
    ASSERT_GE(child, 0);
    if (child == 0) {
        ::execl(CHRONOS_INSPECT, CHRONOS_INSPECT, "--preflight", archive.path, args[0].c_str(),
                args[1].c_str(), args[2].c_str(), args[3].c_str(), args[4].c_str(), args[5].c_str(),
                args[6].c_str(), args[7].c_str(), args[8].c_str(), args[9].c_str(), nullptr);
        ::_exit(127);
    }
    int status = 0;
    ASSERT_EQ(::waitpid(child, &status, 0), child);
    ASSERT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), expected_exit);
    EXPECT_EQ(file_hashes(archive.path), before);
}
} // namespace

TEST(PosixResume, SelfConsistentExhaustedAllocatorCannotOverrideReplayedHighWater) {
    Archive archive(true, 9);
    ASSERT_EQ(ct::verify_files(archive.path, archive.expected).status, ct::FileStatus::Verified);
    const auto before = file_hashes(archive.path);
    EXPECT_EQ(sr::preflight(archive.path, archive.expected, 1).status, sr::Status::StateMismatch);
    EXPECT_THROW((void)chronos::exchange::PreparedHandoff::resume({archive.expected, 1}, archive.path),
                 std::runtime_error);
    EXPECT_EQ(file_hashes(archive.path), before);
}

TEST(Preflight, ExternalCheckpointAndCleanGenesis) {
    Archive genesis(true, 0, {}, 0);
    inspect(genesis, genesis.expected, 0);
    Archive history(true);
    inspect(history, history.expected, 0);
    inspect(history, history.expected, 2, "18446744073709551616");
    inspect(history, history.expected, 3, "2");
    auto anchor = history.expected;
    anchor.identity.epoch[0] ^= 1;
    inspect(history, anchor, 4);
    anchor = history.expected;
    anchor.identity.configuration[0] ^= 1;
    inspect(history, anchor, 3);
    anchor = history.expected;
    anchor.identity.initial_state[0] ^= 1;
    inspect(history, anchor, 4);
    anchor = history.expected;
    anchor.final_recorder_prefix[0] ^= 1;
    inspect(history, anchor, 5);
    Archive prefix(true, 0, {}, 3);
    inspect(prefix, history.expected, 4);
    inspect(history, prefix.expected, 4);
}

TEST(SeededHistory, DirectExchangeAgreesWithGatedEvidenceAndArchivedReplay) {
    using namespace chronos;
    using golden_operations::make;
    for (const auto seed : {17U, 20261218U, 0xffffffffU}) {
        SCOPED_TRACE(seed);
        std::mt19937 random(seed);
        Archive archive(true, 0, {}, 0);
        Archive split(true, 0, {}, 0);
        auto expected = archive.expected;
        Replay recorder(Replay::InMemoryAuthorization{}, expected.identity.context);
        auto reference = exchange::Exchange::isolated(16, 128, 128, 128);
        std::vector<ct::Bytes> payloads;
        {
            ps::Writer writer(archive.path, expected.identity,
                              ps::ContinueClean{expected.terminal});
            const auto record = [&](const Replay::Operation &op, std::uint64_t outcome) {
                SCOPED_TRACE(payloads.size());
                const auto result = recorder.apply(op);
                ASSERT_TRUE(result.committed);
                EXPECT_EQ(result.outcome, outcome);
                const auto evidence = recorder.recorded_evidence(payloads.size());
                ASSERT_EQ(evidence.canonical_state, reference->canonical_isolated_state());
                EXPECT_EQ(evidence.previous_authorization_prefix, expected.final_recorder_prefix);
                expected.final_recorder_prefix = evidence.authorization_prefix;
                const auto &bytes = payloads.emplace_back(ct::encode(expected.identity, evidence));
                expected.terminal = writer.append(bytes, journal::sha256(bytes),
                                                  journal::sha256(evidence.canonical_state), false);
                ++expected.transaction_count;
                EXPECT_EQ(expected.terminal.lsn, expected.transaction_count);
                if (expected.transaction_count == 20) {
                    // Quiescent disposable fixture. Retain the anchor from the writer
                    // independently of the two files consumed by restart.
                    split.expected = expected;
                    for (const auto *name : {"chronos-stor01.journal", "chronos-stor01.manifest"})
                        std::filesystem::copy_file(std::filesystem::path(archive.path) / name,
                                                   std::filesystem::path(split.path) / name,
                                                   std::filesystem::copy_options::overwrite_existing);
                }
            };
            for (std::uint64_t session = 1; session <= 3; ++session) {
                ASSERT_TRUE(reference->open_session(session));
                record(make(Replay::Kind::Open, {session}), 1);
                exchange::RiskLimits risk{10, 10000, 100000, 32, 1000, 200, {1}};
                ASSERT_TRUE(reference->configure_risk(session, risk));
                record(make(Replay::Kind::Risk, {session, 10, 10000, 100000, 32, 1000, 200, 1, 1}),
                       1);
            }
            std::size_t rejected = 0;
            for (std::uint64_t i = 1; i <= 32; ++i) {
                const std::uint64_t session = i <= 2 ? i : 1 + random() % 3;
                const auto request = i % 11 == 0 ? 1 : i;
                Replay::Operation op{};
                exchange::Result outcome;
                if (i % 5 == 0) {
                    const auto target = i - 1;
                    op = make(Replay::Kind::Cancel, {session, request, target});
                    outcome = reference->cancel(session, request, target);
                } else {
                    const std::uint64_t side = i <= 2 ? i - 1 : random() % 2;
                    const std::uint64_t market = i % 7 == 0;
                    const std::uint64_t price = market ? 0 : (i <= 2 ? 100 : 98 + random() % 5);
                    const std::uint64_t quantity = i % 9 == 0 ? 11 : 1 + random() % 10;
                    op = make(Replay::Kind::Submit,
                              {session, request, i, 1, side, market, price, quantity});
                    outcome =
                        reference->submit(session, request, i, core::SymbolId{1},
                                          side ? core::Side::Sell : core::Side::Buy,
                                          market ? core::OrderType::Market : core::OrderType::Limit,
                                          static_cast<core::Price>(price), quantity);
                }
                if (outcome != exchange::Result::Accepted)
                    ++rejected;
                const auto &codes = exchange::operation_result_codes;
                const auto code = std::find(codes.begin(), codes.end(), outcome);
                ASSERT_NE(code, codes.end());
                record(op, 16 + static_cast<std::uint64_t>(code - codes.begin()));
            }
            EXPECT_GT(rejected, 0U);
            EXPECT_GT(reference->trade_count(), 0U);
        }
        const auto before = file_hashes(archive.path);
        const auto files = ct::verify_files(archive.path, expected);
        ASSERT_EQ(files.status, ct::FileStatus::Verified);
        EXPECT_TRUE(std::ranges::equal(payloads, files.transactions()));
        const auto replay = sr::verify(archive.path, expected);
        ASSERT_EQ(replay.status, sr::Status::Verified);
        EXPECT_EQ(replay.final_state, journal::sha256(reference->canonical_isolated_state()));
        EXPECT_EQ(file_hashes(archive.path), before);
        auto resumed = exchange::PreparedHandoff::resume({split.expected, 1}, split.path);
        ASSERT_EQ(resumed->size(), 20U);
        for (std::size_t i = resumed->size(); i < recorder.size(); ++i) {
            const auto evidence = recorder.recorded_evidence(i);
            const auto result = resumed->apply(evidence.operation);
            ASSERT_TRUE(result.committed);
            EXPECT_EQ(result.outcome, evidence.outcome);
            EXPECT_EQ(resumed->canonical_state(), evidence.canonical_state);
            EXPECT_TRUE(std::ranges::equal(resumed->payload(i), payloads[i]));
        }
        resumed.reset();
        EXPECT_EQ(file_hashes(split.path), before);
    }
}

TEST(MalformedCorpus, GatedRequestMutationsAndTruncationsFailClosed) {
    Archive archive(true, 0, {}, 1);
    const auto files = ct::verify_files(archive.path, archive.expected);
    ASSERT_EQ(files.status, ct::FileStatus::Verified);
    ASSERT_EQ(files.transactions().size(), 1U);
    const auto &bytes = files.transactions().front();
    const auto decoded = ct::decode(bytes);
    ASSERT_EQ(decoded.status, ct::DecodeStatus::Valid);
    for (std::size_t length = 0; length < bytes.size(); ++length) {
        const auto truncated = std::span(bytes).first(length);
        EXPECT_EQ(ct::decode(truncated).status, ct::DecodeStatus::Invalid) << length;
    }
    // Recompute both digests so the decoder must check each duplicated request field.
    const auto request_size = decoded.value.request.size();
    ASSERT_GT(request_size, 0U);
    for (std::size_t offset = 0; offset < request_size; ++offset) {
        auto altered = bytes;
        auto body = std::span(altered).first(altered.size() - 32);
        auto request = body.last(request_size);
        request[offset] ^= 1;
        const auto prefix = chronos::journal::sha256(request);
        std::copy(prefix.begin(), prefix.end(), body.begin() + 192);
        const auto checksum = chronos::journal::sha256(body);
        std::copy(checksum.begin(), checksum.end(), altered.end() - 32);
        EXPECT_EQ(ct::decode(altered).status, ct::DecodeStatus::Invalid) << offset;
    }
}

TEST(Preflight, RejectsOpaqueTailTemporaryManifestAndBusyWriter) {
    Archive tail(true);
    std::ofstream(std::filesystem::path(tail.path) / "chronos-stor01.journal",
                  std::ios::binary | std::ios::app).put('x');
    EXPECT_EQ(sr::verify(tail.path, tail.expected).status, sr::Status::Verified);
    inspect(tail, tail.expected, 6);
    Archive temporary(true);
    std::ofstream(std::filesystem::path(temporary.path) / "chronos-stor01.manifest.tmp").put('x');
    inspect(temporary, temporary.expected, 6);
    Archive busy(true);
    ps::Writer writer(busy.path, busy.expected.identity, ps::ContinueClean{busy.expected.terminal});
    inspect(busy, busy.expected, 7);
}

TEST(Preflight, RequiresGatedHistoryAndSemanticAgreement) {
    Archive inconsistent(true, 8);
    ASSERT_EQ(ct::verify_files(inconsistent.path, inconsistent.expected).status,
              ct::FileStatus::Verified);
    EXPECT_EQ(sr::preflight(inconsistent.path, inconsistent.expected, 1).status,
              sr::Status::StateMismatch);
    inspect(inconsistent, inconsistent.expected, 8);
    Archive plain(false);
    inspect(plain, plain.expected, 3);
    Archive valid(true);
    const auto verified = sr::preflight(valid.path, valid.expected, 1);
    ASSERT_EQ(verified.status, sr::Status::Verified);
    EXPECT_EQ(verified.final_state, valid.final);
    EXPECT_EQ(verified.recorder_prefix, valid.expected.final_recorder_prefix);
    EXPECT_EQ(verified.operations, valid.expected.transaction_count);
    std::filesystem::permissions(valid.path, std::filesystem::perms::group_write,
                                 std::filesystem::perm_options::add);
    inspect(valid, valid.expected, 5);
}

TEST(Preflight, CorruptionTruncationAndMismatchedManifestLeaveFilesIntact) {
    Archive history(true);
    const std::filesystem::path directory(history.path);
    const auto journal = directory / "chronos-stor01.journal";
    const auto manifest = directory / "chronos-stor01.manifest";
    Archive prefix(true, 0, {}, 3);
    const auto other = std::filesystem::path(prefix.path) / "chronos-stor01.manifest";
    std::filesystem::copy_file(manifest, other, std::filesystem::copy_options::overwrite_existing);
    inspect(prefix, prefix.expected, 5);
    std::fstream file(journal, std::ios::binary | std::ios::in | std::ios::out);
    file.seekg(ps::header_size + 8);
    const auto original = file.get();
    ASSERT_NE(original, EOF);
    file.seekp(ps::header_size + 8);
    file.put(static_cast<char>(original ^ 1));
    file.close();
    ASSERT_TRUE(file.good());
    inspect(history, history.expected, 5);
    Archive truncated(true);
    std::filesystem::resize_file(std::filesystem::path(truncated.path) / "chronos-stor01.journal",
                                 truncated.expected.terminal.offset - 1);
    inspect(truncated, truncated.expected, 5);
}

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
