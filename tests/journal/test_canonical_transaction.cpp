#include "chronos/journal/canonical_transaction.hpp"
#include "chronos/journal/inspection.hpp"
#include "golden_operations.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <iterator>
#include <unistd.h>

namespace ct = chronos::journal::canonical_transaction;
namespace ps = chronos::journal::posix_storage;
using Replay = chronos::exchange::RestrictedReplay;

TEST(CanonicalTransaction, IndependentRealRecorderGoldenFixtures) {
    const std::array<std::size_t, 12> lengths{1808, 2240, 2272, 3744, 4768, 5904,
                                              9280, 9456, 9104, 9536, 9104, 9104};
    const std::array<std::string_view, 12> digests{
        "8cf100fde03cf09021f422f1dc82121d1e3b4b636e2396019ce920e899667c74",
        "5a54bd806cc4f39c36244f2e2b0675fedd285e1fda0fe8e6b061dbcb9127157c",
        "debf2bbf77bfa0189ffbd882c79ab6f192f5821643db21fcf327dc844975a580",
        "dda99af9804aaafc8e375008473ad53b5ee4d3c023e4bd01929c0ebaea0131b3",
        "f016cae1fe81a8902b878c8b6fc2a3dd64c23654a6dc3da80cd035989d79eabf",
        "70593d6930c81cbb6b97987785b6cb39bec0dd7c9d80b493cbf55cc19f3490dd",
        "f4d1a5bbbfa6eaa128179eaf1ff29bd04f5438996f5f1047abdc9c3b2eef9f63",
        "b182f0e88eb3a27f7230f2d069ae82b16fa1a0f7c5e7e813b5f89ebf0d327a6a",
        "284e2babbf4c0a1a8015f330fc5daec30ffbe72e2cc89173551e34ffc29f30ea",
        "d4e83e70ad07810f864df0e690053235eccdfa0c961fc3b0f896c0e2c91f868b",
        "6eb080a3b5ce3cf6896bc2e179fd1e042d9b8ae959212dfa79297b7614fd27da",
        "4f1a9ff18f09bc110d87fd2fb8e7b43ea89b5f7dd2cdfbc479e23dfd23d706c4"};
    const std::array<std::uint64_t, 12> outcomes{1, 1, 1, 16, 16, 16, 16, 16, 1, 1, 1, 21};
    Replay::AuthorizationIdentity context{};
    context[0] = 1;
    Replay owner(Replay::InMemoryAuthorization{}, context);
    const auto operations = golden_operations::sequence();
    for (std::size_t i = 0; i < operations.size(); ++i) {
        SCOPED_TRACE(i + 1);
        const auto applied = owner.apply(operations[i]);
        ASSERT_TRUE(applied.committed);
        ASSERT_EQ(applied.outcome, outcomes[i]);
        const auto evidence = owner.recorded_evidence(i);
        ps::Identity id{};
        id.context = context;
        id.epoch[0] = 2;
        id.configuration =
            chronos::journal::sha256(std::span(evidence.authorization_request).subspan(24, 40));
        std::copy_n(evidence.authorization_request.end() - 96, 32, id.initial_state.begin());
        const auto name = (i < 9 ? "0" : "") + std::to_string(i + 1) + ".bin";
        std::ifstream file(std::filesystem::path(CHRONOS_TEST_DATA_DIR) / "journal/golden" / name,
                           std::ios::binary);
        ASSERT_TRUE(file.good());
        const ct::Bytes fixture{std::istreambuf_iterator<char>(file),
                                std::istreambuf_iterator<char>()};
        ASSERT_EQ(fixture.size(), lengths[i]);
        const auto digest = chronos::journal::sha256(std::span(fixture).first(fixture.size() - 32));
        constexpr char alphabet[] = "0123456789abcdef";
        std::string encoded_digest;
        for (auto byte : digest) {
            encoded_digest += alphabet[byte >> 4];
            encoded_digest += alphabet[byte & 15];
        }
        EXPECT_EQ(encoded_digest, digests[i]);
        const auto decoded = ct::decode(fixture);
        ASSERT_EQ(decoded.status, ct::DecodeStatus::Valid);
        EXPECT_EQ(decoded.value.sequence, i + 1);
        EXPECT_EQ(decoded.value.kind, static_cast<std::uint64_t>(operations[i].kind));
        EXPECT_EQ(decoded.value.outcome, outcomes[i]);
        EXPECT_EQ(decoded.value.identity.context, id.context);
        EXPECT_EQ(decoded.value.identity.epoch, id.epoch);
        EXPECT_EQ(decoded.value.identity.configuration, id.configuration);
        EXPECT_EQ(decoded.value.identity.initial_state, id.initial_state);
        EXPECT_TRUE(decoded.value.gated);
        EXPECT_EQ(decoded.value.previous_recorder_prefix, evidence.previous_authorization_prefix);
        EXPECT_EQ(decoded.value.recorder_prefix, evidence.authorization_prefix);
        EXPECT_TRUE(std::equal(decoded.value.legacy.begin(), decoded.value.legacy.end(),
                               evidence.legacy_record.begin(), evidence.legacy_record.end()));
        EXPECT_TRUE(std::equal(decoded.value.canonical.begin(), decoded.value.canonical.end(),
                               evidence.canonical_state.begin(), evidence.canonical_state.end()));
        EXPECT_TRUE(std::equal(decoded.value.request.begin(), decoded.value.request.end(),
                               evidence.authorization_request.begin(),
                               evidence.authorization_request.end()));
        EXPECT_EQ(ct::encode(id, evidence), fixture);
    }
}

TEST(CanonicalTransaction, IndependentSyntheticOpenGoldenBytes) {
    // Hand-assembled with Python struct.pack and hashlib.sha256; state is a
    // synthetic byte string, so this fixture is not a semantic replay test.
    constexpr std::string_view hex =
        "43485254584e3031000000010000019401000000000000000000000000000000"
        "0200000000000000000000000000000003000000000000000000000000000000"
        "0000000000000000000000000000000004000000000000000000000000000000"
        "0000000000000000000000000000000000000000000000010000000000000001"
        "0000000000000001000000000000000100000000000000900000000400000000"
        "0000000000000000000000000000000000000000000000000000000000000000"
        "0000000000000000000000000000000000000000000000000000000000000000"
        "4348524f50523031000000000000000100000000000000010000000000000001"
        "0000000000000007000000000000000000000000000000000000000000000000"
        "0000000000000000000000000000000000000000000000000000000000000000"
        "0000000000000000000000000000000000000000000000000000000000000000"
        "0000000000000001000000000000000701020304c466773428808cfc06bce515"
        "35ee0be46504f665c12d05c554c78369083c1d07";
    const auto nibble = [](char c) {
        return static_cast<std::uint8_t>(c <= '9' ? c - '0' : c - 'a' + 10);
    };
    ct::Bytes expected;
    for (std::size_t i = 0; i < hex.size(); i += 2)
        expected.push_back(static_cast<std::uint8_t>((nibble(hex[i]) << 4) | nibble(hex[i + 1])));
    ASSERT_EQ(expected.size(), 404U);
    ps::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    Replay::RecordedEvidence evidence{};
    evidence.sequence = 1;
    evidence.operation.kind = Replay::Kind::Open;
    evidence.operation.args[0] = 7;
    evidence.outcome = 1;
    evidence.legacy_record.assign(expected.begin() + 224, expected.begin() + 368);
    evidence.canonical_state = {1, 2, 3, 4};
    EXPECT_EQ(ct::encode(id, evidence), expected);
    const auto decoded = ct::decode(expected);
    ASSERT_EQ(decoded.status, ct::DecodeStatus::Valid);
    EXPECT_EQ(decoded.value.sequence, 1U);
    EXPECT_EQ(decoded.value.kind, 1U);
    EXPECT_EQ(decoded.value.outcome, 1U);
    EXPECT_FALSE(decoded.value.gated);
    EXPECT_EQ(decoded.value.canonical.size(), 4U);
}

TEST(CanonicalTransaction, OriginalAuthorizedRequestAndCandidateAreBound) {
    Replay::AuthorizationIdentity context{};
    context[0] = 1;
    Replay owner(Replay::InMemoryAuthorization{}, context);
    Replay::Operation op{Replay::Kind::Open};
    op.args[0] = 1;
    ASSERT_TRUE(owner.apply(op).committed);
    const auto evidence = owner.recorded_evidence(0);
    ASSERT_GE(evidence.authorization_request.size(), 136U);
    ps::Identity id{};
    id.context = context;
    id.epoch[0] = 2;
    const auto &request = evidence.authorization_request;
    id.configuration = chronos::journal::sha256(std::span(request).subspan(24, 40));
    std::copy_n(request.end() - 96, 32, id.initial_state.begin());
    const auto bytes = ct::encode(id, evidence);
    const auto decoded = ct::decode(bytes);
    ASSERT_EQ(decoded.status, ct::DecodeStatus::Valid);
    EXPECT_EQ(decoded.value.sequence, 1U);
    EXPECT_TRUE(decoded.value.gated);
    EXPECT_TRUE(std::equal(decoded.value.legacy.begin(), decoded.value.legacy.end(),
                           evidence.legacy_record.begin(), evidence.legacy_record.end()));
    EXPECT_EQ(chronos::journal::sha256(decoded.value.request), evidence.authorization_prefix);
    EXPECT_TRUE(std::equal(bytes.begin(), bytes.begin() + 8, "CHRTXN01"));
    for (const std::size_t position :
         {0U, 16U, 48U, 112U, 120U, 128U, 144U, 148U, 160U, 192U, 224U}) {
        auto altered = bytes;
        altered[position] ^= 1;
        EXPECT_NE(ct::decode(altered).status, ct::DecodeStatus::Valid) << position;
    }
    auto unsupported = bytes;
    unsupported[11] = 2;
    EXPECT_EQ(ct::decode(unsupported).status, ct::DecodeStatus::Unsupported);
    auto trailing = bytes;
    trailing.push_back(0);
    EXPECT_NE(ct::decode(trailing).status, ct::DecodeStatus::Valid);
    auto resigned = bytes;
    resigned[ct::header_size + evidence.legacy_record.size()] ^= 1;
    const auto digest = chronos::journal::sha256(std::span(resigned).first(resigned.size() - 32));
    std::copy(digest.begin(), digest.end(), resigned.end() - 32);
    EXPECT_EQ(ct::decode(resigned).status, ct::DecodeStatus::Invalid);
    const std::vector<std::size_t> fields{
        31,  48,  80,  119, 127,
        135, 143, 147, 151, 155,
        159, 160, 192, 224, ct::header_size + evidence.legacy_record.size()};
    for (const auto position : fields) {
        auto forged = bytes;
        forged[position] ^= 1;
        const auto outer = chronos::journal::sha256(std::span(forged).first(forged.size() - 32));
        std::copy(outer.begin(), outer.end(), forged.end() - 32);
        EXPECT_EQ(ct::decode(forged).status, ct::DecodeStatus::Invalid) << position;
    }
}

TEST(CanonicalTransaction, DirectModeDoesNotInventAuthorization) {
    Replay owner;
    Replay::Operation op{Replay::Kind::Open};
    op.args[0] = 1;
    ASSERT_TRUE(owner.apply(op).committed);
    ps::Identity id{};
    id.context[0] = id.epoch[0] = id.configuration[0] = id.initial_state[0] = 1;
    const auto bytes = ct::encode(id, owner.recorded_evidence(0));
    const auto result = ct::decode(bytes);
    EXPECT_EQ(result.status, ct::DecodeStatus::Valid);
    EXPECT_FALSE(result.value.gated);
}

TEST(CanonicalTransaction, OfflineJournalBindingRejectsTailPromotionAndWrongAnchor) {
    char path[] = "/tmp/chronos-binding-XXXXXX";
    ASSERT_NE(::mkdtemp(path), nullptr);
    struct Cleanup {
        const char *path;
        ~Cleanup() {
            std::error_code ec;
            std::filesystem::remove_all(path, ec);
        }
    } cleanup{path};
    Replay::AuthorizationIdentity context{};
    context[0] = 1;
    Replay owner(Replay::InMemoryAuthorization{}, context);
    Replay::Operation op{Replay::Kind::Open};
    op.args[0] = 1;
    ASSERT_TRUE(owner.apply(op).committed);
    const auto first = owner.recorded_evidence(0);
    ps::Identity id{};
    id.context = context;
    id.epoch[0] = 2;
    id.configuration =
        chronos::journal::sha256(std::span(first.authorization_request).subspan(24, 40));
    std::copy_n(first.authorization_request.end() - 96, 32, id.initial_state.begin());
    std::vector<ct::Bytes> expected_bytes;
    ps::Boundary terminal{};
    {
        ps::Writer writer(path, id);
        const auto operation = [](Replay::Kind kind, std::initializer_list<std::uint64_t> args) {
            Replay::Operation value{kind};
            std::copy(args.begin(), args.end(), value.args.begin());
            return value;
        };
        const std::array operations{operation(Replay::Kind::Open, {2}),
                                    operation(Replay::Kind::Submit, {1, 1, 1, 1, 1, 0, 100, 3}),
                                    operation(Replay::Kind::Submit, {2, 1, 1, 1, 0, 0, 100, 2}),
                                    operation(Replay::Kind::Cancel, {2, 2, 999})};
        for (std::size_t i = 0; i <= operations.size(); ++i) {
            if (i > 0) {
                ASSERT_TRUE(owner.apply(operations[i - 1]).committed);
            }
            const auto evidence = owner.recorded_evidence(static_cast<std::size_t>(i));
            auto bytes = ct::encode(id, evidence);
            const auto hash = chronos::journal::sha256(bytes);
            terminal = writer.append(bytes, hash,
                                     chronos::journal::sha256(evidence.canonical_state), false);
            expected_bytes.push_back(std::move(bytes));
        }
    }
    const auto reopened = ps::reopen_read_only(path, &id);
    ASSERT_EQ(reopened.status, ps::ReopenStatus::Verified);
    ASSERT_EQ(reopened.boundary.prefix, terminal.prefix);
    const auto read = [](const std::filesystem::path &p) {
        std::ifstream f(p, std::ios::binary);
        return ct::Bytes(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    };
    auto journal = read(std::filesystem::path(path) / "chronos-stor01.journal");
    const auto manifest = read(std::filesystem::path(path) / "chronos-stor01.manifest");
    const auto last = owner.recorded_evidence(4);
    EXPECT_NE(last.outcome, 16U); // completed business rejection
    ct::Expected expected{
        id, terminal, 1, 5, true, first.previous_authorization_prefix, last.authorization_prefix};
    const auto verified = ct::verify_committed(journal, manifest, expected);
    ASSERT_TRUE(verified.valid);
    EXPECT_EQ(verified.transactions, expected_bytes);
    {
        const auto directory = std::filesystem::path(path) / "future-schema";
        ASSERT_TRUE(std::filesystem::create_directory(directory));
        auto unsupported = expected_bytes[0];
        unsupported[11] = 2;
        const auto hash =
            chronos::journal::sha256(std::span(unsupported).first(unsupported.size() - 32));
        std::copy(hash.begin(), hash.end(), unsupported.end() - 32);
        ps::Boundary boundary{};
        {
            ps::Writer writer(directory, id);
            boundary = writer.append(unsupported, chronos::journal::sha256(unsupported),
                                     chronos::journal::sha256(first.canonical_state), false);
        }
        const ct::Expected other{id,
                                 boundary,
                                 1,
                                 1,
                                 true,
                                 first.previous_authorization_prefix,
                                 first.authorization_prefix};
        const auto result = ct::verify_files(directory, other);
        EXPECT_EQ(result.status, ct::FileStatus::Unsupported);
        EXPECT_TRUE(result.transactions().empty());
    }
    const auto files = ct::verify_files(path, expected);
    ASSERT_EQ(files.status, ct::FileStatus::Verified);
    EXPECT_TRUE(std::equal(files.transactions().begin(), files.transactions().end(),
                           expected_bytes.begin(), expected_bytes.end()));
    {
        const auto absent = ct::verify_files(std::filesystem::path(path) / "missing", expected);
        EXPECT_EQ(absent.status, ct::FileStatus::IoError);
        EXPECT_TRUE(absent.transactions().empty());
        const auto active = std::filesystem::path(path) / "chronos-stor01.manifest";
        const auto saved = std::filesystem::path(path) / "missing-manifest";
        std::filesystem::rename(active, saved);
        const auto missing_manifest = ct::verify_files(path, expected);
        EXPECT_EQ(missing_manifest.status, ct::FileStatus::IoError);
        EXPECT_TRUE(missing_manifest.transactions().empty());
        std::filesystem::rename(saved, active);
    }
    {
        auto wrong = expected;
        wrong.identity.epoch[0] ^= 1;
        EXPECT_EQ(ct::verify_files(path, wrong).status, ct::FileStatus::IdentityMismatch);
        wrong = expected;
        wrong.identity.context[0] ^= 2;
        EXPECT_EQ(ct::verify_files(path, wrong).status, ct::FileStatus::IdentityMismatch);
        wrong = expected;
        wrong.terminal.offset -= 1;
        EXPECT_EQ(ct::verify_files(path, wrong).status, ct::FileStatus::TerminalMismatch);
        wrong = expected;
        wrong.terminal.lsn -= 1;
        EXPECT_EQ(ct::verify_files(path, wrong).status, ct::FileStatus::TerminalMismatch);
        wrong = expected;
        wrong.first_sequence += 1;
        EXPECT_EQ(ct::verify_files(path, wrong).status, ct::FileStatus::InvalidTransaction);
        wrong = expected;
        wrong.final_recorder_prefix[0] ^= 1;
        EXPECT_EQ(ct::verify_files(path, wrong).status, ct::FileStatus::InvalidTransaction);
        auto corrupt_manifest = manifest;
        corrupt_manifest.back() ^= 1;
        EXPECT_FALSE(ct::verify_committed(journal, corrupt_manifest, expected).valid);
        auto truncated = journal;
        truncated.pop_back();
        EXPECT_FALSE(ct::verify_committed(truncated, manifest, expected).valid);
        const auto word32 = [](const ct::Bytes &data, std::size_t pos) {
            return (std::uint32_t(data[pos]) << 24) | (std::uint32_t(data[pos + 1]) << 16) |
                   (std::uint32_t(data[pos + 2]) << 8) | data[pos + 3];
        };
        for (int scenario = 0; scenario < 2; ++scenario) {
            auto forged = journal;
            const auto terminal_pos = ps::header_size + word32(forged, ps::header_size);
            const auto length = word32(forged, terminal_pos);
            // Re-sign the record and enclosing prefix so the pairing or LSN
            // check is exercised independently of the outer checksum.
            forged[terminal_pos + (scenario == 0 ? 15 : 24)] ^= scenario == 0 ? 2 : 1;
            const auto crc =
                chronos::journal::crc32c(std::span(forged).subspan(terminal_pos, length - 4));
            for (std::size_t i = 0; i < 4; ++i)
                forged[terminal_pos + length - 4 + i] =
                    static_cast<std::uint8_t>(crc >> (24 - 8 * i));
            auto decoded_manifest = ps::decode_manifest(manifest);
            ASSERT_TRUE(decoded_manifest);
            decoded_manifest->boundary.prefix = chronos::journal::sha256(forged);
            const auto resigned_manifest = ps::encode_manifest(*decoded_manifest);
            auto forged_expectation = expected;
            forged_expectation.terminal.prefix = decoded_manifest->boundary.prefix;
            EXPECT_FALSE(ct::verify_committed(forged, resigned_manifest, forged_expectation).valid);
        }
        std::vector<ps::Record> prepares;
        std::vector<ps::Record> terminals;
        std::size_t offset = ps::header_size;
        for (int i = 0; i < 3; ++i) {
            auto length = word32(journal, offset);
            auto prepare = ps::decode_record(std::span(journal).subspan(offset, length));
            ASSERT_TRUE(prepare);
            prepares.push_back(*prepare);
            offset += length;
            length = word32(journal, offset);
            auto terminal_record = ps::decode_record(std::span(journal).subspan(offset, length));
            ASSERT_TRUE(terminal_record);
            terminals.push_back(*terminal_record);
            offset += length;
        }
        {
            const auto raw_prepare = ps::encode_record(prepares[0]);
            const auto raw_terminal = ps::encode_record(terminals[0]);
            ct::Bytes forged(journal.begin(), journal.begin() + ps::header_size);
            forged.insert(forged.end(), raw_prepare.begin(), raw_prepare.end());
            forged.insert(forged.end(), raw_terminal.begin(), raw_terminal.end());
            forged.insert(forged.end(), raw_terminal.begin(), raw_terminal.end());
            const ps::Boundary replacement{2, forged.size(), 3, chronos::journal::sha256(forged)};
            const auto replacement_manifest = ps::encode_manifest({id, replacement});
            auto forged_expectation = expected;
            forged_expectation.terminal = replacement;
            forged_expectation.transaction_count = 2;
            EXPECT_FALSE(
                ct::verify_committed(forged, replacement_manifest, forged_expectation).valid);
        }
        for (const auto selection : {std::array{0, 0}, std::array{0, 2}, std::array{1, 0}}) {
            ct::Bytes forged(journal.begin(), journal.begin() + ps::header_size);
            for (std::size_t i = 0; i < selection.size(); ++i) {
                const auto selected = static_cast<std::size_t>(selection[i]);
                auto prepare = prepares[selected];
                auto terminal_record = terminals[selected];
                prepare.lsn = i + 1;
                terminal_record.lsn = i + 1;
                const auto raw_prepare = ps::encode_record(prepare);
                const auto digest = chronos::journal::sha256(raw_prepare);
                std::copy(digest.begin(), digest.end(), terminal_record.payload.begin());
                const auto raw_terminal = ps::encode_record(terminal_record);
                forged.insert(forged.end(), raw_prepare.begin(), raw_prepare.end());
                forged.insert(forged.end(), raw_terminal.begin(), raw_terminal.end());
            }
            const ps::Boundary replacement{2, forged.size(), 3, chronos::journal::sha256(forged)};
            const auto replacement_manifest = ps::encode_manifest({id, replacement});
            auto forged_expectation = expected;
            forged_expectation.terminal = replacement;
            forged_expectation.transaction_count = 2;
            EXPECT_FALSE(
                ct::verify_committed(forged, replacement_manifest, forged_expectation).valid);
        }
    }
    for (const char *name : {"chronos-stor01.journal", "chronos-stor01.manifest"}) {
        struct Replace {
            std::filesystem::path directory;
            const char *name;
        } replace{path, name};
        ps::set_reopen_hook_for_test(
            [](void *opaque) {
                const auto &change = *static_cast<Replace *>(opaque);
                const auto original = change.directory / change.name;
                std::filesystem::rename(original, change.directory / "saved-file");
                std::filesystem::copy_file(change.directory / "saved-file", original);
            },
            &replace);
        const auto conflict = ct::verify_files(path, expected);
        EXPECT_EQ(conflict.status, ct::FileStatus::Conflict);
        EXPECT_TRUE(conflict.transactions().empty());
        std::filesystem::remove(replace.directory / name);
        std::filesystem::rename(replace.directory / "saved-file", replace.directory / name);
    }
    {
        const auto target = std::filesystem::path(path) / "chronos-stor01.manifest";
        struct Change {
            std::filesystem::path path;
        } change{target};
        ps::set_reopen_hook_for_test(
            [](void *opaque) {
                const auto &p = static_cast<Change *>(opaque)->path;
                std::fstream file(p, std::ios::binary | std::ios::in | std::ios::out);
                file.seekp(170);
                file.put('\x7f');
                file.close();
                std::filesystem::last_write_time(p, std::filesystem::last_write_time(p) +
                                                        std::chrono::seconds(2));
            },
            &change);
        const auto conflict = ct::verify_files(path, expected);
        EXPECT_EQ(conflict.status, ct::FileStatus::Conflict);
        EXPECT_TRUE(conflict.transactions().empty());
        std::ofstream restored(target, std::ios::binary | std::ios::trunc);
        restored.write(reinterpret_cast<const char *>(manifest.data()),
                       static_cast<std::streamsize>(manifest.size()));
    }
    ps::set_reopen_read_fault_for_test(ps::ReopenReadFault::Error);
    const auto read_failure = ct::verify_files(path, expected);
    EXPECT_EQ(read_failure.status, ct::FileStatus::IoError);
    EXPECT_TRUE(read_failure.transactions().empty());
    ps::set_reopen_read_fault_for_test(ps::ReopenReadFault::InterruptOnce);
    EXPECT_EQ(ct::verify_files(path, expected).status, ct::FileStatus::Verified);
    {
        const auto word32 = [](const ct::Bytes &data, std::size_t pos) {
            return (std::uint32_t(data[pos]) << 24) | (std::uint32_t(data[pos + 1]) << 16) |
                   (std::uint32_t(data[pos + 2]) << 8) | data[pos + 3];
        };
        std::vector<std::size_t> offsets{0};
        std::size_t offset = ps::header_size;
        for (std::size_t i = 0; i < 5; ++i) {
            offsets.push_back(offset);
            offset += word32(journal, offset);
            offsets.push_back(offset);
            offset += word32(journal, offset);
        }
        ASSERT_EQ(offset, terminal.offset);
        for (const auto position : offsets) {
            ct::set_snapshot_read_fault_for_test(position, ct::SnapshotReadFault::Error);
            const auto failed = ct::verify_files(path, expected);
            EXPECT_EQ(failed.status, ct::FileStatus::IoError) << position;
            EXPECT_TRUE(failed.transactions().empty());
            EXPECT_EQ(read(std::filesystem::path(path) / "chronos-stor01.journal"), journal);
            EXPECT_EQ(read(std::filesystem::path(path) / "chronos-stor01.manifest"), manifest);
        }
        ct::set_snapshot_read_fault_for_test(16, ct::SnapshotReadFault::Error, true);
        const auto manifest_failure = ct::verify_files(path, expected);
        EXPECT_EQ(manifest_failure.status, ct::FileStatus::IoError);
        EXPECT_TRUE(manifest_failure.transactions().empty());
        EXPECT_EQ(read(std::filesystem::path(path) / "chronos-stor01.manifest"), manifest);
        for (const auto fault :
             {ct::SnapshotReadFault::InterruptOnce, ct::SnapshotReadFault::ShortOnce}) {
            ct::set_snapshot_read_fault_for_test(offsets[5], fault);
            const auto retried = ct::verify_files(path, expected);
            EXPECT_EQ(retried.status, ct::FileStatus::Verified);
            EXPECT_EQ(retried.transactions().size(), expected_bytes.size());
        }
    }
    {
        const auto file = std::filesystem::path(path) / "chronos-stor01.journal";
        struct Truncate {
            std::filesystem::path path;
            std::uint64_t length;
        } change{file, terminal.offset - 1};
        ct::set_snapshot_hook_for_test(
            [](void *opaque) {
                const auto &c = *static_cast<Truncate *>(opaque);
                std::filesystem::resize_file(c.path, c.length);
            },
            &change);
        const auto failed = ct::verify_files(path, expected);
        EXPECT_EQ(failed.status, ct::FileStatus::Conflict);
        EXPECT_TRUE(failed.transactions().empty());
        std::ofstream restore(file, std::ios::binary | std::ios::trunc);
        restore.write(reinterpret_cast<const char *>(journal.data()),
                      static_cast<std::streamsize>(journal.size()));
    }
    {
        struct ReplaceSnapshot {
            std::filesystem::path directory;
        } change{path};
        ct::set_snapshot_hook_for_test(
            [](void *opaque) {
                const auto &directory = static_cast<ReplaceSnapshot *>(opaque)->directory;
                const auto current = directory / "chronos-stor01.journal";
                std::filesystem::rename(current, directory / "snapshot-saved");
                std::filesystem::copy_file(directory / "snapshot-saved", current);
            },
            &change);
        const auto failed = ct::verify_files(path, expected);
        EXPECT_EQ(failed.status, ct::FileStatus::Conflict);
        EXPECT_TRUE(failed.transactions().empty());
        std::filesystem::remove(change.directory / "chronos-stor01.journal");
        std::filesystem::rename(change.directory / "snapshot-saved",
                                change.directory / "chronos-stor01.journal");
    }
    {
        ps::Writer writer(path, id, ps::ContinueClean{terminal});
        const auto conflict = ct::verify_files(path, expected);
        EXPECT_EQ(conflict.status, ct::FileStatus::Conflict);
        EXPECT_TRUE(conflict.transactions().empty());
    }
    {
        std::ofstream tail(std::filesystem::path(path) / "chronos-stor01.journal",
                           std::ios::binary | std::ios::app);
        tail.put('\x55');
    }
    const auto with_tail = ct::verify_files(path, expected);
    EXPECT_EQ(with_tail.status, ct::FileStatus::Verified);
    EXPECT_TRUE(std::equal(with_tail.transactions().begin(), with_tail.transactions().end(),
                           expected_bytes.begin(), expected_bytes.end()));
    journal.push_back(0x55);
    EXPECT_EQ(ct::verify_committed(journal, manifest, expected).transactions, expected_bytes);
    expected.terminal.prefix[0] ^= 1;
    EXPECT_FALSE(ct::verify_committed(journal, manifest, expected).valid);
    EXPECT_EQ(ct::verify_files(path, expected).status, ct::FileStatus::TerminalMismatch);
}
