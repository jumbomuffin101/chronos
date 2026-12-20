#pragma once

#include "chronos/exchange/exchange.hpp"
#include "chronos/gateway/protocol.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>

namespace chronos::gateway {

#ifdef CHRONOS_TEST_GATE_SEAM
namespace detail {
inline void (*test_before_output_reservation)(void *) = nullptr;
inline void *test_output_reservation_context = nullptr;
inline void (*test_before_output_capacity_check)(void *, std::vector<std::uint8_t> &) = nullptr;
inline void *test_output_capacity_context = nullptr;
} // namespace detail
#endif

enum class TracePoint {
    SocketConfigured,
    ClientSendStart,
    ClientSendEnd,
    FrameReceived,
    CommandEnqueued,
    Dispatch,
    TransactionStart,
    TransactionEnd,
    ReportQueued,
    SocketWrite,
    ClientReceived,
    ControlQueued,
    ControlBatchTaken,
    ControlStarted,
    ControlCompleted,
    StopRequested
};
struct TraceEvent {
    TracePoint point;
    std::int64_t monotonic_ns;
    std::uint64_t session_id;
    std::uint64_t request_id;
    std::uint8_t value;
};
// Callback must be nonblocking, noexcept and safe for concurrent client,
// control, stop and gateway threads. The caller owns the context throughout.
struct TraceSink {
    void (*record)(void *, const TraceEvent &) noexcept = nullptr;
    void *context = nullptr;
};
struct TransportOptions {
    // Unspecified preserves the endpoint default: on for gateway, off for client.
    std::optional<bool> tcp_nodelay = std::nullopt;
    TraceSink trace{};
};

// Move-only RAII wrapper; does not take ownership of descriptors passed elsewhere.
class Socket {
  public:
    explicit Socket(int fd = -1) noexcept : fd_(fd) {}
    ~Socket();
    Socket(const Socket &) = delete;
    Socket &operator=(const Socket &) = delete;
    Socket(Socket &&other) noexcept;
    Socket &operator=(Socket &&other) noexcept;
    [[nodiscard]] int get() const noexcept { return fd_; }
    [[nodiscard]] int release() noexcept;

  private:
    int fd_;
};

// Completes partial writes until deadline; fd must be nonblocking. Returns false
// for timeout, disconnect or system error and never raises SIGPIPE.
[[nodiscard]] bool write_all(int fd, std::span<const std::uint8_t> bytes,
                             std::chrono::milliseconds timeout);

#ifdef CHRONOS_DURABLE_GATEWAY
struct DurableConfig {
    std::filesystem::path directory, trust, credentials;
    bool create = false;
};
struct DurableInspection {
    std::array<std::uint8_t, 16> epoch{};
    std::uint64_t lsn{}, high_water{}, trades{};
    std::array<std::uint8_t, 32> state{};
};
[[nodiscard]] DurableInspection inspect_durable(const DurableConfig &config,
                                                const exchange::RiskLimits &risk = {});
#ifdef CHRONOS_TEST_GATE_SEAM
enum class DurableStage { BeforeAppend, AfterJournal, BeforeInstall, BeforeReply };
namespace detail {
inline void (*durable_hook)(DurableStage) noexcept = nullptr;
}
#endif
#endif

class Gateway {
  public:
#ifdef CHRONOS_DURABLE_GATEWAY
    std::array<std::uint8_t, 16> epoch() const noexcept;
    explicit Gateway(DurableConfig config, std::uint16_t port = 0, TransportOptions options = {},
                     exchange::RiskLimits default_risk = {});
#endif
    explicit Gateway(std::uint16_t port = 0, std::size_t max_sessions = 16,
                     std::chrono::milliseconds idle_timeout = std::chrono::seconds(5),
                     TransportOptions options = {}, exchange::RiskLimits default_risk = {},
                     exchange::AllocationMode allocation = exchange::AllocationMode::Shared);
    ~Gateway();
    Gateway(const Gateway &) = delete;
    Gateway &operator=(const Gateway &) = delete;
    [[nodiscard]] std::uint16_t port() const noexcept;
    [[nodiscard]] bool running() const noexcept;
    // Synchronous local administration; applied on the owner thread. A false
    // return in volatile mode means rejection or cancellation. In durable
    // mode, check failed() after joining and inspect any unknown outcome.
    [[nodiscard]] bool failed() const noexcept;
    [[nodiscard]] bool configure_risk(std::uint64_t session, const exchange::RiskLimits &limits,
                                      std::chrono::milliseconds timeout = std::chrono::seconds(2));
    [[nodiscard]] bool set_killed(std::uint64_t session, bool killed,
                                  std::chrono::milliseconds timeout = std::chrono::seconds(2));
    void stop() noexcept;
    // Only call after stop() has joined the owner thread. Volatile, bounded audit.
    [[nodiscard]] std::size_t trade_count() const noexcept;
    [[nodiscard]] std::optional<exchange::AuditTrade> trade(std::size_t index) const noexcept;
    [[nodiscard]] std::optional<exchange::Report> pending_report(std::uint64_t session) const;

  private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

class Client {
  public:
    explicit Client(std::uint16_t port, std::chrono::milliseconds timeout = std::chrono::seconds(2),
                    TransportOptions options = {}, WireMode mode = WireMode::Volatile);
    [[nodiscard]] bool send(const Frame &request);
    [[nodiscard]] bool receive(Frame &response);
    [[nodiscard]] bool exchange(const Frame &request, Frame &response);

  private:
    Socket socket_;
    std::chrono::milliseconds timeout_;
    WireMode mode_;
    FrameDecoder decoder_;
    std::deque<Frame> pending_;
    TransportOptions options_;
};

} // namespace chronos::gateway
