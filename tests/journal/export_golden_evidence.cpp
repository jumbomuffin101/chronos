// Fixture-generation utility; never invokes the transaction codec.
#include "golden_operations.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>

int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    const std::filesystem::path dir(argv[1]);
    golden_operations::Replay::AuthorizationIdentity identity{};
    identity[0] = 1;
    golden_operations::Replay owner(golden_operations::Replay::InMemoryAuthorization{}, identity);
    for (const auto &op : golden_operations::sequence()) {
        const auto applied = owner.apply(op);
        if (!applied.committed)
            return 1;
        const auto evidence = owner.recorded_evidence(owner.size() - 1);
        const auto prefix = dir / std::to_string(evidence.sequence);
        const auto write = [&](const char *ext, const auto &bytes) {
            std::ofstream out(prefix.string() + ext, std::ios::binary);
            out.write(reinterpret_cast<const char *>(bytes.data()),
                      static_cast<std::streamsize>(bytes.size()));
            if (!out)
                throw std::runtime_error("fixture write");
        };
        write(".legacy", evidence.legacy_record);
        write(".state", evidence.canonical_state);
        write(".request", evidence.authorization_request);
        std::cout << evidence.sequence << ' ' << static_cast<std::uint64_t>(op.kind) << ' '
                  << applied.outcome << '\n';
    }
}
