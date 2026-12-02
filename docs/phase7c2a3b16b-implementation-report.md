# Semantic journal replay implementation report

This experimental implementation reuses the file archival verifier and the restricted isolated exchange. It does not install recorder decisions, change the gateway, or publish a candidate. Gated and direct archives use separate recorder-prefix rules; both require the documented fresh configuration and independently supplied terminal anchor.

Regression tests construct actual file archives for both modes using the 12-operation fixture scenario, including two counterparties, FIFO, multi-level market fills, cancellation, report consumption, risk changes, session closure and a completed business rejection. Tests construct new trusted anchors for deliberately altered but structurally valid outcomes and canonical state; semantic replay must reject them. This demonstrates semantic divergence detection, not authentication of a modified archive. Wrong initial identity and terminal, read failure and interrupted-read retry are also exercised. Allocation-failure tests cover successive allocations during file verification and replay, requiring no partial result and unchanged files.

The named-field corruption test independently parses the documented canonical layout, changes a field, rebuilds the transaction and journal with a new caller-supplied terminal, and first requires the structural file verifier to accept it. Canonical-state comparison then rejects changed fill price and quantity, buyer/seller and order identities, FIFO metadata, resting remainder, position, risk limits, owner, report recipient/session, report sequence and contents, lifecycle, allocator high-water, and book price/aggregate. Separately re-encoded wrong risk and cancellation outcomes and a changed report-consumption request are rejected by outcome replay. An altered legacy continuation record with unchanged canonical state reaches and fails the distinct legacy comparison. The former report-recipient test changes the containing session identity; it does not simulate moving one report between otherwise identical session queues. These tests do not authenticate the newly supplied anchors.

| Failure boundary | Evidence and limits |
| --- | --- |
| Journal or manifest open, read, lock, terminal and snapshot verification | Semantic read-error and EINTR regression; existing file verifier tests cover snapshot faults, replacement, manifest reads and competing writers. Arbitrary kernel/device failures are not exhaustively simulated. |
| CHRTXN01 decoding and SHA | Decoder is allocation-free and `noexcept`; malformed operations and unsupported schema are rejected by the structural verifier. No fictitious decoder allocation failure is injected. |
| Fresh isolated exchange, allocator, operation preparation and execution | Allocation sweep walks successive allocations in a three-operation replay; isolated and live ID checks exercise allocator separation. The sweep covers reachable allocations but does not label every allocation site. |
| Canonical encoding and copied legacy evidence | The same allocation sweep covers execution and subsequent state/evidence copies; returned success fields remain empty and journal/manifest bytes unchanged after injected failures. |
| Outcome, canonical and legacy comparisons | Scalar/span comparisons do not allocate; semantic corruption tests exercise each distinct mismatch classification. No comparison-buffer allocation exists to inject. |
| Final result construction | Fixed fields are copied without allocation; final canonical encoding can allocate and is covered by the sweep. No post-construction allocation exists to inject. |
| Repeated verification | Failed read followed by successful verification and repeated successful replay pass. No mutable exchange handle is returned. |

The WSL Ubuntu 24.04 validation copy matched the intended checkout's `include`, `src`, and `tests` trees. Debug passed 329/329 (14.51 s), Release 329/329 (9.52 s), and ASan/UBSan 329/329 (44.44 s). The test sweep injects allocation failures sequentially and checks that files and success fields remain unchanged; the allocator isolation regression checks both a separate isolated exchange and live order-ID progression. Matching, simulation, recorded replay, CHROVIEW, CHRSTATE and the journal inspector demonstrations passed. The sanitizer and field-corruption cases use a 60-second test timeout because they create and verify 21 independent journal fixtures.

## Preliminary performance measurements

Optimized GCC 13.3.0, Linux 6.6.87.2 WSL2 on Intel i7-13620H. Command: build `chronos_canonical_transaction_probe` in Release, then run it with a new empty directory argument. Archive construction is outside the timed intervals. Each combined measurement includes file verification plus semantic replay, one warmup and ten samples; file-only measurements use one warmup and thirty samples. Values below are milliseconds, and min/max are dispersion rather than percentiles. Peak RSS is process-wide cumulative, not per workload. Concurrent system activity and WSL virtualization limit interpretation.

| Workload | Operations | Journal bytes | Canonical bytes summed | File only p50 | File + replay p50 (min–max) | Peak RSS KiB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Constant | 8 | 15,876 | 1,792 | 1.372 | 1.573 (1.528–1.834) | 3,712 |
| Constant | 32 | 63,108 | 7,168 | 5.468 | 6.144 (5.931–6.353) | 4,096 |
| Constant | 128 | 252,036 | 28,672 | 21.532 | 24.676 (23.902–26.718) | 4,780 |
| Trading | 8 | 44,212 | 8,776 | 3.704 | 4.609 (4.298–5.694) | 4,780 |
| Trading | 32 | 594,868 | 139,528 | 52.204 | 59.634 (58.574–67.764) | 6,272 |
| Trading | 128 | 6,821,812 | 1,668,616 | 630.844 | 709.277 (675.379–735.420) | 31,880 |

The trading sequence includes partial fills and multiple participants, followed by accepted submissions and capacity rejections. Ten samples do not support a useful p95 or p99 claim. No production recovery latency is implied.

## Stage audit

The Release `chronos_canonical_transaction_probe_instrumented` uses one warmup and ten samples for the complete semantic call; the existing independent file-only profile has 30 samples. Run with a new empty WSL-native directory. The timers below are non-overlapping, but independent medians must not be summed. `execution` includes `RestrictedReplay::apply`, whose candidate preparation internally clones, executes, captures and encodes state; those internal activities are not independently profiled. `canonical` measures the verifier's additional canonical encoding. `evidence` includes legacy evidence copying. File time includes extraction; its nested breakdown is reported separately by the existing probe. The initial timer measures construction only, not the separate initial digest check. Clocks and the scalar `operator new` counter perturb results; allocation totals omit aligned/external allocations and requested bytes are not retained peak memory.

| Profile | Operations | File p50 ms | Decode p50 ms | Execution p50 ms | Canonical p50 ms | Evidence p50 ms | Combined p50 ms (range) | Average allocations / requested bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | --- | --- |
| Constant | 8 | 1.322 | 0.157 | 0.015 | 0.005 | 0.002 | 1.572 (1.551–1.742) | 317 / 120,786 |
| Constant | 32 | 5.188 | 0.636 | 0.051 | 0.018 | 0.007 | 5.998 (5.900–6.549) | 1,205 / 479,394 |
| Constant | 128 | 21.101 | 2.578 | 0.218 | 0.081 | 0.029 | 24.156 (23.708–27.956) | 4,757 / 1,913,830 |
| Trading | 8 | 3.759 | 0.490 | 0.077 | 0.024 | 0.006 | 4.436 (4.270–5.512) | 681 / 408,290 |
| Trading | 32 | 50.917 | 6.768 | 1.024 | 0.414 | 0.079 | 59.384 (58.475–63.881) | 5,366 / 5,722,510 |
| Trading | 128 | 622.272 | 78.995 | 11.153 | 4.559 | 0.811 | 721.668 (676.196–765.507) | 44,637 / 69,120,600 |

For trading/128, outcome comparison p50 was 0.0067 ms, canonical comparison 0.0730 ms, legacy comparison 0.0713 ms, final result and state digest 0.1434 ms, and fresh exchange construction 0.0010 ms. The verified journal contained 6,821,812 bytes, with 1,668,616 bytes of canonical snapshots; cumulative process peak RSS was 32,128 KiB. The independently timed file-only verifier had p50 628.428 ms (595.933–708.567), including reopen scan 191.599 ms, in-memory scan 186.166 ms and envelope verification 246.353 ms. These explain the dominant costs in this run; they are not separate matching latency. The `scan_reads`, record-decode/CRC, and SHA measurements emitted by the probe are nested inside reopen scan, not additive stages. Workloads are two fixed profiles, not a complete independently varied workload matrix.

This is a restricted fresh-start verifier. It is not live crash recovery, durable authorization, authenticated session recovery, or exactly-once delivery. Additional explicitly re-signed gated corruptions, separate field-level report-recipient mutations, per-allocation-site labeling and independently varied performance workloads remain useful coverage extensions; unsimulated hardware failures and malicious uncooperative writers remain outside the proof.
