#include "chronos/journal/inspection.hpp"
#include "chronos/journal/posix_storage.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <sys/resource.h>
#include <vector>

namespace {
thread_local bool count_allocations = false;
thread_local std::size_t allocations = 0;
thread_local std::size_t requested = 0;
} // namespace
void *operator new(std::size_t size) {
    if (count_allocations) {
        ++allocations;
        requested += size;
    }
    if (void *p = std::malloc(size ? size : 1))
        return p;
    throw std::bad_alloc{};
}
void operator delete(void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }

int main(int argc, char **argv) {
    namespace storage = chronos::journal::posix_storage;
    if (argc != 2) {
        std::cerr << "usage: posix_storage_probe EMPTY_PRIVATE_DIRECTORY\n";
        return 2;
    }
    storage::Identity id{};
    id.context[0] = 1;
    id.epoch[0] = 2;
    id.configuration[0] = 3;
    id.initial_state[0] = 4;
    storage::Writer writer(argv[1], id);
    const std::array<std::uint8_t, 120> command{};
    const std::array<std::uint8_t, 8> outcome{};
    storage::Digest candidate{};
    candidate[0] = 1;
    std::vector<long long> latency;
    latency.reserve(30);
#ifdef CHRONOS_STORAGE_TEST_SEAM
    std::vector<storage::TimingForTest> timings;
    timings.reserve(30);
    storage::enable_timing_for_test(true);
#endif
    std::size_t allocation_total = 0, bytes_total = 0;
    const auto initial = writer.boundary().offset;
    for (int n = 0; n < 35; ++n) {
        allocations = requested = 0;
#ifdef CHRONOS_STORAGE_TEST_SEAM
        storage::reset_timing_for_test();
#endif
        count_allocations = true;
        const auto begin = std::chrono::steady_clock::now();
        const auto result = writer.append(command, outcome, candidate, false);
        const auto end = std::chrono::steady_clock::now();
        count_allocations = false;
#ifdef CHRONOS_STORAGE_TEST_SEAM
        const auto measured_stages = storage::timing_for_test();
#endif
        if (result.lsn != static_cast<std::uint64_t>(n + 1))
            return 1;
        if (n >= 5) {
            latency.push_back(
                std::chrono::duration_cast<std::chrono::nanoseconds>(end - begin).count());
            allocation_total += allocations;
            bytes_total += requested;
#ifdef CHRONOS_STORAGE_TEST_SEAM
            timings.push_back(measured_stages);
#endif
        }
    }
    std::sort(latency.begin(), latency.end());
    struct rusage usage {};
    if (::getrusage(RUSAGE_SELF, &usage) != 0)
        return 1;
    std::cout << "samples=30 warmup=5 p50_ns=" << latency[15] << " p95_ns=" << latency[28]
              << " p99_descriptive_ns=" << latency[29] << " min_ns=" << latency.front()
              << " max_ns=" << latency.back()
              << " avg_allocations=" << static_cast<double>(allocation_total) / 30.0
              << " avg_requested_bytes=" << static_cast<double>(bytes_total) / 30.0
              << " journal_bytes_per_operation=" << (writer.boundary().offset - initial) / 35
              << " manifest_bytes=" << storage::manifest_size << " peak_rss_kib=" << usage.ru_maxrss
              << '\n';
#ifdef CHRONOS_STORAGE_TEST_SEAM
    const auto report_stage = [&](const char *name, auto member) {
        std::vector<std::uint64_t> values;
        values.reserve(timings.size());
        for (const auto &sample : timings)
            values.push_back(sample.*member);
        std::sort(values.begin(), values.end());
        std::cout << name << " p50_ns=" << values[15] << " p95_ns=" << values[28] << '\n';
    };
    report_stage("encode_and_prefix_hash", &storage::TimingForTest::encode_ns);
    report_stage("manifest_encode", &storage::TimingForTest::manifest_encode_ns);
    report_stage("append_pair", &storage::TimingForTest::append_ns);
    report_stage("journal_sync", &storage::TimingForTest::journal_sync_ns);
    report_stage("manifest_create", &storage::TimingForTest::manifest_create_ns);
    report_stage("manifest_write", &storage::TimingForTest::manifest_write_ns);
    report_stage("manifest_sync", &storage::TimingForTest::manifest_sync_ns);
    report_stage("manifest_rename", &storage::TimingForTest::rename_ns);
    report_stage("directory_sync", &storage::TimingForTest::directory_sync_ns);
    storage::enable_timing_for_test(false);
#endif
    std::vector<std::uint8_t> sample(832, 0x5a);
    std::vector<long long> sha_times, crc_times, encoding_times;
    sha_times.reserve(1000);
    crc_times.reserve(1000);
    encoding_times.reserve(1000);
    std::uint64_t checksum = 0;
    for (int n = -50; n < 1000; ++n) {
        sample[0] = static_cast<std::uint8_t>(n);
        auto start = std::chrono::steady_clock::now();
        const auto digest = chronos::journal::sha256(sample);
        auto after_sha = std::chrono::steady_clock::now();
        const auto crc = chronos::journal::crc32c(sample);
        auto after_crc = std::chrono::steady_clock::now();
        const auto record = storage::encode_record({storage::RecordKind::Prepare, 1, sample});
        auto after_encoding = std::chrono::steady_clock::now();
        checksum += digest[0] + crc + record.size();
        if (n >= 0) {
            sha_times.push_back(
                std::chrono::duration_cast<std::chrono::nanoseconds>(after_sha - start).count());
            crc_times.push_back(
                std::chrono::duration_cast<std::chrono::nanoseconds>(after_crc - after_sha)
                    .count());
            encoding_times.push_back(
                std::chrono::duration_cast<std::chrono::nanoseconds>(after_encoding - after_crc)
                    .count());
        }
    }
    for (auto *values : {&sha_times, &crc_times, &encoding_times})
        std::sort(values->begin(), values->end());
    std::cout << "microbench_bytes=832 samples=1000 sha_p50_ns=" << sha_times[500]
              << " sha_p95_ns=" << sha_times[950] << " crc_p50_ns=" << crc_times[500]
              << " crc_p95_ns=" << crc_times[950]
              << " record_encoding_p50_ns=" << encoding_times[500]
              << " record_encoding_p95_ns=" << encoding_times[950] << " checksum=" << checksum
              << '\n';
}
