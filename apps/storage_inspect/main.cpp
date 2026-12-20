#include "chronos/journal/posix_storage.hpp"
#include "chronos/journal/semantic_replay.hpp"

#include <charconv>
#include <iomanip>
#include <iostream>
#include <string_view>

namespace {
namespace ct = chronos::journal::canonical_transaction;
namespace sr = chronos::journal::semantic_replay;

bool number(std::string_view text, std::uint64_t &value, int base = 10) {
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value, base);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

bool hex_bytes(std::string_view text, auto &bytes) {
    if (text.size() != bytes.size() * 2)
        return false;
    for (auto &byte : bytes) {
        std::uint64_t value{};
        if (!number(text.substr(0, 2), value, 16))
            return false;
        byte = static_cast<std::uint8_t>(value);
        text.remove_prefix(2);
    }
    return true;
}

int preflight(char **argv) {
    ct::Expected expected{};
    auto &id = expected.identity;
    auto &end = expected.terminal;
    std::uint64_t scope{};
    if (!hex_bytes(argv[3], id.context) || !hex_bytes(argv[4], id.epoch) ||
        !hex_bytes(argv[5], id.configuration) || !hex_bytes(argv[6], id.initial_state) ||
        !number(argv[7], scope) || !number(argv[8], end.lsn) || !number(argv[9], end.offset) ||
        !number(argv[10], end.generation) || !hex_bytes(argv[11], end.prefix) ||
        !hex_bytes(argv[12], expected.final_recorder_prefix)) {
        std::cerr << "Malformed external checkpoint\n";
        return 2;
    }
    expected.first_sequence = 1;
    expected.transaction_count = end.lsn;
    expected.gated = true;
    const auto result = sr::preflight(argv[2], expected, scope);
    if (result.status == sr::Status::Verified) {
        std::cout << "Read-only preflight verified through LSN " << result.terminal.lsn << '\n';
        return 0;
    }
    if (result.status == sr::Status::UnsupportedProfile ||
        result.file_status == ct::FileStatus::Unsupported) {
        std::cerr << "Unsupported checkpoint profile or format\n";
        return 3;
    }
    if (result.status != sr::Status::StorageFailure) {
        std::cerr << "Semantic replay failed\n";
        return 8;
    }
    switch (result.file_status) {
    case ct::FileStatus::IdentityMismatch:
    case ct::FileStatus::TerminalMismatch:
        std::cerr << "Journal identity or terminal mismatch\n";
        return 4;
    case ct::FileStatus::Ambiguous:
        std::cerr << "Opaque tail or temporary manifest requires inspection\n";
        return 6;
    case ct::FileStatus::Conflict:
        std::cerr << "Directory busy or changed during inspection\n";
        return 7;
    case ct::FileStatus::IoError:
        std::cerr << "Storage read failed, errno " << result.error_number << '\n';
        return 1;
    default:
        std::cerr << "Invalid storage, transaction or recorder chain\n";
        return 5;
    }
}
} // namespace

int main(int argc, char **argv) {
    namespace storage = chronos::journal::posix_storage;
    try {
        if (argc > 1 && std::string_view(argv[1]) == "--preflight") {
            if (argc == 13)
                return preflight(argv);
            std::cerr << "usage: chronos_storage_inspect --preflight DIRECTORY CONTEXT EPOCH "
                         "CONFIG INITIAL SCOPE LSN OFFSET GENERATION PREFIX RECORDER\n";
            return 2;
        }
        if (argc != 2) {
            std::cerr << "usage: chronos_storage_inspect DIRECTORY\n";
            return 2;
        }
        const auto result = storage::reopen_read_only(argv[1]);
        if (result.status != storage::ReopenStatus::Verified) {
            std::cerr << "reopen failed; status " << static_cast<int>(result.status) << ", error "
                      << result.error_number << '\n';
            return 1;
        }
        const auto show = [](const auto &bytes) {
            for (auto byte : bytes)
                std::cout << std::hex << std::setw(2) << std::setfill('0')
                          << static_cast<unsigned>(byte);
            std::cout << std::dec;
        };
        std::cout << "structurally verified context ";
        show(result.identity.context);
        std::cout << ", epoch ";
        show(result.identity.epoch);
        std::cout << ", generation " << result.boundary.generation << ", lsn "
                  << result.boundary.lsn << ", offset " << result.boundary.offset
                  << ", journal bytes " << result.journal_bytes << ", opaque tail bytes "
                  << result.tail_bytes << '\n';
        std::cout << "No authentication, exchange recovery, or power-loss guarantee is implied.\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
