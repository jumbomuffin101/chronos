#include "chronos/gateway/tcp.hpp"

#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string_view>
#include <thread>

namespace {
volatile std::sig_atomic_t interrupted = 0;
void on_signal(int) { interrupted = 1; }
} // namespace
int main(int argc, char **argv) {
    unsigned int port = 8088;
    using namespace chronos::gateway;
#ifdef CHRONOS_DURABLE_GATEWAY
    std::optional<DurableConfig> config;
    const std::string_view mode = argc > 1 ? argv[1] : "";
    const auto hex = [](const auto &value) {
        for (auto byte : value)
            std::cout << std::hex << std::setw(2) << std::setfill('0') << unsigned(byte);
        std::cout << std::dec;
    };
    if ((argc == 5 || argc == 6) &&
        (mode == "--create" || mode == "--resume" || mode == "--inspect")) {
        config = DurableConfig{argv[2], argv[3], argv[4], mode == "--create"};
        argc -= 4;
        argv += 4;
    }
#endif
    if (argc > 2) {
#ifdef CHRONOS_DURABLE_GATEWAY
        std::cerr << "Usage: chronos_gateway --create|--resume|--inspect JOURNAL TRUST CREDENTIALS "
                     "[port]\n";
#endif
        std::cerr << "Usage: chronos_gateway [port]\n";
        return 1;
    }
    if (argc == 2) {
        const std::string_view text{argv[1]};
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), port);
        if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || port > 65535)
            return 1;
    }
    try {
        std::unique_ptr<Gateway> service;
#ifdef CHRONOS_DURABLE_GATEWAY
        if (config) {
            if (mode == "--inspect") {
                if (argc != 1)
                    return 1;
                auto info = inspect_durable(*config);
                std::cout << "verified epoch=";
                hex(info.epoch);
                std::cout << " lsn=" << info.lsn << " high_water=" << info.high_water
                          << " trades=" << info.trades << " state=";
                hex(info.state);
                std::cout << '\n';
                return 0;
            }
            service = std::make_unique<Gateway>(*config, static_cast<std::uint16_t>(port));
            std::cout << "Durable v4 epoch=";
            hex(service->epoch());
            std::cout << '\n';
        } else
#endif
            service = std::make_unique<Gateway>(static_cast<std::uint16_t>(port));
        auto &gateway = *service;
        std::signal(SIGINT, on_signal);
        std::signal(SIGTERM, on_signal);
        std::cout << "Chronos gateway listening on 127.0.0.1:" << gateway.port() << std::endl;
        while (!interrupted && gateway.running())
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (!gateway.running()) {
            std::cerr << "Gateway stopped unexpectedly\n";
            return 1;
        }
        gateway.stop();
        if (gateway.failed()) {
            std::cerr << "Gateway shutdown failed, inspect durable storage before restart\n";
            return 1;
        }
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
