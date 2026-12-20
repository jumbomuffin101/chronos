#pragma once

#include "chronos/exchange/live_owner.hpp"
#include "chronos/gateway/tcp.hpp"
#include "chronos/journal/posix_storage.hpp"

#include <map>
#include <set>

namespace chronos::gateway {
class LiveStore;

class DurableEngine final {
  public:
    DurableEngine(exchange::LiveExchangeOwner &owner, const DurableConfig &config,
                  const exchange::RiskLimits &risk);
    ~DurableEngine();
    [[nodiscard]] std::uint64_t authenticate(const Frame &hello);
    [[nodiscard]] Frame dispatch(std::uint64_t principal, const Frame &frame,
                                 std::uint64_t &awaiting);
    journal::posix_storage::Identifier epoch() const noexcept;
    bool control(std::uint64_t principal, const exchange::RiskLimits *limits, bool killed);
    void disconnect(std::uint64_t principal);
    void delivered(std::uint64_t principal, const exchange::MarketEvent &event);
    [[nodiscard]] bool failed() const noexcept { return failed_; }

  private:
    friend DurableInspection inspect_durable(const DurableConfig &, const exchange::RiskLimits &);
    using Bytes = std::vector<std::uint8_t>;
    using Digest = journal::posix_storage::Digest;
    struct Retry {
        Bytes command;
        std::uint8_t result;
    };
    struct Metadata {
        std::set<std::uint64_t> known, connected;
        std::map<std::uint64_t, std::uint64_t> acknowledged;
        std::map<std::pair<std::uint64_t, std::uint64_t>, Retry> retries;
    };
    enum class Op : std::uint8_t {
        Connect = 1,
        Disconnect,
        Trade,
        Ack,
        Feed,
        Delivered,
        Risk,
        Kill
    };
    static Digest digest(const exchange::Exchange &, const Metadata &);
    static std::uint8_t execute(exchange::Exchange &, Metadata &, const Bytes &,
                                const exchange::RiskLimits &);
    static DurableInspection reconstruct(LiveStore &, exchange::Exchange &, Metadata &,
                                         const exchange::RiskLimits &);
    std::uint8_t apply(const Bytes &command);
    exchange::LiveExchangeOwner &owner_;
    exchange::RiskLimits risk_;
    std::unique_ptr<LiveStore> store_;
    std::unique_ptr<Metadata> metadata_;
    bool failed_ = false;
    std::set<std::uint64_t> active_;
};
} // namespace chronos::gateway
