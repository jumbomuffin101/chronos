#pragma once

#include "chronos/journal/prepared_storage_binding.hpp"

namespace chronos::exchange {

// Isolated experimental owner. The two-identity constructor simulates storage.
class PreparedHandoff final {
  public:
    using Replay = RestrictedReplay;
    using Identity = journal::posix_storage::Identifier;
    struct FreshPosix final {};
    // The operator has independently resolved unknown outcomes and retained
    // the latest trusted checkpoint. Preflight alone cannot supply approval.
    struct ResumePosix {
        journal::canonical_transaction::Expected checkpoint;
        std::uint64_t allocator_scope;
#ifdef CHRONOS_STORAGE_TEST_SEAM
        void (*before_lock)(const std::filesystem::path &) = nullptr;
#endif
    };
    [[nodiscard]] static std::unique_ptr<PreparedHandoff>
    resume(ResumePosix approval, const std::filesystem::path &directory,
           std::uint64_t size_limit = journal::posix_storage::max_storage_size);
    enum class PosixDecisionStatus {
        None,
        ConfirmedCommit,
        ProvenPrecommitRefusal,
        Ambiguous,
        InvalidBinding
    };
    PreparedHandoff(Identity recorder, Identity epoch);
    PreparedHandoff(FreshPosix, Identity recorder, Identity epoch,
                    const std::filesystem::path &directory,
                    std::uint64_t size_limit = journal::posix_storage::max_storage_size);
    PreparedHandoff(const PreparedHandoff &) = delete;
    PreparedHandoff &operator=(const PreparedHandoff &) = delete;
    PreparedHandoff(PreparedHandoff &&) = delete;
    PreparedHandoff &operator=(PreparedHandoff &&) = delete;

    [[nodiscard]] Replay::Applied apply(const Replay::Operation &operation);
    [[nodiscard]] std::size_t size() const { return replay_.size(); }
    [[nodiscard]] Replay::Bytes canonical_state() const { return replay_.canonical_state(); }
    [[nodiscard]] Replay::RecordedEvidence recorded_evidence(std::size_t index) const {
        return replay_.recorded_evidence(index);
    }
    [[nodiscard]] Replay::AuthorizationState state() const { return replay_.authorization_state(); }
    [[nodiscard]] std::span<const std::uint8_t> payload(std::size_t index) const;
    [[nodiscard]] journal::posix_storage::Identity identity() const {
        replay_.require_owner();
        return identity_;
    }
    // This is a simulated in-memory boundary, not a manifest or trust anchor.
    [[nodiscard]] journal::posix_storage::Boundary simulated_boundary() const {
        replay_.require_owner();
        if (writer_)
            throw std::logic_error("POSIX authority has a real terminal");
        return terminal_;
    }
    [[nodiscard]] journal::posix_storage::Boundary terminal_boundary() const {
        replay_.require_owner();
        return terminal_;
    }
    [[nodiscard]] bool uses_posix_authority() const {
        replay_.require_owner();
        return static_cast<bool>(writer_);
    }
    [[nodiscard]] PosixDecisionStatus posix_decision_status() const {
        replay_.require_owner();
        return posix_status_;
    }

#ifdef CHRONOS_STORAGE_TEST_SEAM
    struct TimingForTest {
        std::uint64_t clone = 0, execution = 0, continuation = 0, legacy = 0, canonical = 0;
        std::uint64_t record_holder = 0, request = 0, binding = 0, envelope_nested = 0;
        std::uint64_t decision = 0, installation = 0;
    };
    void enable_timing_for_test(bool enabled) noexcept { timing_enabled_ = enabled; }
    [[nodiscard]] TimingForTest timing_for_test() const {
        replay_.require_owner();
        return timing_;
    }
    enum class Fault {
        None,
        Refuse,
        Ambiguous,
        Invalid,
        Unavailable,
        WrongOwner,
        Replayed,
        WrongContext,
        WrongConfiguration,
        WrongInitialState,
        WrongAllocatorScope,
        WrongSequence,
        WrongPreviousRecorder,
        WrongResultingRecorder,
        WrongRequestDigest,
        WrongLegacyDigest,
        WrongCandidateDigest,
        WrongPayloadDigest,
        WrongPayloadLength,
        WrongJournalIdentity,
        WrongEpoch,
        WrongPreviousLsn,
        WrongPreviousOffset,
        WrongPreviousGeneration,
        WrongPreviousJournalPrefix,
        WrongNextLsn,
        WrongNextOffset,
        WrongNextGeneration,
        WrongNextPrefix,
        WrongWriterIdentity,
        WrongWriterPrior,
        WrongConfirmation,
        DuplicateInstallation
    };
    enum class PreparationStage {
        None,
        Clone,
        Execute,
        Legacy,
        Canonical,
        RecordHolder,
        Request,
        Binding,
        DecisionSession
    };
    enum class CrashForTest { None, AfterConfirmed, AfterInstall, BeforeReturn };
    void fault_for_test(Fault value) noexcept { fault_ = value; }
    void confirmed_hook_for_test(void (*hook)() noexcept) noexcept { confirmed_hook_ = hook; }
    void crash_for_test(CrashForTest value) noexcept { crash_ = value; }
    void fail_stage_for_test(PreparationStage value) noexcept { failed_stage_ = value; }
    void stage_failure_hook_for_test(void (*hook)(void *), void *context) noexcept {
        stage_failure_hook_ = hook;
        stage_failure_context_ = context;
    }
    void hook_for_test(void (*hook)(void *, std::span<const std::uint8_t>),
                       void *context) noexcept {
        hook_ = hook;
        hook_context_ = context;
    }
#endif

  private:
    // Remains set until all transaction temporaries have been destroyed.
    bool transaction_active_ = false;
    // Release the directory lock only after recorder and binding cleanup.
    std::unique_ptr<journal::posix_storage::Writer> writer_;
    Replay replay_;
    journal::posix_storage::Identity identity_{};
    journal::posix_storage::Boundary terminal_{};
    PosixDecisionStatus posix_status_ = PosixDecisionStatus::None;
    std::array<std::unique_ptr<journal::prepared_storage_binding::Binding>, Replay::max_operations>
        bindings_{};
#ifdef CHRONOS_STORAGE_TEST_SEAM
    Fault fault_ = Fault::None;
    void (*confirmed_hook_)() noexcept = nullptr;
    CrashForTest crash_ = CrashForTest::None;
    bool timing_enabled_ = false;
    TimingForTest timing_{};
    PreparationStage failed_stage_ = PreparationStage::None;
    void (*stage_failure_hook_)(void *) = nullptr;
    void *stage_failure_context_ = nullptr;
    void (*hook_)(void *, std::span<const std::uint8_t>) = nullptr;
    void *hook_context_ = nullptr;
    journal::posix_storage::Digest previous_decision_{};
#endif
};
} // namespace chronos::exchange
