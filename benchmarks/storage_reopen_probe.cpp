#include "chronos/journal/inspection.hpp"
#include "chronos/journal/posix_storage.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <new>
#include <sys/resource.h>
#include <vector>

namespace {
thread_local bool measuring = false;
thread_local std::size_t allocations = 0, allocated = 0;
} // namespace
void *operator new(std::size_t size) {
    if (measuring) {
        ++allocations;
        allocated += size;
    }
    if (auto *p = std::malloc(size ? size : 1))
        return p;
    throw std::bad_alloc{};
}
void operator delete(void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }

int main(int argc, char **argv) {
    namespace s = chronos::journal::posix_storage;
    if (argc != 2) {
        std::cerr << "usage: storage_reopen_probe EMPTY_PRIVATE_DIRECTORY\n";
        return 2;
    }
    const std::filesystem::path root(argv[1]);
    s::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    struct Scenario {
        const char *name;
        int count;
        std::size_t bytes;
        int tail;
    };
    for (const auto scenario :
         {Scenario{"empty", 0, 1, 0}, Scenario{"one", 1, 1, 0}, Scenario{"many", 32, 1, 0},
          Scenario{"large", 2, 512 * 1024, 0}, Scenario{"complete_tail", 1, 1, 1},
          Scenario{"partial_tail", 1, 1, 2}}) {
        const auto dir = root / scenario.name;
        if (!std::filesystem::create_directory(dir)) {
            std::cerr << "scenario directory exists\n";
            return 1;
        }
        {
            s::Writer writer(dir, id);
            std::vector<std::uint8_t> command(scenario.bytes, 0x5a);
            const std::array<std::uint8_t, 1> outcome{1};
            s::Digest state{};
            state[0] = 1;
            for (int i = 0; i < scenario.count; ++i)
                static_cast<void>(writer.append(command, outcome, state, false));
        }
        if (scenario.tail) {
            std::vector<std::uint8_t> payload(36);
            payload.back() = 1;
            auto bytes = s::encode_record({s::RecordKind::Prepare, 2, payload});
            if (scenario.tail == 2)
                bytes.resize(7);
            std::ofstream stream(dir / "chronos-stor01.journal", std::ios::binary | std::ios::app);
            stream.write(reinterpret_cast<const char *>(bytes.data()),
                         static_cast<std::streamsize>(bytes.size()));
            if (!stream)
                return 1;
        }
        std::vector<long long> samples;
        samples.reserve(30);
#ifdef CHRONOS_STORAGE_TEST_SEAM
        std::vector<s::ReopenTimingForTest> timings;
        timings.reserve(30);
        s::enable_reopen_timing_for_test(true);
#endif
        std::size_t total_allocs = 0, total_bytes = 0;
        std::uint64_t journal_bytes = 0, tail_bytes = 0;
        for (int i = -5; i < 30; ++i) {
            allocations = allocated = 0;
#ifdef CHRONOS_STORAGE_TEST_SEAM
            s::reset_reopen_timing_for_test();
#endif
            measuring = true;
            const auto start = std::chrono::steady_clock::now();
            const auto result = s::reopen_read_only(dir, &id);
            const auto end = std::chrono::steady_clock::now();
            measuring = false;
#ifdef CHRONOS_STORAGE_TEST_SEAM
            const auto stages = s::reopen_timing_for_test();
#endif
            if (result.status != s::ReopenStatus::Verified ||
                result.boundary.lsn != static_cast<std::uint64_t>(scenario.count))
                return 1;
            journal_bytes = result.journal_bytes;
            tail_bytes = result.tail_bytes;
            if (i >= 0) {
                samples.push_back(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count());
                total_allocs += allocations;
                total_bytes += allocated;
#ifdef CHRONOS_STORAGE_TEST_SEAM
                timings.push_back(stages);
#endif
            }
        }
        std::sort(samples.begin(), samples.end());
        rusage usage{};
        if (::getrusage(RUSAGE_SELF, &usage) != 0)
            return 1;
        std::cout << scenario.name << " n=30 p50_ns=" << samples[15] << " p95_ns=" << samples[28]
                  << " p99_descriptive_ns=" << samples[29] << " min_ns=" << samples.front()
                  << " max_ns=" << samples.back() << " journal_bytes=" << journal_bytes
                  << " tail_bytes=" << tail_bytes
                  << " avg_allocs=" << static_cast<double>(total_allocs) / 30.0
                  << " avg_requested=" << static_cast<double>(total_bytes) / 30.0
                  << " process_peak_rss_kib=" << usage.ru_maxrss << '\n';
#ifdef CHRONOS_STORAGE_TEST_SEAM
        const auto report = [&](const char *label, auto member) {
            std::vector<std::uint64_t> values;
            values.reserve(timings.size());
            for (const auto &sample : timings)
                values.push_back(sample.*member);
            std::sort(values.begin(), values.end());
            std::cout << "  " << label << " p50_ns=" << values[15] << " p95_ns=" << values[28]
                      << '\n';
        };
        report("open_lock_stat", &s::ReopenTimingForTest::open_lock_stat_ns);
        report("manifest_read_validate", &s::ReopenTimingForTest::manifest_ns);
        report("header_read_validate", &s::ReopenTimingForTest::header_ns);
        report("record_reads", &s::ReopenTimingForTest::scan_reads_ns);
        report("record_decode_crc", &s::ReopenTimingForTest::record_decode_crc_ns);
        report("sha256_updates", &s::ReopenTimingForTest::digest_ns);
        s::enable_reopen_timing_for_test(false);
#endif
        const auto reference = s::reopen_read_only(dir, &id);
        if (reference.status != s::ReopenStatus::Verified)
            return 1;
        std::vector<long long> continuation;
        continuation.reserve(30);
        for (int i = -5; i < 30; ++i) {
            const auto start = std::chrono::steady_clock::now();
            bool accepted = false;
            try {
                s::Writer writer(dir, id, s::ContinueClean{reference.boundary});
                accepted = true;
            } catch (const std::exception &) {
            }
            const auto end = std::chrono::steady_clock::now();
            if (accepted != (scenario.tail == 0))
                return 1;
            if (i >= 0)
                continuation.push_back(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count());
        }
        std::sort(continuation.begin(), continuation.end());
        std::cout << "  continuation_" << (scenario.tail ? "reject_tail" : "open")
                  << " n=30 p50_ns=" << continuation[15] << " p95_ns=" << continuation[28]
                  << " min_ns=" << continuation.front() << " max_ns=" << continuation.back()
                  << '\n';
        if (scenario.tail == 0) {
            auto boundary = reference.boundary;
            std::vector<long long> appends;
            for (int i = 0; i < 5; ++i) {
                s::Writer writer(dir, id, s::ContinueClean{boundary});
                const std::array<std::uint8_t, 1> data{1};
                s::Digest state{};
                state[0] = 1;
                const auto start = std::chrono::steady_clock::now();
                boundary = writer.append(data, data, state, false);
                const auto end = std::chrono::steady_clock::now();
                appends.push_back(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count());
            }
            std::sort(appends.begin(), appends.end());
            const auto after = s::reopen_read_only(dir, &id);
            if (after.status != s::ReopenStatus::Verified || after.boundary.lsn != boundary.lsn)
                return 1;
            std::cout << "  resumed_append n=5 p50_ns=" << appends[2]
                      << " min_ns=" << appends.front() << " max_ns=" << appends.back()
                      << " journal_bytes_each=130 manifest_bytes_each=172\n";
        }
    }
}
