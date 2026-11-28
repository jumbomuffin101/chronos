#include "chronos/journal/inspection.hpp"

#include <array>
#include <cstdint>
#include <gtest/gtest.h>
#include <optional>
#include <span>
#include <stdexcept>
#include <type_traits>

#ifndef CHRONOS_TEST_ID_SEAM
#error This controlled authority model is test-only.
#endif

namespace {
// A lifecycle model only: it cannot authorize RestrictedReplay or access storage.
class ControlledAuthorityModel final {
  public:
    enum class State {
        Ready,
        Preparing,
        AwaitingDecision,
        Authorized,
        Installed,
        FailedStop,
        Stopped
    };
    enum class TerminalDecision {
        None,
        AuthorizedForExactCandidate,
        RefusedBeforeExternalCommit,
        AmbiguousExternalCommit,
        InvalidDecision,
        AuthorityUnavailable
    };
    enum class TestDecision {
        Permit,
        Refuse,
        Ambiguous,
        UnavailableBeforeAttempt,
        UnavailableAfterAttempt,
        WrongIdentity,
        WrongSequence,
        WrongPrefix,
        WrongDigest,
        WrongLength,
        ReplayPrevious
    };
    using Identity = std::array<std::uint8_t, 16>;
    using Digest = std::array<std::uint8_t, 32>;

    explicit ControlledAuthorityModel(Identity identity) : identity_(identity) {}
    ControlledAuthorityModel(const ControlledAuthorityModel &) = delete;
    ControlledAuthorityModel &operator=(const ControlledAuthorityModel &) = delete;
    ControlledAuthorityModel(ControlledAuthorityModel &&) = delete;
    ControlledAuthorityModel &operator=(ControlledAuthorityModel &&) = delete;

    void prepare(std::span<const std::uint8_t> exact_request) {
        require(State::Ready);
        if (exact_request.empty() || exact_request.size() > 140000)
            throw std::length_error("test request bounds");
        if (sequence_ >= 128)
            throw std::length_error("test operation capacity");
        terminal_ = TerminalDecision::None;
        state_ = State::Preparing;
        pending_ = Binding{identity_, sequence_ + 1, prefix_, exact_request.size(),
                           chronos::journal::sha256(exact_request)};
    }
    void begin_decision() {
        require(State::Preparing);
        state_ = State::AwaitingDecision;
    }
    void decide(TestDecision selected) {
        if (selected == TestDecision::UnavailableBeforeAttempt) {
            require(State::Preparing);
            terminal_ = TerminalDecision::AuthorityUnavailable;
            pending_.reset();
            state_ = State::Ready;
            return;
        }
        require(State::AwaitingDecision);
        if (selected == TestDecision::Refuse) {
            terminal_ = TerminalDecision::RefusedBeforeExternalCommit;
            pending_.reset();
            state_ = State::Ready;
            return;
        }
        if (selected == TestDecision::Ambiguous ||
            selected == TestDecision::UnavailableAfterAttempt) {
            terminal_ = selected == TestDecision::Ambiguous
                            ? TerminalDecision::AmbiguousExternalCommit
                            : TerminalDecision::AuthorityUnavailable;
            state_ = State::FailedStop;
            return;
        }
        auto result = authority_.decision(*pending_);
        switch (selected) {
        case TestDecision::WrongIdentity:
            result.identity[0] ^= 1;
            break;
        case TestDecision::WrongSequence:
            ++result.sequence;
            break;
        case TestDecision::WrongPrefix:
            result.prefix[0] ^= 1;
            break;
        case TestDecision::WrongDigest:
            result.digest[0] ^= 1;
            break;
        case TestDecision::WrongLength:
            ++result.length;
            break;
        case TestDecision::ReplayPrevious:
            if (previous_)
                result = *previous_;
            else
                result.sequence = 0;
            break;
        case TestDecision::Permit:
            break;
        default:
            terminal_ = TerminalDecision::InvalidDecision;
            state_ = State::FailedStop;
            return;
        }
        if (result != *pending_) {
            terminal_ = TerminalDecision::InvalidDecision;
            state_ = State::FailedStop;
            return;
        }
        authorized_ = result;
        terminal_ = TerminalDecision::AuthorizedForExactCandidate;
        state_ = State::Authorized;
    }
    void install() {
        require(State::Authorized);
        if (!authorized_ || !pending_ || *authorized_ != *pending_) {
            state_ = State::FailedStop;
            return;
        }
        // In this model these fixed-size assignments cannot allocate or throw.
        previous_ = *authorized_;
        prefix_ = authorized_->digest;
        sequence_ = authorized_->sequence;
        authorized_.reset();
        pending_.reset();
        state_ = State::Installed;
    }
    void next() {
        require(State::Installed);
        state_ = State::Ready;
    }
    [[nodiscard]] bool stop() {
        if (state_ == State::AwaitingDecision) {
            terminal_ = TerminalDecision::AmbiguousExternalCommit;
            state_ = State::FailedStop;
            return false;
        }
        if (state_ == State::FailedStop)
            return false;
        if (state_ == State::Authorized) {
            install();
            if (state_ == State::FailedStop)
                return false;
        }
        pending_.reset();
        state_ = State::Stopped;
        return true;
    }
    [[nodiscard]] State state() const noexcept { return state_; }
    [[nodiscard]] std::uint64_t sequence() const noexcept { return sequence_; }
    [[nodiscard]] Digest prefix() const noexcept { return prefix_; }
    [[nodiscard]] TerminalDecision terminal() const noexcept { return terminal_; }

  private:
    struct Binding {
        Identity identity;
        std::uint64_t sequence;
        Digest prefix;
        std::size_t length;
        Digest digest;
        bool operator==(const Binding &) const = default;
    };
    class Authority final {
      public:
        [[nodiscard]] Binding decision(const Binding &binding) const noexcept { return binding; }
    };
    void require(State state) const {
        if (state_ != state)
            throw std::logic_error("illegal model transition");
    }
    Identity identity_{};
    State state_ = State::Ready;
    TerminalDecision terminal_ = TerminalDecision::None;
    std::uint64_t sequence_ = 0;
    Digest prefix_{};
    Authority authority_{};
    std::optional<Binding> pending_, authorized_, previous_;
};
static_assert(!std::is_copy_constructible_v<ControlledAuthorityModel>);
static_assert(!std::is_move_constructible_v<ControlledAuthorityModel>);

TEST(StorageAuthorityContract, PermitIsOneShotAndSequenceIsContiguous) {
    using M = ControlledAuthorityModel;
    M::Identity id{};
    id[0] = 1;
    M model(id);
    const std::array<std::uint8_t, 3> first{1, 2, 3};
    model.prepare(first);
    EXPECT_THROW(model.install(), std::logic_error);
    model.begin_decision();
    model.decide(M::TestDecision::Permit);
    EXPECT_EQ(model.terminal(), M::TerminalDecision::AuthorizedForExactCandidate);
    model.install();
    EXPECT_EQ(model.sequence(), 1U);
    EXPECT_EQ(model.prefix(), chronos::journal::sha256(first));
    EXPECT_THROW(model.install(), std::logic_error);
    model.next();
    const std::array<std::uint8_t, 2> second{4, 5};
    model.prepare(second);
    model.begin_decision();
    model.decide(M::TestDecision::Permit);
    model.install();
    EXPECT_EQ(model.sequence(), 2U);
}

TEST(StorageAuthorityContract, RefusalAndUnavailableBeforeAttemptLeaveNoCommit) {
    using M = ControlledAuthorityModel;
    M::Identity id{};
    id[0] = 1;
    M model(id);
    const std::array<std::uint8_t, 1> request{1};
    for (auto decision : {M::TestDecision::Refuse, M::TestDecision::UnavailableBeforeAttempt}) {
        model.prepare(request);
        if (decision != M::TestDecision::UnavailableBeforeAttempt)
            model.begin_decision();
        model.decide(decision);
        EXPECT_EQ(model.state(), M::State::Ready);
        EXPECT_EQ(model.terminal(), decision == M::TestDecision::Refuse
                                        ? M::TerminalDecision::RefusedBeforeExternalCommit
                                        : M::TerminalDecision::AuthorityUnavailable);
        EXPECT_EQ(model.sequence(), 0U);
    }
}

TEST(StorageAuthorityContract, AmbiguousAndMismatchedDecisionsFailStop) {
    using M = ControlledAuthorityModel;
    const std::array<std::uint8_t, 1> request{1};
    for (auto decision : {M::TestDecision::Ambiguous, M::TestDecision::UnavailableAfterAttempt,
                          M::TestDecision::WrongIdentity, M::TestDecision::WrongSequence,
                          M::TestDecision::WrongPrefix, M::TestDecision::WrongDigest,
                          M::TestDecision::WrongLength, M::TestDecision::ReplayPrevious}) {
        M::Identity id{};
        id[0] = 1;
        M model(id);
        model.prepare(request);
        model.begin_decision();
        model.decide(decision);
        EXPECT_EQ(model.state(), M::State::FailedStop);
        EXPECT_EQ(model.terminal(), decision == M::TestDecision::Ambiguous
                                        ? M::TerminalDecision::AmbiguousExternalCommit
                                    : decision == M::TestDecision::UnavailableAfterAttempt
                                        ? M::TerminalDecision::AuthorityUnavailable
                                        : M::TerminalDecision::InvalidDecision);
        EXPECT_EQ(model.sequence(), 0U);
        EXPECT_THROW(model.prepare(request), std::logic_error);
        EXPECT_THROW(model.install(), std::logic_error);
    }
}

TEST(StorageAuthorityContract, PendingShutdownFailsStoppedAndAuthorizedShutdownInstalls) {
    using M = ControlledAuthorityModel;
    M::Identity id{};
    id[0] = 1;
    const std::array<std::uint8_t, 1> request{1};
    M pending(id);
    pending.prepare(request);
    pending.begin_decision();
    EXPECT_FALSE(pending.stop());
    EXPECT_EQ(pending.state(), M::State::FailedStop);
    EXPECT_EQ(pending.terminal(), M::TerminalDecision::AmbiguousExternalCommit);
    EXPECT_THROW(pending.decide(M::TestDecision::Permit), std::logic_error);
    EXPECT_THROW(pending.prepare(request), std::logic_error);
    M authorized(id);
    authorized.prepare(request);
    authorized.begin_decision();
    authorized.decide(M::TestDecision::Permit);
    EXPECT_TRUE(authorized.stop());
    EXPECT_EQ(authorized.state(), M::State::Stopped);
    EXPECT_EQ(authorized.sequence(), 1U);
    EXPECT_THROW(authorized.prepare(request), std::logic_error);
}

TEST(StorageAuthorityContract, PriorCapabilityCannotAuthorizeLaterRequest) {
    using M = ControlledAuthorityModel;
    M::Identity id{};
    id[0] = 1;
    const std::array<std::uint8_t, 1> request{1};
    M model(id);
    model.prepare(request);
    model.begin_decision();
    model.decide(M::TestDecision::Permit);
    model.install();
    model.next();
    const auto prefix = model.prefix();
    model.prepare(request);
    model.begin_decision();
    model.decide(M::TestDecision::ReplayPrevious);
    EXPECT_EQ(model.state(), M::State::FailedStop);
    EXPECT_EQ(model.sequence(), 1U);
    EXPECT_EQ(model.prefix(), prefix);
    EXPECT_THROW(model.install(), std::logic_error);
}

TEST(StorageAuthorityContract, UnknownDecisionFailsStopAndDuplicateCannotInstallTwice) {
    using M = ControlledAuthorityModel;
    M::Identity id{};
    id[0] = 1;
    const std::array<std::uint8_t, 1> request{7};
    M invalid(id);
    invalid.prepare(request);
    invalid.begin_decision();
    invalid.decide(static_cast<M::TestDecision>(255));
    EXPECT_EQ(invalid.state(), M::State::FailedStop);
    EXPECT_EQ(invalid.terminal(), M::TerminalDecision::InvalidDecision);
    EXPECT_THROW(invalid.decide(M::TestDecision::Permit), std::logic_error);
    EXPECT_FALSE(invalid.stop());
    EXPECT_EQ(invalid.state(), M::State::FailedStop);

    M duplicate(id);
    duplicate.prepare(request);
    duplicate.begin_decision();
    duplicate.decide(M::TestDecision::Permit);
    EXPECT_THROW(duplicate.decide(M::TestDecision::Permit), std::logic_error);
    duplicate.install();
    EXPECT_THROW(duplicate.install(), std::logic_error);
    EXPECT_EQ(duplicate.sequence(), 1U);
}

TEST(StorageAuthorityContract, BadPreparationAndPreDecisionShutdownDoNotCommit) {
    using M = ControlledAuthorityModel;
    M::Identity id{};
    id[0] = 1;
    M model(id);
    EXPECT_THROW(model.prepare({}), std::length_error);
    EXPECT_EQ(model.state(), M::State::Ready);
    const std::array<std::uint8_t, 1> request{1};
    model.prepare(request);
    EXPECT_TRUE(model.stop());
    EXPECT_EQ(model.sequence(), 0U);
    EXPECT_EQ(model.state(), M::State::Stopped);
    EXPECT_THROW(model.begin_decision(), std::logic_error);
}
} // namespace
