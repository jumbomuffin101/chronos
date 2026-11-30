# Read-only storage reopen implementation report

The preceding foundation was committed and pushed as `c9c6c441955b20c71227c699b4088c59c49b9b97`. Its review and 293-test matrix are recorded in [the foundation report](phase7c2a3b13-implementation-report.md). The new opt-in reopen verifier and inspector are standalone and read-only; [the reopen design](phase7c2a3b14-storage-reopen-design.md) describes the result, trust boundary, advisory locking, bounded scan, tail handling, and limitations. No exchange operation is authorized or applied.

## Validation

On the WSL-native validation copy, with `CHRONOS_ENABLE_STORAGE_EXPERIMENT=ON`, full CTest passed **304/304 Debug (2.83 s), 304/304 Release (1.95 s), and 304/304 ASan/UBSan (8.47 s)**, each with four CTest workers. The suites include storage fault tests, gateway and protocol regressions, and all eight child-process exit boundaries. Reopen is checked against each observed boundary. These process exits are not power-loss tests.

Final review added deterministic allocation-failure cleanup, in-place manifest modification, zero-length manifest and oversized sparse-journal cases. The allocation test injects `std::bad_alloc` at a record allocation and checks unchanged files and successful subsequent inspection; allocation failure propagates rather than returning a verified result. The full review rerun passed **306/306 Debug (1.83 s), 306/306 Release (2.09 s), and 306/306 ASan/UBSan (6.36 s)**. The same matching, simulation, replay, snapshot and inspector demonstrations passed again.

New coverage includes empty, single and multiple terminal histories; identity and epoch mismatches against expected values and between journal and manifest; invalid LSN, offsets, prefix digest, corrupted and incomplete committed records, oversized record lengths, unsupported format, missing files, read failure and EINTR; complete and partial tails and garbage; conflicting writer and concurrent replacement of both names; a large bounded prefix; and unchanged file bytes after inspection. Incremental SHA-256 is compared with the existing one-shot implementation over boundary sizes and different chunk sizes. Concurrent test hooks run only in the separately compiled test-seam library. Test seams simulate failures; they cannot prove every filesystem or device failure mode.

Release demonstrations: matching produced fills of 40 and 30 and remainder 30; seed-42 five-command liquidity sweep accepted five orders and produced four trades; replay verified 12 records. The snapshot demonstration reported a successful CHROVIEW comparison and a 9,348-byte CHRSTATE image with matching exact state and follow-on commands. The inspector verified LSN 32 at offset 4,292 with no tail and separately LSN 1 at offset 262 with seven opaque tail bytes. C++ formatting and SHA-256 comparison of all changed C++ and CMake files between tested WSL source and Windows checkout passed. Browser behavior did not change.

## Performance

Three runs on WSL2 Linux 6.6.87.2, WSL-native ext4 `/dev/sdd`, GCC 13.3 Release, each used five warmups and 30 measured calls per workload. Times below are p50/p95 microseconds; stage timing uses test-only monotonic-clock instrumentation and adds overhead. Independent percentiles cannot be summed. p99 for 30 samples is only descriptive; scheduling, caching, instrumentation and WSL virtualization limit reproducibility and prevent production claims.

| Workload | Bytes / tail | Run 1 p50/p95 | Run 2 p50/p95 | Run 3 p50/p95 |
| --- | --- | --- | --- | --- |
| Empty | 132 / 0 | 26.92 / 50.66 | 22.72 / 86.20 | 18.96 / 21.67 |
| One terminal | 262 / 0 | 35.09 / 67.40 | 35.54 / 41.47 | 25.72 / 41.27 |
| 32 terminals | 4,292 / 0 | 250.97 / 333.78 | 272.40 / 318.27 | 226.09 / 258.53 |
| Large, two terminals | 1,048,966 / 0 | 35,959 / 41,845 | 34,951 / 37,435 | 35,535 / 39,706 |
| Complete tail | 326 / 64 | 25.56 / 39.80 | 25.71 / 47.91 | 25.61 / 34.30 |
| Partial tail | 269 / 7 | 30.24 / 32.18 | 25.65 / 41.04 | 25.71 / 42.85 |

For the large prefix, p50 record decoding including CRC was 19.13–19.56 ms, SHA updates including prepare binding 15.12–15.66 ms, bounded record reads 0.28–0.37 ms, manifest read/validation 4.60–4.74 µs and header read/validation 3.94–4.12 µs. The open/lock/stat timer excludes final identity rechecks. In the 32-terminal case, corresponding p50 ranges were 72–86 µs decoding/CRC, 66–79 µs SHA and 52–63 µs reads. These observations identify scan CPU work as the dominant measured cost for the large fixture, not a production hardware prediction.

Ordinary allocation averages were 0 for empty, 4 / 204 requested bytes for one terminal and either tail, 128 / 6,528 bytes for 32 terminals, and 8 / about 2.10 MB for the large fixture. The latter reflects bounded record buffers and copies, not journal-sized persistent state. Cumulative process peak RSS was 7,392–7,520 KiB in the large runs; it is not an isolated per-call peak and excludes allocation categories outside the probe's ordinary-allocation counter.

Reproduce with an opt-in Release build, build target `chronos_reopen_probe_instrumented`, then run `build/release/tests/chronos_reopen_probe_instrumented NEW_EMPTY_PRIVATE_DIRECTORY` once per fresh WSL-native directory. The probe creates fixture files and leaves them for inspection; the verifier itself performs no file writes. Ordinary builds also provide `chronos_storage_reopen_probe` without stage hooks.

## Remaining limitations

The verifier does not authenticate storage, semantically validate opaque payloads, infer prior successful fsync or acknowledgment, or restore an exchange. A noncooperating actor can race or evade advisory locks and metadata checks. The 64 MiB upper bound was not filled in this run; a roughly 1 MiB prefix was measured. The active manifest may represent either side of an interrupted rename; tail bytes remain opaque and no repair or writer resume is implemented. Durable storage authorization, restart reconstruction, allocator reconciliation, session and report recovery, and power-loss qualification remain future work.
