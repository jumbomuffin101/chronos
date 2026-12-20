#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace chronos::journal::posix_storage {

// Standalone experimental storage only. It cannot authorize a recorder.
using Digest = std::array<std::uint8_t, 32>;
using Identifier = std::array<std::uint8_t, 16>;
struct Identity {
    Identifier context{};
    Identifier epoch{};
    Digest configuration{};
    Digest initial_state{};
    bool operator==(const Identity &) const = default;
};
struct Boundary {
    std::uint64_t lsn = 0;
    std::uint64_t offset = 0;
    std::uint64_t generation = 0;
    Digest prefix{};
};
// Explicit operator assertion: the supplied boundary is independently trusted
// and any prior ambiguous storage failure has been resolved outside this API.
struct ContinueClean {
    Boundary trusted_boundary;
};
enum class State {
    Uninitialized,
    Ready,
    Preparing,
    Appending,
    JournalSynced,
    PublishingManifest,
    TerminalPublished,
    FailedStop
};
struct FailureInfo {
    State stage = State::Uninitialized;
    int error_number = 0;
};

// Unstable experimental header, separate from the existing CHRJRNL1 inspector.
// This codec alone does not create, synchronize or inspect a journal.
inline constexpr std::size_t header_size = 132;
inline constexpr std::size_t manifest_size = 172;
inline constexpr std::size_t record_overhead = 28;
inline constexpr std::size_t max_record_size = 1024 * 1024;
inline constexpr std::uint64_t max_storage_size = 64ULL * 1024 * 1024;
using EncodedHeader = std::array<std::uint8_t, header_size>;
using EncodedManifest = std::array<std::uint8_t, manifest_size>;
enum class RecordKind : std::uint8_t { Prepare = 1, Commit = 2, Reject = 3 };
struct Record {
    RecordKind kind;
    std::uint64_t lsn;
    std::vector<std::uint8_t> payload;
};
struct Manifest {
    Identity identity;
    Boundary boundary;
};
enum class InspectionError { None, Header, Manifest, Identity, Boundary, Prefix, Record, Sequence };
struct Inspection {
    InspectionError error = InspectionError::None;
    Boundary boundary{};
    std::size_t tail_bytes = 0;
    [[nodiscard]] bool ok() const noexcept { return error == InspectionError::None; }
};
[[nodiscard]] EncodedHeader encode_header(const Identity &identity);
[[nodiscard]] std::optional<Identity> decode_header(std::span<const std::uint8_t> bytes) noexcept;
[[nodiscard]] std::vector<std::uint8_t> encode_record(const Record &record);
[[nodiscard]] std::optional<Record> decode_record(std::span<const std::uint8_t> bytes);
[[nodiscard]] EncodedManifest encode_manifest(const Manifest &manifest);
[[nodiscard]] std::optional<Manifest> decode_manifest(std::span<const std::uint8_t> bytes) noexcept;
// Structural check of caller-provided bounded bytes; it neither reads files nor
// authenticates a manifest or proves synchronization.
[[nodiscard]] Inspection inspect_prefix(std::span<const std::uint8_t> journal,
                                        std::span<const std::uint8_t> manifest);

enum class ReopenStatus {
    Verified,
    Unsupported,
    Invalid,
    IdentityMismatch,
    Conflict,
    Ambiguous,
    IoError
};
struct ReopenResult {
    ReopenStatus status = ReopenStatus::IoError;
    Identity identity{};
    Boundary boundary{};
    std::uint64_t journal_bytes = 0;
    std::uint64_t tail_bytes = 0;
    int error_number = 0;
};
// Acquires a shared advisory directory lock and scans the committed prefix
// without modifying storage. A non-empty tail is opaque and never promoted.
[[nodiscard]] ReopenResult reopen_read_only(const std::filesystem::path &directory,
                                            const Identity *expected = nullptr);

// Linux-only experimental writer. Creation is exclusive and never opens an
// existing history. No recovery, recorder authorization or exchange output.
class Writer final {
  public:
    Writer(const std::filesystem::path &directory, const Identity &identity,
           std::uint64_t size_limit = max_storage_size);
    Writer(const std::filesystem::path &directory, const Identity &identity, ContinueClean approval,
           std::uint64_t size_limit = max_storage_size);
    ~Writer() noexcept;
    Writer(const Writer &) = delete;
    Writer &operator=(const Writer &) = delete;
    Writer(Writer &&) = delete;
    Writer &operator=(Writer &&) = delete;
    [[nodiscard]] Boundary append(std::span<const std::uint8_t> command,
                                  std::span<const std::uint8_t> outcome,
                                  const Digest &candidate_state, bool rejected);
    // Computes a proposed next terminal from the owner's in-memory prefix.
    // It performs no filesystem I/O and is not a commit or authority decision.
    [[nodiscard]] Boundary preview_append(std::span<const std::uint8_t> command,
                                          std::span<const std::uint8_t> outcome,
                                          const Digest &candidate_state, bool rejected);
    [[nodiscard]] State state() const noexcept;
    [[nodiscard]] Identity identity() const noexcept;
    [[nodiscard]] std::vector<std::uint8_t> committed_copy() const;
    [[nodiscard]] Boundary boundary() const noexcept;
    [[nodiscard]] std::optional<FailureInfo> failure() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

#ifdef CHRONOS_STORAGE_TEST_SEAM
// Available only in the separate storage-test library.
enum class FaultPoint {
    JournalCreate,
    HeaderWrite,
    HeaderSync,
    PrepareWrite,
    TerminalWrite,
    JournalSync,
    TemporaryCreate,
    TemporaryWrite,
    TemporarySync,
    TemporaryClose,
    Rename,
    DirectorySync
};
enum class FaultAction { Fail, InterruptOnce, ShortOnce, PartialThenFail, RepeatedInterrupts };
enum class CrashPoint {
    BeforeAppend,
    AfterPrepare,
    AfterTerminal,
    AfterJournalSync,
    BeforeRename,
    AfterRename,
    AfterDirectorySync,
    AfterPublication,
    BeforeContinuationLock,
    AfterContinuationVerification
};
struct TimingForTest {
    std::uint64_t encode_ns = 0, append_ns = 0, journal_sync_ns = 0;
    std::uint64_t manifest_encode_ns = 0;
    std::uint64_t manifest_create_ns = 0, manifest_write_ns = 0, manifest_sync_ns = 0;
    std::uint64_t rename_ns = 0, directory_sync_ns = 0;
};
void enable_timing_for_test(bool enabled) noexcept;
void reset_timing_for_test() noexcept;
[[nodiscard]] TimingForTest timing_for_test() noexcept;
void set_fault_for_test(FaultPoint point, FaultAction action) noexcept;
void clear_fault_for_test() noexcept;
void set_crash_point_for_test(CrashPoint point) noexcept;
void set_preparation_hook_for_test(void (*hook)(void *), void *context) noexcept;
enum class ReopenReadFault { None, Error, InterruptOnce, Allocation, ShortOnce };
struct ReopenTimingForTest {
    std::uint64_t open_lock_stat_ns = 0, manifest_ns = 0, header_ns = 0;
    std::uint64_t scan_reads_ns = 0, record_decode_crc_ns = 0, digest_ns = 0;
};
void enable_reopen_timing_for_test(bool enabled) noexcept;
void reset_reopen_timing_for_test() noexcept;
[[nodiscard]] ReopenTimingForTest reopen_timing_for_test() noexcept;
void set_reopen_read_fault_for_test(ReopenReadFault fault) noexcept;
void set_reopen_hook_for_test(void (*hook)(void *), void *context) noexcept;
#endif

} // namespace chronos::journal::posix_storage
