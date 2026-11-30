#include "chronos/journal/posix_storage.hpp"

#include <cerrno>
#include <fcntl.h>
#include <iostream>
#include <stdexcept>
#include <sys/file.h>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>
#include <vector>

namespace {
class Fd final {
  public:
    explicit Fd(int value) : value_(value) {
        if (value < 0)
            throw std::system_error(errno, std::generic_category(), "open");
    }
    ~Fd() { (void)::close(value_); }
    Fd(const Fd &) = delete;
    Fd &operator=(const Fd &) = delete;
    [[nodiscard]] int get() const noexcept { return value_; }

  private:
    int value_;
};
std::vector<std::uint8_t> read_bounded(int directory, const char *name, std::uint64_t maximum) {
    Fd file(::openat(directory, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW));
    struct stat before {};
    if (::fstat(file.get(), &before) < 0)
        throw std::system_error(errno, std::generic_category(), "fstat");
    if (!S_ISREG(before.st_mode) || before.st_size < 0 ||
        static_cast<std::uint64_t>(before.st_size) > maximum)
        throw std::runtime_error("file type or size invalid");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(before.st_size));
    std::size_t done = 0;
    while (done < bytes.size()) {
        const auto count = ::read(file.get(), bytes.data() + done, bytes.size() - done);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            throw std::runtime_error("file read incomplete");
        done += static_cast<std::size_t>(count);
    }
    struct stat after {};
    if (::fstat(file.get(), &after) < 0 || after.st_size != before.st_size)
        throw std::runtime_error("file changed while reading");
    return bytes;
}
} // namespace

int main(int argc, char **argv) {
    namespace storage = chronos::journal::posix_storage;
    if (argc != 2) {
        std::cerr << "usage: chronos_storage_inspect DIRECTORY\n";
        return 2;
    }
    try {
        Fd directory(::open(argv[1], O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
        if (::flock(directory.get(), LOCK_SH | LOCK_NB) < 0)
            throw std::system_error(errno, std::generic_category(), "storage lock");
        const auto journal =
            read_bounded(directory.get(), "chronos-stor01.journal", storage::max_storage_size);
        const auto manifest =
            read_bounded(directory.get(), "chronos-stor01.manifest", storage::manifest_size);
        const auto result = storage::inspect_prefix(journal, manifest);
        if (!result.ok()) {
            std::cerr << "invalid prefix, code " << static_cast<int>(result.error) << '\n';
            return 1;
        }
        std::cout << "manifest prefix valid; lsn " << result.boundary.lsn << ", offset "
                  << result.boundary.offset << ", tail bytes " << result.tail_bytes << '\n';
        std::cout << "No authentication, exchange recovery, or power-loss guarantee is implied.\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
