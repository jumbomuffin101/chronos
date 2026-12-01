# Clean continuation implementation report

The read-only reopen milestone was committed and pushed as `6793aa057ed2efcbd06bca10e340489d527df44d`. Its final review passed 306/306 tests in each Debug, Release and ASan/UBSan configuration. The continuation changes remain uncommitted. [The design](phase7c2a3b15-storage-continuation-design.md) specifies the operator-supplied trusted boundary, `RejectTail` policy, retained exclusive lock and storage-only trust limits.

The continuation path uses the same locked structural verifier as read-only inspection. It rejects any tail, stale temporary manifest, identity mismatch, mismatched exact boundary, malformed prefix, oversized journal, inaccessible files or conflicting writer. It retains old journal bytes and the original identity. Each next LSN and generation are derived from the verified terminal; the existing prepare/terminal, journal sync and manifest publication path is used. Failures during append enter sticky fail-stop. The caller must independently resolve an earlier ambiguous publication: neither a clean tail nor an on-disk manifest proves that a failed sync succeeded.

Tests cover clean empty, one and five-terminal continuation; old-prefix byte preservation; exclusive writer/inspector conflict; changed identity and anchor; tail and temporary-file rejection without mutation; LSN exhaustion; journal inode replacement after verification; and injected PREPARE, terminal, journal sync, temporary-file creation/write/sync/close, rename and directory-sync failures with sticky fail-stop and retained in-memory confirmed boundary. Ten controlled subprocess exits cover before locking, after verification, before append, after PREPARE, after terminal, after journal sync, before rename, after rename, after directory sync and after publication. The inspector observes the manifest-controlled old or new boundary, never promoting tail bytes. Process exits do not prove power-loss durability. The generic writer fault seam models selected syscall failures, not every close or device failure; no claim is made that all operations have dedicated injection hooks.

With `CHRONOS_ENABLE_STORAGE_EXPERIMENT=ON` and four CTest workers, the final full runs passed **314/314 Debug (2.51 s), 314/314 Release (2.17 s), and 314/314 ASan/UBSan (6.74 s)**. Added resumed-writer tests exercise short writes, interrupted writes and short verification reads. The matching CLI, five-command seed-42 simulation, 12-record replay verification, CHROVIEW comparison and CHRSTATE follow-on comparison passed. The inspector verified the 37-terminal resumed benchmark fixture at byte 4,942 with no tail. Gateway and protocol regressions were included in the full suites. Formatting and Git whitespace checks passed.

The finalization review reran the full suites against a WSL source tree checked byte-for-byte against the Windows checkout's `include`, `src`, and `tests` trees: **314/314 Debug (3.68 s), 314/314 Release (3.14 s), and 314/314 ASan/UBSan (9.60 s)**. The CLI, replay, snapshot and inspector demonstrations passed again. The caller-provided terminal is an assertion; these tests do not establish an independent durable trust anchor or resolve an ambiguous prior publication.

## Local performance

A single WSL2 Linux 6.6.87.2, WSL-native ext4, GCC 13.3 Release run used five warmups and 30 samples for exclusive reopen or tail rejection. Results include locking, full structural verification, identity checks and prefix readback. Each append is measured separately after opening an independently resumed writer, over five samples with an increasing prefix; five observations are insufficient for a tail-latency claim. Each appended 130 journal bytes and rewrote a 172-byte manifest, excluding filesystem metadata.

| Fixture | Reopen or rejection p50 / p95 | Resumed append p50 (range) |
| --- | --- | --- |
| Empty, 132 bytes | 50.69 / 87.12 µs | 15.91 ms (7.61–19.52) |
| One terminal, 262 bytes | 55.66 / 86.87 µs | 16.59 ms (8.02–18.83) |
| 32 terminals, 4,292 bytes | 194.01 / 222.72 µs | 16.68 ms (7.62–18.08) |
| Two large terminals, 1,048,966 bytes | 25.27 / 33.74 ms | 18.54 ms (13.46–27.73) |
| Complete 64-byte tail | 27.21 / 28.63 µs rejection | not attempted |
| Partial 7-byte tail | 26.18 / 29.23 µs rejection | not attempted |

The release probe creates fresh fixtures and verifies the boundary after resumed appends; run `build/release/chronos_storage_reopen_probe NEW_EMPTY_PRIVATE_DIRECTORY`. The read-only scan timings from the same run were p50 23.28 µs empty, 24.66 µs one terminal, 154.26 µs for 32 terminals and 26.10 ms for the large prefix. Timer granularity, page cache, allocation, scheduling, WSL virtualization and a single run limit comparison; these are not production trading latency measurements. Tail rejection includes exception handling. No separate identity-only timing or allocation count was measured for continuation. The large continuation retains one bounded prefix in addition to bounded scan buffers.

## Limitations

Independent anchor provenance and prior storage-failure resolution are caller/operator responsibilities, not enforced by authentication. `PreserveAndBranch`, destructive tail repair, append-resume after an unresolved ambiguity, durable recorder authorization, exchange reconstruction, global allocator reconciliation, live publication, durable private reports and exactly-once delivery are unsupported. Advisory locks and metadata checks cannot defeat a noncooperating actor racing syscalls. Hardware power-loss behavior and non-WSL filesystems have not been qualified.
