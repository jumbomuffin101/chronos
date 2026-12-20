#include "chronos/journal/inspection.hpp"
#include "chronos/journal/posix_storage.hpp"

#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <iterator>
#include <limits>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace storage = chronos::journal::posix_storage;

TEST(StorageFormat, HeaderRoundTripAndLengthBounds) {
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    const auto bytes = storage::encode_header(id);
    const auto decoded = storage::decode_header(bytes);
    ASSERT_TRUE(decoded);
    EXPECT_EQ(decoded->context, id.context);
    EXPECT_EQ(decoded->epoch, id.epoch);
    EXPECT_EQ(decoded->configuration, id.configuration);
    EXPECT_EQ(decoded->initial_state, id.initial_state);
    EXPECT_FALSE(storage::decode_header(std::span{bytes}.first(bytes.size() - 1)));
    EXPECT_THROW(static_cast<void>(storage::encode_header({})), std::invalid_argument);
}

TEST(StorageFormat, RejectsCorruptionAndUnknownVersionEvenWithValidChecksum) {
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    const auto valid = storage::encode_header(id);
    for (std::size_t index = 0; index < valid.size(); ++index) {
        auto changed = valid;
        changed[index] ^= 1;
        EXPECT_FALSE(storage::decode_header(changed)) << index;
    }
    auto future = valid;
    future[11] = 2;
    const auto checksum = chronos::journal::crc32c(std::span{future}.first(128));
    for (std::size_t i = 0; i < 4; ++i)
        future[128 + i] = static_cast<std::uint8_t>(checksum >> (8 * (3 - i)));
    EXPECT_FALSE(storage::decode_header(future));
}

TEST(StorageFormat, BoundedRecordsRejectCorruptionAndMalformedFields) {
    const storage::Record input{storage::RecordKind::Prepare, 1, {1, 2, 3}};
    const auto bytes = storage::encode_record(input);
    const auto decoded = storage::decode_record(bytes);
    ASSERT_TRUE(decoded);
    EXPECT_EQ(decoded->kind, input.kind);
    EXPECT_EQ(decoded->lsn, input.lsn);
    EXPECT_EQ(decoded->payload, input.payload);
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        auto changed = bytes;
        changed[index] ^= 1;
        EXPECT_FALSE(storage::decode_record(changed)) << index;
    }
    for (std::size_t field : {std::size_t{5}, std::size_t{6}}) {
        auto changed = bytes;
        changed[field] = field == 5 ? 2 : 4;
        const auto checksum =
            chronos::journal::crc32c(std::span{changed}.first(changed.size() - 4));
        for (std::size_t i = 0; i < 4; ++i)
            changed[changed.size() - 4 + i] = static_cast<std::uint8_t>(checksum >> (8 * (3 - i)));
        EXPECT_FALSE(storage::decode_record(changed));
    }
    EXPECT_THROW(static_cast<void>(storage::encode_record({storage::RecordKind::Prepare, 0, {}})),
                 std::invalid_argument);
    EXPECT_THROW(static_cast<void>(storage::encode_record({storage::RecordKind::Prepare, 129, {}})),
                 std::invalid_argument);
    EXPECT_THROW(
        static_cast<void>(storage::encode_record(
            {storage::RecordKind::Prepare, std::numeric_limits<std::uint64_t>::max(), {}})),
        std::invalid_argument);
    EXPECT_THROW(static_cast<void>(
                     storage::encode_record({storage::RecordKind::Prepare, 1,
                                             std::vector<std::uint8_t>(storage::max_record_size)})),
                 std::invalid_argument);
}

TEST(StorageFormat, ManifestRoundTripAndIdentityAndBoundaryValidation) {
    storage::Manifest manifest{};
    manifest.identity.context[0] = 1;
    manifest.identity.epoch[0] = 2;
    manifest.identity.configuration[0] = 3;
    manifest.identity.initial_state[0] = 4;
    manifest.boundary.offset = storage::header_size;
    manifest.boundary.generation = 1;
    manifest.boundary.prefix[0] = 5;
    const auto bytes = storage::encode_manifest(manifest);
    const auto decoded = storage::decode_manifest(bytes);
    ASSERT_TRUE(decoded);
    EXPECT_EQ(decoded->identity.context, manifest.identity.context);
    EXPECT_EQ(decoded->identity.epoch, manifest.identity.epoch);
    EXPECT_EQ(decoded->identity.configuration, manifest.identity.configuration);
    EXPECT_EQ(decoded->identity.initial_state, manifest.identity.initial_state);
    EXPECT_EQ(decoded->boundary.lsn, 0U);
    EXPECT_EQ(decoded->boundary.offset, storage::header_size);
    EXPECT_EQ(decoded->boundary.generation, 1U);
    EXPECT_EQ(decoded->boundary.prefix, manifest.boundary.prefix);
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        auto changed = bytes;
        changed[index] ^= 1;
        EXPECT_FALSE(storage::decode_manifest(changed)) << index;
    }
    manifest.boundary.offset = storage::header_size - 1;
    EXPECT_THROW(static_cast<void>(storage::encode_manifest(manifest)), std::invalid_argument);
    manifest.boundary.offset = storage::header_size;
    manifest.boundary.generation = std::numeric_limits<std::uint64_t>::max();
    EXPECT_THROW(static_cast<void>(storage::encode_manifest(manifest)), std::invalid_argument);
}

TEST(StorageFormat, PrefixInspectorValidatesPairAndReportsUncommittedTail) {
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    const auto header = storage::encode_header(id);
    std::vector<std::uint8_t> journal(header.begin(), header.end());
    std::vector<std::uint8_t> prepare_payload(36, 0);
    prepare_payload.back() = 9; // arbitrary candidate-state digest
    const auto prepare = storage::encode_record({storage::RecordKind::Prepare, 1, prepare_payload});
    const auto digest = chronos::journal::sha256(prepare);
    std::vector<std::uint8_t> terminal_payload(digest.begin(), digest.end());
    terminal_payload.insert(terminal_payload.end(), 4, 0); // empty outcome
    const auto terminal =
        storage::encode_record({storage::RecordKind::Commit, 1, terminal_payload});
    journal.insert(journal.end(), prepare.begin(), prepare.end());
    journal.insert(journal.end(), terminal.begin(), terminal.end());
    storage::Manifest manifest{id, {1, journal.size(), 2, chronos::journal::sha256(journal)}};
    const auto encoded = storage::encode_manifest(manifest);
    journal.push_back(0xff); // opaque, uncommitted suffix
    const auto inspected = storage::inspect_prefix(journal, encoded);
    EXPECT_TRUE(inspected.ok());
    EXPECT_EQ(inspected.boundary.lsn, 1U);
    EXPECT_EQ(inspected.tail_bytes, 1U);
    journal[storage::header_size + 4] ^= 1;
    EXPECT_EQ(storage::inspect_prefix(journal, encoded).error, storage::InspectionError::Prefix);
    manifest.boundary.prefix = chronos::journal::sha256(
        std::span<const std::uint8_t>(journal).first(manifest.boundary.offset));
    EXPECT_EQ(storage::inspect_prefix(journal, storage::encode_manifest(manifest)).error,
              storage::InspectionError::Record);
}

TEST(StorageFormat, PrefixInspectorRejectsValidHashOfIncompletePairAndWrongIdentity) {
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    const auto header = storage::encode_header(id);
    std::vector<std::uint8_t> journal(header.begin(), header.end());
    std::vector<std::uint8_t> payload(36);
    payload.back() = 1;
    const auto prepare = storage::encode_record({storage::RecordKind::Prepare, 1, payload});
    journal.insert(journal.end(), prepare.begin(), prepare.end());
    storage::Manifest manifest{id, {1, journal.size(), 2, chronos::journal::sha256(journal)}};
    auto encoded = storage::encode_manifest(manifest);
    EXPECT_EQ(storage::inspect_prefix(journal, encoded).error, storage::InspectionError::Sequence);
    manifest.identity.epoch[0] ^= 1;
    encoded = storage::encode_manifest(manifest);
    EXPECT_EQ(storage::inspect_prefix(journal, encoded).error, storage::InspectionError::Identity);
    manifest.identity.epoch[0] ^= 1;
    manifest.identity.configuration[0] ^= 1;
    encoded = storage::encode_manifest(manifest);
    EXPECT_EQ(storage::inspect_prefix(journal, encoded).error, storage::InspectionError::Identity);
    manifest.identity.configuration[0] ^= 1;
    manifest.identity.context[0] ^= 2;
    encoded = storage::encode_manifest(manifest);
    EXPECT_EQ(storage::inspect_prefix(journal, encoded).error, storage::InspectionError::Identity);
}

TEST(StorageFormat, PrefixInspectorRejectsGapsDuplicateLsnAndWrongPrepareBinding) {
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    const auto header = storage::encode_header(id);
    const auto pair = [](std::uint64_t lsn, bool wrong_binding) {
        std::vector<std::uint8_t> payload(36);
        payload.back() = 1;
        const auto prepare = storage::encode_record({storage::RecordKind::Prepare, lsn, payload});
        auto digest = chronos::journal::sha256(prepare);
        if (wrong_binding)
            digest[0] ^= 1;
        std::vector<std::uint8_t> terminal_payload(digest.begin(), digest.end());
        terminal_payload.insert(terminal_payload.end(), 4, 0);
        const auto terminal =
            storage::encode_record({storage::RecordKind::Commit, lsn, terminal_payload});
        auto both = prepare;
        both.insert(both.end(), terminal.begin(), terminal.end());
        return both;
    };
    for (int scenario = 0; scenario < 3; ++scenario) {
        std::vector<std::uint8_t> journal(header.begin(), header.end());
        const auto first = pair(scenario == 0 ? 2 : 1, scenario == 2);
        journal.insert(journal.end(), first.begin(), first.end());
        if (scenario == 1) {
            const auto duplicate = pair(1, false);
            journal.insert(journal.end(), duplicate.begin(), duplicate.end());
        }
        const std::uint64_t expected_lsn = scenario == 1 ? 2 : 1;
        storage::Manifest manifest{
            id,
            {expected_lsn, journal.size(), expected_lsn + 1, chronos::journal::sha256(journal)}};
        const auto result = storage::inspect_prefix(journal, storage::encode_manifest(manifest));
        EXPECT_EQ(result.error, scenario == 2 ? storage::InspectionError::Record
                                              : storage::InspectionError::Sequence);
    }
}

namespace {
class TemporaryDirectory final {
  public:
    TemporaryDirectory() {
        char pattern[] = "/tmp/chronos-storage-XXXXXX";
        const char *created = ::mkdtemp(pattern);
        if (!created)
            throw std::runtime_error("mkdtemp failed");
        path_ = created;
    }
    ~TemporaryDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }
    [[nodiscard]] const std::filesystem::path &path() const { return path_; }

  private:
    std::filesystem::path path_;
};
std::vector<std::uint8_t> read_bytes(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw std::runtime_error("test file read failed");
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
} // namespace

TEST(StorageFormat, WriterPublishesAndInspectorChecksIsolatedFiles) {
    TemporaryDirectory temp;
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    {
        storage::Writer writer(temp.path(), id);
        EXPECT_EQ(writer.state(), storage::State::Ready);
        EXPECT_EQ(writer.boundary().lsn, 0U);
        EXPECT_THROW(storage::Writer(temp.path(), id), std::system_error);
        const std::array<std::uint8_t, 2> command{1, 2};
        const std::array<std::uint8_t, 1> outcome{3};
        storage::Digest candidate{};
        candidate[0] = 4;
        const auto first = writer.append(command, outcome, candidate, false);
        EXPECT_EQ(first.lsn, 1U);
        EXPECT_EQ(writer.state(), storage::State::TerminalPublished);
        const auto second = writer.append(command, outcome, candidate, true);
        EXPECT_EQ(second.lsn, 2U);
        const auto journal = read_bytes(temp.path() / "chronos-stor01.journal");
        const auto manifest = read_bytes(temp.path() / "chronos-stor01.manifest");
        const auto inspected = storage::inspect_prefix(journal, manifest);
        EXPECT_TRUE(inspected.ok());
        EXPECT_EQ(inspected.boundary.lsn, 2U);
        EXPECT_EQ(inspected.boundary.offset, journal.size());
        EXPECT_EQ(inspected.tail_bytes, 0U);
    }
    EXPECT_THROW(storage::Writer(temp.path(), id), std::runtime_error);
}

TEST(StorageFormat, WriterRejectsNonOwnerMutation) {
    TemporaryDirectory temp;
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    storage::Writer writer(temp.path(), id);
    bool rejected = false;
    std::thread other([&] {
        const std::array<std::uint8_t, 1> data{1};
        storage::Digest candidate{};
        candidate[0] = 1;
        try {
            static_cast<void>(writer.append(data, data, candidate, false));
        } catch (const std::logic_error &) {
            rejected = true;
        }
    });
    other.join();
    EXPECT_TRUE(rejected);
    EXPECT_EQ(writer.state(), storage::State::Ready);
    EXPECT_EQ(writer.boundary().lsn, 0U);
}

TEST(StorageFormat, PreviewMatchesActualCommitWithoutMutatingFiles) {
    TemporaryDirectory temp;
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    storage::Writer writer(temp.path(), id);
    const auto journal_path = temp.path() / "chronos-stor01.journal";
    const auto manifest_path = temp.path() / "chronos-stor01.manifest";
    const auto original_journal = read_bytes(journal_path);
    const auto original_manifest = read_bytes(manifest_path);
    const std::array<std::uint8_t, 2> command{1, 2};
    const std::array<std::uint8_t, 1> outcome{3};
    storage::Digest candidate{};
    candidate[0] = 4;
    const auto predicted = writer.preview_append(command, outcome, candidate, false);
    EXPECT_EQ(writer.state(), storage::State::Ready);
    EXPECT_EQ(writer.boundary().lsn, 0U);
    EXPECT_EQ(read_bytes(journal_path), original_journal);
    EXPECT_EQ(read_bytes(manifest_path), original_manifest);
    const auto rejected = writer.preview_append(command, outcome, candidate, true);
    EXPECT_NE(predicted.prefix, rejected.prefix);
    const auto actual = writer.append(command, outcome, candidate, false);
    EXPECT_EQ(predicted.lsn, actual.lsn);
    EXPECT_EQ(predicted.offset, actual.offset);
    EXPECT_EQ(predicted.generation, actual.generation);
    EXPECT_EQ(predicted.prefix, actual.prefix);
    const auto next = writer.preview_append(command, outcome, candidate, false);
    EXPECT_EQ(next.lsn, 2U);
    EXPECT_NE(next.prefix, predicted.prefix);
    const auto second = writer.append(command, outcome, candidate, false);
    EXPECT_EQ(next.prefix, second.prefix);
    EXPECT_EQ(next.offset, second.offset);
    candidate = {};
    EXPECT_THROW((void)writer.preview_append(command, outcome, candidate, false),
                 std::length_error);
    EXPECT_EQ(writer.state(), storage::State::TerminalPublished);
    EXPECT_EQ(writer.boundary().prefix, second.prefix);
    bool rejected_thread = false;
    std::thread other([&] {
        try {
            (void)writer.preview_append(command, outcome, candidate, false);
        } catch (const std::logic_error &) {
            rejected_thread = true;
        }
    });
    other.join();
    EXPECT_TRUE(rejected_thread);
}

TEST(StorageFormat, WriterRejectsConflictingProcess) {
    TemporaryDirectory temp;
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    storage::Writer writer(temp.path(), id);
    const pid_t child = ::fork();
    ASSERT_GE(child, 0);
    if (child == 0) {
        try {
            storage::Writer conflicting(temp.path(), id);
        } catch (const std::system_error &) {
            ::_exit(0);
        } catch (...) {
            ::_exit(2);
        }
        ::_exit(1);
    }
    int status = 0;
    ASSERT_EQ(::waitpid(child, &status, 0), child);
    ASSERT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 0);
    EXPECT_EQ(writer.state(), storage::State::Ready);
}

TEST(StorageFormat, WriterRejectsUnsafeDirectoryAndStaleTemporaryManifest) {
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    {
        TemporaryDirectory temp;
        std::filesystem::permissions(temp.path(), std::filesystem::perms::group_write,
                                     std::filesystem::perm_options::add);
        EXPECT_THROW(storage::Writer(temp.path(), id), std::runtime_error);
        EXPECT_FALSE(std::filesystem::exists(temp.path() / "chronos-stor01.journal"));
    }
    {
        TemporaryDirectory temp;
        std::ofstream stale(temp.path() / "chronos-stor01.manifest.tmp");
        stale << "unrecovered";
        stale.close();
        EXPECT_THROW(storage::Writer(temp.path(), id), std::runtime_error);
        EXPECT_FALSE(std::filesystem::exists(temp.path() / "chronos-stor01.journal"));
        EXPECT_TRUE(std::filesystem::exists(temp.path() / "chronos-stor01.manifest.tmp"));
    }
}

TEST(StorageFormat, WriterEnforcesRestrictedLsnCapacityWithoutMutation) {
    TemporaryDirectory temp;
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    storage::Writer writer(temp.path(), id);
    storage::Digest candidate{};
    candidate[0] = 1;
    const std::array<std::uint8_t, 1> data{1};
    for (std::uint64_t n = 1; n <= 128; ++n)
        ASSERT_EQ(writer.append(data, data, candidate, false).lsn, n);
    const auto before = writer.boundary();
    EXPECT_THROW(static_cast<void>(writer.append(data, data, candidate, false)), std::length_error);
    EXPECT_EQ(writer.boundary().lsn, before.lsn);
    EXPECT_EQ(writer.boundary().offset, before.offset);
    EXPECT_EQ(writer.state(), storage::State::TerminalPublished);
    EXPECT_TRUE(storage::inspect_prefix(read_bytes(temp.path() / "chronos-stor01.journal"),
                                        read_bytes(temp.path() / "chronos-stor01.manifest"))
                    .ok());
}

TEST(StorageFormat, WriterEnforcesConfiguredJournalSizeBeforeMutation) {
    TemporaryDirectory temp;
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    storage::Writer writer(temp.path(), id, storage::header_size + 64);
    const auto before = writer.boundary();
    storage::Digest candidate{};
    candidate[0] = 1;
    const std::array<std::uint8_t, 1> data{1};
    EXPECT_THROW(static_cast<void>(writer.append(data, data, candidate, false)), std::length_error);
    EXPECT_EQ(writer.boundary().lsn, before.lsn);
    EXPECT_EQ(writer.boundary().offset, before.offset);
    EXPECT_EQ(writer.state(), storage::State::Ready);
    EXPECT_TRUE(storage::inspect_prefix(read_bytes(temp.path() / "chronos-stor01.journal"),
                                        read_bytes(temp.path() / "chronos-stor01.manifest"))
                    .ok());
}

TEST(StorageFormat, WriterFailStopsIfExistingPrefixChangesWithoutSizeChange) {
    TemporaryDirectory temp;
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    storage::Writer writer(temp.path(), id);
    const auto before = writer.boundary();
    {
        std::fstream journal(temp.path() / "chronos-stor01.journal",
                             std::ios::in | std::ios::out | std::ios::binary);
        ASSERT_TRUE(journal);
        journal.put('X');
        journal.flush();
        ASSERT_TRUE(journal);
    }
    storage::Digest candidate{};
    candidate[0] = 1;
    const std::array<std::uint8_t, 1> data{1};
    EXPECT_THROW(static_cast<void>(writer.append(data, data, candidate, false)),
                 std::runtime_error);
    EXPECT_EQ(writer.state(), storage::State::FailedStop);
    EXPECT_EQ(writer.boundary().lsn, before.lsn);
    EXPECT_EQ(writer.boundary().offset, before.offset);
    ASSERT_TRUE(writer.failure());
    EXPECT_EQ(writer.failure()->stage, storage::State::Preparing);
    EXPECT_THROW(static_cast<void>(writer.append(data, data, candidate, false)), std::logic_error);
}

TEST(StorageFormat, WriterFailStopsIfJournalOrManifestPathIsReplaced) {
    for (const char *name : {"chronos-stor01.journal", "chronos-stor01.manifest"}) {
        TemporaryDirectory temp;
        storage::Identity id{};
        id.context[0] = 1;
        id.epoch[0] = 2;
        id.configuration[0] = 3;
        id.initial_state[0] = 4;
        storage::Writer writer(temp.path(), id);
        const auto before = writer.boundary();
        const auto original = read_bytes(temp.path() / name);
        std::filesystem::rename(temp.path() / name, temp.path() / "displaced");
        {
            std::ofstream replacement(temp.path() / name, std::ios::binary);
            ASSERT_TRUE(replacement);
            replacement.write(reinterpret_cast<const char *>(original.data()),
                              static_cast<std::streamsize>(original.size()));
            ASSERT_TRUE(replacement);
        }
        storage::Digest candidate{};
        candidate[0] = 1;
        const std::array<std::uint8_t, 1> data{1};
        EXPECT_THROW(static_cast<void>(writer.append(data, data, candidate, false)),
                     std::runtime_error);
        EXPECT_EQ(writer.state(), storage::State::FailedStop);
        EXPECT_EQ(writer.boundary().lsn, before.lsn);
        EXPECT_EQ(writer.boundary().offset, before.offset);
        EXPECT_EQ(read_bytes(temp.path() / name), original);
    }
}

TEST(StorageFormat, WriterFailStopsIfManifestContentsChangeInPlace) {
    TemporaryDirectory temp;
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    storage::Writer writer(temp.path(), id);
    const auto before = writer.boundary();
    {
        std::fstream manifest(temp.path() / "chronos-stor01.manifest",
                              std::ios::in | std::ios::out | std::ios::binary);
        ASSERT_TRUE(manifest);
        manifest.put('X');
        manifest.flush();
        ASSERT_TRUE(manifest);
    }
    const std::array<std::uint8_t, 1> data{1};
    storage::Digest candidate{};
    candidate[0] = 1;
    EXPECT_THROW(static_cast<void>(writer.append(data, data, candidate, false)),
                 std::runtime_error);
    EXPECT_EQ(writer.state(), storage::State::FailedStop);
    EXPECT_EQ(writer.boundary().lsn, before.lsn);
    EXPECT_EQ(writer.boundary().offset, before.offset);
}

#ifdef CHRONOS_STORAGE_TEST_SEAM
TEST(StorageFormat, WriterGuardsReentrantAndThrowingPreparation) {
    TemporaryDirectory temp;
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    storage::Writer writer(temp.path(), id);
    struct Context {
        storage::Writer *writer;
        bool rejected;
    } context{&writer, false};
    storage::set_preparation_hook_for_test(
        [](void *opaque) {
            auto &ctx = *static_cast<Context *>(opaque);
            const std::array<std::uint8_t, 1> bytes{1};
            storage::Digest state{};
            state[0] = 1;
            try {
                static_cast<void>(ctx.writer->append(bytes, bytes, state, false));
            } catch (const std::logic_error &) {
                ctx.rejected = true;
            }
        },
        &context);
    const std::array<std::uint8_t, 1> data{1};
    storage::Digest state{};
    state[0] = 1;
    EXPECT_EQ(writer.append(data, data, state, false).lsn, 1U);
    EXPECT_TRUE(context.rejected);
    const auto before = writer.boundary();
    storage::set_preparation_hook_for_test(
        [](void *) { throw std::runtime_error("test preparation exception"); }, nullptr);
    EXPECT_THROW(static_cast<void>(writer.append(data, data, state, false)), std::runtime_error);
    EXPECT_EQ(writer.state(), storage::State::TerminalPublished);
    EXPECT_EQ(writer.boundary().lsn, before.lsn);
    EXPECT_EQ(writer.boundary().offset, before.offset);
    EXPECT_EQ(writer.append(data, data, state, false).lsn, 2U);
}

TEST(StorageFormat, WriterRetriesShortWritesAndInterruptedWrites) {
    for (auto point : {storage::FaultPoint::PrepareWrite, storage::FaultPoint::TerminalWrite,
                       storage::FaultPoint::TemporaryWrite}) {
        for (auto action : {storage::FaultAction::InterruptOnce, storage::FaultAction::ShortOnce,
                            storage::FaultAction::RepeatedInterrupts}) {
            TemporaryDirectory temp;
            storage::Identity id{};
            id.context[0] = 1;
            id.epoch[0] = 2;
            id.configuration[0] = 3;
            id.initial_state[0] = 4;
            storage::Writer writer(temp.path(), id);
            storage::set_fault_for_test(point, action);
            storage::Digest candidate{};
            candidate[0] = 1;
            const std::array<std::uint8_t, 1> data{9};
            EXPECT_EQ(writer.append(data, data, candidate, false).lsn, 1U);
            storage::clear_fault_for_test();
            const auto journal = read_bytes(temp.path() / "chronos-stor01.journal");
            const auto manifest = read_bytes(temp.path() / "chronos-stor01.manifest");
            EXPECT_TRUE(storage::inspect_prefix(journal, manifest).ok());
        }
    }
}

TEST(StorageFormat, WriterRetriesInterruptedSyncs) {
    for (auto point : {storage::FaultPoint::JournalSync, storage::FaultPoint::TemporarySync,
                       storage::FaultPoint::DirectorySync}) {
        TemporaryDirectory temp;
        storage::Identity id{};
        id.context[0] = 1;
        id.epoch[0] = 2;
        id.configuration[0] = 3;
        id.initial_state[0] = 4;
        storage::Writer writer(temp.path(), id);
        storage::set_fault_for_test(point, storage::FaultAction::RepeatedInterrupts);
        storage::Digest candidate{};
        candidate[0] = 1;
        const std::array<std::uint8_t, 1> data{9};
        EXPECT_EQ(writer.append(data, data, candidate, false).lsn, 1U);
        storage::clear_fault_for_test();
        EXPECT_TRUE(storage::inspect_prefix(read_bytes(temp.path() / "chronos-stor01.journal"),
                                            read_bytes(temp.path() / "chronos-stor01.manifest"))
                        .ok());
    }
}

TEST(StorageFormat, WriterFailStopsAtInjectedAppendAndPublicationFailures) {
    for (auto point : {storage::FaultPoint::PrepareWrite, storage::FaultPoint::TerminalWrite,
                       storage::FaultPoint::JournalSync, storage::FaultPoint::TemporaryCreate,
                       storage::FaultPoint::TemporaryWrite, storage::FaultPoint::TemporarySync,
                       storage::FaultPoint::TemporaryClose, storage::FaultPoint::Rename,
                       storage::FaultPoint::DirectorySync}) {
        TemporaryDirectory temp;
        storage::Identity id{};
        id.context[0] = 1;
        id.epoch[0] = 2;
        id.configuration[0] = 3;
        id.initial_state[0] = 4;
        storage::Writer writer(temp.path(), id);
        const auto before = writer.boundary();
        const auto action = (point == storage::FaultPoint::PrepareWrite ||
                             point == storage::FaultPoint::TerminalWrite ||
                             point == storage::FaultPoint::TemporaryWrite)
                                ? storage::FaultAction::PartialThenFail
                                : storage::FaultAction::Fail;
        storage::set_fault_for_test(point, action);
        storage::Digest candidate{};
        candidate[0] = 1;
        const std::array<std::uint8_t, 1> data{9};
        EXPECT_THROW(static_cast<void>(writer.append(data, data, candidate, false)),
                     std::system_error);
        storage::clear_fault_for_test();
        EXPECT_EQ(writer.state(), storage::State::FailedStop);
        EXPECT_EQ(writer.boundary().lsn, before.lsn);
        EXPECT_EQ(writer.boundary().offset, before.offset);
        ASSERT_TRUE(writer.failure());
        EXPECT_NE(writer.failure()->error_number, 0);
        EXPECT_THROW(static_cast<void>(writer.append(data, data, candidate, false)),
                     std::logic_error);
        const auto journal = read_bytes(temp.path() / "chronos-stor01.journal");
        const auto manifest = read_bytes(temp.path() / "chronos-stor01.manifest");
        const auto inspected = storage::inspect_prefix(journal, manifest);
        ASSERT_TRUE(inspected.ok());
        // Rename has occurred before directory-sync failure, but durability is unknown.
        EXPECT_EQ(inspected.boundary.lsn, point == storage::FaultPoint::DirectorySync ? 1U : 0U);
    }
}

TEST(StorageFormat, WriterInitializationFailureDoesNotOverwriteOrRepair) {
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    {
        TemporaryDirectory temp;
        storage::set_fault_for_test(storage::FaultPoint::JournalCreate, storage::FaultAction::Fail);
        EXPECT_THROW(storage::Writer(temp.path(), id), std::system_error);
        storage::clear_fault_for_test();
        EXPECT_FALSE(std::filesystem::exists(temp.path() / "chronos-stor01.journal"));
    }
    for (auto point : {storage::FaultPoint::HeaderWrite, storage::FaultPoint::HeaderSync,
                       storage::FaultPoint::TemporaryCreate, storage::FaultPoint::TemporaryWrite,
                       storage::FaultPoint::TemporarySync, storage::FaultPoint::TemporaryClose,
                       storage::FaultPoint::Rename, storage::FaultPoint::DirectorySync}) {
        TemporaryDirectory temp;
        storage::set_fault_for_test(point, point == storage::FaultPoint::HeaderWrite
                                               ? storage::FaultAction::PartialThenFail
                                               : storage::FaultAction::Fail);
        EXPECT_THROW(storage::Writer(temp.path(), id), std::system_error);
        storage::clear_fault_for_test();
        EXPECT_TRUE(std::filesystem::exists(temp.path() / "chronos-stor01.journal"));
        EXPECT_THROW(storage::Writer(temp.path(), id), std::exception);
    }
}

TEST(StorageFormat, ProcessExitAtPublicationBoundariesPreservesInspectableManifestPrefix) {
    for (auto point :
         {storage::CrashPoint::BeforeAppend, storage::CrashPoint::AfterPrepare,
          storage::CrashPoint::AfterTerminal, storage::CrashPoint::AfterJournalSync,
          storage::CrashPoint::BeforeRename, storage::CrashPoint::AfterRename,
          storage::CrashPoint::AfterDirectorySync, storage::CrashPoint::AfterPublication}) {
        TemporaryDirectory temp;
        const pid_t child = ::fork();
        ASSERT_GE(child, 0);
        if (child == 0) {
            storage::Identity id{};
            id.context[0] = 1;
            id.epoch[0] = 2;
            id.configuration[0] = 3;
            id.initial_state[0] = 4;
            try {
                storage::Writer writer(temp.path(), id);
                storage::Digest candidate{};
                candidate[0] = 1;
                const std::array<std::uint8_t, 1> data{9};
                storage::set_crash_point_for_test(point);
                static_cast<void>(writer.append(data, data, candidate, false));
            } catch (...) {
                ::_exit(87);
            }
            ::_exit(88);
        }
        int status = 0;
        ASSERT_EQ(::waitpid(child, &status, 0), child);
        ASSERT_TRUE(WIFEXITED(status));
        ASSERT_EQ(WEXITSTATUS(status), 86);
        const auto journal = read_bytes(temp.path() / "chronos-stor01.journal");
        const auto manifest = read_bytes(temp.path() / "chronos-stor01.manifest");
        const auto inspected = storage::inspect_prefix(journal, manifest);
        ASSERT_TRUE(inspected.ok());
        const bool renamed = point == storage::CrashPoint::AfterRename ||
                             point == storage::CrashPoint::AfterDirectorySync ||
                             point == storage::CrashPoint::AfterPublication;
        EXPECT_EQ(inspected.boundary.lsn, renamed ? 1U : 0U);
        const auto reopened = storage::reopen_read_only(temp.path());
        EXPECT_EQ(reopened.status, storage::ReopenStatus::Verified);
        EXPECT_EQ(reopened.boundary.lsn, renamed ? 1U : 0U);
        EXPECT_EQ(reopened.tail_bytes, inspected.tail_bytes);
        const pid_t verifier = ::fork();
        ASSERT_GE(verifier, 0);
        if (verifier == 0) {
            try {
                const auto fresh_journal = read_bytes(temp.path() / "chronos-stor01.journal");
                const auto fresh_manifest = read_bytes(temp.path() / "chronos-stor01.manifest");
                const auto fresh = storage::inspect_prefix(fresh_journal, fresh_manifest);
                ::_exit(fresh.ok() && fresh.boundary.lsn == (renamed ? 1U : 0U) ? 0 : 1);
            } catch (...) {
                ::_exit(2);
            }
        }
        int verify_status = 0;
        ASSERT_EQ(::waitpid(verifier, &verify_status, 0), verifier);
        ASSERT_TRUE(WIFEXITED(verify_status));
        EXPECT_EQ(WEXITSTATUS(verify_status), 0);
    }
}
#endif
