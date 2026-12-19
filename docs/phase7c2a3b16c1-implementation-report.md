# Prepared handoff implementation report

The non-durable Phase 16c.1 handoff was committed as `5511200d1c7a6cbc37c0cab872e6278b38ecbe7a`; the cleanup-reentrancy guards were committed in `ed7f5f8`. At that committed boundary, it added an owner-held prepared transaction in the actual restricted isolated recorder path and reused the original CHRAUTH3 encoder. The mode has a private candidate, canonical bytes, legacy record, exact original request, CHRTXN01 payload and a simulated prior-boundary binding before its in-memory decision. It performs no POSIX journal operation during simulated authorization or installation.

Tests compare the pre-install payload with independently encoded installed evidence and the original gated recorder across the twelve-operation multi-counterparty fixture, checking every result and canonical state. The test archives installed bytes only afterward and verifies them with the existing isolated semantic verifier. Tests cover reentrant calls during preparation, simulated refusal, unavailable, ambiguous, invalid, wrong-owner and replayed decisions, sticky fail-stop, and allocation failures during preparation. These simulated faults are not POSIX writer failures or process-exit tests of durable authorization.

The simulated terminal is owner-held and derived in memory; it is not a filesystem terminal or an authenticated expectation. At the Phase 16c.1 commit boundary, real writer integration, per-syscall ambiguity testing, independently trusted anchors, crash recovery, and global-ID reconciliation were not implemented. The working tree subsequently acquired separate, uncommitted Phase 16c.2 POSIX changes; their presence must not be confused with the simulated handoff or treated as part of the Phase 16c.1 commit.

## Validation

The final WSL source passed Debug 337/337 (15.71 s), Release 337/337 (9.71 s), and ASan/UBSan 337/337 (43.00 s). The matching CLI, five-command seed-42 simulation, 12-record replay, CHROVIEW, CHRSTATE and journal-inspector demonstrations passed. Full suites include existing gateway/protocol and standalone storage fault/process-exit tests. Formatting and Windows/WSL source comparison passed. The new allocation sweep verifies unchanged state on preparation failures; a second test arms scalar allocation failure immediately before the simulated decision and observes no allocation during publication. This does not inject failure into every allocator implementation or simulate a process crash.

## Preliminary performance

`chronos_prepared_handoff_probe` runs each 12-operation history once as warmup and 30 measured times in a GCC 13.3 Release build on WSL2, Intel i7-13620H. Owner construction, operation setup and state comparisons are outside the timed command calls. Each run checks identical outcomes and canonical states in all three modes. Times below are sums for a twelve-operation history, not single-order latency. Scalar `operator new` counts and requested bytes exclude aligned/external allocations; they are not peak memory. The fixed trading history covers growing state, two price levels, same-price FIFO, multiple counterparties and a partial fill. Results depend on WSL scheduling and are not POSIX authorization or production latency.

| History | Mode | p50 (min–max), ms | Mean allocations | Mean requested bytes |
| --- | --- | ---: | ---: | ---: |
| Constant | Direct | 0.0221 (0.0169–0.0314) | 192 | 25,236 |
| Constant | Existing gated | 0.2661 (0.2486–0.3920) | 204 | 37,140 |
| Constant | Prepared | 0.9428 (0.8920–1.1503) | 276 | 82,260 |
| Trading | Direct | 0.1196 (0.0917–0.2044) | 601 | 139,020 |
| Trading | Existing gated | 0.9111 (0.8716–1.5223) | 613 | 178,236 |
| Trading | Prepared | 3.2000 (3.0971–5.4254) | 685 | 332,604 |

This probe measures complete command calls; it does not independently time cloning, execution, the individual encoders, decision handling or installation. It does not isolate each allocation site. The comparison identifies additional prepared-mode work but does not attribute its cost precisely; stage instrumentation and broader workload distributions remain follow-up work.

## Final decision and failure audit

The simulated decision now carries fixed-size facts derived from the actual owner-held identity, candidate evidence, binding and prior terminal. Before authorization the owner checks each fact, the aggregate digest, the exact prepared object and owner, and the one-shot consumed state. The test seam changes one field at a time: recorder context, configuration, initial state, allocator scope, sequence, previous and resulting recorder prefixes, request, legacy, state and payload digests, payload length, journal context and epoch, prior LSN, offset and prefix, and next LSN. Wrong owner, prior decision reuse and an already-consumed decision are separately exercised. Every case follows one successful transaction, then checks no second record, state, allocator continuation or terminal advancement and sticky fail-stop. The already-consumed case tests rejection of a consumed simulated decision; no public second-install API exists. Journal and recorder context are distinct decision fields even though the current format derives both from the same identity.

| Preparation stage | Injection and observed classification |
| --- | --- |
| Candidate clone and authoritative execution | Deterministic pre-stage `bad_alloc` injection plus successive actual global allocation failures. No candidate is published; canonical state includes unchanged private allocator high-water. |
| Continuation/legacy and canonical encoding | Pre-stage failures and global allocation sweep; original state and recorder prefix remain unchanged. The sweep does not identify every library-internal allocation by name. |
| Record-holder and request construction | Pre-stage failures and allocation sweep; no record slot or sequence advances. |
| CHRTXN01 and binding | Pre-binding failure plus allocation sweep across the real encoder and binding; no owner mutation. The two operations share a constructor, so the pre-stage seam does not distinguish their individual internal allocations. |
| Decision-session preparation | Pre-decision `bad_alloc` injection; the guard resets after cleanup without consuming a decision. |
| Publication | Scalar allocator armed immediately before the decision remains unconsumed through installation. A cleanup hook attempts reentrant mutation while a failed candidate is unwinding and is rejected while the guard remains active. Aligned/external allocators and arbitrary hardware failure are outside this test. |

Pre-stage injection deliberately simulates an exception at a named boundary; it is not described as proof that every allocation within that stage was exercised. The existing successive allocation sweep complements it. The simulated decision is generated inside the owner and has no external reusable decision interface. These tests do not validate storage authorization.

## Resumed cleanup-reentrancy audit

M1 found a separate input lifetime issue. During candidate cloning an allocation
callback could change the caller's Open participant from 1 to 2. Both isolated
entry points now copy the fixed-size operation before validation and cloning.
`SnapshotsCallerBeforeClone` compares direct, gated and prepared evidence and
canonical state against an unmodified reference. This assumes owner-thread use.

The resumed audit found that the state enum alone did not cover the entire call lifetime. On refusal or after successful publication, the enum could become `Refused` or `Installed` before temporary candidates and records were destroyed. A deallocation callback could then reenter the same owner before the outer call returned. The original `RestrictedReplay` direct path could likewise be reentered while preparing a candidate because its authorization state is not set to Preparing in direct mode. Nested work could mutate the authoritative owner during an outer operation.

Commit `ed7f5f8` added a separate call-lifetime guard to both `PreparedHandoff::apply` and `RestrictedReplay::apply`. Each guard is set before candidate preparation and is cleared only after later transaction temporaries have been destroyed. It rejects same-owner reentry during preparation, refusal cleanup and successful-publication cleanup without changing the durable/storage protocol. Regression tests arm deallocation hooks during refusal and successful publication, check that nested work is rejected, and verify the expected state, sequence and prefixes. A direct-mode allocation/deallocation hook exercises the earlier preparation window. The global-allocation hooks are test-only; arbitrary external allocator behavior remains outside the proof.

The 21 decision fault cases remain a loop within one test, not 21 separately registered CTest tests. They individually change the simulated decision field, check that no second record or state is published, and require sticky fail-stop. Preparation-stage fault tests and the global allocation sweep verify unchanged canonical state and prefixes; the 128-operation test checks every payload against the existing gated recorder. These are in-memory handoff guarantees and do not validate the separate POSIX integration.

The final settled-source rerun passed Release **356/356** (11.87 s), ASan/UBSan **356/356** (51.93 s), and Debug **356/356** (22.40 s). These historical counts cover the earlier mixed checkout, including the later uncommitted POSIX files already present when the audit resumed; they are not a new POSIX engineering audit. The earlier 341/341 results refer to the committed 16c.1 snapshot. Formatting, Git whitespace and byte-for-byte Windows/WSL source comparisons passed. No files were staged or committed by this resumed audit.

### Resumed in-memory stage measurement

The instrumented Release probe ran without a POSIX directory argument, so no POSIX authority was created. It used GCC 13.3, WSL2 Linux 6.6.87.2, one warmup and 30 samples. Times are sums over each history, not per-command latency. The scalar allocation counter omits aligned/external allocations; timer calls perturb execution. Setup and verification are outside measured calls.

| Profile | Operations | Direct p50 ms | Gated p50 ms | Prepared p50 ms (min–max) | Prepared mean allocations / requested bytes |
| --- | ---: | ---: | ---: | --- | --- |
| Constant | 12 | 0.0179 | 0.2103 | 0.7955 (0.7393–1.0012) | 276 / 82,260 |
| Trading | 12 | 0.0874 | 0.7302 | 2.6490 (2.5640–3.1069) | 685 / 332,604 |
| Growing book | 32 | 0.7881 | 5.8550 | 20.9304 (19.9214–26.8096) | 4,487 / 2,806,450 |

For the 12-operation trading history, the p50 stage sums were clone 0.0046 ms, execution 0.0090 ms, continuation capture 0.0103 ms, legacy encoding 0.0175 ms, canonical encoding 0.0274 ms, record holder 0.0012 ms, request and digest 0.3214 ms, binding 2.1441 ms, decision 0.0020 ms and installation 0.0005 ms. Envelope construction was 0.9498 ms nested inside binding; independent stage medians should not be added. The binding stage includes complete envelope construction, validation and hashing, and remains the dominant measured in-memory component in this run. These WSL figures do not establish production or POSIX storage latency.

The call-lifetime fixes were isolated from the separately scoped 16c.2 changes and committed in `ed7f5f85c523674c2fa73546852afe4c1bed6274`. The remaining mixed working tree must not be committed wholesale as a 16c.1-only change.

The independently exported staged tree was checked against all 335 staged Git blobs and its extracted WSL source was checked byte-for-byte against that archive. With the storage experiment enabled, its complete suites passed Debug 343/343 (16.81 s), Release 343/343 (8.82 s), and ASan/UBSan 343/343 (42.62 s); changed C++ files passed clang-format and the staged patch passed Git whitespace checks. These results are distinct from the 16c.2 mixed-tree tests. The commit tree is `e1dfa1a6a23b11e66c66a38a37705322db97c310`.

Final audit suites passed Debug 341/341 (15.59 s), Release 341/341 (9.91 s), and ASan/UBSan 341/341 (45.40 s). The 128-operation capacity test compares every payload and state against the existing gated recorder and checks the next operation leaves state unchanged.

## Instrumented stage profile

The opt-in `chronos_prepared_handoff_probe_instrumented` uses test-library-only monotonic clocks, 30 samples after warmup and the same WSL2/GCC 13.3 environment described above. Values are sums over a history; separate stage medians must not be summed, and `envelope` is nested inside `binding`. The timer calls perturb measurements and are absent from the production library. Request timing includes its digest; binding includes envelope construction, decoding, hashing and transcript construction. Evidence copies and some bookkeeping are outside named stages. Allocations are counted only for complete calls, using scalar `operator new` interception.

| Profile | Operations | Direct p50 ms | Gated p50 ms | Prepared p50 ms (range) | Prepared allocations / requested bytes |
| --- | ---: | ---: | ---: | --- | --- |
| Constant | 12 | 0.0259 | 0.2868 | 1.0113 (0.9202–2.0780) | 276 / 82,260 |
| Trading | 12 | 0.1390 | 0.9484 | 3.5403 (3.1919–5.7494) | 685 / 332,604 |
| Growing book | 32 | 0.9208 | 7.2326 | 26.1749 (24.7414–36.1795) | 4,487 / 2,806,450 |

For the trading history, stage p50 values were clone 0.0070 ms, execution 0.0149 ms, continuation capture 0.0144 ms, legacy encoding 0.0239 ms, canonical encoding 0.0379 ms, record-holder creation 0.0018 ms, CHRAUTH3 and request digest 0.4245 ms, complete binding 2.8400 ms, decision 0.0036 ms and installation 0.0008 ms. Envelope construction within binding was 1.2656 ms and must not be added again. The binding path performs full-envelope encoding and validation, a further decode and several hashes of growing evidence; the measured binding stage dominates this run and explains most of the observed difference from the existing gate. This is a test-instrumented observation, not an isolated cost for each hash or a POSIX latency claim. The fixed profiles do not exhaust latency distributions or production workloads.
