#include "chronos/journal/semantic_replay.hpp"

#include <algorithm>
#include <array>
#include <new>
#include <optional>
#ifdef CHRONOS_STORAGE_TEST_SEAM
#include <chrono>
#endif

namespace chronos::journal::semantic_replay {
namespace {
using Replay = exchange::RestrictedReplay;
using Digest = posix_storage::Digest;
#ifdef CHRONOS_STORAGE_TEST_SEAM
thread_local bool timing_enabled = false;
thread_local TimingForTest timing;
using Clock = std::chrono::steady_clock;
#define PROFILE_START() const auto profile_start = Clock::now()
#define PROFILE_END(field)                                                                         \
    if (timing_enabled)                                                                            \
    timing.field += static_cast<std::uint64_t>(                                                    \
        std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - profile_start)         \
            .count())
#else
#define PROFILE_START() ((void)0)
#define PROFILE_END(field) ((void)0)
#endif

Digest configuration(std::uint64_t capacity) noexcept {
    std::array<std::uint8_t, 40> bytes{};
    const std::array<std::uint64_t, 5> words{16, 128, 128, 128, capacity};
    for (std::size_t i = 0; i < words.size(); ++i)
        for (std::size_t j = 0; j < 8; ++j)
            bytes[i * 8 + j] = static_cast<std::uint8_t>(words[i] >> (56 - 8 * j));
    return sha256(bytes);
}
} // namespace

#ifdef CHRONOS_STORAGE_TEST_SEAM
void enable_timing_for_test(bool enabled) noexcept { timing_enabled = enabled; }
TimingForTest timing_for_test() noexcept { return timing; }
#endif

static Result verify_snapshot(const std::filesystem::path &directory,
                              const canonical_transaction::Expected &expected,
                              canonical_transaction::FilePolicy policy) {
    Result result;
    try {
#ifdef CHRONOS_STORAGE_TEST_SEAM
        timing = {};
#endif
        auto files = [&] {
            PROFILE_START();
            auto value = canonical_transaction::verify_files(directory, expected, policy);
            PROFILE_END(file_ns);
            return value;
        }();
        result.file_status = files.status;
        result.error_number = files.error_number;
        if (files.status != canonical_transaction::FileStatus::Verified) {
            result.status = Status::StorageFailure;
            return result;
        }
        const Digest zero{};
        if (expected.first_sequence != 1 || expected.transaction_count > Replay::max_operations ||
            expected.previous_recorder_prefix != zero ||
            (!expected.gated && expected.final_recorder_prefix != zero)) {
            result.status = Status::UnsupportedProfile;
            return result;
        }
        std::size_t capacity = Replay::max_operations + 1;
        for (std::size_t i = 0; i <= Replay::max_operations; ++i) {
            if (configuration(i) == expected.identity.configuration) {
                capacity = i;
                break;
            }
        }
        if (capacity > Replay::max_operations || capacity < expected.transaction_count) {
            result.status = Status::UnsupportedProfile;
            return result;
        }
        std::optional<Replay> replay;
        {
            PROFILE_START();
            replay.emplace(capacity);
            PROFILE_END(initial_ns);
        }
        if (sha256(replay->canonical_state()) != expected.identity.initial_state) {
            result.status = Status::InitialStateMismatch;
            return result;
        }
        std::uint64_t sequence = 0;
        for (const auto &payload : files.transactions()) {
            const auto decoded = [&] {
                PROFILE_START();
                const auto value = canonical_transaction::decode(payload);
                PROFILE_END(decode_ns);
                return value;
            }();
            if (decoded.status != canonical_transaction::DecodeStatus::Valid ||
                decoded.value.sequence != ++sequence || decoded.value.legacy.size() < 136) {
                result.status = Status::InvalidTransaction;
                return result;
            }
            const auto actual = [&] {
                PROFILE_START();
                const auto value = replay->apply(decoded.value.operation);
                PROFILE_END(execution_ns);
                return value;
            }();
            PROFILE_START();
            if (!actual.committed || actual.outcome != decoded.value.outcome) {
                result.status = Status::OutcomeMismatch;
                return result;
            }
            PROFILE_END(outcome_ns);
            const auto state = [&] {
                PROFILE_START();
                auto value = replay->canonical_state();
                PROFILE_END(canonical_ns);
                return value;
            }();
            const auto evidence = [&] {
                PROFILE_START();
                auto value = replay->recorded_evidence(static_cast<std::size_t>(sequence - 1));
                PROFILE_END(evidence_ns);
                return value;
            }();
            const bool state_equal = [&] {
                PROFILE_START();
                const bool value = std::ranges::equal(state, decoded.value.canonical);
                PROFILE_END(comparison_ns);
                return value;
            }();
            if (!state_equal) {
                result.status = Status::StateMismatch;
                return result;
            }
            const bool legacy_equal = [&] {
                PROFILE_START();
                const bool value = std::ranges::equal(evidence.legacy_record, decoded.value.legacy);
                PROFILE_END(legacy_comparison_ns);
                return value;
            }();
            if (!legacy_equal) {
                result.status = Status::LegacyMismatch;
                return result;
            }
        }
        if (sequence != expected.transaction_count) {
            result.status = Status::InvalidTransaction;
            return result;
        }
        PROFILE_START();
        result.identity = expected.identity;
        result.terminal = expected.terminal;
        result.terminal_sequence = sequence;
        result.operations = sequence;
        result.gated = expected.gated;
        result.recorder_prefix = expected.final_recorder_prefix;
        result.final_state = sha256(replay->canonical_state());
        result.status = Status::Verified;
        PROFILE_END(result_ns);
    } catch (const std::bad_alloc &) {
        result = {};
        result.status = Status::ResourceFailure;
    } catch (const std::exception &) {
        result = {};
        result.status = Status::ReplayFailure;
    }
    return result;
}

Result verify(const std::filesystem::path &directory,
              const canonical_transaction::Expected &expected) {
    return verify_snapshot(directory, expected, canonical_transaction::FilePolicy::ArchivePrefix);
}

Result preflight(const std::filesystem::path &directory,
                 const canonical_transaction::Expected &expected, std::uint64_t allocator_scope) {
    if (allocator_scope != 1 || !expected.gated || expected.first_sequence != 1 ||
        expected.previous_recorder_prefix != Digest{} ||
        expected.identity.configuration != configuration(Replay::max_operations) ||
        expected.transaction_count != expected.terminal.lsn ||
        expected.transaction_count > Replay::max_operations ||
        (expected.transaction_count == 0) != (expected.final_recorder_prefix == Digest{})) {
        Result result;
        result.status = Status::UnsupportedProfile;
        return result;
    }
    return verify_snapshot(directory, expected, canonical_transaction::FilePolicy::CleanSnapshot);
}
} // namespace chronos::journal::semantic_replay
