# Experimental prepared authority handoff

`PreparedHandoff` is an optional, synchronous, isolated-owner experiment in the Linux storage-experiment library. Its authority is an in-process simulation: it does no journal I/O, is not durable, cannot be attached to the gateway, and does not accept a caller-supplied decision. The wrapper privately owns the existing nonmovable `RestrictedReplay`; it uses the same isolated candidate cloning, Exchange execution, legacy encoder, canonical encoder and CHRAUTH3 encoder as the existing recorder. The public installed-evidence accessor is never called during preparation.

The original direct and in-memory gated `RestrictedReplay` paths remain available. Their shared CHRAUTH3 encoder was extracted without changing the format. The wrapper's initial recorder and epoch identities are explicit. It constructs a fresh private exchange with the existing limits and derives an initial simulated header boundary in memory. Subsequent simulated boundaries use the prior boundary and binding digest; these are not CHSTOR01 manifest boundaries, an independently trusted anchor, or evidence of storage synchronization. Resumed authority and caller-selected terminal expectations are unsupported.

## Lifecycle

```text
Idle/Installed/Refused/Unavailable -> Preparing
  clone private candidate -> execute -> encode state and legacy record
  -> encode original CHRAUTH3 -> encode CHRTXN01 -> bind prior simulated boundary
  -> preconstruct record, payload holder and next metadata -> Prepared
  -> AwaitingDecision -> simulated refusal / unavailable / failed-stop
                      -> validate owner, prepared-object identity and digest
                      -> Authorized -> no-throw swaps and scalar publication -> Installed
```

The prepared object is a stack-local, noncopyable aggregate owned by the wrapper's `apply` call. It owns the candidate, record holder, bound payload and next metadata. It is never returned; the only payload accessor exposes installed bytes read-only. Preparation and authority reentrancy are rejected using the recorder's state guard. A preparation exception restores Idle after temporary destruction; proven simulated refusal or unavailable leaves the installed state, sequence and simulated terminal unchanged. Simulated ambiguity, invalid decisions, wrong owner and replayed decisions enter sticky fail-stop. A separate test-only hook can observe immutable pre-install payload bytes and exercise reentrancy; it is not available in the ordinary library and runs before the decision.

The request, original legacy record, canonical state, resulting recorder-prefix hash, CHRTXN01 payload and simulated next terminal are all computed before presentation to the authority. `Binding` commits to the supplied journal/recorder identities, prior recorder and journal prefixes, sequence, previous terminal and next LSN. Its transcript is not itself a journal record. The simulated owner/one-shot decision checks the exact prepared object and digest before setting Authorized. No replay or reconstructed candidate supplies expected evidence.

After Authorized, the path performs pointer swaps, bounded index increment, fixed-size digest/boundary copies and enum assignment. It performs no explicit allocation, serialization, hashing, I/O, locking, callbacks or candidate execution. Compile-time checks cover the swap, assignment and destruction properties used here. The old exchange and temporary evidence are destroyed after publication with standard allocators; no external callback is installed by this path. This is an in-process exception-safety argument, not a guarantee against arbitrary replacement global allocation functions or process failure.

The operation and decision occur on the owner thread; foreign-thread access through owner-bound state accessors is rejected. Destruction is synchronous under normal C++ lifetime rules; asynchronous shutdown is not modeled. The test library supports simulated faults and a hook, but neither is a storage decision source.

Before POSIX integration, design a privately owned writer and an independently justified terminal expectation, persist or derive the prior-boundary binding under a versioned contract, classify every write/sync/rename ambiguity, and prove confirmed terminal identity before installation. Restart reconstruction, global allocator reconciliation, session/private-report recovery, authenticated clients and live publication remain separate work.
