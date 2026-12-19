#include "chronos/exchange/prepared_handoff.hpp"
#include "chronos/journal/semantic_replay.hpp"
#include "golden_operations.hpp"

#include <cerrno>
#include <fstream>
#include <gtest/gtest.h>
#include <map>
#include <sys/wait.h>
#include <unistd.h>

using Handoff = chronos::exchange::PreparedHandoff;
using Replay = chronos::exchange::RestrictedReplay;
namespace ps = chronos::journal::posix_storage;
namespace ct = chronos::journal::canonical_transaction;
namespace sr = chronos::journal::semantic_replay;

namespace {
struct Directory {
    char path[40] = "/tmp/chronos-authority-XXXXXX";
    Directory() {
        if (!::mkdtemp(path))
            throw std::runtime_error("mkdtemp failed");
    }
    ~Directory() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};
Handoff::Identity id(std::uint8_t value) {
    Handoff::Identity result{};
    result[0] = value;
    return result;
}

ct::Expected checkpoint(const Handoff &owner) {
    ps::Digest prefix{};
    if (owner.size())
        prefix = owner.recorded_evidence(owner.size() - 1).authorization_prefix;
    return {owner.identity(), owner.terminal_boundary(), 1, owner.size(), true, {}, prefix};
}

auto contents(const std::filesystem::path &directory) {
    std::map<std::string, ct::Bytes> files;
    for (const auto &entry : std::filesystem::directory_iterator(directory)) {
        std::ifstream stream(entry.path(), std::ios::binary);
        if (!stream)
            throw std::runtime_error("fixture read failed");
        files.emplace(entry.path().filename(), ct::Bytes(std::istreambuf_iterator<char>(stream),
                                                         std::istreambuf_iterator<char>()));
    }
    return files;
}
} // namespace

TEST(PosixResume, SplitHistoriesMatchEveryRecordAndNextAllocation) {
    const auto ops = golden_operations::sequence();
    Directory continuous;
    Handoff reference(Handoff::FreshPosix{}, id(1), id(2), continuous.path);
    for (const auto &op : ops)
        ASSERT_TRUE(reference.apply(op).committed);
    const auto next = golden_operations::make(Replay::Kind::Submit, {1, 5, 5, 1, 0, 0, 90, 1});
    const auto result = reference.apply(next);
    ASSERT_TRUE(result.committed);
    ASSERT_EQ(result.outcome, 16U);
    for (const std::size_t split : {0U, 3U, 6U, 7U, 12U}) {
        SCOPED_TRACE(split);
        Directory directory;
        ct::Expected anchor{};
        ct::Bytes state;
        {
            Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path);
            for (std::size_t i = 0; i < split; ++i)
                ASSERT_TRUE(owner.apply(ops[i]).committed);
            anchor = checkpoint(owner);
            state = owner.canonical_state();
        }
        const auto before = contents(directory.path);
        auto resumed = Handoff::resume({anchor, 1}, directory.path);
        ASSERT_TRUE(resumed->uses_posix_authority());
        EXPECT_EQ(resumed->size(), split);
        EXPECT_EQ(resumed->canonical_state(), state);
        EXPECT_EQ(resumed->terminal_boundary().prefix, anchor.terminal.prefix);
        EXPECT_THROW((void)Handoff::resume({anchor, 1}, directory.path), std::exception);
        EXPECT_EQ(contents(directory.path), before);
        for (std::size_t i = split; i < ops.size(); ++i) {
            const auto actual = resumed->apply(ops[i]);
            ASSERT_TRUE(actual.committed);
            EXPECT_EQ(actual.outcome, reference.recorded_evidence(i).outcome);
        }
        const auto allocated = resumed->apply(next);
        ASSERT_TRUE(allocated.committed);
        EXPECT_EQ(allocated.outcome, result.outcome);
        EXPECT_EQ(resumed->canonical_state(), reference.canonical_state());
        ASSERT_EQ(resumed->size(), reference.size());
        for (std::size_t i = 0; i < reference.size(); ++i) {
            EXPECT_TRUE(std::ranges::equal(resumed->payload(i), reference.payload(i)));
            EXPECT_EQ(resumed->recorded_evidence(i).authorization_request,
                      reference.recorded_evidence(i).authorization_request);
        }
        const auto final = checkpoint(*resumed);
        resumed.reset();
        EXPECT_TRUE(contents(directory.path) == contents(continuous.path));
        EXPECT_EQ(sr::preflight(directory.path, final, 1).status, sr::Status::Verified);
    }
}

TEST(PosixResume, ReplacementAfterReplayRefusesEvenIdenticalBytes) {
    for (const auto *name : {"chronos-stor01.journal", "chronos-stor01.manifest"}) {
        Directory directory;
        ct::Expected anchor{};
        {
            Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path);
            ASSERT_TRUE(owner.apply(golden_operations::sequence()[0]).committed);
            anchor = checkpoint(owner);
        }
        const auto before = contents(directory.path);
        static thread_local const char *target;
        target = name;
        Handoff::ResumePosix approval{anchor, 1};
        approval.before_lock = [](const std::filesystem::path &path) {
            std::filesystem::copy_file(path / target, path / "replacement");
            std::filesystem::rename(path / "replacement", path / target);
        };
        EXPECT_THROW((void)Handoff::resume(approval, directory.path), std::runtime_error);
        EXPECT_EQ(contents(directory.path), before);
        EXPECT_EQ(sr::preflight(directory.path, anchor, 1).status, sr::Status::Verified);
    }
}

TEST(PosixResume, RefusalsAndPostRestartAmbiguityPreserveInstalledPrefix) {
    Directory directory;
    const auto ops = golden_operations::sequence();
    ct::Expected anchor{}, older{};
    {
        Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path);
        older = checkpoint(owner);
        ASSERT_TRUE(owner.apply(ops[0]).committed);
        anchor = checkpoint(owner);
    }
    const auto before = contents(directory.path);
    EXPECT_THROW((void)Handoff::resume({older, 1}, directory.path), std::runtime_error);
    EXPECT_THROW((void)Handoff::resume({anchor, 2}, directory.path), std::runtime_error);
    EXPECT_THROW((void)Handoff::resume({anchor, 1}, directory.path, anchor.terminal.offset - 1),
                 std::runtime_error);
    Handoff::ResumePosix interrupted{anchor, 1};
    interrupted.before_lock = [](const std::filesystem::path &) { throw std::bad_alloc{}; };
    EXPECT_THROW((void)Handoff::resume(interrupted, directory.path), std::bad_alloc);
    EXPECT_EQ(contents(directory.path), before);
    {
        auto owner = Handoff::resume({anchor, 1}, directory.path, anchor.terminal.offset);
        EXPECT_THROW((void)owner->apply(ops[1]), std::length_error);
        EXPECT_EQ(owner->size(), 1U);
        EXPECT_EQ(contents(directory.path), before);
    }
    {
        auto owner = Handoff::resume({anchor, 1}, directory.path);
        const auto state = owner->canonical_state();
        ps::set_preparation_hook_for_test([](void *) { throw std::bad_alloc{}; }, nullptr);
        EXPECT_FALSE(owner->apply(ops[1]).committed);
        EXPECT_EQ(owner->posix_decision_status(),
                  Handoff::PosixDecisionStatus::ProvenPrecommitRefusal);
        EXPECT_EQ(contents(directory.path), before);
        ps::set_fault_for_test(ps::FaultPoint::DirectorySync, ps::FaultAction::Fail);
        EXPECT_FALSE(owner->apply(ops[1]).committed);
        ps::clear_fault_for_test();
        EXPECT_EQ(owner->posix_decision_status(), Handoff::PosixDecisionStatus::Ambiguous);
        EXPECT_EQ(owner->state(), Replay::AuthorizationState::FailedStop);
        EXPECT_EQ(owner->canonical_state(), state);
        EXPECT_EQ(owner->size(), 1U);
        EXPECT_THROW((void)owner->apply(ops[1]), std::logic_error);
    }
    const auto after = contents(directory.path);
    EXPECT_EQ(ps::reopen_read_only(directory.path).boundary.lsn, 2U);
    EXPECT_THROW((void)Handoff::resume({anchor, 1}, directory.path), std::runtime_error);
    EXPECT_EQ(contents(directory.path), after);
}

TEST(PosixResume, ProcessExitBeforeAndAfterExclusiveVerificationLeavesNoWrite) {
    Directory directory;
    ct::Expected anchor{};
    {
        Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path);
        ASSERT_TRUE(owner.apply(golden_operations::sequence()[0]).committed);
        anchor = checkpoint(owner);
    }
    const auto before = contents(directory.path);
    for (const auto point :
         {ps::CrashPoint::BeforeContinuationLock, ps::CrashPoint::AfterContinuationVerification}) {
        const auto child = ::fork();
        ASSERT_GE(child, 0);
        if (child == 0) {
            ps::set_crash_point_for_test(point);
            try {
                (void)Handoff::resume({anchor, 1}, directory.path);
            } catch (...) {
                ::_exit(99);
            }
            ::_exit(98);
        }
        int status = 0;
        ASSERT_EQ(::waitpid(child, &status, 0), child);
        ASSERT_TRUE(WIFEXITED(status));
        ASSERT_EQ(WEXITSTATUS(status), 86);
        EXPECT_EQ(contents(directory.path), before);
    }
    auto owner = Handoff::resume({anchor, 1}, directory.path);
    EXPECT_EQ(owner->size(), 1U);
}

TEST(PosixResume, CompetingProcessWinsBetweenSnapshotAndAttach) {
    Directory directory;
    ct::Expected anchor{};
    {
        Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path);
        anchor = checkpoint(owner);
    }
    const auto before = contents(directory.path);
    static thread_local int ready[2], proceed[2];
    ASSERT_EQ(::pipe(ready), 0);
    ASSERT_EQ(::pipe(proceed), 0);
    const auto child = ::fork();
    ASSERT_GE(child, 0);
    if (child == 0) {
        ::close(ready[0]);
        ::close(proceed[1]);
        Handoff::ResumePosix approval{anchor, 1};
        approval.before_lock = [](const std::filesystem::path &) {
            char signal = 'x';
            if (::write(ready[1], &signal, 1) != 1 || ::read(proceed[0], &signal, 1) != 1)
                ::_exit(98);
        };
        try {
            (void)Handoff::resume(approval, directory.path);
        } catch (const std::system_error &error) {
            ::_exit(error.code().value() == EWOULDBLOCK ? 0 : 97);
        } catch (...) {
            ::_exit(96);
        }
        ::_exit(99);
    }
    ::close(ready[1]);
    ::close(proceed[0]);
    char signal{};
    ASSERT_EQ(::read(ready[0], &signal, 1), 1);
    ::close(ready[0]);
    auto winner = Handoff::resume({anchor, 1}, directory.path);
    ASSERT_EQ(::write(proceed[1], &signal, 1), 1);
    ::close(proceed[1]);
    int status = 0;
    ASSERT_EQ(::waitpid(child, &status, 0), child);
    ASSERT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 0);
    EXPECT_EQ(contents(directory.path), before);
    EXPECT_TRUE(winner->apply(golden_operations::sequence()[0]).committed);
}

TEST(PosixResume, ExhaustedSequenceCannotWrapOrAppend) {
    Directory directory;
    const auto op = golden_operations::make(Replay::Kind::Open, {1});
    ct::Expected anchor{};
    {
        Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path);
        for (std::size_t i = 0; i < Replay::max_operations; ++i)
            ASSERT_TRUE(owner.apply(op).committed);
        anchor = checkpoint(owner);
    }
    const auto before = contents(directory.path);
    auto owner = Handoff::resume({anchor, 1}, directory.path);
    ASSERT_EQ(owner->size(), Replay::max_operations);
    EXPECT_THROW((void)owner->apply(op), std::length_error);
    EXPECT_EQ(owner->terminal_boundary().prefix, anchor.terminal.prefix);
    EXPECT_TRUE(contents(directory.path) == before);
}

TEST(PosixAuthority, FreshSequenceReplaysActualCommittedTransactions) {
    struct Capture {
        Handoff *owner = nullptr;
        std::vector<ct::Bytes> payloads;
        static void run(void *context, std::span<const std::uint8_t> bytes) {
            auto &capture = *static_cast<Capture *>(context);
            const auto index = capture.payloads.size();
            EXPECT_EQ(capture.owner->size(), index);
            EXPECT_EQ(capture.owner->terminal_boundary().lsn, index);
            EXPECT_THROW((void)capture.owner->payload(index), std::out_of_range);
            capture.payloads.emplace_back(bytes.begin(), bytes.end());
        }
    } capture;
    Directory directory;
    Replay reference(Replay::InMemoryAuthorization{}, id(1));
    ct::Expected expected{};
    const auto operations = golden_operations::sequence();
    {
        Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path);
        capture.owner = &owner;
        owner.hook_for_test(&Capture::run, &capture);
        ASSERT_TRUE(owner.uses_posix_authority());
        EXPECT_EQ(owner.terminal_boundary().lsn, 0U);
        EXPECT_THROW((void)owner.simulated_boundary(), std::logic_error);
        EXPECT_THROW((Handoff(Handoff::FreshPosix{}, id(3), id(4), directory.path)),
                     std::exception);
        for (std::size_t i = 0; i < operations.size(); ++i) {
            const auto actual = owner.apply(operations[i]);
            const auto other = reference.apply(operations[i]);
            ASSERT_TRUE(actual.committed);
            EXPECT_EQ(owner.posix_decision_status(), Handoff::PosixDecisionStatus::ConfirmedCommit);
            EXPECT_EQ(actual.outcome, other.outcome);
            EXPECT_EQ(owner.canonical_state(), reference.canonical_state());
            const auto evidence = reference.recorded_evidence(i);
            EXPECT_TRUE(
                std::ranges::equal(owner.payload(i), ct::encode(owner.identity(), evidence)));
            EXPECT_TRUE(std::ranges::equal(owner.payload(i), capture.payloads.at(i)));
            EXPECT_EQ(owner.terminal_boundary().lsn, i + 1);
        }
        const auto last = owner.recorded_evidence(operations.size() - 1);
        expected = {
            owner.identity(),         owner.terminal_boundary(), 1, operations.size(), true, {},
            last.authorization_prefix};
    }
    EXPECT_EQ(ps::reopen_read_only(directory.path, &expected.identity).status,
              ps::ReopenStatus::Verified);
    const auto files = ct::verify_files(directory.path, expected);
    ASSERT_EQ(files.status, ct::FileStatus::Verified);
    EXPECT_TRUE(std::ranges::equal(files.transactions(), capture.payloads));
    const auto verified = sr::verify(directory.path, expected);
    EXPECT_EQ(verified.status, sr::Status::Verified);
    EXPECT_EQ(verified.final_state, chronos::journal::sha256(reference.canonical_state()));
}

TEST(PosixAuthority, WriterFailuresAreStickyAndNeverInstallTheCandidate) {
    const std::array points{ps::FaultPoint::PrepareWrite,   ps::FaultPoint::TerminalWrite,
                            ps::FaultPoint::JournalSync,    ps::FaultPoint::TemporaryCreate,
                            ps::FaultPoint::TemporaryWrite, ps::FaultPoint::TemporarySync,
                            ps::FaultPoint::TemporaryClose, ps::FaultPoint::Rename,
                            ps::FaultPoint::DirectorySync};
    const auto op = golden_operations::make(Replay::Kind::Open, {1});
    for (const auto point : points) {
        SCOPED_TRACE(static_cast<int>(point));
        Directory directory;
        {
            Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path);
            const auto before = owner.canonical_state();
            const auto initial = owner.terminal_boundary();
            ps::set_fault_for_test(point, ps::FaultAction::Fail);
            EXPECT_FALSE(owner.apply(op).committed);
            ps::clear_fault_for_test();
            EXPECT_EQ(owner.size(), 0U);
            EXPECT_EQ(owner.canonical_state(), before);
            EXPECT_EQ(owner.terminal_boundary().prefix, initial.prefix);
            EXPECT_EQ(owner.state(), Replay::AuthorizationState::FailedStop);
            EXPECT_EQ(owner.posix_decision_status(), Handoff::PosixDecisionStatus::Ambiguous);
            EXPECT_THROW((void)owner.payload(0), std::out_of_range);
            EXPECT_THROW((void)owner.apply(op), std::logic_error);
        }
        const auto reopened = ps::reopen_read_only(directory.path);
        ASSERT_EQ(reopened.status, ps::ReopenStatus::Verified);
        EXPECT_EQ(reopened.boundary.lsn, point == ps::FaultPoint::DirectorySync ? 1U : 0U);
    }
}

TEST(PosixAuthority, CapacityRefusalOccursBeforeStorageMutation) {
    Directory directory;
    Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path, ps::header_size);
    const auto before = owner.canonical_state();
    const auto terminal = owner.terminal_boundary();
    const auto op = golden_operations::make(Replay::Kind::Open, {1});
    EXPECT_THROW((void)owner.apply(op), std::length_error);
    EXPECT_EQ(owner.posix_decision_status(), Handoff::PosixDecisionStatus::ProvenPrecommitRefusal);
    EXPECT_EQ(owner.state(), Replay::AuthorizationState::Idle);
    EXPECT_EQ(owner.size(), 0U);
    EXPECT_EQ(owner.canonical_state(), before);
    EXPECT_EQ(owner.terminal_boundary().prefix, terminal.prefix);
}

TEST(PosixAuthority, RecordCapacityPreservesConfirmedTerminal) {
    Directory directory;
    const auto op = golden_operations::make(Replay::Kind::Open, {1});
    Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path);
    for (std::size_t i = 0; i < Replay::max_operations; ++i)
        ASSERT_TRUE(owner.apply(op).committed);
    const auto state = owner.canonical_state();
    const auto terminal = owner.terminal_boundary();
    EXPECT_THROW((void)owner.apply(op), std::length_error);
    EXPECT_EQ(owner.size(), Replay::max_operations);
    EXPECT_EQ(owner.canonical_state(), state);
    EXPECT_EQ(owner.terminal_boundary().prefix, terminal.prefix);
}

TEST(PosixAuthority, InterruptedAndShortWritesRetryButPartialFailureStops) {
    const auto op = golden_operations::make(Replay::Kind::Open, {1});
    for (const auto action : {ps::FaultAction::InterruptOnce, ps::FaultAction::ShortOnce,
                              ps::FaultAction::PartialThenFail}) {
        SCOPED_TRACE(static_cast<int>(action));
        Directory directory;
        Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path);
        const auto before = owner.canonical_state();
        ps::set_fault_for_test(ps::FaultPoint::PrepareWrite, action);
        const auto result = owner.apply(op);
        ps::clear_fault_for_test();
        if (action == ps::FaultAction::PartialThenFail) {
            EXPECT_FALSE(result.committed);
            EXPECT_EQ(owner.state(), Replay::AuthorizationState::FailedStop);
            EXPECT_EQ(owner.posix_decision_status(), Handoff::PosixDecisionStatus::Ambiguous);
            EXPECT_EQ(owner.canonical_state(), before);
            EXPECT_EQ(owner.size(), 0U);
        } else {
            EXPECT_TRUE(result.committed);
            EXPECT_EQ(owner.size(), 1U);
            EXPECT_EQ(owner.terminal_boundary().lsn, 1U);
        }
    }
}

TEST(PosixAuthority, InconsistentWriterRefusesBeforeAppend) {
    for (const auto fault : {Handoff::Fault::WrongWriterIdentity, Handoff::Fault::WrongWriterPrior}) {
        Directory directory;
        Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path);
        const auto read = [&](const char *name) {
            std::ifstream input(std::filesystem::path(directory.path) / name, std::ios::binary);
            EXPECT_TRUE(input.good());
            return ct::Bytes(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
        };
        const auto journal = read("chronos-stor01.journal");
        const auto manifest = read("chronos-stor01.manifest");
        const auto op = golden_operations::make(Replay::Kind::Open, {1});
        owner.fault_for_test(fault);
        EXPECT_THROW((void)owner.apply(op), std::logic_error);
        EXPECT_EQ(owner.state(), Replay::AuthorizationState::FailedStop);
        EXPECT_EQ(owner.posix_decision_status(), Handoff::PosixDecisionStatus::InvalidBinding);
        owner.fault_for_test(Handoff::Fault::None);
        EXPECT_THROW((void)owner.apply(op), std::logic_error);
        EXPECT_EQ(owner.size(), 0U);
        EXPECT_EQ(journal, read("chronos-stor01.journal"));
        EXPECT_EQ(manifest, read("chronos-stor01.manifest"));
    }
}

TEST(PosixAuthority, CommittedTerminalCanExistWithoutInstallation) {
    using Fault = Handoff::Fault;
    const std::array faults{Fault::WrongOwner,
                            Fault::WrongContext,
                            Fault::WrongConfiguration,
                            Fault::WrongInitialState,
                            Fault::WrongAllocatorScope,
                            Fault::WrongSequence,
                            Fault::WrongPreviousRecorder,
                            Fault::WrongResultingRecorder,
                            Fault::WrongRequestDigest,
                            Fault::WrongLegacyDigest,
                            Fault::WrongCandidateDigest,
                            Fault::WrongPayloadDigest,
                            Fault::WrongPayloadLength,
                            Fault::WrongJournalIdentity,
                            Fault::WrongEpoch,
                            Fault::WrongPreviousLsn,
                            Fault::WrongPreviousOffset,
                            Fault::WrongPreviousGeneration,
                            Fault::WrongNextOffset,
                            Fault::WrongNextGeneration,
                            Fault::WrongNextPrefix,
                            Fault::WrongConfirmation,
                            Fault::WrongPreviousJournalPrefix,
                            Fault::WrongNextLsn,
                            Fault::Replayed,
                            Fault::DuplicateInstallation};
    const auto op = golden_operations::make(Replay::Kind::Open, {1});
    for (const auto fault : faults) {
        SCOPED_TRACE(static_cast<int>(fault));
        Directory directory;
        {
            Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path);
            const auto before = owner.canonical_state();
            owner.fault_for_test(fault);
            EXPECT_FALSE(owner.apply(op).committed);
            EXPECT_EQ(owner.state(), Replay::AuthorizationState::FailedStop);
            EXPECT_EQ(owner.posix_decision_status(), Handoff::PosixDecisionStatus::InvalidBinding);
            EXPECT_EQ(owner.canonical_state(), before);
            EXPECT_EQ(owner.size(), 0U);
            EXPECT_EQ(owner.terminal_boundary().lsn, 0U);
            owner.fault_for_test(Fault::None);
            EXPECT_THROW((void)owner.apply(op), std::logic_error);
        }
        const auto reopened = ps::reopen_read_only(directory.path);
        ASSERT_EQ(reopened.status, ps::ReopenStatus::Verified);
        EXPECT_EQ(reopened.boundary.lsn, 1U);
    }
}

TEST(PosixAuthority, ReplacedJournalOrManifestFailsStoppedWithoutInstallation) {
    for (const auto *name : {"chronos-stor01.journal", "chronos-stor01.manifest"}) {
        SCOPED_TRACE(name);
        Directory directory;
        Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path);
        const auto before = owner.canonical_state();
        const auto path = std::filesystem::path(directory.path) / name;
        std::filesystem::rename(path, std::filesystem::path(directory.path) / "old-file");
        {
            std::ofstream replacement(path, std::ios::binary);
            replacement << "replacement";
        }
        EXPECT_FALSE(owner.apply(golden_operations::make(Replay::Kind::Open, {1})).committed);
        EXPECT_EQ(owner.state(), Replay::AuthorizationState::FailedStop);
        EXPECT_EQ(owner.posix_decision_status(), Handoff::PosixDecisionStatus::Ambiguous);
        EXPECT_EQ(owner.canonical_state(), before);
        EXPECT_EQ(owner.size(), 0U);
    }
}

TEST(PosixAuthority, PrewriteWriterPreparationFailureAllowsRetry) {
    Directory directory;
    Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path);
    const auto before = owner.canonical_state();
    const auto terminal = owner.terminal_boundary();
    const auto op = golden_operations::make(Replay::Kind::Open, {1});
    owner.fault_for_test(Handoff::Fault::Refuse);
    EXPECT_FALSE(owner.apply(op).committed);
    EXPECT_EQ(owner.state(), Replay::AuthorizationState::Refused);
    EXPECT_EQ(owner.posix_decision_status(), Handoff::PosixDecisionStatus::ProvenPrecommitRefusal);
    EXPECT_EQ(owner.terminal_boundary().prefix, terminal.prefix);
    owner.fault_for_test(Handoff::Fault::None);
    ps::set_preparation_hook_for_test([](void *) { throw std::bad_alloc{}; }, nullptr);
    EXPECT_FALSE(owner.apply(op).committed);
    ps::set_preparation_hook_for_test(nullptr, nullptr);
    EXPECT_EQ(owner.state(), Replay::AuthorizationState::Refused);
    EXPECT_EQ(owner.posix_decision_status(), Handoff::PosixDecisionStatus::ProvenPrecommitRefusal);
    EXPECT_EQ(owner.canonical_state(), before);
    EXPECT_EQ(owner.terminal_boundary().prefix, terminal.prefix);
    EXPECT_TRUE(owner.apply(op).committed);
}

TEST(PosixAuthority, InterruptedSyncIsRetriedBeforeInstallation) {
    const auto op = golden_operations::make(Replay::Kind::Open, {1});
    for (const auto point : {ps::FaultPoint::JournalSync, ps::FaultPoint::TemporarySync,
                             ps::FaultPoint::DirectorySync}) {
        SCOPED_TRACE(static_cast<int>(point));
        Directory directory;
        Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path);
        ps::set_fault_for_test(point, ps::FaultAction::InterruptOnce);
        EXPECT_TRUE(owner.apply(op).committed);
        ps::clear_fault_for_test();
        EXPECT_EQ(owner.terminal_boundary().lsn, 1U);
        EXPECT_EQ(owner.size(), 1U);
    }
}

TEST(PosixAuthority, WriterPreparationRejectsReentrantMutation) {
    struct Hook {
        Handoff *owner;
        Replay::Operation operation;
        bool rejected = false;
        static void run(void *context) {
            auto &self = *static_cast<Hook *>(context);
            try {
                (void)self.owner->apply(self.operation);
            } catch (const std::logic_error &) {
                self.rejected = true;
            }
        }
    };
    Directory directory;
    Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path);
    const auto op = golden_operations::make(Replay::Kind::Open, {1});
    Hook hook{&owner, op};
    ps::set_preparation_hook_for_test(&Hook::run, &hook);
    EXPECT_TRUE(owner.apply(op).committed);
    ps::set_preparation_hook_for_test(nullptr, nullptr);
    EXPECT_TRUE(hook.rejected);
    EXPECT_EQ(owner.size(), 1U);
}

TEST(PosixAuthority, ProcessExitBoundariesLeaveOnlyInspectableManifestPrefix) {
    const std::array points{ps::CrashPoint::BeforeAppend,       ps::CrashPoint::AfterPrepare,
                            ps::CrashPoint::AfterTerminal,      ps::CrashPoint::AfterJournalSync,
                            ps::CrashPoint::BeforeRename,       ps::CrashPoint::AfterRename,
                            ps::CrashPoint::AfterDirectorySync, ps::CrashPoint::AfterPublication};
    for (std::size_t i = 0; i < points.size() + 3; ++i) {
        SCOPED_TRACE(i);
        Directory directory;
        const pid_t child = ::fork();
        ASSERT_GE(child, 0);
        if (child == 0) {
            try {
                Handoff owner(Handoff::FreshPosix{}, id(1), id(2), directory.path);
                if (i < points.size())
                    ps::set_crash_point_for_test(points[i]);
                else if (i == points.size())
                    owner.crash_for_test(Handoff::CrashForTest::AfterConfirmed);
                else if (i == points.size() + 1)
                    owner.crash_for_test(Handoff::CrashForTest::AfterInstall);
                else
                    owner.crash_for_test(Handoff::CrashForTest::BeforeReturn);
                (void)owner.apply(golden_operations::make(Replay::Kind::Open, {1}));
            } catch (...) {
                ::_exit(98);
            }
            ::_exit(99);
        }
        int status = 0;
        ASSERT_EQ(::waitpid(child, &status, 0), child);
        ASSERT_TRUE(WIFEXITED(status));
        const int expected_exit = i < points.size() ? 86 : 87 + static_cast<int>(i - points.size());
        ASSERT_EQ(WEXITSTATUS(status), expected_exit);
        const bool published = i >= 5;
        const pid_t inspector = ::fork();
        ASSERT_GE(inspector, 0);
        if (inspector == 0) {
            const auto result = ps::reopen_read_only(directory.path);
            ::_exit(result.status == ps::ReopenStatus::Verified &&
                            result.boundary.lsn == (published ? 1U : 0U)
                        ? 0
                        : 1);
        }
        int inspection = 0;
        ASSERT_EQ(::waitpid(inspector, &inspection, 0), inspector);
        ASSERT_TRUE(WIFEXITED(inspection));
        EXPECT_EQ(WEXITSTATUS(inspection), 0);
    }
}
