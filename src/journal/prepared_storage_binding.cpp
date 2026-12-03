#include "chronos/journal/prepared_storage_binding.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#ifdef CHRONOS_STORAGE_TEST_SEAM
#include <chrono>
#endif

namespace chronos::journal::prepared_storage_binding {
#ifdef CHRONOS_STORAGE_TEST_SEAM
namespace {
thread_local bool timing_enabled = false;
thread_local std::uint64_t envelope_ns = 0;
} // namespace
void enable_timing_for_test(bool enabled) noexcept { timing_enabled = enabled; }
std::uint64_t last_envelope_timing_for_test() noexcept { return envelope_ns; }
#endif
Binding::Binding(const posix_storage::Identity &identity, const posix_storage::Boundary &previous,
                 const exchange::RestrictedReplay::RecordedEvidence &evidence) {
    using namespace posix_storage;
    const auto nonzero = [](const auto &value) {
        return std::any_of(value.begin(), value.end(), [](auto byte) { return byte != 0; });
    };
    if (!evidence.has_authorization_prefix || evidence.authorization_request.empty() ||
        previous.lsn >= exchange::RestrictedReplay::max_operations || previous.generation == 0 ||
        previous.generation == std::numeric_limits<std::uint64_t>::max() ||
        previous.offset < header_size || previous.offset > max_storage_size ||
        !nonzero(previous.prefix) || evidence.sequence != previous.lsn + 1 ||
        sha256(evidence.authorization_request) != evidence.authorization_prefix)
        throw std::invalid_argument("invalid fresh-profile transaction binding");
    if (previous.lsn == 0 && nonzero(evidence.previous_authorization_prefix))
        throw std::invalid_argument("fresh recorder prefix must be zero");
#ifdef CHRONOS_STORAGE_TEST_SEAM
    const auto envelope_start = std::chrono::steady_clock::now();
#endif
    payload_ = canonical_transaction::encode(identity, evidence);
#ifdef CHRONOS_STORAGE_TEST_SEAM
    envelope_ns =
        timing_enabled
            ? static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                             std::chrono::steady_clock::now() - envelope_start)
                                             .count())
            : 0;
#endif
    const auto decoded = canonical_transaction::decode(payload_);
    if (decoded.status != canonical_transaction::DecodeStatus::Valid || !decoded.value.gated ||
        decoded.value.sequence != evidence.sequence ||
        decoded.value.previous_recorder_prefix != evidence.previous_authorization_prefix ||
        decoded.value.recorder_prefix != evidence.authorization_prefix)
        throw std::invalid_argument("inconsistent prepared transaction");
    payload_digest_ = sha256(payload_);
    candidate_digest_ = sha256(evidence.canonical_state);
    next_lsn_ = previous.lsn + 1;

    // Private in-memory binding transcript; it is not currently a journal format.
    canonical_transaction::Bytes transcript;
    transcript.reserve(272);
    const auto append = [&](const auto &bytes) {
        transcript.insert(transcript.end(), bytes.begin(), bytes.end());
    };
    const auto word = [&](std::uint64_t value) {
        for (int i = 7; i >= 0; --i)
            transcript.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    };
    word(0x434852424e443031ULL); // CHRBND01, in-memory domain separation
    append(identity.context);
    append(identity.epoch);
    append(identity.configuration);
    append(identity.initial_state);
    word(evidence.sequence);
    append(evidence.previous_authorization_prefix);
    append(evidence.authorization_prefix); // also the exact request digest
    append(payload_digest_);
    word(next_lsn_);
    word(previous.lsn);
    word(previous.offset);
    word(previous.generation);
    append(previous.prefix);
    binding_digest_ = sha256(transcript);
}
} // namespace chronos::journal::prepared_storage_binding
