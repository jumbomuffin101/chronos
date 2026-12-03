#include "chronos/exchange/prepared_handoff.hpp"
#include "chronos/journal/semantic_replay.hpp"
#include "golden_operations.hpp"

#include <gtest/gtest.h>
#include <thread>
#include <unistd.h>

using Handoff = chronos::exchange::PreparedHandoff;
using Replay = chronos::exchange::RestrictedReplay;
namespace ct = chronos::journal::canonical_transaction;
namespace ps = chronos::journal::posix_storage;
namespace sr = chronos::journal::semantic_replay;

namespace {
struct Hook {
    Handoff *owner;
    Replay::Operation operation;
    std::size_t before;
    ct::Bytes bytes;
    bool rejected = false;
    static void run(void *context, std::span<const std::uint8_t> payload) {
        auto &self = *static_cast<Hook *>(context);
        EXPECT_EQ(self.owner->size(), self.before);
        EXPECT_EQ(self.owner->state(), Replay::AuthorizationState::Prepared);
        EXPECT_THROW((void)self.owner->payload(self.before), std::out_of_range);
        self.bytes.assign(payload.begin(), payload.end());
        try {
            (void)self.owner->apply(self.operation);
        } catch (const std::logic_error &) {
            self.rejected = true;
        }
    }
};
Handoff::Identity identity(std::uint8_t first) {
    Handoff::Identity value{};
    value[0] = first;
    return value;
}
} // namespace

TEST(PreparedHandoff, ExactPreinstallEvidenceMatchesExistingRecorderAndOfflineReplay) {
    Handoff handoff(identity(1), identity(2));
    Replay reference(Replay::InMemoryAuthorization{}, identity(1));
    const auto operations = golden_operations::sequence();
    for (std::size_t i = 0; i < operations.size(); ++i) {
        Hook hook{&handoff, operations[i], i, {}, false};
        handoff.hook_for_test(&Hook::run, &hook);
        const auto actual = handoff.apply(operations[i]);
        const auto expected = reference.apply(operations[i]);
        ASSERT_TRUE(actual.committed);
        ASSERT_TRUE(expected.committed);
        EXPECT_EQ(actual.outcome, expected.outcome);
        EXPECT_TRUE(hook.rejected);
        const auto original = reference.recorded_evidence(i);
        const auto installed = handoff.recorded_evidence(i);
        EXPECT_EQ(installed.legacy_record, original.legacy_record);
        EXPECT_EQ(installed.canonical_state, original.canonical_state);
        EXPECT_EQ(installed.authorization_request, original.authorization_request);
        EXPECT_EQ(installed.authorization_prefix, original.authorization_prefix);
        EXPECT_EQ(handoff.canonical_state(), reference.canonical_state());
        EXPECT_EQ(hook.bytes, ct::encode(handoff.identity(), original));
        EXPECT_TRUE(std::ranges::equal(hook.bytes, handoff.payload(i)));
    }
    handoff.hook_for_test(nullptr, nullptr);
    char path[] = "/tmp/chronos-handoff-XXXXXX";
    ASSERT_NE(::mkdtemp(path), nullptr);
    struct Cleanup {
        const char *path;
        ~Cleanup() {
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }
    } cleanup{path};
    ps::Boundary terminal{};
    {
        ps::Writer writer(path, handoff.identity());
        for (std::size_t i = 0; i < operations.size(); ++i) {
            const auto bytes = handoff.payload(i);
            const auto evidence = handoff.recorded_evidence(i);
            terminal = writer.append(bytes, chronos::journal::sha256(bytes),
                                     chronos::journal::sha256(evidence.canonical_state), false);
        }
    }
    const auto last = handoff.recorded_evidence(operations.size() - 1);
    const ct::Expected expected{handoff.identity(),       terminal, 1, operations.size(), true, {},
                                last.authorization_prefix};
    EXPECT_EQ(sr::verify(path, expected).status, sr::Status::Verified);
}

TEST(PreparedHandoff, PriorDecisionCannotAuthorizeNextOperation) {
    Handoff owner(identity(1), identity(2));
    const auto first = golden_operations::make(Replay::Kind::Open, {1});
    const auto second = golden_operations::make(Replay::Kind::Open, {2});
    ASSERT_TRUE(owner.apply(first).committed);
    const auto before = owner.canonical_state();
    const auto boundary = owner.simulated_boundary();
    owner.fault_for_test(Handoff::Fault::Replayed);
    EXPECT_FALSE(owner.apply(second).committed);
    EXPECT_EQ(owner.size(), 1U);
    EXPECT_EQ(owner.canonical_state(), before);
    EXPECT_EQ(owner.simulated_boundary().prefix, boundary.prefix);
    EXPECT_EQ(owner.state(), Replay::AuthorizationState::FailedStop);
    EXPECT_THROW((void)owner.apply(second), std::logic_error);
}

TEST(PreparedHandoff, IndividualDecisionFactMismatchesFailStopWithoutPublication) {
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
                            Fault::WrongPreviousJournalPrefix,
                            Fault::WrongNextLsn,
                            Fault::Replayed,
                            Fault::DuplicateInstallation};
    const auto first = golden_operations::make(Replay::Kind::Open, {1});
    const auto second = golden_operations::make(Replay::Kind::Open, {2});
    for (const auto fault : faults) {
        SCOPED_TRACE(static_cast<int>(fault));
        Handoff owner(identity(1), identity(2));
        ASSERT_TRUE(owner.apply(first).committed);
        const auto before = owner.canonical_state();
        const auto original = owner.recorded_evidence(0);
        const auto boundary = owner.simulated_boundary();
        owner.fault_for_test(fault);
        EXPECT_FALSE(owner.apply(second).committed);
        EXPECT_EQ(owner.size(), 1U);
        EXPECT_EQ(owner.canonical_state(), before);
        EXPECT_EQ(owner.recorded_evidence(0).authorization_prefix, original.authorization_prefix);
        const auto after = owner.simulated_boundary();
        EXPECT_EQ(after.lsn, boundary.lsn);
        EXPECT_EQ(after.offset, boundary.offset);
        EXPECT_EQ(after.generation, boundary.generation);
        EXPECT_EQ(after.prefix, boundary.prefix);
        EXPECT_EQ(owner.state(), Replay::AuthorizationState::FailedStop);
        EXPECT_THROW((void)owner.payload(1), std::out_of_range);
        owner.fault_for_test(Fault::None);
        EXPECT_THROW((void)owner.apply(second), std::logic_error);
    }
}

TEST(PreparedHandoff, StagedPreparationFailuresPreserveStateAndPermitRetry) {
    using Stage = Handoff::PreparationStage;
    const std::array stages{Stage::Clone,     Stage::Execute,        Stage::Legacy,
                            Stage::Canonical, Stage::RecordHolder,   Stage::Request,
                            Stage::Binding,   Stage::DecisionSession};
    const auto open = golden_operations::make(Replay::Kind::Open, {1});
    const auto order = golden_operations::make(Replay::Kind::Submit, {1, 1, 1, 1, 0, 0, 100, 3});
    const auto next = golden_operations::make(Replay::Kind::Open, {2});
    for (const auto stage : stages) {
        SCOPED_TRACE(static_cast<int>(stage));
        Handoff owner(identity(1), identity(2));
        ASSERT_TRUE(owner.apply(open).committed);
        ASSERT_TRUE(owner.apply(order).committed);
        const auto before = owner.canonical_state();
        const auto original = owner.recorded_evidence(1);
        const auto terminal = owner.simulated_boundary();
        owner.fail_stage_for_test(stage);
        EXPECT_THROW((void)owner.apply(next), std::bad_alloc);
        EXPECT_EQ(owner.size(), 2U);
        EXPECT_EQ(owner.canonical_state(), before);
        EXPECT_EQ(owner.recorded_evidence(1).authorization_prefix, original.authorization_prefix);
        EXPECT_EQ(owner.simulated_boundary().prefix, terminal.prefix);
        EXPECT_EQ(owner.state(), Replay::AuthorizationState::Idle);
        EXPECT_THROW((void)owner.payload(2), std::out_of_range);
        owner.fail_stage_for_test(Stage::None);
        EXPECT_TRUE(owner.apply(next).committed);
    }
}

TEST(PreparedHandoff, ThrowingPreparationHookDoesNotInstall) {
    Handoff owner(identity(1), identity(2));
    const auto before = owner.canonical_state();
    const auto op = golden_operations::make(Replay::Kind::Open, {1});
    owner.hook_for_test([](void *, std::span<const std::uint8_t>) { throw std::bad_alloc{}; },
                        nullptr);
    EXPECT_THROW((void)owner.apply(op), std::bad_alloc);
    EXPECT_EQ(owner.size(), 0U);
    EXPECT_EQ(owner.canonical_state(), before);
    EXPECT_EQ(owner.state(), Replay::AuthorizationState::Idle);
    owner.hook_for_test(nullptr, nullptr);
    EXPECT_TRUE(owner.apply(op).committed);
}

TEST(PreparedHandoff, ForeignThreadCannotInspectOwnerBoundState) {
    Handoff owner(identity(1), identity(2));
    bool rejected = false;
    std::thread thread([&] {
        try {
            (void)owner.simulated_boundary();
        } catch (const std::logic_error &) {
            rejected = true;
        }
    });
    thread.join();
    EXPECT_TRUE(rejected);
}

TEST(PreparedHandoff, RefusalUnavailableAndFailStopPreserveState) {
    using Fault = Handoff::Fault;
    const auto op = golden_operations::make(Replay::Kind::Open, {1});
    for (const auto fault : {Fault::Refuse, Fault::Unavailable, Fault::Ambiguous, Fault::Invalid,
                             Fault::WrongOwner, Fault::Replayed}) {
        SCOPED_TRACE(static_cast<int>(fault));
        Handoff owner(identity(1), identity(2));
        const auto initial = owner.canonical_state();
        const auto boundary = owner.simulated_boundary();
        owner.fault_for_test(fault);
        EXPECT_FALSE(owner.apply(op).committed);
        EXPECT_EQ(owner.canonical_state(), initial);
        EXPECT_EQ(owner.size(), 0U);
        EXPECT_EQ(owner.simulated_boundary().prefix, boundary.prefix);
        EXPECT_THROW((void)owner.payload(0), std::out_of_range);
        owner.fault_for_test(Fault::None);
        if (fault == Fault::Refuse || fault == Fault::Unavailable) {
            EXPECT_TRUE(owner.apply(op).committed);
        } else {
            EXPECT_EQ(owner.state(), Replay::AuthorizationState::FailedStop);
            EXPECT_THROW((void)owner.apply(op), std::logic_error);
        }
    }
}

TEST(PreparedHandoff, CapacityBoundaryPreservesInstalledHistory) {
    Handoff owner(identity(1), identity(2));
    Replay reference(Replay::InMemoryAuthorization{}, identity(1));
    const auto op = golden_operations::make(Replay::Kind::Open, {1});
    for (std::size_t i = 0; i < Replay::max_operations; ++i) {
        const auto actual = owner.apply(op);
        const auto expected = reference.apply(op);
        ASSERT_TRUE(actual.committed);
        ASSERT_TRUE(expected.committed);
        EXPECT_EQ(actual.outcome, expected.outcome);
        EXPECT_EQ(owner.canonical_state(), reference.canonical_state());
        EXPECT_TRUE(std::ranges::equal(
            owner.payload(i), ct::encode(owner.identity(), reference.recorded_evidence(i))));
    }
    const auto before = owner.canonical_state();
    const auto terminal = owner.simulated_boundary();
    EXPECT_THROW((void)owner.apply(op), std::length_error);
    EXPECT_EQ(owner.size(), Replay::max_operations);
    EXPECT_EQ(owner.canonical_state(), before);
    EXPECT_EQ(owner.simulated_boundary().prefix, terminal.prefix);
}
