#include "chronos/journal/inspection.hpp"
#include "chronos/journal/posix_storage.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <iterator>
#include <sys/wait.h>
#include <unistd.h>

namespace storage = chronos::journal::posix_storage;
namespace {
class Temp final {
  public:
    Temp() {
        char pattern[] = "/tmp/chronos-reopen-XXXXXX";
        const auto *created = ::mkdtemp(pattern);
        if (!created)
            throw std::runtime_error("mkdtemp");
        path = created;
    }
    ~Temp() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
    std::filesystem::path path;
};
storage::Identity identity() {
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    return id;
}
std::vector<std::uint8_t> read_file(const std::filesystem::path &path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
        throw std::runtime_error("read fixture");
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}
void write_file(const std::filesystem::path &path, std::span<const std::uint8_t> bytes,
                bool append = false) {
    std::ofstream stream(path, std::ios::binary | (append ? std::ios::app : std::ios::trunc));
    stream.write(reinterpret_cast<const char *>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    if (!stream)
        throw std::runtime_error("write fixture");
}
void create(const std::filesystem::path &path, int count) {
    storage::Writer writer(path, identity());
    const std::array<std::uint8_t, 1> bytes{9};
    storage::Digest state{};
    state[0] = 1;
    for (int i = 0; i < count; ++i)
        static_cast<void>(writer.append(bytes, bytes, state, false));
}
} // namespace

TEST(StorageReopen, EmptyAndMultipleTerminalsAreVerifiedWithoutMutation) {
    for (int count : {0, 1, 5}) {
        Temp temp;
        create(temp.path, count);
        const auto journal_path = temp.path / "chronos-stor01.journal";
        const auto manifest_path = temp.path / "chronos-stor01.manifest";
        const auto before_journal = read_file(journal_path),
                   before_manifest = read_file(manifest_path);
        const auto expected = identity();
        const auto result = storage::reopen_read_only(temp.path, &expected);
        EXPECT_EQ(result.status, storage::ReopenStatus::Verified);
        EXPECT_EQ(result.boundary.lsn, static_cast<std::uint64_t>(count));
        EXPECT_EQ(result.journal_bytes, before_journal.size());
        EXPECT_EQ(result.tail_bytes, 0U);
        EXPECT_EQ(read_file(journal_path), before_journal);
        EXPECT_EQ(read_file(manifest_path), before_manifest);
    }
}

TEST(StorageReopen, ExpectedIdentityMismatchAndWriterConflictAreExplicit) {
    Temp temp;
    {
        storage::Writer writer(temp.path, identity());
        EXPECT_EQ(storage::reopen_read_only(temp.path).status, storage::ReopenStatus::Conflict);
    }
    for (int index = 0; index < 4; ++index) {
        auto expected = identity();
        if (index == 0)
            expected.context[0] ^= 2;
        if (index == 1)
            expected.epoch[0] ^= 1;
        if (index == 2)
            expected.configuration[0] ^= 1;
        if (index == 3)
            expected.initial_state[0] ^= 1;
        EXPECT_EQ(storage::reopen_read_only(temp.path, &expected).status,
                  storage::ReopenStatus::IdentityMismatch);
    }
}

TEST(StorageReopen, CompletePartialAndGarbageTailsStayOpaqueAndUnchanged) {
    for (int scenario = 0; scenario < 5; ++scenario) {
        Temp temp;
        create(temp.path, 0);
        auto path = temp.path / "chronos-stor01.journal";
        std::vector<std::uint8_t> payload(36);
        payload.back() = 1;
        const auto prepare = storage::encode_record({storage::RecordKind::Prepare, 1, payload});
        const auto digest = chronos::journal::sha256(prepare);
        std::vector<std::uint8_t> terminal_payload(digest.begin(), digest.end());
        terminal_payload.insert(terminal_payload.end(), 4, 0);
        const auto terminal =
            storage::encode_record({storage::RecordKind::Commit, 1, terminal_payload});
        std::vector<std::uint8_t> tail;
        if (scenario == 0)
            tail = prepare;
        if (scenario == 1) {
            tail = prepare;
            tail.insert(tail.end(), terminal.begin(), terminal.end());
        }
        if (scenario == 2)
            tail.assign(prepare.begin(), prepare.begin() + 7);
        if (scenario == 3)
            tail = {0xff, 0, 0x81};
        if (scenario == 4) {
            tail = prepare;
            tail.insert(tail.end(), terminal.begin(), terminal.end());
            tail.insert(tail.end(), prepare.begin(), prepare.end());
            tail.insert(tail.end(), terminal.begin(), terminal.end());
        }
        write_file(path, tail, true);
        const auto before = read_file(path);
        const auto result = storage::reopen_read_only(temp.path);
        EXPECT_EQ(result.status, storage::ReopenStatus::Verified);
        EXPECT_EQ(result.boundary.lsn, 0U);
        EXPECT_EQ(result.tail_bytes, tail.size());
        EXPECT_EQ(read_file(path), before);
    }
}

TEST(StorageReopen, InvalidBoundariesAndPrefixDigestFailClosed) {
    for (int scenario = 0; scenario < 4; ++scenario) {
        Temp temp;
        create(temp.path, 1);
        const auto journal_path = temp.path / "chronos-stor01.journal";
        const auto manifest_path = temp.path / "chronos-stor01.manifest";
        auto journal = read_file(journal_path);
        auto manifest = storage::decode_manifest(read_file(manifest_path));
        ASSERT_TRUE(manifest);
        if (scenario == 0) {
            manifest->boundary.lsn = 2;
            manifest->boundary.generation = 3;
        }
        if (scenario == 1) {
            manifest->boundary.offset = storage::header_size + 1;
            manifest->boundary.prefix =
                chronos::journal::sha256(std::span{journal}.first(storage::header_size + 1));
        }
        if (scenario == 2)
            manifest->boundary.prefix[0] ^= 1;
        if (scenario == 3) {
            journal.pop_back();
            write_file(journal_path, journal);
        }
        if (scenario != 3)
            write_file(manifest_path, storage::encode_manifest(*manifest));
        const auto before_journal = read_file(journal_path),
                   before_manifest = read_file(manifest_path);
        EXPECT_EQ(storage::reopen_read_only(temp.path).status, storage::ReopenStatus::Invalid);
        EXPECT_EQ(read_file(journal_path), before_journal);
        EXPECT_EQ(read_file(manifest_path), before_manifest);
    }
}

TEST(StorageReopen, MissingInitializationFilesAreAmbiguous) {
    Temp temp;
    EXPECT_EQ(storage::reopen_read_only(temp.path).status, storage::ReopenStatus::Ambiguous);
}

TEST(StorageReopen, OversizedRecordAndMismatchedManifestIdentityFailClosed) {
    for (int scenario = 0; scenario < 6; ++scenario) {
        Temp temp;
        create(temp.path, 1);
        const auto journal_path = temp.path / "chronos-stor01.journal";
        const auto manifest_path = temp.path / "chronos-stor01.manifest";
        auto journal = read_file(journal_path);
        auto manifest = storage::decode_manifest(read_file(manifest_path));
        ASSERT_TRUE(manifest);
        if (scenario == 0) {
            const std::uint32_t length = static_cast<std::uint32_t>(storage::max_record_size + 1);
            for (int i = 0; i < 4; ++i)
                journal[storage::header_size + i] =
                    static_cast<std::uint8_t>(length >> (24 - 8 * i));
            manifest->boundary.prefix = chronos::journal::sha256(journal);
            write_file(journal_path, journal);
        } else if (scenario == 5) {
            const auto start = storage::header_size;
            const auto length = (static_cast<std::uint32_t>(journal[start]) << 24) |
                                (static_cast<std::uint32_t>(journal[start + 1]) << 16) |
                                (static_cast<std::uint32_t>(journal[start + 2]) << 8) |
                                journal[start + 3];
            journal[start + 5] = 2;
            const auto checksum = chronos::journal::crc32c(
                std::span<const std::uint8_t>(journal).subspan(start, length - 4));
            for (int i = 0; i < 4; ++i)
                journal[start + length - 4 + i] =
                    static_cast<std::uint8_t>(checksum >> (24 - 8 * i));
            manifest->boundary.prefix = chronos::journal::sha256(journal);
            write_file(journal_path, journal);
        } else if (scenario == 1) {
            manifest->identity.context[0] ^= 2;
        } else if (scenario == 2) {
            manifest->identity.epoch[0] ^= 1;
        } else if (scenario == 3) {
            manifest->identity.configuration[0] ^= 1;
        } else {
            manifest->identity.initial_state[0] ^= 1;
        }
        write_file(manifest_path, storage::encode_manifest(*manifest));
        const auto before_journal = read_file(journal_path);
        const auto before_manifest = read_file(manifest_path);
        const auto expected = scenario == 0   ? storage::ReopenStatus::Invalid
                              : scenario == 5 ? storage::ReopenStatus::Unsupported
                                              : storage::ReopenStatus::IdentityMismatch;
        EXPECT_EQ(storage::reopen_read_only(temp.path).status, expected);
        EXPECT_EQ(read_file(journal_path), before_journal);
        EXPECT_EQ(read_file(manifest_path), before_manifest);
    }
}

TEST(StorageReopen, CorruptCommittedDataAndUnsupportedVersionsFailClosed) {
    {
        Temp temp;
        create(temp.path, 1);
        const auto path = temp.path / "chronos-stor01.journal";
        auto bytes = read_file(path);
        bytes[storage::header_size + 24] ^= 1;
        write_file(path, bytes);
        const auto before = read_file(path);
        EXPECT_EQ(storage::reopen_read_only(temp.path).status, storage::ReopenStatus::Invalid);
        EXPECT_EQ(read_file(path), before);
    }
    {
        Temp temp;
        create(temp.path, 0);
        const auto path = temp.path / "chronos-stor01.journal";
        auto bytes = read_file(path);
        bytes[11] = 2;
        write_file(path, bytes);
        EXPECT_EQ(storage::reopen_read_only(temp.path).status, storage::ReopenStatus::Unsupported);
    }
}

TEST(StorageReopen, ReadFaultAndConcurrentReplacementAreReported) {
    Temp temp;
    create(temp.path, 1);
    storage::set_reopen_read_fault_for_test(storage::ReopenReadFault::InterruptOnce);
    EXPECT_EQ(storage::reopen_read_only(temp.path).status, storage::ReopenStatus::Verified);
    storage::set_reopen_read_fault_for_test(storage::ReopenReadFault::Error);
    EXPECT_EQ(storage::reopen_read_only(temp.path).status, storage::ReopenStatus::IoError);
    for (const char *name : {"chronos-stor01.manifest", "chronos-stor01.journal"}) {
        struct Change {
            std::filesystem::path dir;
            const char *name;
        } change{temp.path, name};
        storage::set_reopen_hook_for_test(
            [](void *opaque) {
                const auto &c = *static_cast<Change *>(opaque);
                const auto original = read_file(c.dir / c.name);
                std::filesystem::rename(c.dir / c.name, c.dir / "displaced");
                write_file(c.dir / c.name, original);
            },
            &change);
        EXPECT_EQ(storage::reopen_read_only(temp.path).status, storage::ReopenStatus::Conflict);
        std::filesystem::remove(temp.path / "displaced");
    }
}

TEST(StorageReopen, SharedLockRejectsConcurrentWriterProcess) {
    Temp temp;
    create(temp.path, 0);
    struct Context {
        std::filesystem::path path;
        bool rejected = false;
    } context{temp.path};
    storage::set_reopen_hook_for_test(
        [](void *opaque) {
            auto &ctx = *static_cast<Context *>(opaque);
            const pid_t child = ::fork();
            if (child == 0) {
                try {
                    storage::Writer writer(ctx.path, identity());
                } catch (const std::system_error &) {
                    ::_exit(0);
                } catch (...) {
                    ::_exit(2);
                }
                ::_exit(1);
            }
            int status = 0;
            ctx.rejected = child > 0 && ::waitpid(child, &status, 0) == child &&
                           WIFEXITED(status) && WEXITSTATUS(status) == 0;
        },
        &context);
    EXPECT_EQ(storage::reopen_read_only(temp.path).status, storage::ReopenStatus::Verified);
    EXPECT_TRUE(context.rejected);
}

TEST(StorageReopen, InPlaceChangeAndAllocationFailureLeaveStorageUntouched) {
    Temp temp;
    create(temp.path, 1);
    const auto journal = temp.path / "chronos-stor01.journal";
    auto manifest = temp.path / "chronos-stor01.manifest";
    const auto before_journal = read_file(journal);
    const auto before_manifest = read_file(manifest);
    storage::set_reopen_read_fault_for_test(storage::ReopenReadFault::Allocation);
    EXPECT_THROW(static_cast<void>(storage::reopen_read_only(temp.path)), std::bad_alloc);
    EXPECT_EQ(read_file(journal), before_journal);
    EXPECT_EQ(read_file(manifest), before_manifest);
    EXPECT_EQ(storage::reopen_read_only(temp.path).status, storage::ReopenStatus::Verified);
    storage::set_reopen_hook_for_test(
        [](void *opaque) {
            const auto &path = *static_cast<std::filesystem::path *>(opaque);
            auto bytes = read_file(path);
            bytes.back() ^= 1;
            write_file(path, bytes);
            std::filesystem::last_write_time(path, std::filesystem::last_write_time(path) +
                                                       std::chrono::seconds(2));
        },
        &manifest);
    EXPECT_EQ(storage::reopen_read_only(temp.path).status, storage::ReopenStatus::Conflict);
    EXPECT_EQ(read_file(journal), before_journal);
}

TEST(StorageReopen, EmptyAndOversizedFilesFailWithoutMutation) {
    for (bool oversized : {false, true}) {
        Temp temp;
        create(temp.path, 0);
        const auto journal = temp.path / "chronos-stor01.journal";
        const auto manifest = temp.path / "chronos-stor01.manifest";
        if (oversized)
            std::filesystem::resize_file(journal, storage::max_storage_size + 1);
        else
            std::filesystem::resize_file(manifest, 0);
        const auto size = std::filesystem::file_size(journal);
        const auto bytes = read_file(manifest);
        EXPECT_EQ(storage::reopen_read_only(temp.path).status, storage::ReopenStatus::Invalid);
        EXPECT_EQ(std::filesystem::file_size(journal), size);
        EXPECT_EQ(read_file(manifest), bytes);
    }
}

TEST(StorageReopen, ScansMultipleLargeBoundedRecords) {
    Temp temp;
    {
        storage::Writer writer(temp.path, identity());
        std::vector<std::uint8_t> command(512 * 1024, 0x5a);
        const std::array<std::uint8_t, 1> outcome{1};
        storage::Digest state{};
        state[0] = 1;
        EXPECT_EQ(writer.append(command, outcome, state, false).lsn, 1U);
        EXPECT_EQ(writer.append(command, outcome, state, false).lsn, 2U);
    }
    const auto result = storage::reopen_read_only(temp.path);
    EXPECT_EQ(result.status, storage::ReopenStatus::Verified);
    EXPECT_EQ(result.boundary.lsn, 2U);
    EXPECT_GT(result.journal_bytes, 1024U * 1024U);
    EXPECT_EQ(result.tail_bytes, 0U);
}

TEST(StorageContinuation, CleanHistoryExtendsExactPrefixAndRejectsCompetingOwners) {
    for (int count : {0, 1, 5}) {
        Temp temp;
        create(temp.path, count);
        const auto path = temp.path / "chronos-stor01.journal";
        const auto old = read_file(path);
        const auto before = storage::reopen_read_only(temp.path, nullptr);
        ASSERT_EQ(before.status, storage::ReopenStatus::Verified);
        {
            storage::Writer writer(temp.path, identity(), storage::ContinueClean{before.boundary});
            EXPECT_EQ(storage::reopen_read_only(temp.path).status, storage::ReopenStatus::Conflict);
            EXPECT_THROW(
                storage::Writer(temp.path, identity(), storage::ContinueClean{before.boundary}),
                std::exception);
            const std::array<std::uint8_t, 1> command{7};
            storage::Digest state{};
            state[0] = 1;
            const auto next = writer.append(command, command, state, false);
            EXPECT_EQ(next.lsn, static_cast<std::uint64_t>(count + 1));
            EXPECT_EQ(next.generation, before.boundary.generation + 1);
        }
        const auto after = storage::reopen_read_only(temp.path);
        ASSERT_EQ(after.status, storage::ReopenStatus::Verified);
        EXPECT_EQ(after.tail_bytes, 0U);
        const auto bytes = read_file(path);
        ASSERT_GE(bytes.size(), old.size());
        EXPECT_TRUE(std::equal(old.begin(), old.end(), bytes.begin()));
    }
}

TEST(StorageContinuation, RejectsTailWrongAnchorAndTemporaryManifestWithoutMutation) {
    for (int scenario = 0; scenario < 3; ++scenario) {
        Temp temp;
        create(temp.path, 1);
        const auto journal = temp.path / "chronos-stor01.journal";
        const auto manifest = temp.path / "chronos-stor01.manifest";
        auto boundary = storage::reopen_read_only(temp.path).boundary;
        if (scenario == 0) {
            const std::array<std::uint8_t, 3> tail{1, 2, 3};
            write_file(journal, tail, true);
        } else if (scenario == 1) {
            boundary.prefix[0] ^= 1;
        } else {
            const std::array<std::uint8_t, 1> byte{1};
            write_file(temp.path / "chronos-stor01.manifest.tmp", byte);
        }
        const auto old_journal = read_file(journal), old_manifest = read_file(manifest);
        EXPECT_THROW(storage::Writer(temp.path, identity(), storage::ContinueClean{boundary}),
                     std::exception);
        EXPECT_EQ(read_file(journal), old_journal);
        EXPECT_EQ(read_file(manifest), old_manifest);
    }
}

TEST(StorageContinuation, ResumedWriterCrashBoundariesRetainManifestControlledPrefix) {
    for (auto point :
         {storage::CrashPoint::BeforeContinuationLock,
          storage::CrashPoint::AfterContinuationVerification, storage::CrashPoint::BeforeAppend,
          storage::CrashPoint::AfterPrepare, storage::CrashPoint::AfterTerminal,
          storage::CrashPoint::AfterJournalSync, storage::CrashPoint::BeforeRename,
          storage::CrashPoint::AfterRename, storage::CrashPoint::AfterDirectorySync,
          storage::CrashPoint::AfterPublication}) {
        Temp temp;
        create(temp.path, 1);
        const auto previous = storage::reopen_read_only(temp.path).boundary;
        const auto child = ::fork();
        ASSERT_GE(child, 0);
        if (child == 0) {
            storage::set_crash_point_for_test(point);
            storage::Writer writer(temp.path, identity(), storage::ContinueClean{previous});
            const std::array<std::uint8_t, 1> data{7};
            storage::Digest state{};
            state[0] = 1;
            static_cast<void>(writer.append(data, data, state, false));
            ::_exit(1);
        }
        int status = 0;
        ASSERT_EQ(::waitpid(child, &status, 0), child);
        ASSERT_TRUE(WIFEXITED(status));
        ASSERT_EQ(WEXITSTATUS(status), 86);
        const auto result = storage::reopen_read_only(temp.path);
        ASSERT_EQ(result.status, storage::ReopenStatus::Verified);
        const bool renamed = point == storage::CrashPoint::AfterRename ||
                             point == storage::CrashPoint::AfterDirectorySync ||
                             point == storage::CrashPoint::AfterPublication;
        EXPECT_EQ(result.boundary.lsn, renamed ? 2U : 1U);
        if (!renamed && point != storage::CrashPoint::BeforeAppend &&
            point != storage::CrashPoint::BeforeContinuationLock &&
            point != storage::CrashPoint::AfterContinuationVerification) {
            EXPECT_GT(result.tail_bytes, 0U);
        }
    }
}

TEST(StorageContinuation, PublicationFailuresAreStickyAndKeepConfirmedBoundary) {
    for (const auto point :
         {storage::FaultPoint::PrepareWrite, storage::FaultPoint::TerminalWrite,
          storage::FaultPoint::JournalSync, storage::FaultPoint::TemporaryCreate,
          storage::FaultPoint::TemporaryWrite, storage::FaultPoint::TemporarySync,
          storage::FaultPoint::TemporaryClose, storage::FaultPoint::Rename,
          storage::FaultPoint::DirectorySync}) {
        Temp temp;
        create(temp.path, 1);
        const auto previous = storage::reopen_read_only(temp.path).boundary;
        storage::Writer writer(temp.path, identity(), storage::ContinueClean{previous});
        storage::set_fault_for_test(point, storage::FaultAction::Fail);
        const std::array<std::uint8_t, 1> data{7};
        storage::Digest state{};
        state[0] = 1;
        EXPECT_THROW(static_cast<void>(writer.append(data, data, state, false)), std::exception);
        EXPECT_EQ(writer.state(), storage::State::FailedStop);
        EXPECT_EQ(writer.boundary().lsn, previous.lsn);
        EXPECT_EQ(writer.boundary().prefix, previous.prefix);
        EXPECT_THROW(static_cast<void>(writer.append(data, data, state, false)), std::logic_error);
        storage::clear_fault_for_test();
    }
}

TEST(StorageContinuation, ReplacedJournalAfterVerificationFailsStopped) {
    Temp temp;
    create(temp.path, 1);
    const auto previous = storage::reopen_read_only(temp.path).boundary;
    storage::Writer writer(temp.path, identity(), storage::ContinueClean{previous});
    const auto path = temp.path / "chronos-stor01.journal";
    const auto bytes = read_file(path);
    std::filesystem::rename(path, temp.path / "old-journal");
    write_file(path, bytes);
    const std::array<std::uint8_t, 1> data{7};
    storage::Digest state{};
    state[0] = 1;
    EXPECT_THROW(static_cast<void>(writer.append(data, data, state, false)), std::exception);
    EXPECT_EQ(writer.state(), storage::State::FailedStop);
    EXPECT_EQ(read_file(path), bytes);
}

TEST(StorageContinuation, IdentityAndExhaustionFailBeforeMutation) {
    Temp temp;
    create(temp.path, 128);
    const auto journal = temp.path / "chronos-stor01.journal";
    const auto manifest = temp.path / "chronos-stor01.manifest";
    const auto old_journal = read_file(journal), old_manifest = read_file(manifest);
    const auto boundary = storage::reopen_read_only(temp.path).boundary;
    auto other = identity();
    other.epoch[0] ^= 1;
    EXPECT_THROW(storage::Writer(temp.path, other, storage::ContinueClean{boundary}),
                 std::exception);
    {
        storage::Writer writer(temp.path, identity(), storage::ContinueClean{boundary});
        const std::array<std::uint8_t, 1> data{1};
        storage::Digest state{};
        state[0] = 1;
        EXPECT_THROW(static_cast<void>(writer.append(data, data, state, false)), std::length_error);
        EXPECT_EQ(writer.boundary().lsn, 128U);
    }
    EXPECT_EQ(read_file(journal), old_journal);
    EXPECT_EQ(read_file(manifest), old_manifest);
}

TEST(StorageContinuation, ShortWritesAndInterruptsContinueWithoutLosingBytes) {
    for (const auto action :
         {storage::FaultAction::ShortOnce, storage::FaultAction::InterruptOnce}) {
        for (const auto point :
             {storage::FaultPoint::PrepareWrite, storage::FaultPoint::TerminalWrite,
              storage::FaultPoint::TemporaryWrite}) {
            Temp temp;
            create(temp.path, 1);
            const auto boundary = storage::reopen_read_only(temp.path).boundary;
            {
                storage::Writer writer(temp.path, identity(), storage::ContinueClean{boundary});
                storage::set_fault_for_test(point, action);
                const std::array<std::uint8_t, 1> data{7};
                storage::Digest state{};
                state[0] = 1;
                EXPECT_EQ(writer.append(data, data, state, false).lsn, 2U);
                storage::clear_fault_for_test();
            }
            const auto after = storage::reopen_read_only(temp.path);
            EXPECT_EQ(after.status, storage::ReopenStatus::Verified);
            EXPECT_EQ(after.boundary.lsn, 2U);
            EXPECT_EQ(after.tail_bytes, 0U);
        }
    }
}

TEST(StorageContinuation, ShortVerificationReadIsRetried) {
    Temp temp;
    create(temp.path, 1);
    const auto boundary = storage::reopen_read_only(temp.path).boundary;
    storage::set_reopen_read_fault_for_test(storage::ReopenReadFault::ShortOnce);
    storage::Writer writer(temp.path, identity(), storage::ContinueClean{boundary});
    EXPECT_EQ(writer.boundary().lsn, 1U);
}
