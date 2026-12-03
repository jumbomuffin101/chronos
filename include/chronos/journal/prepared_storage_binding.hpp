#pragma once

#include "chronos/journal/canonical_transaction.hpp"

namespace chronos::journal::prepared_storage_binding {

#ifdef CHRONOS_STORAGE_TEST_SEAM
void enable_timing_for_test(bool enabled) noexcept;
[[nodiscard]] std::uint64_t last_envelope_timing_for_test() noexcept;
#endif

// Experimental, in-memory staging only. This is neither an authorization
// capability nor proof that an owner prepared these bytes before installation.
class Binding final {
  public:
    Binding(const posix_storage::Identity &identity, const posix_storage::Boundary &previous,
            const exchange::RestrictedReplay::RecordedEvidence &evidence);
    Binding(const Binding &) = delete;
    Binding &operator=(const Binding &) = delete;
    Binding(Binding &&) = delete;
    Binding &operator=(Binding &&) = delete;
    [[nodiscard]] std::span<const std::uint8_t> payload() const noexcept { return payload_; }
    [[nodiscard]] const posix_storage::Digest &payload_digest() const noexcept {
        return payload_digest_;
    }
    [[nodiscard]] const posix_storage::Digest &candidate_digest() const noexcept {
        return candidate_digest_;
    }
    [[nodiscard]] const posix_storage::Digest &binding_digest() const noexcept {
        return binding_digest_;
    }
    [[nodiscard]] std::uint64_t next_lsn() const noexcept { return next_lsn_; }

  private:
    canonical_transaction::Bytes payload_;
    posix_storage::Digest payload_digest_{};
    posix_storage::Digest candidate_digest_{};
    posix_storage::Digest binding_digest_{};
    std::uint64_t next_lsn_ = 0;
};
} // namespace chronos::journal::prepared_storage_binding
