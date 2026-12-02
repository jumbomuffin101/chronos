#include "chronos/journal/canonical_transaction.hpp"
#include "chronos/journal/inspection.hpp"
#include "chronos/journal/semantic_replay.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <new>
#include <stdexcept>
#include <sys/resource.h>

#ifdef CHRONOS_STORAGE_TEST_SEAM
namespace {
thread_local bool count_allocations = false;
thread_local std::uint64_t allocation_count = 0, allocation_bytes = 0;
} // namespace
void *operator new(std::size_t size) {
    if (count_allocations) {
        ++allocation_count;
        allocation_bytes += size;
    }
    if (void *p = std::malloc(size ? size : 1))
        return p;
    throw std::bad_alloc{};
}
void operator delete(void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void *operator new(std::size_t n, const std::nothrow_t &) noexcept {
    try {
        return ::operator new(n);
    } catch (...) {
        return nullptr;
    }
}
void operator delete(void *p, const std::nothrow_t &) noexcept { ::operator delete(p); }
#endif

namespace ct = chronos::journal::canonical_transaction;
namespace ps = chronos::journal::posix_storage;
using Replay = chronos::exchange::RestrictedReplay;
using Clock = std::chrono::steady_clock;

static void report(const char *name, std::vector<std::int64_t> samples) {
    std::sort(samples.begin(), samples.end());
    std::cout << ' ' << name << "_n=" << samples.size() << ' ' << name
              << "_p50_ns=" << samples[samples.size() / 2] << ' ' << name
              << "_min_ns=" << samples.front() << ' ' << name << "_max_ns=" << samples.back();
}
int main(int argc, char **argv) {
    if (argc != 2) {
        std::cerr << "usage: chronos_canonical_transaction_probe EMPTY_DIRECTORY\n";
        return 2;
    }
    for (const bool trading : {false, true}) {
        for (const std::size_t count : {std::size_t{8}, std::size_t{32}, std::size_t{128}}) {
            const auto path = std::filesystem::path(argv[1]) /
                              ((trading ? "trading-" : "constant-") + std::to_string(count));
            if (!std::filesystem::create_directory(path))
                throw std::runtime_error("fixture directory already exists");
            Replay::AuthorizationIdentity context{};
            context[0] = 1;
            Replay owner(Replay::InMemoryAuthorization{}, context);
            Replay::Operation open{Replay::Kind::Open};
            open.args[0] = 1;
            if (!owner.apply(open).committed)
                return 1;
            const auto first = owner.recorded_evidence(0);
            ps::Identity identity{};
            identity.context = context;
            identity.epoch[0] = 2;
            identity.configuration =
                chronos::journal::sha256(std::span(first.authorization_request).subspan(24, 40));
            std::copy_n(first.authorization_request.end() - 96, 32, identity.initial_state.begin());
            std::vector<std::int64_t> enc, dec, hash;
            std::size_t payload_bytes = 0;
            std::size_t canonical_bytes = 0;
            std::size_t request_bytes = 0;
            std::size_t accepted_submissions = 0;
            ps::Boundary terminal{};
            {
                ps::Writer writer(path, identity);
                for (std::size_t i = 0; i < count; ++i) {
                    if (i > 0) {
                        Replay::Operation op{Replay::Kind::Open};
                        op.args[0] = 1;
                        if (trading && i == 1) {
                            op.args[0] = 2;
                        } else if (trading && i == 2) {
                            op.args[0] = 3;
                        } else if (trading && i == 3) {
                            op.kind = Replay::Kind::Submit;
                            op.args = {1, 1, 1, 1, 1, 0, 100, 5};
                        } else if (trading && i == 4) {
                            op.kind = Replay::Kind::Submit;
                            op.args = {3, 1, 1, 1, 1, 0, 100, 2};
                        } else if (trading && i == 5) {
                            op.kind = Replay::Kind::Submit;
                            op.args = {2, 1, 1, 1, 0, 1, 0, 6};
                        } else if (trading) {
                            op.kind = Replay::Kind::Submit;
                            op.args = {1, i - 4, i - 4, 1, 0, 0, 99, 1};
                        }
                        const auto applied = owner.apply(op);
                        if (!applied.committed)
                            return 1;
                        if (trading && i >= 3 && i <= 5 && applied.outcome != 16)
                            return 1;
                        if (op.kind == Replay::Kind::Submit && applied.outcome == 16)
                            ++accepted_submissions;
                    }
                    const auto evidence = owner.recorded_evidence(i);
                    const auto a = Clock::now();
                    const auto bytes = ct::encode(identity, evidence);
                    const auto b = Clock::now();
                    const auto parsed = ct::decode(bytes);
                    const auto c = Clock::now();
                    const auto digest = chronos::journal::sha256(bytes);
                    const auto d = Clock::now();
                    if (parsed.status != ct::DecodeStatus::Valid)
                        return 1;
                    terminal = writer.append(
                        bytes, digest, chronos::journal::sha256(evidence.canonical_state), false);
                    payload_bytes += bytes.size();
                    canonical_bytes += evidence.canonical_state.size();
                    request_bytes += evidence.authorization_request.size();
                    enc.push_back(
                        std::chrono::duration_cast<std::chrono::nanoseconds>(b - a).count());
                    dec.push_back(
                        std::chrono::duration_cast<std::chrono::nanoseconds>(c - b).count());
                    hash.push_back(
                        std::chrono::duration_cast<std::chrono::nanoseconds>(d - c).count());
                }
            }
            const auto last = owner.recorded_evidence(count - 1);
            const ct::Expected expected{identity,
                                        terminal,
                                        1,
                                        count,
                                        true,
                                        first.previous_authorization_prefix,
                                        last.authorization_prefix};
            std::vector<std::int64_t> verify;
#ifdef CHRONOS_STORAGE_TEST_SEAM
            std::vector<ct::VerificationTiming> stages;
            std::vector<ps::ReopenTimingForTest> reopen_stages;
            std::uint64_t file_allocation_count = 0, file_allocation_bytes = 0;
            ct::enable_verification_timing_for_test(true);
            ps::enable_reopen_timing_for_test(true);
#endif
            for (int i = 0; i < 31; ++i) {
#ifdef CHRONOS_STORAGE_TEST_SEAM
                ct::reset_verification_timing_for_test();
                ps::reset_reopen_timing_for_test();
                allocation_count = 0;
                allocation_bytes = 0;
                count_allocations = true;
#endif
                const auto start = Clock::now();
                const auto result = ct::verify_files(path, expected);
                const auto end = Clock::now();
#ifdef CHRONOS_STORAGE_TEST_SEAM
                count_allocations = false;
#endif
                if (result.status != ct::FileStatus::Verified ||
                    result.transactions().size() != count)
                    return 1;
                if (i > 0)
                    verify.push_back(
                        std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count());
#ifdef CHRONOS_STORAGE_TEST_SEAM
                if (i > 0) {
                    stages.push_back(ct::verification_timing_for_test());
                    reopen_stages.push_back(ps::reopen_timing_for_test());
                    file_allocation_count += allocation_count;
                    file_allocation_bytes += allocation_bytes;
                }
#endif
            }
            std::vector<std::int64_t> semantic;
#ifdef CHRONOS_STORAGE_TEST_SEAM
            namespace sr = chronos::journal::semantic_replay;
            std::vector<sr::TimingForTest> semantic_stages;
            std::uint64_t semantic_allocations = 0, semantic_bytes = 0;
            sr::enable_timing_for_test(true);
#endif
            const auto expected_state = chronos::journal::sha256(owner.canonical_state());
            for (int i = 0; i < 11; ++i) {
#ifdef CHRONOS_STORAGE_TEST_SEAM
                allocation_count = 0;
                allocation_bytes = 0;
                count_allocations = true;
#endif
                const auto start = Clock::now();
                const auto result = chronos::journal::semantic_replay::verify(path, expected);
                const auto end = Clock::now();
#ifdef CHRONOS_STORAGE_TEST_SEAM
                count_allocations = false;
#endif
                if (result.status != chronos::journal::semantic_replay::Status::Verified ||
                    result.final_state != expected_state || result.operations != count)
                    return 1;
                if (i > 0) {
                    semantic.push_back(
                        std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count());
#ifdef CHRONOS_STORAGE_TEST_SEAM
                    semantic_stages.push_back(sr::timing_for_test());
                    semantic_allocations += allocation_count;
                    semantic_bytes += allocation_bytes;
#endif
                }
            }
            rusage rss{};
            if (::getrusage(RUSAGE_SELF, &rss) != 0)
                return 1;
            std::cout << "workload=" << (trading ? "trading" : "constant")
                      << " operations=" << count << " accepted_submissions=" << accepted_submissions
                      << " payload_bytes=" << payload_bytes << " journal_bytes=" << terminal.offset
                      << " canonical_snapshot_bytes=" << canonical_bytes
                      << " request_bytes=" << request_bytes << " peak_rss_kib=" << rss.ru_maxrss;
            report("encode", enc);
            report("decode", dec);
            report("hash", hash);
            report("file_verify", verify);
            report("file_and_semantic", semantic);
            std::cout << '\n';
#ifdef CHRONOS_STORAGE_TEST_SEAM
            const auto semantic_stage = [&](const char *name, auto member) {
                std::vector<std::int64_t> values;
                for (const auto &s : semantic_stages)
                    values.push_back(static_cast<std::int64_t>(s.*member));
                report(name, values);
            };
            semantic_stage("semantic_file", &sr::TimingForTest::file_ns);
            semantic_stage("semantic_initial", &sr::TimingForTest::initial_ns);
            semantic_stage("semantic_decode", &sr::TimingForTest::decode_ns);
            semantic_stage("semantic_execution", &sr::TimingForTest::execution_ns);
            semantic_stage("semantic_outcome", &sr::TimingForTest::outcome_ns);
            semantic_stage("semantic_canonical", &sr::TimingForTest::canonical_ns);
            semantic_stage("semantic_evidence", &sr::TimingForTest::evidence_ns);
            semantic_stage("semantic_comparison", &sr::TimingForTest::comparison_ns);
            semantic_stage("semantic_legacy_comparison", &sr::TimingForTest::legacy_comparison_ns);
            semantic_stage("semantic_result", &sr::TimingForTest::result_ns);
            std::cout << " semantic_avg_allocations="
                      << static_cast<double>(semantic_allocations) / 10
                      << " semantic_avg_requested_bytes="
                      << static_cast<double>(semantic_bytes) / 10 << '\n';
            sr::enable_timing_for_test(false);
            const auto stage = [&](const char *name, auto member) {
                std::vector<std::int64_t> values;
                for (const auto &s : stages)
                    values.push_back(static_cast<std::int64_t>(s.*member));
                report(name, values);
            };
            const auto reopen_stage = [&](const char *name, auto member) {
                std::vector<std::int64_t> values;
                for (const auto &s : reopen_stages)
                    values.push_back(static_cast<std::int64_t>(s.*member));
                report(name, values);
            };
            stage("open_lock", &ct::VerificationTiming::open_lock_ns);
            stage("reopen_scan", &ct::VerificationTiming::reopen_scan_ns);
            stage("snapshot_read", &ct::VerificationTiming::snapshot_read_ns);
            stage("buffer_scan", &ct::VerificationTiming::buffer_scan_ns);
            stage("envelope_verify", &ct::VerificationTiming::envelope_verify_ns);
            stage("metadata", &ct::VerificationTiming::metadata_ns);
            reopen_stage("scan_reads", &ps::ReopenTimingForTest::scan_reads_ns);
            reopen_stage("scan_decode_crc", &ps::ReopenTimingForTest::record_decode_crc_ns);
            reopen_stage("scan_sha", &ps::ReopenTimingForTest::digest_ns);
            std::cout << " file_avg_allocations="
                      << static_cast<double>(file_allocation_count) / 30.0
                      << " file_avg_requested_bytes="
                      << static_cast<double>(file_allocation_bytes) / 30.0;
            std::cout << '\n';
            ct::enable_verification_timing_for_test(false);
            ps::enable_reopen_timing_for_test(false);
#endif
        }
    }
}
