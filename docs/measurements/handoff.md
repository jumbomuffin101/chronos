# Isolated handoff measurements · 2026-12-18

The instrumented probe compares four ways to execute the same history.
Direct execution, in-memory authorization, simulated handoff and fresh
POSIX handoff run in that order for each operation. The probe checks
commit status, outcome and canonical state after stopping the clock.

The [raw candidate samples](handoff-samples.csv) contain 1,080 observations.
The [comparison](handoff-comparison.csv) includes all six runs and seven
storage stages. Baseline runs 1, 4 and 5 used the M2 probe before raw export.
Candidate runs 2, 3 and 6 used the same libraries with raw export enabled.
The original probe emitted summaries only. See the [ledger](../autonomous-progress.md)
for source identities and validation.

## Reproduce

Run `python3 scripts/check_handoff_measurements.py` from the repository root
to verify the sample inventory, recompute candidate mode summaries and
check the results table. Baseline and individual stage timings are available
only as summaries. The check validates their coverage and ordering.

WSL2 Linux 6.6.87.2, ext4 on /dev/sdd, Core i7-13620H, 16 virtual CPUs,
GCC 13.3.0, CMake 3.28.3, Release, GoogleTest f8d7d77c. The source copy
was on Linux storage. Each invocation created fresh subdirectories and
wrote its log to the Windows workspace. Use a new empty directory per run.

~~~bash
cmake --preset release -DCHRONOS_ENABLE_STORAGE_EXPERIMENT=ON
cmake --build --preset release --target chronos_prepared_handoff_probe_instrumented -j 4
directory=$(mktemp -d /var/tmp/chronos-probe.XXXXXXXX)
build/release/tests/chronos_prepared_handoff_probe_instrumented "$directory" --raw
~~~

Omit the final flag for the original summary interface. Each workload
has one discarded warmup and 30 measured histories. Constant opens the same
session 12 times. Trading uses 12 operations including risk configuration,
multiple fills, cancellation, report consumption and rejection. Growing
opens one session and places 31 unit bids at 99.

Elapsed nanoseconds sum steady-clock durations of apply calls within one
history. Setup, directory creation, verification and raw output occur outside
those intervals. Timers inside apply contribute overhead. The probe reports
the 16th sorted observation as p50. Stage medians cannot be added to infer
a whole-history median. Allocations count intercepted scalar new calls and
requested bytes, excluding aligned and external allocators. Journal size is
the final committed offset and excludes the manifest and write amplification.

## Results

Values are POSIX p50 milliseconds per history in execution order within each
version. Counts and sizes are per history.

| Workload | Baseline | Candidate | Allocations | Journal bytes |
| --- | --- | --- | ---: | ---: |
| Constant | 143.25, 128.25, 115.50 | 122.72, 112.03, 125.35 | 420 | 23,748 |
| Trading | 131.51, 135.54, 146.23 | 144.02, 147.51, 194.94 | 829 | 78,372 |
| Growing | 507.25, 494.77, 468.98 | 505.57, 461.90, 691.22 | 4,871 | 584,900 |

Across all 558 histories including warmups, SHA-256 comparisons found one
journal and one manifest digest per workload. The measured file lengths
matched the reported offsets. Recomputing min, upper median, max, mean
allocation counts and mean requested bytes reproduced all candidate summaries
at the printed precision.

Trading's median of run p50s increased from 135.54 to 147.51 ms. Comparing
those two runs, journal sync increased from 40.82 to 44.53 ms, manifest sync
from 40.69 to 44.73 ms and directory sync from 34.32 to 37.17 ms. In run 6,
directory sync alone reached 60.40 ms for trading and 143.47 ms for growing.
The growing prepared in-memory path also rose from 38.16 ms in run 5 to
41.89 ms in run 6. These measurements locate substantial variation in sync
time. Host load and virtual disk scheduling were uncontrolled. The causal
effect of raw export remains unresolved and performance acceptance is open.
The workload excludes process restart, network delivery and power loss.
