#include "chronos/exchange/prepared_handoff.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <new>
#include <vector>

namespace {
thread_local bool measuring = false;
thread_local std::uint64_t allocations = 0, bytes = 0;
} // namespace
void *operator new(std::size_t size) {
    if (measuring) {
        ++allocations;
        bytes += size;
    }
    if (auto *p = std::malloc(size ? size : 1))
        return p;
    throw std::bad_alloc{};
}
void operator delete(void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }

using Replay = chronos::exchange::RestrictedReplay;
using Handoff = chronos::exchange::PreparedHandoff;
using Clock = std::chrono::steady_clock;
Replay::Operation operation(Replay::Kind kind, std::initializer_list<std::uint64_t> args) {
    Replay::Operation result{kind};
    std::copy(args.begin(), args.end(), result.args.begin());
    return result;
}
int main() {
    const std::array trading{
        operation(Replay::Kind::Open, {1}),
        operation(Replay::Kind::Open, {2}),
        operation(Replay::Kind::Risk, {1, 100, 1000000, 10000000, 100, 10000, 1000, 1, 1}),
        operation(Replay::Kind::Submit, {1, 1, 1, 1, 1, 0, 100, 3}),
        operation(Replay::Kind::Submit, {2, 1, 1, 1, 1, 0, 100, 2}),
        operation(Replay::Kind::Submit, {1, 2, 2, 1, 1, 0, 101, 4}),
        operation(Replay::Kind::Submit, {2, 2, 2, 1, 0, 1, 0, 6}),
        operation(Replay::Kind::Cancel, {1, 3, 2}),
        operation(Replay::Kind::Consume, {1, 1}),
        operation(Replay::Kind::Open, {3}),
        operation(Replay::Kind::Close, {3}),
        operation(Replay::Kind::Cancel, {1, 4, 999})};
    for (int profile = 0; profile < 3; ++profile) {
        std::vector<Replay::Operation> operations;
        if (profile == 0)
            operations.assign(12, operation(Replay::Kind::Open, {1}));
        else if (profile == 1)
            operations.assign(trading.begin(), trading.end());
        else {
            operations.push_back(operation(Replay::Kind::Open, {1}));
            for (std::uint64_t i = 1; i <= 31; ++i)
                operations.push_back(operation(Replay::Kind::Submit, {1, i, i, 1, 0, 0, 99, 1}));
        }
        const char *workload = profile == 0 ? "constant" : profile == 1 ? "trading" : "growing";
        std::array<std::vector<std::int64_t>, 3> samples;
#ifdef CHRONOS_STORAGE_TEST_SEAM
        std::array<std::vector<std::uint64_t>, 11> stages;
#endif
        std::array<std::uint64_t, 3> total_allocations{}, total_bytes{};
        for (int run = 0; run < 31; ++run) {
            Replay::AuthorizationIdentity context{}, epoch{};
            context[0] = 1;
            epoch[0] = 2;
            Replay direct;
            Replay gated(Replay::InMemoryAuthorization{}, context);
            Handoff prepared(context, epoch);
#ifdef CHRONOS_STORAGE_TEST_SEAM
            prepared.enable_timing_for_test(true);
            std::array<std::uint64_t, 11> stage_total{};
#endif
            std::array<std::int64_t, 3> elapsed{};
            std::array<std::uint64_t, 3> count{}, requested{};
            for (const auto &op : operations) {
                const auto run_one = [&](std::size_t index, auto &owner) {
                    allocations = bytes = 0;
                    measuring = true;
                    const auto start = Clock::now();
                    const auto applied = owner.apply(op);
                    const auto finish = Clock::now();
                    measuring = false;
                    elapsed[index] +=
                        std::chrono::duration_cast<std::chrono::nanoseconds>(finish - start)
                            .count();
                    count[index] += allocations;
                    requested[index] += bytes;
                    return applied;
                };
                const auto a = run_one(0, direct);
                const auto b = run_one(1, gated);
                const auto c = run_one(2, prepared);
#ifdef CHRONOS_STORAGE_TEST_SEAM
                const auto t = prepared.timing_for_test();
                const std::array stage_values{t.clone,    t.execution,   t.continuation,
                                              t.legacy,   t.canonical,   t.record_holder,
                                              t.request,  t.binding,     t.envelope_nested,
                                              t.decision, t.installation};
                for (std::size_t i = 0; i < stages.size(); ++i)
                    stage_total[i] += stage_values[i];
#endif
                if (!a.committed || !b.committed || !c.committed || a.outcome != b.outcome ||
                    a.outcome != c.outcome || direct.canonical_state() != gated.canonical_state() ||
                    direct.canonical_state() != prepared.canonical_state())
                    return 1;
            }
            if (run > 0) {
                for (std::size_t i = 0; i < samples.size(); ++i) {
                    samples[i].push_back(elapsed[i]);
                    total_allocations[i] += count[i];
                    total_bytes[i] += requested[i];
                }
#ifdef CHRONOS_STORAGE_TEST_SEAM
                for (std::size_t i = 0; i < stages.size(); ++i)
                    stages[i].push_back(stage_total[i]);
#endif
            }
        }
        constexpr std::array modes{"direct", "gated", "prepared"};
        for (std::size_t i = 0; i < samples.size(); ++i) {
            std::sort(samples[i].begin(), samples[i].end());
            std::cout << "workload=" << workload << " mode=" << modes[i]
                      << " operations=" << operations.size() << " samples=" << samples[i].size()
                      << " p50_ns=" << samples[i][samples[i].size() / 2]
                      << " min_ns=" << samples[i].front() << " max_ns=" << samples[i].back()
                      << " mean_allocations=" << static_cast<double>(total_allocations[i]) / 30
                      << " mean_requested_bytes=" << static_cast<double>(total_bytes[i]) / 30
                      << '\n';
        }
#ifdef CHRONOS_STORAGE_TEST_SEAM
        constexpr std::array stage_names{
            "clone",   "execution", "continuation",    "legacy",   "canonical",   "record_holder",
            "request", "binding",   "envelope_nested", "decision", "installation"};
        for (std::size_t i = 0; i < stages.size(); ++i) {
            std::sort(stages[i].begin(), stages[i].end());
            std::cout << "workload=" << workload << " stage=" << stage_names[i]
                      << " samples=" << stages[i].size()
                      << " p50_ns=" << stages[i][stages[i].size() / 2]
                      << " min_ns=" << stages[i].front() << " max_ns=" << stages[i].back() << '\n';
        }
#endif
    }
}
