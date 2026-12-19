# Fresh POSIX authority implementation report

This uncommitted experiment adds `PreparedHandoff::FreshPosix` for a newly created Linux journal. It retains the existing direct and in-memory modes and does not modify the live gateway or web applications. The owner uses the original prepared candidate and immutable CHRTXN01 evidence, previews the exact next terminal, synchronously invokes its privately owned writer, validates the confirmed boundary and only then installs through the existing nonthrowing publication path. `Writer::preview_append` is non-authorizing and uses the same record planner as `append`; it performs no filesystem I/O.

Targeted tests cover a twelve-operation multi-counterparty sequence with independent semantic replay of the actual journal, capacity exhaustion, prewrite allocation failure and retry, short writes and EINTR, partial-write failure, journal/manifest sync and rename failures, file replacement, reentrancy, and individual invalid decision fields. Failures after possible storage mutation are sticky and do not publish the candidate. Tests deliberately demonstrate that the visible journal can contain a committed terminal when an invalid decision prevents in-memory installation. Process-exit hooks cover the writer's eight append/publication points plus after confirmation, after installation and before return, followed by a fresh inspector subprocess. These tests do not reconstruct an exchange or simulate power loss.

The authoritative current-process genesis and returned terminal are not independently authenticated across restarts. No existing-journal authority attach, automatic tail repair, client acknowledgment recovery, live gateway mode or global allocator reconciliation is provided. A crash after confirmation can require operator-directed inspection and future recovery work; there is no exactly-once delivery claim.

## Source review and coverage audit

The current implementation is an **experimental fresh-journal path**, not a reviewed production durability or recovery facility. `PreparedHandoff` owns the restricted recorder, candidate and private writer. The writer's exclusive directory lock and fresh-file creation establish only a current-process genesis. The recorder builds the candidate, CHRAUTH3, canonical and legacy evidence, CHRTXN01 payload and binding before storage; these steps can allocate or throw while authoritative state is unchanged. The shared record planner then computes a non-authorizing terminal preview. The writer checks its held prior boundary and filesystem identities, constructs record/manifest buffers, appends PREPARE and COMMIT, syncs the journal, writes and syncs the temporary manifest, renames it, syncs the directory and checks path identity before reporting confirmation. Any failure once the writer enters its guarded I/O path is conservatively failed-stop; it can leave a visible terminal even though the candidate is not installed.

After the writer returns, the owner compares its returned and stored boundaries to the precomputed boundary, checks the preconstructed owner/prepared-object decision and fixed-size facts, then installs via pointer swaps and scalar updates. Production code performs no explicit allocation, hashing, serialization, I/O, lock acquisition or callback after confirmation. Standard destructors run after publication; the separate call-lifetime guard prevents nested same-owner mutation during cleanup. The M1 test seam arms scalar allocation failure immediately after confirmation and checks that installation returns with the fault still armed. The writer's internal syscall error is collapsed into the owner classification; the public owner interface does not expose the writer's detailed errno.

CHRTXN01 decoding validates the CHRAUTH3 context, configuration, initial-state digest, allocator-scope tag, sequence, request/legacy/state hashes and previous/resulting recorder prefixes. Binding also includes the caller-supplied journal context/epoch and previous terminal. The private writer is constructed from the same identity and its prior in-memory boundary is compared before append; the returned terminal is compared to the preview after append. This is an owner-controlled fresh-process chain, not independent authentication: the source of identity and genesis is the same process, and CHRTXN01 itself does not embed the preceding manifest boundary. The simulated test decision is created by the owner, rather than being a separately authenticated storage capability.

| Case | Existing evidence | Review assessment |
| --- | --- | --- |
| Fresh genesis, first and sequential commits | `FreshSequenceReplaysActualCommittedTransactions` | Implemented; full sequence and post-close structural/semantic replay pass in the reported mixed-tree suites. |
| FIFO, partial fills, multiple counterparties and business rejection | Same twelve-operation reference fixture | Implemented and compared to the existing in-memory recorder; this is not an independent exchange implementation. |
| Wrong owner, epoch, sequence, prefix, payload and candidate facts | `CommittedTerminalCanExistWithoutInstallation` | Decision-fact mutations after writer confirmation fail-stop with no installation. InconsistentWriterRefusesBeforeAppend separately perturbs the identity and prior generation read from the writer and compares both files byte for byte. |
| PREPARE/terminal writes, journal sync, manifest create/write/sync/close, rename, directory sync | `WriterFailuresAreStickyAndNeverInstallTheCandidate` | Injected failures fail-stop; directory-sync failure can leave a visible committed terminal. Arbitrary kernel and device failures remain untested. |
| Partial write, short write and EINTR | `InterruptedAndShortWritesRetryButPartialFailureStops`, `InterruptedSyncIsRetriedBeforeInstallation` | Covered for PREPARE write and the listed sync points; not every syscall/offset/action combination is injected through this integration. |
| Journal and manifest replacement | `ReplacedJournalOrManifestFailsStoppedWithoutInstallation` | Covered for path replacement before an operation; hostile concurrent mutation is not exhaustively modeled. |
| Capacity, prewrite allocation and reentrancy | `CapacityRefusalOccursBeforeStorageMutation`, `RecordCapacityPreservesConfirmedTerminal`, `PosixPreparationFailuresLeaveGenesisUnchanged`, `WriterPreparationRejectsReentrantMutation` | Covered in the fresh profile; storage failure and business rejection remain distinct. |
| Publication visibility and ambiguous installation | `CommittedTerminalCanExistWithoutInstallation`, process-exit hooks | No installed record after injected decision failure; a terminal may exist without installation. The POSIX capture hook checks the prior count and LSN and requires the pending payload accessor to throw. |
| Process exit after confirmation and around installation | `ProcessExitBoundariesLeaveOnlyInspectableManifestPrefix` | Forked inspector checks the visible manifest boundary at 11 exit points; it does not prove power-loss durability, actual in-memory recovery, or external response delivery. |
| Independent semantic replay | `FreshSequenceReplaysActualCommittedTransactions` | Fresh isolated verifier replays the file-extracted committed sequence using the controlled test's terminal anchor; not authenticated recovery. |

Remaining limits include arbitrary I/O fault timing and independently trusted restart anchors. No live gateway, session/report recovery, power-loss or exactly-once guarantee follows from these tests.

### Ownership and failure boundaries

```text
PreparedHandoff (one owner thread, transaction guard through cleanup)
  |-- RestrictedReplay -> installed state, record slots, recorder prefix
  |-- Prepared -> private candidate, original request, payload, binding
  |-- Decision -> owner, prepared object, prior and next terminal facts
  +-- Writer -> directory lock, file descriptors, committed prefix
        preview -> predicted boundary only
        append -> sync journal -> replace synced manifest -> sync directory
        confirm -> validate returned and held boundary -> consume decision
  install by swaps -> advance count and prefixes -> destroy temporaries -> return
```

The standalone writer previously permitted a nested append from destruction of
its plan after publication. The outer call returned LSN 1 with the writer already
at LSN 2. The append guard now covers disposal of the plan and rejects nested
preview and append. The state remains observable for inspection.

| M1 transition | Required observation | Regression |
| --- | --- | --- |
| Writer identity or previous generation differs before preview | Sticky invalid binding, both files unchanged | InconsistentWriterRefusesBeforeAppend |
| Writer throws during private planning | Retry requires ready or published state, same identity and same complete prior terminal | PrewriteWriterPreparationFailureAllowsRetry |
| Returned prefix differs or prior generation, next offset, generation or prefix fact differs | Sticky invalid binding with possible visible commit, no installed record | CommittedTerminalCanExistWithoutInstallation |
| Writer destroys buffers after publication | Nested append refused, one terminal | WriterRejectsAppendDuringPlanCleanup |
| Confirmation through return | Scalar allocation trap remains armed | PosixPreparationFailuresLeaveGenesisUnchanged |

| Stage | Owner and failure boundary | Authoritative effect |
| --- | --- | --- |
| Candidate, evidence, CHRTXN01 and terminal preview | The handoff owns all temporary buffers and the private candidate. Preparation can allocate, throw or encounter the test-only reentrancy hook; preview does no I/O. | A refusal before writer I/O leaves installed state, record prefix and existing storage terminal unchanged. |
| Append and manifest publication | The private, creating-thread writer checks its current boundary and path identities, then writes and syncs the journal and publishes and syncs the manifest. Syscalls and planning can fail; partial writes and interrupted syscalls require the writer's retry logic. | Once its guarded I/O path begins, errors are classified conservatively as ambiguous and sticky fail-stop, even if the terminal is visible; no candidate is installed. A business rejection is instead an authorized committed operation with a rejected outcome. |
| Confirmation, decision and installation | The owner compares confirmed boundaries and fixed decision facts with its prepared object. After confirmation production publication uses fixed comparisons, nothrow pointer swaps and scalar assignments; it does not re-execute the candidate. The active-call guard extends through temporary destruction. | A mismatch is sticky fail-stop without installation, although storage may already be committed. A successful installation publishes the candidate and record together in this single-owner process. |

Writer destruction closes owned descriptors and releases its directory lock through RAII; ordinary descriptor-close errors in destructors are not surfaced, and destruction does not recover or reconcile an uncertain decision. The lock and file-identity checks are local cooperation and replacement defenses, not a protection against arbitrary hostile filesystem modification. The selected filesystem, kernel and storage stack must actually honor successful sync calls; the process-exit tests cannot establish their power-loss behavior.

The historical pre-M1 mixed-tree WSL full-suite rerun passed Debug 356/356 (21.56 s), Release 356/356 (11.17 s), and ASan/UBSan 356/356 (51.44 s). A separate focused Release rerun passed 11/11 `PosixAuthority` tests (1.93 s). These results are for the uncommitted mixed source, not the independently validated 16c.1-only commit. The tests compare bytes captured by a test-only hook before the decision with the installed bytes and the actual committed journal payloads, then independently replay all operations. The process-exit test uses a fresh inspector subprocess. Crashes after installation and immediately before return occur at adjacent test points; the surviving journal does not prove what happened to in-memory state or an outward response. The existing in-memory allocation guard covers the shared nonthrowing publication path, and a POSIX allocation sweep verifies that failures during preparation leave genesis files and private state unchanged; no fault is artificially thrown inside a `noexcept` publication.

## Preliminary four-mode benchmark

An instrumented GCC 13.3 Release run on WSL2 Linux 6.6.87.2, Intel i7-13620H, used native ext4 (`/dev/sdd`). Run `chronos_prepared_handoff_probe_instrumented EMPTY_DIRECTORY` with a fresh WSL-native directory. Each profile has one warmup and 30 samples; each sample is the sum of the listed command calls. Fresh owner and journal creation, verification and input setup are outside timing. Each operation checks that all four modes produce identical outcomes and canonical states. Scalar allocation counts omit aligned/external allocations, requested bytes are cumulative rather than retained memory, and journal bytes are terminal file sizes rather than total physical I/O. Timing hooks perturb execution; no production or end-to-end network latency is implied.

| Workload | Operations | Direct p50 ms | Gated p50 ms | Prepared p50 ms | POSIX p50 ms (min–max) | POSIX allocations / requested bytes | Journal bytes |
| --- | ---: | ---: | ---: | ---: | --- | --- | ---: |
| Constant | 12 | 0.114 | 0.493 | 1.750 | 80.763 (49.407–88.271) | 420 / 748,500 | 23,748 |
| Trading | 12 | 0.379 | 1.725 | 5.829 | 92.692 (84.417–104.174) | 829 / 2,054,080 | 78,372 |
| Growing book | 32 | 2.096 | 10.496 | 38.165 | 378.118 (299.155–416.986) | 4,871 / 31,382,300 | 584,900 |

For the 12-operation trading profile, POSIX handoff p50 stage sums were clone 0.0166 ms, execution 0.0279 ms, continuation 0.0267 ms, legacy 0.0405 ms, canonical 0.0764 ms, request plus digest 0.6907 ms, binding 4.5987 ms, decision 0.0098 ms and installation 0.0020 ms. The envelope encoder's 2.0217 ms is nested within binding. Writer stage p50 sums were record planning 5.7646 ms, record writes 0.2738 ms, journal sync 26.1586 ms, manifest write 0.2547 ms, manifest file sync 24.1397 ms, rename 0.8013 ms and directory sync 20.6226 ms. These separately computed medians cannot be summed as one observed run. Writer planning timing excludes the additional prewrite preview; filesystem checks, preview and other bookkeeping are not isolated. The sync measurements identify substantial cost in this environment but do not prove a power-loss guarantee or predict production hardware.

## Audit rerun

The same instrumented benchmark was rerun against the reviewed mixed source on WSL-native ext4 (`/dev/sdd`), using one warmup and 30 samples per profile. Setup and verification were outside timing. Values are milliseconds per whole history, not per order; ranges are the minimum and maximum of 30 samples. The POSIX allocation counts are mean scalar allocations and requested bytes across each history.

| Profile | Operations | Direct p50 | Gated p50 | Prepared p50 | POSIX p50 (range) | POSIX allocations / requested bytes | Journal bytes |
| --- | ---: | ---: | ---: | ---: | --- | --- | ---: |
| Constant | 12 | 0.119 | 0.478 | 1.697 | 78.370 (51.333–84.130) | 420 / 748,500 | 23,748 |
| Trading | 12 | 0.359 | 1.621 | 5.629 | 87.678 (56.775–94.794) | 829 / 2,054,080 | 78,372 |
| Growing | 32 | 2.063 | 10.360 | 37.062 | 351.756 (302.590–415.077) | 4,871 / 31,382,300 | 584,900 |

For trading, the POSIX p50 stage sums were binding 4.458 ms, writer planning 5.684 ms, journal sync 24.550 ms, manifest sync 22.694 ms, directory sync 19.781 ms, decision 0.0083 ms and installation 0.0019 ms. Independent stage medians are not additive; preview and bookkeeping are not fully isolated, and the timing hooks affect measurements. The benchmark checks equivalent outcomes and canonical state; it does not prove crash durability. Raw output is retained at `/home/aryanr/chronos-review10/r16c2-review-benchmark.log` in the development environment.
