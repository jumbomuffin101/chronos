#include "chronos/journal/inspection.hpp"
#include "chronos/journal/posix_storage.hpp"
#include "reopen_internal.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

namespace chronos::journal::posix_storage {
namespace {
constexpr const char *journal_name = "chronos-stor01.journal";
constexpr const char *manifest_name = "chronos-stor01.manifest";
class Fd final {
  public:
    explicit Fd(int fd) noexcept : fd_(fd) {}
    ~Fd() noexcept {
        if (fd_ >= 0)
            (void)::close(fd_);
    }
    Fd(const Fd &) = delete;
    Fd &operator=(const Fd &) = delete;
    [[nodiscard]] int get() const noexcept { return fd_; }

  private:
    int fd_;
};
#ifdef CHRONOS_STORAGE_TEST_SEAM
thread_local ReopenReadFault read_fault = ReopenReadFault::None;
thread_local void (*reopen_hook)(void *) = nullptr;
thread_local void *reopen_hook_context = nullptr;
thread_local bool timing_enabled = false;
thread_local ReopenTimingForTest timings{};
std::uint64_t timestamp() noexcept {
    timespec value{};
    if (!timing_enabled || ::clock_gettime(CLOCK_MONOTONIC, &value) != 0)
        return 0;
    return static_cast<std::uint64_t>(value.tv_sec) * 1000000000ULL +
           static_cast<std::uint64_t>(value.tv_nsec);
}
#define REOPEN_START(name) const auto reopen_time_##name = timestamp()
#define REOPEN_END(name, field)                                                                    \
    do {                                                                                           \
        const auto end = timestamp();                                                              \
        if (reopen_time_##name != 0 && end >= reopen_time_##name)                                  \
            timings.field += end - reopen_time_##name;                                             \
    } while (false)
#else
#define REOPEN_START(name)                                                                         \
    do {                                                                                           \
    } while (false)
#define REOPEN_END(name, field)                                                                    \
    do {                                                                                           \
    } while (false)
#endif
bool same_stat(const struct stat &a, const struct stat &b) noexcept {
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_mode == b.st_mode &&
           a.st_size == b.st_size && a.st_mtim.tv_sec == b.st_mtim.tv_sec &&
           a.st_mtim.tv_nsec == b.st_mtim.tv_nsec && a.st_ctim.tv_sec == b.st_ctim.tv_sec &&
           a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
}
bool unchanged(int directory, int fd, const char *name, const struct stat &before) noexcept {
    struct stat descriptor {
    }, path{};
    return ::fstat(fd, &descriptor) == 0 &&
           ::fstatat(directory, name, &path, AT_SYMLINK_NOFOLLOW) == 0 &&
           same_stat(before, descriptor) && same_stat(before, path);
}
bool read_exact(int fd, std::span<std::uint8_t> output, std::uint64_t offset, int &error) noexcept {
    std::size_t done = 0;
    while (done < output.size()) {
        std::size_t amount = output.size() - done;
#ifdef CHRONOS_STORAGE_TEST_SEAM
        if (read_fault == ReopenReadFault::InterruptOnce) {
            read_fault = ReopenReadFault::None;
            continue;
        }
        if (read_fault == ReopenReadFault::Error) {
            read_fault = ReopenReadFault::None;
            error = EIO;
            return false;
        }
        if (read_fault == ReopenReadFault::ShortOnce) {
            read_fault = ReopenReadFault::None;
            amount = 1;
        }
#endif
        const auto n = ::pread(fd, output.data() + done, amount, static_cast<off_t>(offset + done));
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0) {
            error = errno;
            return false;
        }
        if (n == 0) {
            error = EIO;
            return false;
        }
        done += static_cast<std::size_t>(n);
    }
    return true;
}
std::uint64_t number(std::span<const std::uint8_t> bytes, std::size_t offset,
                     std::size_t count) noexcept {
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < count; ++i)
        value = (value << 8) | bytes[offset + i];
    return value;
}
bool same_identity(const Identity &a, const Identity &b) noexcept {
    return a.context == b.context && a.epoch == b.epoch && a.configuration == b.configuration &&
           a.initial_state == b.initial_state;
}
bool nonzero(std::span<const std::uint8_t> bytes) noexcept {
    return std::any_of(bytes.begin(), bytes.end(), [](auto v) { return v != 0; });
}
} // namespace

#ifdef CHRONOS_STORAGE_TEST_SEAM
void set_reopen_read_fault_for_test(ReopenReadFault fault) noexcept { read_fault = fault; }
void set_reopen_hook_for_test(void (*hook)(void *), void *context) noexcept {
    reopen_hook = hook;
    reopen_hook_context = context;
}
void enable_reopen_timing_for_test(bool enabled) noexcept { timing_enabled = enabled; }
void reset_reopen_timing_for_test() noexcept { timings = {}; }
ReopenTimingForTest reopen_timing_for_test() noexcept { return timings; }
#endif

ReopenResult detail::verify_locked(int directory_fd, const std::filesystem::path &path,
                                   const Identity *expected) {
    REOPEN_START(open);
    ReopenResult result{};
    struct stat ds {};
    if (::fstat(directory_fd, &ds) < 0) {
        result.error_number = errno;
        return result;
    }
    Fd manifest(
        ::openat(directory_fd, manifest_name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    if (manifest.get() < 0) {
        result.error_number = errno;
        result.status = errno == ENOENT ? ReopenStatus::Ambiguous : ReopenStatus::IoError;
        return result;
    }
    Fd journal(
        ::openat(directory_fd, journal_name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    if (journal.get() < 0) {
        result.error_number = errno;
        result.status = errno == ENOENT ? ReopenStatus::Ambiguous : ReopenStatus::IoError;
        return result;
    }
    struct stat ms {
    }, js{};
    if (::fstat(manifest.get(), &ms) < 0 || ::fstat(journal.get(), &js) < 0) {
        result.error_number = errno;
        return result;
    }
    const auto finish = [&](ReopenStatus status) {
        struct stat dir_descriptor {
        }, dir_path{};
        if (::fstat(directory_fd, &dir_descriptor) < 0 ||
            ::fstatat(AT_FDCWD, path.c_str(), &dir_path, AT_SYMLINK_NOFOLLOW) < 0 ||
            !same_stat(ds, dir_descriptor) || !same_stat(ds, dir_path) ||
            !unchanged(directory_fd, manifest.get(), manifest_name, ms) ||
            !unchanged(directory_fd, journal.get(), journal_name, js))
            result.status = ReopenStatus::Conflict;
        else
            result.status = status;
        return result;
    };
    if (!S_ISREG(ms.st_mode) || !S_ISREG(js.st_mode) ||
        ms.st_size != static_cast<off_t>(manifest_size) ||
        js.st_size < static_cast<off_t>(header_size) ||
        static_cast<std::uint64_t>(js.st_size) > max_storage_size)
        return finish(ReopenStatus::Invalid);
    REOPEN_END(open, open_lock_stat_ns);
#ifdef CHRONOS_STORAGE_TEST_SEAM
    if (reopen_hook) {
        auto hook = reopen_hook;
        auto *context = reopen_hook_context;
        reopen_hook = nullptr;
        hook(context);
    }
#endif
    std::array<std::uint8_t, manifest_size> mb{};
    std::array<std::uint8_t, header_size> hb{};
    REOPEN_START(manifest_read);
    if (!read_exact(manifest.get(), mb, 0, result.error_number))
        return finish(ReopenStatus::IoError);
    REOPEN_END(manifest_read, manifest_ns);
    REOPEN_START(header_read);
    if (!read_exact(journal.get(), hb, 0, result.error_number))
        return finish(ReopenStatus::IoError);
    REOPEN_END(header_read, header_ns);
    constexpr std::array<std::uint8_t, 8> jm{'C', 'H', 'S', 'T', 'O', 'R', '0', '1'};
    constexpr std::array<std::uint8_t, 8> mm{'C', 'H', 'S', 'M', 'A', 'N', '0', '1'};
    if (!std::equal(jm.begin(), jm.end(), hb.begin()) ||
        !std::equal(mm.begin(), mm.end(), mb.begin()) || number(hb, 8, 4) != 1 ||
        number(mb, 8, 4) != 1)
        return finish(ReopenStatus::Unsupported);
    REOPEN_START(header_decode);
    const auto header = decode_header(hb);
    REOPEN_END(header_decode, header_ns);
    REOPEN_START(manifest_decode);
    const auto decoded = decode_manifest(mb);
    REOPEN_END(manifest_decode, manifest_ns);
    if (!header || !decoded)
        return finish(ReopenStatus::Invalid);
    if (!same_identity(*header, decoded->identity) ||
        (expected && !same_identity(*header, *expected)))
        return finish(ReopenStatus::IdentityMismatch);
    result.identity = *header;
    result.boundary = decoded->boundary;
    result.journal_bytes = static_cast<std::uint64_t>(js.st_size);
    if (result.boundary.offset > result.journal_bytes)
        return finish(ReopenStatus::Invalid);
    result.tail_bytes = result.journal_bytes - result.boundary.offset;
    ::chronos::journal::Sha256Stream hash;
    REOPEN_START(header_digest);
    const bool header_hashed = hash.update(hb);
    REOPEN_END(header_digest, digest_ns);
    if (!header_hashed)
        return finish(ReopenStatus::Invalid);
    std::uint64_t offset = header_size, next = 1;
    bool pending = false;
    Digest prepare_digest{};
    while (offset < result.boundary.offset) {
        std::array<std::uint8_t, 24> prefix{};
        if (result.boundary.offset - offset < record_overhead)
            return finish(ReopenStatus::Invalid);
        REOPEN_START(record_header_read);
        if (!read_exact(journal.get(), prefix, offset, result.error_number))
            return finish(ReopenStatus::IoError);
        REOPEN_END(record_header_read, scan_reads_ns);
        const auto length = number(prefix, 0, 4);
        if (length < record_overhead || length > max_record_size ||
            length > result.boundary.offset - offset)
            return finish(ReopenStatus::Invalid);
        if (number(prefix, 4, 2) != 1 || prefix[6] < 1 || prefix[6] > 3)
            return finish(ReopenStatus::Unsupported);
#ifdef CHRONOS_STORAGE_TEST_SEAM
        if (read_fault == ReopenReadFault::Allocation) {
            read_fault = ReopenReadFault::None;
            throw std::bad_alloc();
        }
#endif
        std::vector<std::uint8_t> raw(static_cast<std::size_t>(length));
        REOPEN_START(record_read);
        if (!read_exact(journal.get(), raw, offset, result.error_number))
            return finish(ReopenStatus::IoError);
        REOPEN_END(record_read, scan_reads_ns);
        REOPEN_START(record_decode);
        const auto record = decode_record(raw);
        REOPEN_END(record_decode, record_decode_crc_ns);
        REOPEN_START(record_digest);
        const bool hashed = hash.update(raw);
        REOPEN_END(record_digest, digest_ns);
        if (!record || record->lsn != next || !hashed)
            return finish(ReopenStatus::Invalid);
        if (!pending) {
            if (record->kind != RecordKind::Prepare || record->payload.size() < 36 ||
                number(record->payload, 0, 4) != record->payload.size() - 36 ||
                !nonzero(std::span<const std::uint8_t>(record->payload).last(32)))
                return finish(ReopenStatus::Invalid);
            REOPEN_START(prepare_digest);
            prepare_digest = ::chronos::journal::sha256(raw);
            REOPEN_END(prepare_digest, digest_ns);
            pending = true;
        } else {
            if (record->kind == RecordKind::Prepare || record->payload.size() < 36 ||
                !std::equal(prepare_digest.begin(), prepare_digest.end(),
                            record->payload.begin()) ||
                number(record->payload, 32, 4) != record->payload.size() - 36)
                return finish(ReopenStatus::Invalid);
            pending = false;
            ++next;
        }
        offset += length;
    }
    REOPEN_START(final_digest);
    const auto final_hash = hash.finish();
    REOPEN_END(final_digest, digest_ns);
    if (pending || next - 1 != result.boundary.lsn || final_hash != result.boundary.prefix)
        return finish(ReopenStatus::Invalid);
    return finish(ReopenStatus::Verified);
}

ReopenResult reopen_read_only(const std::filesystem::path &path, const Identity *expected) {
    REOPEN_START(directory_open);
    Fd directory(::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
    if (directory.get() < 0) {
        ReopenResult result{};
        result.error_number = errno;
        return result;
    }
    if (::flock(directory.get(), LOCK_SH | LOCK_NB) < 0) {
        ReopenResult result{};
        result.error_number = errno;
        result.status = (errno == EWOULDBLOCK || errno == EAGAIN) ? ReopenStatus::Conflict
                                                                  : ReopenStatus::IoError;
        return result;
    }
    REOPEN_END(directory_open, open_lock_stat_ns);
    return detail::verify_locked(directory.get(), path, expected);
}
} // namespace chronos::journal::posix_storage
