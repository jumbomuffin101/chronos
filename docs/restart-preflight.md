# Read-only journal preflight

Use this Linux experiment to check a stopped isolated recorder against an
independently retained checkpoint. A successful run describes a snapshot.
It grants no write authority and makes no claim about responses received
by clients. The TCP gateway cannot resume from this result.

## Establish the expected history

At provisioning, retain the context, unique epoch, configuration digest,
initial canonical state digest and allocator scope outside the journal
directory. Protect that record against substitution. For each accepted
checkpoint, retain the entire terminal and recorder prefix together in an
independent store that prevents rollback. Establish which checkpoint is
current before inspection. Operators supply those facts to this tool.

If the latest trusted checkpoint is missing or disputed, stop. Inferring
expectations from the journal under examination would accept substitution.
Rolling back both the external record and the journal together is undetectable
by this reader. If storage advanced beyond the retained checkpoint, preserve
the files and reconcile the unknown outcome independently. A lost response
does not establish that an operation can be retried.

## Run on a local Linux filesystem

Use an owner-controlled directory with group and other write permissions
disabled. Stop the writer first. The following Bash command uses shell
variables populated from the independently trusted record.

~~~bash
cmake --preset release -DCHRONOS_ENABLE_STORAGE_EXPERIMENT=ON
cmake --build --preset release --target chronos_storage_inspect -j 4
./build/release/chronos_storage_inspect --preflight "$directory" \
  "$context" "$epoch" "$configuration" "$initial_state" "$scope" \
  "$lsn" "$offset" "$generation" "$journal_prefix" "$recorder_prefix"
~~~

Use 32 hexadecimal digits each for context and epoch. Use 64 hexadecimal
digits per digest and prefix, without a 0x prefix. Supply unsigned decimal
integers for scope, LSN, offset and generation. The scope is 1 for the
isolated allocator. The LSN counts committed operations including business
rejections. Offset counts journal bytes through that terminal. Generation
is LSN plus one. At genesis LSN is zero, the journal prefix hashes the
encoded header, offset equals the header length and the recorder prefix
is 64 zero digits. The recorder prefix after a commit hashes the final
CHRAUTH3 request.

The reader supports CHSTOR01 and CHSMAN01 version 1 and gated CHRTXN01
version 1 with the isolated configuration (16, 128, 128, 128, 128).
It starts at sequence 1 with an empty recorder chain. No migration is
performed. The single-directory invocation still reports structural
inspection and may report an opaque tail on a verified prefix.

## Interpret the exit status

| Exit | Observation |
| --- | --- |
| 0 | Exact clean snapshot and complete semantic replay verified |
| 1 | Read, open or other execution failure |
| 2 | Invalid arguments, lengths, encoding or integer overflow |
| 3 | Unsupported profile, allocator scope or format |
| 4 | Identity or terminal mismatch, including an older valid history |
| 5 | Unsafe directory permissions, invalid storage, envelope or recorder chain |
| 6 | Extra journal bytes or a temporary manifest |
| 7 | Lock conflict or snapshot changed during inspection |
| 8 | Replay, initial state or replay resource failure |

Every nonzero exit refuses verification. For contention, wait for the
owner to finish and recheck checkpoint freshness. For other failures,
preserve the original files and investigate before attempting recovery.
The tool performs no repair, truncation, writer creation or attachment.

The reader holds a shared advisory directory lock while checking paths,
scanning the committed records and copying verified payloads. It then
replays the private copy and compares outcomes, canonical bytes and legacy
records. Another process may change storage after the snapshot. A future
writer must revalidate under exclusive ownership. Advisory locks require
cooperating processes. These checks cannot establish power-loss durability.

## Resume a stopped isolated owner

Only use this path after an operator has reconciled unknown outcomes and
identified the latest trusted checkpoint. The caller is responsible for
the authenticity, freshness and retention of that checkpoint. The CLI
returns a diagnostic exit code. A separate C++ call performs the complete
verification again for its own snapshot.

~~~cpp
#include "chronos/exchange/prepared_handoff.hpp"

using Owner = chronos::exchange::PreparedHandoff;
using Expected = chronos::journal::canonical_transaction::Expected;

std::unique_ptr<Owner> resume_isolated(const std::filesystem::path &directory,
                                       const Expected &trusted,
                                       std::uint64_t allocator_scope,
                                       std::uint64_t size_limit) {
    return Owner::resume({trusted, allocator_scope}, directory, size_limit);
}
~~~

Populate Expected with the same independently retained identity and terminal
used for inspection. Set first_sequence to 1, transaction_count to the LSN,
gated to true, previous_recorder_prefix to zero and final_recorder_prefix to
the retained recorder digest. Supply the approved journal size limit in
bytes. A smaller limit than the committed prefix refuses attachment.

1. The factory pins the directory, journal and manifest inodes, then runs
   the semantic preflight. The checked scope is the isolated allocator.
2. A second clean snapshot computes the exact offset, generation, LSN and
   SHA-256 prefix preceding each transaction. A private gated recorder
   executes from genesis. Every outcome and regenerated CHRTXN01 payload
   must match. This reconstitutes orders, consumed IDs, cancellations,
   reports and sequence counters through execution. The final canonical
   digest and recorder prefix must agree with the independent checks.
3. The continuation writer acquires a nonblocking exclusive directory lock.
   It verifies the manifest, clean terminal, size limit and journal bytes
   again. The factory compares all pinned inode identities before returning.
   An exception destroys the private state. Inspect the cause and recheck
   freshness before another attempt. Never start a fresh journal in its place.
4. Use the returned owner on its creating thread. The writer retains the
   lock through binding and recorder destruction. Release the owner before
   running a separate inspector. An idle successful attach emits no record.
   The first new operation uses the following LSN and the restored allocator.

The version 1 profile starts the private ID counter at zero and admits up to
128 operations. At capacity the owner can be inspected but further operations
fail before writing. A claimed maximum ID inconsistent with replay is refused.
The profile cannot reach 64-bit ID exhaustion in 128 commands. It cannot
publish IDs to the live process allocator. Continuation uses the same formats
as fresh recording. There is no truncation, migration or client reconciliation
performed by the factory.

After a storage error, a proven precommit refusal may be retried on the
same owner. Ambiguous or invalid confirmation stops the owner. Preserve the
files and use the operator procedure above. The journal can contain a visible
commit even when the owner withheld installation.
