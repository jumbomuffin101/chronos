#include "chronos/journal/posix_storage.hpp"
#include "chronos/journal/inspection.hpp"
#include "reopen_internal.hpp"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <limits>
#include <stdexcept>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <system_error>
#include <thread>
#include <time.h>
#include <unistd.h>

namespace chronos::journal::posix_storage {
namespace {
enum class Point {
    JournalCreate,
    HeaderWrite,
    HeaderSync,
    PrepareWrite,
    TerminalWrite,
    JournalSync,
    TemporaryCreate,
    TemporaryWrite,
    TemporarySync,
    TemporaryClose,
    Rename,
    DirectorySync
};
enum class CrashStage {
    BeforeAppend,
    AfterPrepare,
    AfterTerminal,
    AfterJournalSync,
    BeforeRename,
    AfterRename,
    AfterDirectorySync,
    AfterPublication,
    BeforeContinuationLock,
    AfterContinuationVerification
};
#ifdef CHRONOS_STORAGE_TEST_SEAM
thread_local bool fault_active = false;
thread_local FaultPoint fault_point = FaultPoint::JournalCreate;
thread_local FaultAction fault_action = FaultAction::Fail;
thread_local unsigned fault_remaining = 0;
thread_local bool crash_active = false;
thread_local CrashPoint crash_point = CrashPoint::BeforeAppend;
thread_local void (*preparation_hook)(void *) = nullptr;
thread_local void *preparation_hook_context = nullptr;
thread_local bool timing_enabled = false;
thread_local TimingForTest timings{};
std::uint64_t timestamp() noexcept {
    timespec value{};
    if (!timing_enabled || ::clock_gettime(CLOCK_MONOTONIC, &value) != 0)
        return 0;
    return static_cast<std::uint64_t>(value.tv_sec) * 1000000000ULL +
           static_cast<std::uint64_t>(value.tv_nsec);
}
#define CHRONOS_TIME_BEGIN(field) const auto chronos_time_##field = timestamp()
#define CHRONOS_TIME_END(field)                                                                    \
    do {                                                                                           \
        const auto end = timestamp();                                                              \
        if (chronos_time_##field != 0 && end >= chronos_time_##field)                              \
            timings.field += end - chronos_time_##field;                                           \
    } while (false)
#else
#define CHRONOS_TIME_BEGIN(field)                                                                  \
    do {                                                                                           \
    } while (false)
#define CHRONOS_TIME_END(field)                                                                    \
    do {                                                                                           \
    } while (false)
#endif
void crash_at(CrashStage stage) noexcept {
#ifdef CHRONOS_STORAGE_TEST_SEAM
    if (crash_active && static_cast<int>(crash_point) == static_cast<int>(stage))
        ::_exit(86);
#else
    (void)stage;
#endif
}
// Returns 0 (no fault), 1 (error), 2 (EINTR), or 3 (short write).
int injected(Point point) noexcept {
#ifdef CHRONOS_STORAGE_TEST_SEAM
    if (fault_active && static_cast<int>(fault_point) == static_cast<int>(point)) {
        if (fault_action == FaultAction::RepeatedInterrupts) {
            if (--fault_remaining == 0)
                fault_active = false;
            return 2;
        }
        fault_active = false;
        return static_cast<int>(fault_action) + 1;
    }
#else
    (void)point;
#endif
    return 0;
}
void fail_at(Point point) {
    if (injected(point) != 0) {
        errno = EIO;
        throw std::system_error(errno, std::generic_category(), "injected storage failure");
    }
}
constexpr const char *journal_name = "chronos-stor01.journal";
constexpr const char *manifest_name = "chronos-stor01.manifest";
constexpr const char *temporary_name = "chronos-stor01.manifest.tmp";
constexpr unsigned rename_noreplace = 1;
class Fd final {
  public:
    explicit Fd(int value = -1) noexcept : value_(value) {}
    ~Fd() noexcept {
        if (value_ >= 0)
            (void)::close(value_);
    }
    Fd(const Fd &) = delete;
    Fd &operator=(const Fd &) = delete;
    [[nodiscard]] int get() const noexcept { return value_; }
    void reset(int value) noexcept {
        if (value_ >= 0)
            (void)::close(value_);
        value_ = value;
    }
    void close_checked() {
        const int value = value_;
        value_ = -1;
        if (::close(value) < 0)
            throw std::system_error(errno, std::generic_category(), "close temporary manifest");
    }

  private:
    int value_;
};
[[noreturn]] void io_error(const char *operation) {
    throw std::system_error(errno, std::generic_category(), operation);
}
void write_all(int fd, std::span<const std::uint8_t> data, std::uint64_t offset, Point point) {
    std::size_t written = 0;
    while (written < data.size()) {
        const auto position = offset + written;
        const auto fault = injected(point);
        if (fault == 1) {
            errno = ENOSPC;
            io_error("injected pwrite failure");
        }
        if (fault == 2)
            continue; // simulated EINTR, before writing any bytes
        const auto amount = (fault == 3 || fault == 4)
                                ? std::min<std::size_t>(1, data.size() - written)
                                : data.size() - written;
        const auto n = ::pwrite(fd, data.data() + written, amount, static_cast<off_t>(position));
        if (n < 0) {
            if (errno == EINTR)
                continue;
            io_error("pwrite");
        }
        if (n == 0) {
            errno = EIO;
            io_error("pwrite returned zero");
        }
        written += static_cast<std::size_t>(n);
        if (fault == 4) {
            errno = ENOSPC;
            io_error("injected failure after partial write");
        }
    }
}
void sync_file(int fd, bool data_only, Point point) {
    int result;
    do {
        const auto fault = injected(point);
        if (fault != 0) {
            errno = fault == 2 ? EINTR : EIO;
            result = -1;
        } else {
            result = data_only ? ::fdatasync(fd) : ::fsync(fd);
        }
    } while (result < 0 && errno == EINTR);
    if (result < 0)
        io_error("file sync");
}
void put32(std::vector<std::uint8_t> &out, std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8)
        out.push_back(static_cast<std::uint8_t>(value >> shift));
}
void verify_prefix(int fd, std::span<const std::uint8_t> expected) {
    std::array<std::uint8_t, 4096> buffer{};
    std::size_t position = 0;
    while (position < expected.size()) {
        const auto wanted = std::min(buffer.size(), expected.size() - position);
        const auto count = ::pread(fd, buffer.data(), wanted, static_cast<off_t>(position));
        if (count < 0) {
            if (errno == EINTR)
                continue;
            io_error("read journal prefix");
        }
        if (count == 0)
            throw std::runtime_error("journal prefix truncated");
        const auto size = static_cast<std::size_t>(count);
        if (!std::equal(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(size),
                        expected.begin() + static_cast<std::ptrdiff_t>(position)))
            throw std::runtime_error("journal prefix changed");
        position += size;
    }
}

struct AppendPlan {
    std::vector<std::uint8_t> prepare;
    std::vector<std::uint8_t> terminal;
    std::vector<std::uint8_t> next_prefix;
    Boundary next;
    EncodedManifest manifest;
};

void validate_append_args(const Boundary &previous, std::span<const std::uint8_t> command,
                          std::span<const std::uint8_t> outcome, const Digest &candidate_state) {
    if (previous.lsn >= 128 || previous.generation == std::numeric_limits<std::uint64_t>::max() ||
        command.size() > max_record_size - record_overhead - 36 ||
        outcome.size() > max_record_size - record_overhead - 36 ||
        std::all_of(candidate_state.begin(), candidate_state.end(), [](auto v) { return v == 0; }))
        throw std::length_error("storage operation bounds");
}

AppendPlan prepare_append(const Identity &identity, const Boundary &previous,
                          std::span<const std::uint8_t> prefix, std::uint64_t size_limit,
                          std::span<const std::uint8_t> command,
                          std::span<const std::uint8_t> outcome, const Digest &candidate_state,
                          bool rejected) {
    const auto lsn = previous.lsn + 1;
    std::vector<std::uint8_t> prepare_payload;
    prepare_payload.reserve(36 + command.size());
    put32(prepare_payload, static_cast<std::uint32_t>(command.size()));
    prepare_payload.insert(prepare_payload.end(), command.begin(), command.end());
    prepare_payload.insert(prepare_payload.end(), candidate_state.begin(), candidate_state.end());
    auto prepare = encode_record({RecordKind::Prepare, lsn, std::move(prepare_payload)});
    const auto prepare_hash = sha256(prepare);
    std::vector<std::uint8_t> terminal_payload;
    terminal_payload.reserve(36 + outcome.size());
    terminal_payload.insert(terminal_payload.end(), prepare_hash.begin(), prepare_hash.end());
    put32(terminal_payload, static_cast<std::uint32_t>(outcome.size()));
    terminal_payload.insert(terminal_payload.end(), outcome.begin(), outcome.end());
    auto terminal = encode_record(
        {rejected ? RecordKind::Reject : RecordKind::Commit, lsn, std::move(terminal_payload)});
    if (prefix.size() > size_limit || prepare.size() + terminal.size() > size_limit - prefix.size())
        throw std::length_error("journal capacity");
    std::vector<std::uint8_t> next_prefix(prefix.begin(), prefix.end());
    next_prefix.reserve(prefix.size() + prepare.size() + terminal.size());
    next_prefix.insert(next_prefix.end(), prepare.begin(), prepare.end());
    next_prefix.insert(next_prefix.end(), terminal.begin(), terminal.end());
    const Boundary next{lsn, next_prefix.size(), previous.generation + 1, sha256(next_prefix)};
    CHRONOS_TIME_BEGIN(manifest_encode_ns);
    const auto manifest = encode_manifest({identity, next});
    CHRONOS_TIME_END(manifest_encode_ns);
    return {std::move(prepare), std::move(terminal), std::move(next_prefix), next, manifest};
}
} // namespace

#ifdef CHRONOS_STORAGE_TEST_SEAM
void set_fault_for_test(FaultPoint point, FaultAction action) noexcept {
    fault_point = point;
    fault_action = action;
    fault_remaining = action == FaultAction::RepeatedInterrupts ? 3U : 1U;
    fault_active = true;
}
void clear_fault_for_test() noexcept { fault_active = false; }
void set_crash_point_for_test(CrashPoint point) noexcept {
    crash_point = point;
    crash_active = true;
}
void set_preparation_hook_for_test(void (*hook)(void *), void *context) noexcept {
    preparation_hook = hook;
    preparation_hook_context = context;
}
void enable_timing_for_test(bool enabled) noexcept { timing_enabled = enabled; }
void reset_timing_for_test() noexcept { timings = {}; }
TimingForTest timing_for_test() noexcept { return timings; }
#endif

struct Writer::Impl {
    Fd directory;
    Fd journal;
    Identity identity;
    std::uint64_t size_limit;
    const std::thread::id owner_thread = std::this_thread::get_id();
    State current = State::Uninitialized;
    // TerminalPublished is visible while the append plan is still being destroyed.
    bool append_active = false;
    Boundary committed{};
    std::optional<FailureInfo> last_failure;
    std::vector<std::uint8_t> prefix;
    dev_t journal_device{};
    ino_t journal_inode{};
    dev_t manifest_device{};
    ino_t manifest_inode{};
    EncodedManifest confirmed_manifest{};
    std::filesystem::path directory_path;
    dev_t directory_device{};
    ino_t directory_inode{};

    Impl(const std::filesystem::path &path, const Identity &id, std::uint64_t limit)
        : directory(::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW)),
          journal(open_journal(directory.get(), id, limit)), identity(id), size_limit(limit),
          directory_path(path) {
        if (directory.get() < 0)
            io_error("open directory");
        struct stat directory_stat {};
        if (::fstat(directory.get(), &directory_stat) < 0)
            io_error("fstat directory");
        directory_device = directory_stat.st_dev;
        directory_inode = directory_stat.st_ino;
        const auto header = encode_header(identity);
        struct stat journal_stat {};
        if (::fstat(journal.get(), &journal_stat) < 0)
            io_error("fstat created journal");
        journal_device = journal_stat.st_dev;
        journal_inode = journal_stat.st_ino;
        prefix.assign(header.begin(), header.end());
        committed = Boundary{0, header.size(), 1, sha256(prefix)};
        const auto manifest = encode_manifest({identity, committed});
        try {
            write_all(journal.get(), prefix, 0, Point::HeaderWrite);
            sync_file(journal.get(), true, Point::HeaderSync);
            current = State::JournalSynced;
            publish(manifest, true);
            current = State::Ready;
        } catch (...) {
            current = State::FailedStop;
            throw;
        }
    }
    Impl(const std::filesystem::path &path, const Identity &id, ContinueClean approval,
         std::uint64_t limit)
        : directory(::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW)),
          identity(id), size_limit(limit), directory_path(path) {
        if (directory.get() < 0)
            io_error("open continuation directory");
        (void)encode_header(id);
        if (limit < header_size || limit > max_storage_size)
            throw std::invalid_argument("invalid storage size limit");
        struct stat ds {};
        if (::fstat(directory.get(), &ds) < 0)
            io_error("fstat continuation directory");
        if (!S_ISDIR(ds.st_mode) || ds.st_uid != ::geteuid() || (ds.st_mode & 0022) != 0)
            throw std::runtime_error("untrusted continuation directory");
        directory_device = ds.st_dev;
        directory_inode = ds.st_ino;
        crash_at(CrashStage::BeforeContinuationLock);
        if (::flock(directory.get(), LOCK_EX | LOCK_NB) < 0)
            io_error("exclusive continuation lock");
        struct stat temporary {};
        if (::fstatat(directory.get(), temporary_name, &temporary, AT_SYMLINK_NOFOLLOW) == 0)
            throw std::runtime_error("temporary manifest requires operator intervention");
        if (errno != ENOENT)
            io_error("inspect temporary manifest");
        const auto verified = detail::verify_locked(directory.get(), path, &identity);
        const auto &expected = approval.trusted_boundary;
        if (verified.status != ReopenStatus::Verified || verified.tail_bytes != 0 ||
            verified.boundary.lsn != expected.lsn || verified.boundary.offset != expected.offset ||
            verified.boundary.generation != expected.generation ||
            verified.boundary.prefix != expected.prefix || verified.boundary.offset > limit)
            throw std::runtime_error("continuation boundary is not exactly verified and clean");
        crash_at(CrashStage::AfterContinuationVerification);
        journal.reset(
            ::openat(directory.get(), journal_name, O_RDWR | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
        if (journal.get() < 0)
            io_error("open continuation journal");
        struct stat js {
        }, ms{};
        Fd active(::openat(directory.get(), manifest_name,
                           O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
        if (active.get() < 0 || ::fstat(journal.get(), &js) < 0 || ::fstat(active.get(), &ms) < 0)
            io_error("open continuation files");
        if (!S_ISREG(js.st_mode) || !S_ISREG(ms.st_mode) ||
            js.st_size != static_cast<off_t>(expected.offset) ||
            ms.st_size != static_cast<off_t>(manifest_size))
            throw std::runtime_error("continuation file type or length changed");
        journal_device = js.st_dev;
        journal_inode = js.st_ino;
        manifest_device = ms.st_dev;
        manifest_inode = ms.st_ino;
        confirmed_manifest = encode_manifest({identity, expected});
        verify_prefix(active.get(), confirmed_manifest);
        prefix.resize(static_cast<std::size_t>(expected.offset));
        std::size_t done = 0;
        while (done < prefix.size()) {
            const auto n = ::pread(journal.get(), prefix.data() + done, prefix.size() - done,
                                   static_cast<off_t>(done));
            if (n < 0 && errno == EINTR)
                continue;
            if (n <= 0) {
                if (n == 0)
                    errno = EIO;
                io_error("read continuation prefix");
            }
            done += static_cast<std::size_t>(n);
        }
        if (sha256(prefix) != expected.prefix)
            throw std::runtime_error("continuation prefix changed");
        committed = expected;
        check_paths(true);
        current = State::Ready;
    }
    void check_paths(bool include_manifest, bool verify_manifest = true) const {
        struct stat st {};
        if (::fstatat(AT_FDCWD, directory_path.c_str(), &st, AT_SYMLINK_NOFOLLOW) < 0)
            io_error("inspect directory path");
        if (!S_ISDIR(st.st_mode) || st.st_dev != directory_device || st.st_ino != directory_inode)
            throw std::runtime_error("directory path identity changed");
        if (::fstatat(directory.get(), journal_name, &st, AT_SYMLINK_NOFOLLOW) < 0)
            io_error("inspect journal path");
        if (!S_ISREG(st.st_mode) || st.st_dev != journal_device || st.st_ino != journal_inode)
            throw std::runtime_error("journal path identity changed");
        if (include_manifest) {
            if (::fstatat(directory.get(), manifest_name, &st, AT_SYMLINK_NOFOLLOW) < 0)
                io_error("inspect manifest path");
            if (!S_ISREG(st.st_mode) || st.st_dev != manifest_device || st.st_ino != manifest_inode)
                throw std::runtime_error("manifest path identity changed");
            if (verify_manifest) {
                Fd active(
                    ::openat(directory.get(), manifest_name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW));
                if (active.get() < 0)
                    io_error("open active manifest");
                struct stat opened {};
                if (::fstat(active.get(), &opened) < 0)
                    io_error("fstat active manifest");
                if (!S_ISREG(opened.st_mode) || opened.st_dev != manifest_device ||
                    opened.st_ino != manifest_inode ||
                    opened.st_size != static_cast<off_t>(manifest_size))
                    throw std::runtime_error("active manifest identity changed");
                verify_prefix(active.get(), confirmed_manifest);
            }
        }
    }
    static int open_journal(int dir, const Identity &id, std::uint64_t limit) {
        if (dir < 0)
            io_error("open directory");
        (void)encode_header(id); // validate before creating any file
        if (limit < header_size || limit > max_storage_size)
            throw std::invalid_argument("invalid storage size limit");
        struct stat st {};
        if (::fstat(dir, &st) < 0)
            io_error("fstat directory");
        if (!S_ISDIR(st.st_mode) || st.st_uid != ::geteuid() || (st.st_mode & 0022) != 0)
            throw std::runtime_error(
                "storage directory must be owned and not group/world writable");
        if (::flock(dir, LOCK_EX | LOCK_NB) < 0)
            io_error("exclusive directory lock");
        struct stat existing {};
        if (::fstatat(dir, manifest_name, &existing, AT_SYMLINK_NOFOLLOW) == 0)
            throw std::runtime_error("existing manifest requires inspection");
        if (errno != ENOENT)
            io_error("inspect existing manifest");
        if (::fstatat(dir, temporary_name, &existing, AT_SYMLINK_NOFOLLOW) == 0)
            throw std::runtime_error("existing temporary manifest requires inspection");
        if (errno != ENOENT)
            io_error("inspect existing temporary manifest");
        fail_at(Point::JournalCreate);
        const int fd =
            ::openat(dir, journal_name, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0)
            io_error("create journal");
        return fd;
    }
    void publish(const EncodedManifest &manifest, bool initial) {
        current = State::PublishingManifest;
        CHRONOS_TIME_BEGIN(manifest_create_ns);
        fail_at(Point::TemporaryCreate);
        Fd temporary(::openat(directory.get(), temporary_name,
                              O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600));
        if (temporary.get() < 0)
            io_error("create temporary manifest");
        CHRONOS_TIME_END(manifest_create_ns);
        CHRONOS_TIME_BEGIN(manifest_write_ns);
        write_all(temporary.get(), manifest, 0, Point::TemporaryWrite);
        CHRONOS_TIME_END(manifest_write_ns);
        CHRONOS_TIME_BEGIN(manifest_sync_ns);
        sync_file(temporary.get(), false, Point::TemporarySync);
        CHRONOS_TIME_END(manifest_sync_ns);
        struct stat prepared_manifest {};
        if (::fstat(temporary.get(), &prepared_manifest) < 0)
            io_error("fstat temporary manifest");
        check_paths(!initial);
        fail_at(Point::TemporaryClose);
        temporary.close_checked();
        crash_at(CrashStage::BeforeRename);
        CHRONOS_TIME_BEGIN(rename_ns);
        fail_at(Point::Rename);
        if (initial) {
#ifdef SYS_renameat2
            if (::syscall(SYS_renameat2, directory.get(), temporary_name, directory.get(),
                          manifest_name, rename_noreplace) < 0)
                io_error("publish initial manifest");
#else
            errno = ENOSYS;
            io_error("renameat2 unavailable");
#endif
        } else if (::renameat(directory.get(), temporary_name, directory.get(), manifest_name) <
                   0) {
            io_error("publish manifest");
        }
        CHRONOS_TIME_END(rename_ns);
        crash_at(CrashStage::AfterRename);
        CHRONOS_TIME_BEGIN(directory_sync_ns);
        sync_file(directory.get(), false, Point::DirectorySync);
        CHRONOS_TIME_END(directory_sync_ns);
        manifest_device = prepared_manifest.st_dev;
        manifest_inode = prepared_manifest.st_ino;
        check_paths(true, false);
        confirmed_manifest = manifest;
        crash_at(CrashStage::AfterDirectorySync);
    }
};

Writer::Writer(const std::filesystem::path &directory, const Identity &identity,
               std::uint64_t size_limit)
    : impl_(std::make_unique<Impl>(directory, identity, size_limit)) {}
Writer::Writer(const std::filesystem::path &directory, const Identity &identity,
               ContinueClean approval, std::uint64_t size_limit)
    : impl_(std::make_unique<Impl>(directory, identity, approval, size_limit)) {}
Writer::~Writer() noexcept = default;
State Writer::state() const noexcept { return impl_->current; }
Identity Writer::identity() const noexcept { return impl_->identity; }
std::vector<std::uint8_t> Writer::committed_copy() const {
    if (impl_->owner_thread != std::this_thread::get_id() || impl_->append_active ||
        (impl_->current != State::Ready && impl_->current != State::TerminalPublished))
        throw std::logic_error("committed copy requires an idle owner");
    return impl_->prefix;
}
Boundary Writer::boundary() const noexcept { return impl_->committed; }
std::optional<FailureInfo> Writer::failure() const noexcept { return impl_->last_failure; }

Boundary Writer::preview_append(std::span<const std::uint8_t> command,
                                std::span<const std::uint8_t> outcome,
                                const Digest &candidate_state, bool rejected) {
    auto &s = *impl_;
    if (s.owner_thread != std::this_thread::get_id())
        throw std::logic_error("storage writer requires creating thread");
    if (s.append_active || (s.current != State::Ready && s.current != State::TerminalPublished))
        throw std::logic_error("storage writer is not ready");
    validate_append_args(s.committed, command, outcome, candidate_state);
    struct Guard {
        Impl &state;
        State previous;
        ~Guard() noexcept {
            if (state.current == State::Preparing)
                state.current = previous;
        }
    } guard{s, s.current};
    s.current = State::Preparing;
    return prepare_append(s.identity, s.committed, s.prefix, s.size_limit, command, outcome,
                          candidate_state, rejected)
        .next;
}

Boundary Writer::append(std::span<const std::uint8_t> command,
                        std::span<const std::uint8_t> outcome, const Digest &candidate_state,
                        bool rejected) {
    auto &s = *impl_;
    if (s.owner_thread != std::this_thread::get_id())
        throw std::logic_error("storage writer requires creating thread");
    if (s.append_active || (s.current != State::Ready && s.current != State::TerminalPublished))
        throw std::logic_error("storage writer is not ready");
    validate_append_args(s.committed, command, outcome, candidate_state);
    struct PreparationGuard {
        Impl &state;
        State previous;
        ~PreparationGuard() noexcept {
            if (state.current == State::Preparing)
                state.current = previous;
            state.append_active = false;
        }
    } guard{s, s.current};
    s.append_active = true;
    s.current = State::Preparing;
#ifdef CHRONOS_STORAGE_TEST_SEAM
    if (preparation_hook) {
        const auto hook = preparation_hook;
        auto *context = preparation_hook_context;
        preparation_hook = nullptr;
        hook(context);
    }
#endif
    CHRONOS_TIME_BEGIN(encode_ns);
    auto plan = prepare_append(s.identity, s.committed, s.prefix, s.size_limit, command, outcome,
                               candidate_state, rejected);
    CHRONOS_TIME_END(encode_ns);
    try {
        s.check_paths(true);
        struct stat st {};
        if (::fstat(s.journal.get(), &st) < 0)
            io_error("fstat journal");
        if (st.st_size < 0 || static_cast<std::uint64_t>(st.st_size) != s.committed.offset)
            throw std::runtime_error("journal size changed");
        verify_prefix(s.journal.get(), s.prefix);
        s.current = State::Appending;
        crash_at(CrashStage::BeforeAppend);
        CHRONOS_TIME_BEGIN(append_ns);
        write_all(s.journal.get(), plan.prepare, s.committed.offset, Point::PrepareWrite);
        crash_at(CrashStage::AfterPrepare);
        write_all(s.journal.get(), plan.terminal, s.committed.offset + plan.prepare.size(),
                  Point::TerminalWrite);
        crash_at(CrashStage::AfterTerminal);
        CHRONOS_TIME_END(append_ns);
        CHRONOS_TIME_BEGIN(journal_sync_ns);
        sync_file(s.journal.get(), true, Point::JournalSync);
        CHRONOS_TIME_END(journal_sync_ns);
        s.current = State::JournalSynced;
        crash_at(CrashStage::AfterJournalSync);
        s.publish(plan.manifest, false);
        s.prefix.swap(plan.next_prefix);
        s.committed = plan.next;
        s.current = State::TerminalPublished;
        crash_at(CrashStage::AfterPublication);
    } catch (const std::system_error &error) {
        s.last_failure = FailureInfo{s.current, error.code().value()};
        s.current = State::FailedStop;
        throw;
    } catch (...) {
        s.last_failure = FailureInfo{s.current, 0};
        s.current = State::FailedStop;
        throw;
    }
    return plan.next;
}
} // namespace chronos::journal::posix_storage
