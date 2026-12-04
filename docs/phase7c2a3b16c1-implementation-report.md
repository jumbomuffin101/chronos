# Prepared handoff implementation report

The Phase 16c.1 handoff is a non-durable simulation, committed as `5511200d1c7a6cbc37c0cab872e6278b38ecbe7a`. It adds an owner-held prepared transaction in the actual restricted isolated recorder path and reuses the original CHRAUTH3 encoder. The new mode has a private candidate, canonical bytes, legacy record, exact original request, CHRTXN01 payload and a simulated prior-boundary binding before its in-memory decision. It performs no POSIX journal operation during authorization or installation.

Tests compare the pre-install payload with independently encoded installed evidence and the original gated recorder across the twelve-operation multi-counterparty fixture, checking every result and canonical state. The test archives installed bytes only afterward and verifies them with the existing isolated semantic verifier. Tests cover reentrant calls during preparation, simulated refusal, unavailable, ambiguous, invalid, wrong-owner and replayed decisions, sticky fail-stop, and allocation failures during preparation. These simulated faults are not POSIX writer failures or process-exit tests of durable authorization.

The simulated terminal is owner-held and derived in memory; it is not a filesystem terminal or an authenticated expectation. The wrapper cannot resume an existing journal. Real writer integration, per-syscall ambiguity testing, independently trusted anchors, crash recovery, and global-ID reconciliation are not implemented. A future authority must also address actual journal-byte offsets and journal prefix continuity; the simulated boundary is not a substitute.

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

Final audit suites passed Debug 341/341 (15.59 s), Release 341/341 (9.91 s), and ASan/UBSan 341/341 (45.40 s). The 128-operation capacity test compares every payload and state against the existing gated recorder and checks the next operation leaves state unchanged.

## Instrumented stage profile

The opt-in `chronos_prepared_handoff_probe_instrumented` uses test-library-only monotonic clocks, 30 samples after warmup and the same WSL2/GCC 13.3 environment described above. Values are sums over a history; separate stage medians must not be summed, and `envelope` is nested inside `binding`. The timer calls perturb measurements and are absent from the production library. Request timing includes its digest; binding includes envelope construction, decoding, hashing and transcript construction. Evidence copies and some bookkeeping are outside named stages. Allocations are counted only for complete calls, using scalar `operator new` interception.

| Profile | Operations | Direct p50 ms | Gated p50 ms | Prepared p50 ms (range) | Prepared allocations / requested bytes |
| --- | ---: | ---: | ---: | --- | --- |
| Constant | 12 | 0.0259 | 0.2868 | 1.0113 (0.9202–2.0780) | 276 / 82,260 |
| Trading | 12 | 0.1390 | 0.9484 | 3.5403 (3.1919–5.7494) | 685 / 332,604 |
| Growing book | 32 | 0.9208 | 7.2326 | 26.1749 (24.7414–36.1795) | 4,487 / 2,806,450 |

For the trading history, stage p50 values were clone 0.0070 ms, execution 0.0149 ms, continuation capture 0.0144 ms, legacy encoding 0.0239 ms, canonical encoding 0.0379 ms, record-holder creation 0.0018 ms, CHRAUTH3 and request digest 0.4245 ms, complete binding 2.8400 ms, decision 0.0036 ms and installation 0.0008 ms. Envelope construction within binding was 1.2656 ms and must not be added again. The binding path performs full-envelope encoding and validation, a further decode and several hashes of growing evidence; the measured binding stage dominates this run and explains most of the observed difference from the existing gate. This is a test-instrumented observation, not an isolated cost for each hash or a POSIX latency claim. The fixed profiles do not exhaust latency distributions or production workloads.

## Cleanup-reentrancy follow-up

The state enum alone did not cover the entire call lifetime: refusal or successful publication could make reentry appear permissible while transaction temporaries were still being destroyed. The direct recorder also lacked a call-lifetime guard during candidate preparation. Separate owner-held call guards now remain active until the candidate and record temporaries have been destroyed. Regression tests exercise refusal, successful publication, failed cleanup and direct-mode preparation and check that nested mutation is rejected while state and prefixes remain correct. These are in-memory guarantees; they do not implement storage authorization.
