#pragma once

#include "chronos/exchange/restricted_replay.hpp"
#include "chronos/journal/posix_storage.hpp"

namespace chronos::journal::canonical_transaction {

using Identity = posix_storage::Identity;
using Bytes = std::vector<std::uint8_t>;
enum class DecodeStatus { Valid, Invalid, Unsupported };
struct View {
    Identity identity{};
    std::uint64_t sequence = 0;
    std::uint64_t kind = 0;
    std::uint64_t outcome = 0;
    bool gated = false;
    posix_storage::Digest previous_recorder_prefix{};
    posix_storage::Digest recorder_prefix{};
    std::span<const std::uint8_t> legacy;
    std::span<const std::uint8_t> canonical;
    std::span<const std::uint8_t> request;
    exchange::RestrictedReplay::Operation operation{};
};
struct Decoded {
    DecodeStatus status = DecodeStatus::Invalid;
    View value{};
};
inline constexpr std::size_t header_size = 224;
inline constexpr std::size_t max_size = 280000;
// The returned view borrows its input. Structural binding only; no replay or authorization.
[[nodiscard]] Decoded decode(std::span<const std::uint8_t> bytes) noexcept;
[[nodiscard]] Bytes encode(const Identity &identity,
                           const exchange::RestrictedReplay::RecordedEvidence &evidence);
struct Expected {
    Identity identity;
    posix_storage::Boundary terminal;
    std::uint64_t first_sequence;
    std::uint64_t transaction_count;
    bool gated;
    posix_storage::Digest previous_recorder_prefix;
    posix_storage::Digest final_recorder_prefix;
};
struct VerifiedPayloads {
    bool valid = false;
    bool unsupported = false;
    std::vector<Bytes> transactions;
};
// Input bytes are bounded; the trusted expectation must come from outside them.
// Only validated committed payloads are returned; tail bytes are never parsed.
[[nodiscard]] VerifiedPayloads verify_committed(std::span<const std::uint8_t> journal,
                                                std::span<const std::uint8_t> manifest,
                                                const Expected &expected);
enum class FileStatus {
    Verified,
    Invalid,
    Conflict,
    IoError,
    Unsupported,
    IdentityMismatch,
    TerminalMismatch,
    InvalidTransaction,
    Ambiguous
};
enum class FilePolicy { ArchivePrefix, CleanSnapshot, Reconstruct };
class FileResult {
  public:
    FileStatus status = FileStatus::IoError;
    int error_number = 0;
    [[nodiscard]] std::span<const Bytes> transactions() const noexcept { return transactions_; }
    // Reconstruct only. Each entry describes the actual prefix before its PREPARE.
    [[nodiscard]] std::span<const posix_storage::Boundary> prior_boundaries() const noexcept {
        return prior_;
    }

  private:
    friend FileResult verify_files(const std::filesystem::path &, const Expected &, FilePolicy);
    std::vector<Bytes> transactions_;
    std::vector<posix_storage::Boundary> prior_;
};
// Shared advisory lock remains held until verification and copying complete.
[[nodiscard]] FileResult verify_files(const std::filesystem::path &directory,
                                      const Expected &expected,
                                      FilePolicy policy = FilePolicy::ArchivePrefix);
#ifdef CHRONOS_STORAGE_TEST_SEAM
enum class SnapshotReadFault { Error, InterruptOnce, ShortOnce };
void set_snapshot_read_fault_for_test(std::uint64_t offset, SnapshotReadFault fault,
                                      bool manifest = false) noexcept;
void set_snapshot_hook_for_test(void (*hook)(void *), void *context) noexcept;
struct VerificationTiming {
    std::uint64_t open_lock_ns = 0, reopen_scan_ns = 0, snapshot_read_ns = 0;
    std::uint64_t buffer_scan_ns = 0, envelope_verify_ns = 0, metadata_ns = 0, total_ns = 0;
};
void enable_verification_timing_for_test(bool enabled) noexcept;
void reset_verification_timing_for_test() noexcept;
[[nodiscard]] VerificationTiming verification_timing_for_test() noexcept;
#endif

} // namespace chronos::journal::canonical_transaction
