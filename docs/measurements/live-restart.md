# Gateway restart measurements · 2026-12-19

[Raw observations](live-restart.csv) · [Probe](../../scripts/measure_live_restart.py)
· [Allocation and storage-stage measurements](handoff.md)

## Experiment

The M4 and M5 Release gateway executables had the same SHA-256 digest
`eff44ca57f4be504848c841c986a757b7bf1c7c52221bfc521feb92c0a4916b2`.
M4 was built independently from its verified 153-path source inventory.
M5 added browser integration and native tests. These binaries provide a
control for run-to-run variation. No new native execution path is being
attributed to M5.

Use Linux, Python 3.10+ and two Release executables with the storage
experiment enabled. To reproduce the same-code control with one checkout,
pass its gateway for both arguments. Use a fresh output filename.

```bash
gateway=build/release/chronos_gateway
python3 -B scripts/measure_live_restart.py "$gateway" "$gateway" > live-restart-local.csv
```

Environment was WSL2 Ubuntu 24.04, GCC 13.3.0, CMake 3.28.3, Intel Core
i7-13620H, 16 virtual CPUs and native Linux ext4. The probe alternates
binary order, discards sample 0 for each group and retains ten measured
samples per group. Every history uses fresh private storage. It opens a
session, submits 4 or 48 distinct zero-quantity limit orders, checks each
risk rejection and closes the session. It restarts the process, logs in,
retries the last request and closes again.

Raw timings use perf_counter_ns. New and retry measurements cover send to
complete receipt for one pre-encoded request. Resume covers process spawn
to receipt of the listening announcement, including verification and
reconstruction. Inspection, comparisons, setup and credential generation
are outside these intervals. This is a rejection and retry workload.
Accepted orders, partial fills and participant reports are covered by the
[recovery demonstration](../recovery-demo/README.md). The Python client
does not instrument C++ allocations. See the separate isolated handoff
probe for allocation counts and their scope.

## Observed distributions

Each cell gives minimum / median / maximum in milliseconds. The median
averages the two central observations.

| Requests | Build | Last new rejection | Resume | Identical retry |
| ---: | --- | --- | --- | --- |
| 4 | M4 | 5.093 / 6.549 / 10.879 | 1.390 / 2.695 / 3.787 | 0.066 / 0.124 / 0.231 |
| 4 | M5 | 5.875 / 8.126 / 18.097 | 1.346 / 2.823 / 3.840 | 0.049 / 0.129 / 0.291 |
| 48 | M4 | 5.633 / 8.287 / 11.444 | 3.592 / 7.517 / 10.947 | 0.052 / 0.143 / 0.235 |
| 48 | M5 | 4.632 / 8.537 / 11.676 | 3.618 / 6.412 / 8.917 | 0.077 / 0.120 / 0.211 |

The four-request journals grew from 2,244 to 2,896 bytes. The longer
journals grew from 18,304 to 18,956 bytes. Both grew by 652 bytes for
the second connect and disconnect. Every final LSN equalled the number of
requests plus four. No retry added a trade, allocated an order ID or
consumed another decision. All 44 histories including warmups matched
the corresponding replay digest and byte counts.

The largest increase in the median of the new rejection was 1.577 ms
on the short workload. Since the executable bytes match, differences
between labels cannot be attributed to a native binary change. Scheduling
and filesystem latency were uncontrolled. The longer history requires
checking more prefixes and reconstructing more retry records. These small
distributions do not support a latency guarantee or a release decision.
The prior isolated handoff timing variation still needs human review.
