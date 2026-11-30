#include "chronos/journal/posix_storage.hpp"

#include <iomanip>
#include <iostream>

int main(int argc, char **argv) {
    namespace storage = chronos::journal::posix_storage;
    if (argc != 2) {
        std::cerr << "usage: chronos_storage_inspect DIRECTORY\n";
        return 2;
    }
    try {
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
