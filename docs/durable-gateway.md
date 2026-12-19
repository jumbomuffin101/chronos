# Durable loopback gateway v4

This opt-in Linux experiment is approved for local implementation and testing.
The default gateway, dashboard, adapter and example CLI client use
[v3](phase5-protocol-spec.md). See the [v4 terminal walkthrough](recovery-demo/README.md).
A v3 client cannot authenticate to v4. Only use disposable simulation data
on a trusted local machine. The transport sends bearer credentials in clear
on loopback. Anyone who can observe them can impersonate the principal.
There is no server authentication, credential rotation or public deployment mode.

## Start and inspect

Use the storage-enabled Release preset from AGENTS.md. In Bash on a native
Linux filesystem, create independent empty directories and provision a
private credential file. Use the same shell for all commands.

```bash
umask 077
root=$(mktemp -d)
mkdir "$root/journal" "$root/trust"
python3 -c 'import secrets
for i in (1,2):
    print(i, secrets.token_hex(32))' > "$root/keys"
paths=("$root/journal" "$root/trust" "$root/keys")
gateway=./build/release/chronos_gateway
"$gateway" --create "${paths[@]}" 0
```

Record the printed epoch and loopback port. Stop with Ctrl+C, check exit
status and inspect while stopped. Supply the original paths.

```bash
"$gateway" --inspect "${paths[@]}"
```

Verify the epoch, last log sequence number (LSN), order ID high-water,
trade count and state digest against independently retained expectations.
Inspect uses shared locks and a private replay allocator. It cannot grant
write authority. Resolve any unknown outcome before the next command.

```bash
"$gateway" --resume "${paths[@]}" 0
```

Resume is the operator's assertion that the separate trust directory is
current and all prior storage ambiguity has been resolved. Retain that
directory independently of any journal rollback. A coordinated rollback of
both directories across a process restart is undetectable. Use owner-controlled
directories with stable paths, cooperative locking and no concurrent file
edits. Both must be distinct, outside each other and owned by the caller
with no group or world write permission. Keep the credential file outside
both directories, mode 0600, one link, at most 2048 bytes. Each line contains
a nonzero decimal uint64 principal, a single space and a unique 64-digit
hex token from a secure random generator. Provision 1 to 16 unique principals.
Neither token bytes nor Hello frames are journal commands.

## Client reconciliation

Use big-endian fields and the [v3 frame layout](phase5-protocol-spec.md)
with version byte 4. The C++ Client accepts WireMode::Durable as the fourth
constructor argument. Route interleaved frames by type and request ID.

1. Send Hello with 8 bytes of principal, 16 raw epoch bytes and 32 raw
   token bytes. HelloAck returns the stable principal as uint64. Error 13
   closes the connection on stale epoch, bad credentials or an already
   connected principal. Idle connections time out after five seconds.
2. Assign a unique nonzero request ID across submit and cancel per principal
   and epoch. Retain the exact frame until resolved. OrderAck always carries
   client order ID, one exchange result byte (0 for acceptance) and eight
   reserved zero bytes. Execution carries the actual command and report
   sequences. An identical retry returns the stored OrderAck, including
   business rejections. Conflicting reuse returns error 14. A protocol
   error or an ingress refusal is outside the business result cache.
3. On a lost response reconnect to the same verified epoch and retry the
   same request. Never infer cancellation from EOF. Resting orders, risk,
   pending reports and retry records survive transport loss. Submit an
   explicit cancellation to remove an open order.
4. Deduplicate Execution by epoch, principal and report sequence. Record
   receipt locally before sending ReportAck (type 24, uint64 report
   sequence). The gateway echoes ReportAck after installing the dequeue.
   Only one report is outstanding per principal. Repeating the last confirmed
   sequence is harmless. A premature or unrelated sequence gets error 6.
   Report sequences are global and can skip other principals' reports.
5. Subscribe again after every login. Start with a fresh MarketData snapshot.
   Check subsequent sequence continuity per symbol. On a gap or unexpected
   sequence, discard the local view and resubscribe. A socket write records
   a delivery attempt only. The feed retains at most 32 events per subscription.

## Storage and failure boundaries

The CHRLIV04 profile uses the experimental POSIX envelope. Its separate
188-byte live.anchor contains eight magic bytes, the genesis order ID
high-water and a 172-byte manifest. Configuration binds allocator scope 2,
capacities, genesis, default risk and the provisioned principal/token digest
table. Scope 1 [isolated restart](restart-preflight.md) remains separate.
Creation uses a random context and epoch. Never promote a standalone journal
or derive replacement trust data from a journal.

Each PREPARE contains the exact prior anchor, operation, principal, operation
fields and resulting state digest. Operations 1 to 8 are connect, disconnect,
trade request, report acknowledgment, subscription change, feed delivery,
risk configuration and kill switch. COMMIT binds the PREPARE hash and one
result byte. A business rejection commits retry evidence. Replay reconstructs
the exact exchange, allocator, risk, reports, subscriptions, feed, session
and retry state from genesis and verifies every result and digest.

The exclusive owner stages privately, checks the predicted terminal against
the synced writer and manifest, then writes, syncs, renames and directory-syncs
the new external anchor. Only then does it install with nonthrowing swaps and
publish the order ID. Owner cleanup retains allocator registration. Startup
refuses conflicting process history. After an unclean process exit, resume
records outstanding disconnects before listening.

| Observation | Required action |
| --- | --- |
| Failed append, sync, checkpoint or confirmation | Stop service. Treat the result as unknown. Preserve journal, manifests, temporary files and trust data together. |
| Journal ahead of anchor, unexpected tail, stale anchor, changed credentials or configuration | Refuse startup. Inspect separately and retain all evidence. There is no automatic repair, truncation or volatile fallback. |
| Confirmed checkpoint but process died before installation or reply | Inspect offline and reconcile. After verified resume, retry the original request and deduplicate reports. |
| Capacity exhausted | Preserve and inspect. A full history has no writable continuation or compaction path. |

The storage limit is 128 operations or 64 MiB, including controls, connections,
disconnects, acknowledgments and feed deliveries. This is a short simulation
profile. Reserve space for shutdown. Full replay and state copies trade
throughput for bounded validation. Tests cover process termination and
injected failures. They do not certify power-loss behavior.

Run `ctest --preset release -R DurableGateway --no-tests=error` with storage
enabled. Then run the independent client from the repository root.

```bash
python3 scripts/check_durable_gateway.py build/release/chronos_gateway
```

It creates disposable storage, verifies both sides of a partial fill and
checks the exact report frames, public updates, stored requests, terminal
links and replay totals. After restart it retries one accepted request and
one business rejection, then verifies the snapshot still shows three units
bid at 100, one trade and two issued IDs. Its trace excludes Hello payloads.

See [implementation](../src/gateway/durable.cpp),
[loopback and failure cases](../tests/gateway/test_durable.cpp) and
[validation history](autonomous-progress.md).
