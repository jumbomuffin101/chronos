#pragma once

#include "chronos/journal/canonical_transaction.hpp"

namespace chronos::journal::semantic_replay {

enum class Status {
    Verified,
    StorageFailure,
    UnsupportedProfile,
    InitialStateMismatch,
    InvalidTransaction,
    OutcomeMismatch,
    StateMismatch,
    LegacyMismatch,
    ResourceFailure,
    ReplayFailure
};

// Success fields are populated only after the entire prefix has replayed.
struct Result {
    Status status = Status::ReplayFailure;
    canonical_transaction::FileStatus file_status = canonical_transaction::FileStatus::IoError;
    int error_number = 0;
    posix_storage::Identity identity{};
    posix_storage::Boundary terminal{};
    std::uint64_t terminal_sequence = 0;
    std::uint64_t operations = 0;
    bool gated = false;
    posix_storage::Digest recorder_prefix{};
    posix_storage::Digest final_state{};
};

// Experimental evidence only: expected is an external trust anchor. No live
// exchange or mutable candidate is returned or published.
[[nodiscard]] Result verify(const std::filesystem::path &directory,
                            const canonical_transaction::Expected &expected);

// The caller independently retains the latest checkpoint and allocator scope.
// This read-only result confers no right to attach or resume.
[[nodiscard]] Result preflight(const std::filesystem::path &directory,
                               const canonical_transaction::Expected &expected,
                               std::uint64_t allocator_scope);

#ifdef CHRONOS_STORAGE_TEST_SEAM
struct TimingForTest {
    std::uint64_t file_ns = 0, initial_ns = 0, decode_ns = 0, execution_ns = 0;
    std::uint64_t outcome_ns = 0, canonical_ns = 0, evidence_ns = 0, comparison_ns = 0;
    std::uint64_t legacy_comparison_ns = 0, result_ns = 0;
};
void enable_timing_for_test(bool enabled) noexcept;
[[nodiscard]] TimingForTest timing_for_test() noexcept;
#endif

} // namespace chronos::journal::semantic_replay
