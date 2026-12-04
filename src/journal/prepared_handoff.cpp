#include "chronos/exchange/prepared_handoff.hpp"

#include <limits>
#include <new>

#ifdef CHRONOS_STORAGE_TEST_SEAM
#include <chrono>
#define TIME_START(name) const auto name = std::chrono::steady_clock::now()
#define TIME_END(name, field)                                                                      \
    if (timing_enabled_)                                                                           \
    timing_.field +=                                                                               \
        static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(           \
                                       std::chrono::steady_clock::now() - name)                    \
                                       .count())
#define PREPARATION_FAULT(stage)                                                                   \
    if (failed_stage_ == PreparationStage::stage) {                                                \
        if (stage_failure_hook_)                                                                   \
            stage_failure_hook_(stage_failure_context_);                                           \
        throw std::bad_alloc{};                                                                    \
    }
#else
#define TIME_START(name) ((void)0)
#define TIME_END(name, field) ((void)0)
#define PREPARATION_FAULT(stage) ((void)0)
#endif

namespace chronos::exchange {
namespace ps = journal::posix_storage;
namespace binding = journal::prepared_storage_binding;

PreparedHandoff::PreparedHandoff(Identity recorder, Identity epoch)
    : replay_(Replay::InMemoryAuthorization{}, recorder) {
    if (std::all_of(epoch.begin(), epoch.end(), [](auto b) { return b == 0; }))
        throw std::invalid_argument("zero journal epoch");
    identity_.context = recorder;
    identity_.epoch = epoch;
    std::array<std::uint8_t, 40> config{};
    config[7] = 16;
    config[15] = config[23] = config[31] = config[39] = 128;
    identity_.configuration = journal::sha256(config);
    identity_.initial_state = journal::sha256(replay_.canonical_state());
    terminal_.offset = ps::header_size;
    terminal_.generation = 1;
    terminal_.prefix = journal::sha256(ps::encode_header(identity_));
}

std::span<const std::uint8_t> PreparedHandoff::payload(std::size_t index) const {
    replay_.require_owner();
    if (index >= replay_.count_ || !bindings_[index])
        throw std::out_of_range("prepared handoff payload index");
    return bindings_[index]->payload();
}

RestrictedReplay::Applied PreparedHandoff::apply(const Replay::Operation &operation) {
    replay_.require_owner();
    using State = Replay::AuthorizationState;
    if (transaction_active_)
        throw std::logic_error("handoff call already active");
    if (replay_.authorization_state_ == State::FailedStop)
        throw std::logic_error("handoff failed stopped");
    if (replay_.authorization_state_ == State::Preparing ||
        replay_.authorization_state_ == State::Prepared ||
        replay_.authorization_state_ == State::AwaitingDecision ||
        replay_.authorization_state_ == State::Authorized)
        throw std::logic_error("handoff already pending");
    if (!Replay::valid(operation))
        throw std::invalid_argument("unsupported operation");
    if (replay_.count_ >= Replay::max_operations || replay_.records_[replay_.count_] ||
        bindings_[replay_.count_])
        throw std::length_error("handoff capacity");
    struct Guard {
        State &state;
        bool &active;
        ~Guard() noexcept {
            if (state == State::Preparing || state == State::Prepared)
                state = State::Idle;
            active = false;
        }
    } guard{replay_.authorization_state_, transaction_active_};
    transaction_active_ = true;
#ifdef CHRONOS_STORAGE_TEST_SEAM
    timing_ = {};
    binding::enable_timing_for_test(timing_enabled_);
#endif
    replay_.authorization_state_ = State::Preparing;
    PREPARATION_FAULT(Clone);
    TIME_START(clone_start);
    auto candidate = replay_.clone_candidate();
    TIME_END(clone_start, clone);
    PREPARATION_FAULT(Execute);
    TIME_START(execution_start);
    const auto outcome = Replay::execute(*candidate, operation);
    TIME_END(execution_start, execution);
    TIME_START(continuation_start);
    const auto words = candidate->isolated_continuation_state(Replay::max_state_words);
    TIME_END(continuation_start, continuation);
    PREPARATION_FAULT(Legacy);
    TIME_START(legacy_start);
    auto legacy = Replay::encode(replay_.count_ + 1, operation, outcome, words);
    TIME_END(legacy_start, legacy);
    PREPARATION_FAULT(Canonical);
    TIME_START(canonical_start);
    auto canonical = candidate->canonical_isolated_state(replay_.canonical_limit_);
    TIME_END(canonical_start, canonical);
    PREPARATION_FAULT(RecordHolder);
    TIME_START(holder_start);
    auto record = std::make_unique<Replay::InstalledRecord>(
        Replay::InstalledRecord{std::move(legacy), std::move(canonical), {}});
    TIME_END(holder_start, record_holder);
    Replay::Bytes request;
    PREPARATION_FAULT(Request);
    TIME_START(request_start);
    replay_.make_authorization_request(operation, outcome, *record, request);
    const auto request_digest = journal::sha256(request);
    TIME_END(request_start, request);
    Replay::RecordedEvidence evidence{
        replay_.count_ + 1, operation, outcome, record->legacy,
        record->canonical,  request,   true,    replay_.authorization_prefix_,
        request_digest};
    PREPARATION_FAULT(Binding);
    TIME_START(binding_start);
    auto bound = std::make_unique<binding::Binding>(identity_, terminal_, evidence);
    TIME_END(binding_start, binding);
#ifdef CHRONOS_STORAGE_TEST_SEAM
    timing_.envelope_nested = binding::last_envelope_timing_for_test();
#endif
    if (bound->next_lsn() != terminal_.lsn + 1 ||
        bound->payload().size() > ps::max_storage_size - terminal_.offset ||
        terminal_.generation == std::numeric_limits<std::uint64_t>::max())
        throw std::length_error("simulated boundary exhausted");
    const ps::Boundary next{bound->next_lsn(), terminal_.offset + bound->payload().size(),
                            terminal_.generation + 1, bound->binding_digest()};
    struct DecisionFacts {
        ps::Identifier recorder_context{}, journal_context{}, epoch{};
        ps::Digest configuration{}, initial_state{}, previous_recorder{}, resulting_recorder{};
        ps::Digest request_digest{}, legacy_digest{}, candidate_digest{}, payload_digest{};
        ps::Digest previous_journal_prefix{};
        std::uint64_t allocator_scope = 1, sequence = 0, payload_length = 0;
        std::uint64_t previous_lsn = 0, previous_offset = 0, previous_generation = 0, next_lsn = 0;
        bool operator==(const DecisionFacts &) const = default;
    } facts;
    facts.recorder_context = identity_.context;
    facts.journal_context = identity_.context;
    facts.epoch = identity_.epoch;
    facts.configuration = identity_.configuration;
    facts.initial_state = identity_.initial_state;
    facts.previous_recorder = replay_.authorization_prefix_;
    facts.resulting_recorder = request_digest;
    facts.request_digest = request_digest;
    facts.legacy_digest = journal::sha256(record->legacy);
    facts.candidate_digest = bound->candidate_digest();
    facts.payload_digest = bound->payload_digest();
    facts.previous_journal_prefix = terminal_.prefix;
    facts.sequence = replay_.count_ + 1;
    facts.payload_length = bound->payload().size();
    facts.previous_lsn = terminal_.lsn;
    facts.previous_offset = terminal_.offset;
    facts.previous_generation = terminal_.generation;
    facts.next_lsn = bound->next_lsn();
    record->has_authorization_prefix = true;
    record->previous_authorization_prefix = replay_.authorization_prefix_;
    record->authorization_prefix = request_digest;
    record->authorization_request.swap(request);
    struct Prepared final {
        std::unique_ptr<Exchange> candidate;
        std::unique_ptr<Replay::InstalledRecord> record;
        std::unique_ptr<binding::Binding> binding;
        ps::Boundary next;
        ps::Digest request_digest;
        DecisionFacts facts;
        Prepared(std::unique_ptr<Exchange> c, std::unique_ptr<Replay::InstalledRecord> r,
                 std::unique_ptr<binding::Binding> b, ps::Boundary n, ps::Digest d,
                 DecisionFacts f) noexcept
            : candidate(std::move(c)), record(std::move(r)), binding(std::move(b)), next(n),
              request_digest(d), facts(f) {}
        Prepared(const Prepared &) = delete;
        Prepared &operator=(const Prepared &) = delete;
    } prepared(std::move(candidate), std::move(record), std::move(bound), next, request_digest,
               facts);
    replay_.authorization_state_ = State::Prepared;
    PREPARATION_FAULT(DecisionSession);
#ifdef CHRONOS_STORAGE_TEST_SEAM
    if (fault_ == Fault::Unavailable) {
        replay_.authorization_state_ = State::Unavailable;
        return {false, 0};
    }
    if (hook_)
        hook_(hook_context_, prepared.binding->payload());
#endif
    replay_.authorization_state_ = State::AwaitingDecision;
    TIME_START(decision_start);
    // The closed simulated authority returns a one-use owner and digest-bound
    // decision; all bytes, hashes, allocations and next metadata already exist.
    struct Decision {
        const PreparedHandoff *owner;
        const Prepared *prepared;
        ps::Digest digest;
        DecisionFacts facts;
        bool consumed = false;
        Decision(const PreparedHandoff *o, const Prepared *p, ps::Digest d,
                 DecisionFacts f) noexcept
            : owner(o), prepared(p), digest(d), facts(f) {}
        Decision(const Decision &) = delete;
        Decision &operator=(const Decision &) = delete;
        Decision(Decision &&) = delete;
        Decision &operator=(Decision &&) = delete;
    } decision{this, &prepared, prepared.binding->binding_digest(), prepared.facts};
#ifdef CHRONOS_STORAGE_TEST_SEAM
    if (fault_ == Fault::Refuse) {
        replay_.authorization_state_ = State::Refused;
        return {false, 0};
    }
    if (fault_ == Fault::Ambiguous || fault_ == Fault::Invalid) {
        replay_.authorization_state_ = State::FailedStop;
        return {false, 0};
    }
    if (fault_ == Fault::WrongOwner)
        decision.owner = nullptr;
    if (fault_ == Fault::Replayed)
        decision.digest = previous_decision_;
    switch (fault_) {
    case Fault::WrongContext:
        decision.facts.recorder_context[0] ^= 1;
        break;
    case Fault::WrongConfiguration:
        decision.facts.configuration[0] ^= 1;
        break;
    case Fault::WrongInitialState:
        decision.facts.initial_state[0] ^= 1;
        break;
    case Fault::WrongAllocatorScope:
        ++decision.facts.allocator_scope;
        break;
    case Fault::WrongSequence:
        ++decision.facts.sequence;
        break;
    case Fault::WrongPreviousRecorder:
        decision.facts.previous_recorder[0] ^= 1;
        break;
    case Fault::WrongResultingRecorder:
        decision.facts.resulting_recorder[0] ^= 1;
        break;
    case Fault::WrongRequestDigest:
        decision.facts.request_digest[0] ^= 1;
        break;
    case Fault::WrongLegacyDigest:
        decision.facts.legacy_digest[0] ^= 1;
        break;
    case Fault::WrongCandidateDigest:
        decision.facts.candidate_digest[0] ^= 1;
        break;
    case Fault::WrongPayloadDigest:
        decision.facts.payload_digest[0] ^= 1;
        break;
    case Fault::WrongPayloadLength:
        ++decision.facts.payload_length;
        break;
    case Fault::WrongJournalIdentity:
        decision.facts.journal_context[0] ^= 1;
        break;
    case Fault::WrongEpoch:
        decision.facts.epoch[0] ^= 1;
        break;
    case Fault::WrongPreviousLsn:
        ++decision.facts.previous_lsn;
        break;
    case Fault::WrongPreviousOffset:
        ++decision.facts.previous_offset;
        break;
    case Fault::WrongPreviousJournalPrefix:
        decision.facts.previous_journal_prefix[0] ^= 1;
        break;
    case Fault::WrongNextLsn:
        ++decision.facts.next_lsn;
        break;
    case Fault::DuplicateInstallation:
        decision.consumed = true;
        break;
    default:
        break;
    }
#endif
    if (decision.consumed || decision.owner != this || decision.prepared != &prepared ||
        decision.digest != prepared.binding->binding_digest() || decision.facts != prepared.facts) {
        replay_.authorization_state_ = State::FailedStop;
        return {false, 0};
    }
    decision.consumed = true;
    TIME_END(decision_start, decision);
    TIME_START(installation_start);
    replay_.authorization_state_ = State::Authorized;
    static_assert(std::is_nothrow_swappable_v<std::unique_ptr<Exchange>>);
    static_assert(std::is_nothrow_swappable_v<std::unique_ptr<Replay::InstalledRecord>>);
    static_assert(std::is_nothrow_swappable_v<std::unique_ptr<binding::Binding>>);
    static_assert(std::is_nothrow_destructible_v<Exchange>);
    static_assert(std::is_nothrow_destructible_v<Replay::InstalledRecord>);
    static_assert(std::is_nothrow_destructible_v<binding::Binding>);
    static_assert(std::is_nothrow_copy_assignable_v<ps::Boundary>);
    static_assert(std::is_nothrow_copy_assignable_v<ps::Digest>);
    replay_.state_.swap(prepared.candidate);
    replay_.records_[replay_.count_].swap(prepared.record);
    bindings_[replay_.count_].swap(prepared.binding);
    ++replay_.count_;
    replay_.authorization_prefix_ = prepared.request_digest;
    terminal_ = prepared.next;
    replay_.authorization_state_ = State::Installed;
    TIME_END(installation_start, installation);
#ifdef CHRONOS_STORAGE_TEST_SEAM
    previous_decision_ = decision.digest;
#endif
    return {true, outcome};
}
} // namespace chronos::exchange
