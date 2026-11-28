# Storage-authority contract and allocator prerequisites

Status: design and test-only state-model prerequisites. No external authority, journal writer, manifest, filesystem synchronization, restart recovery or live publication is implemented. The existing isolated recorder's in-memory decision is a closed local computation, not an independent authority or a durable decision. A model in `tests/exchange` cannot authorize the recorder.

## Proposed authority and provenance

The owner/controller alone constructs and retains an authority capability for one owner lifetime. The capability and each pending-decision handle are noncopyable and nontransferable; callers and command inputs cannot construct a trusted receipt. An authority invocation receives one immutable, bounded request and may return only a typed terminal result. The owner accepts a result only through the exact authority object and one-shot pending handle it created for that request; it checks both provenance and all request bindings. A caller-supplied Boolean or matching digest is not authority provenance. Any adapter across process boundaries needs an independently specified authenticated channel and identity binding, neither of which exists here.

The intended order is prepare private candidate; capture actual outcome and canonical state; allocate and validate all bounded records and installation resources; submit exact bytes; authority establishes a terminal storage boundary; validate its authorization; install nonthrowingly; publish outputs. An externally committed decision must never be reclassified as an abort when installation or response is missing. No output or ID is exposed before installation.

## Request identity

A future versioned canonical format must use explicit fixed-width big-endian fields, checked lengths and reserved-zero validation, never pointers or C++ object bytes. The version-1 design binds: magic and format version; context identity and stream epoch; configuration digest and initial canonical-state digest; isolated operation index and previous committed-prefix digest; typed command kind and canonical arguments; authoritative outcome; candidate canonical-state digest and exact byte length; encoded record digest and exact byte length; and exact total request length. The request digest covers all these fields and the exact canonical record bytes, with the digest field omitted or zeroed according to a final fixed encoding. The authority must compare the immutable bytes or their collision-resistant digest against the bound request, not accept a caller assertion about them. Full candidate bytes remain privately owned until installation. Format and bound values are **proposed**, not an implemented wire format; initial-state and configuration identity must be validated against independently configured owner state.

The current `CHRAUTH2` in-memory request has a different concrete layout and a zero initial prefix; it is not this future format. Its sequence is an isolated operation index, not a journal LSN. A later storage contract must add a journal UUID/epoch, LSN, exact terminal offset, committed-prefix digest and manifest publication generation as separate, validated values. The terminal source must be independently trusted; hashing a stream and a self-supplied manifest does not authenticate either.

## Outcomes and fail-stop

| Decision | Effect |
| --- | --- |
| AuthorizedForExactCandidate | Verify authority provenance and every binding, then consume the one-shot capability and install. |
| RefusedBeforeExternalCommit | Discard candidate, publish no result and retain the previous prefix and sequence. |
| AmbiguousExternalCommit | Stop admission, retain diagnostic evidence and withhold outputs; never automatically retry or claim rollback. |
| InvalidDecision | Fail-stop; mismatched or stale authority, sequence, length, prefix or digest cannot install. |
| AuthorityUnavailable | Abort only when non-invocation or precommit refusal is proven; otherwise treat as ambiguous and fail-stop. |

`Ready → Preparing → AwaitingDecision → Authorized → Installed → Ready` is the successful path. Preparation failure returns to Ready before any external attempt. Refusal returns to Ready only on an explicit precommit guarantee. Ambiguity, invalid receipt or uncertainty enters terminal FailedStop. A verified decision is never downgraded to abort. An ordinary fresh object is not recovery: without persisted external identity and decision evidence it must not resume a previously ambiguous production stream. The test model's fresh object has no such persistence and makes no restart claim.

## Ownership, allocator and shutdown

The current restricted owner clones a private unsynchronized owner-thread allocator. A prepared ID and its high-water state remain in the private candidate until installation and cannot interfere with live IDs. In the live path, `AllocationRegistry` leases coordinate live exchange lifetimes and prevent shared/exclusive coexistence, while `OrderIdAllocator::Reservation` currently holds the synchronized allocator mutex for its reservation lifetime. An exclusive lease is not a durable allocator reservation or a process-restart boundary. Existing gateway owner shutdown releases its lease only when the owner is not frozen or dispatching.

Future durable live processing needs a dedicated exclusive reservation capability that freezes competing allocators and gateway admission across the pending decision, establishes lock order, retains the high-water candidate without publishing IDs, and reconciles every historical ID and persisted high-water before reopening admission. Never perform journal write or sync while holding the current global allocator mutex. Shutdown during an uncertain decision must retain the lease or fail closed under an explicit process/operator policy; release and restart require verified recovery. No production allocator locking changes in this milestone.

The current recorder is synchronous, owner-thread-only and has no external callback or shutdown method within `apply`; no concurrent decision-to-install interruption is supported. A future asynchronous authority requires a separately designed lifetime, cancellation, shutdown and destruction protocol. After an attempted decision, loss of authority cannot be assumed to mean refusal. No session or private-report recovery is implied.

## Remaining implementation and verification

Before integration: implement the owner-scoped authority interface and prove capability provenance; specify exact format and bounds; stage immutable candidate and all publication resources; implement no-throw install with fault injection; define cancellation and shutdown barriers; specify actual POSIX append/sync, manifest ordering and filesystem assumptions; verify torn tails and terminal identity; add restart admission gating, allocator reconciliation and candidate publication checks; and test crash/recovery and private-report isolation. Storage sync, authenticated reconnect and exactly-once delivery are not provided.
