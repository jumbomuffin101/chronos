# Standalone storage: read-only reopen

The experimental `reopen_read_only` API inspects the active CHSTOR01 journal and CHSMAN01 manifest. It does not install or reconstruct exchange state, authorize a recorder, resume a writer, modify files, or establish client delivery. This is a structural check, not authentication against substitution by an adversary.

## Contract and identity

The result contains a status, context and epoch identifiers, configuration and initial-state digests, generation, terminal LSN, exact byte offset and committed-prefix SHA-256, journal length, opaque tail length, and an OS error when applicable. This format has no independent journal UUID: the context and epoch together identify its journal instance. An optional expected identity can bind all four identity fields to the caller's expectations; journal header and manifest must also agree. Neither matching identities nor checksums authenticate their origin.

`Verified` means the observed manifest describes a structurally valid prefix: supported header and manifest, valid CRCs and prefix digest, exact terminal boundary, contiguous LSNs, and paired PREPARE and terminal records with matching prepare digest. Payloads remain opaque and are not verified exchange decisions. `Unsupported`, `Invalid`, `IdentityMismatch`, `Ambiguous` (including missing initialization files), `Conflict`, and `IoError` identify distinct failure classes. Other fields should not be treated as verified unless status is `Verified`.

## Snapshot and limits

The verifier opens a controlled directory descriptor, takes a nonblocking shared advisory lock, opens the two fixed names read-only without following their final symlinks, and requires regular files. The cooperating writer takes the exclusive directory lock. Descriptor and path identity, size, mode, and modification/change times are checked again at the end. Detected replacement or modification returns `Conflict`; locks are advisory, and metadata checks cannot provide an atomic or adversary-proof snapshot against noncooperating processes. Parent path components and privileged filesystem manipulation are outside the security model. I/O faults fail closed.

The manifest is 172 bytes, header 132 bytes, record maximum 1 MiB, journal maximum 64 MiB and format limit 128 operations. The prefix is processed incrementally with SHA-256 and bounded per-record buffers; decoding can temporarily retain approximately two copies of a record. No attacker-controlled recursive parsing or allocation proportional to journal length occurs. Checked format bounds constrain offsets and sequence numbers.

## Publication ambiguity and tails

Only the active manifest is considered. Its presence does not prove that an earlier rename was followed by a successful directory synchronization, or that a client received an acknowledgement. After an interrupted publication the old or new active manifest may be observed; the verifier checks the complete one actually present. A leftover temporary manifest is not promoted or repaired. Missing or inconsistent required state fails closed.

All bytes after the manifest boundary are opaque uncommitted tail, whether they encode complete PREPARE or terminal records, a partial record, or garbage. They are not parsed, promoted, truncated or overwritten. Explicit future policy is required before append-resume; current verification alone cannot resolve a prior synchronization failure or justify recovery/publication.

## Future work

Storage-authority integration requires separately specified authorization, durable admission and acknowledgment boundaries, exact replay semantics and fault testing. Cold-start exchange reconstruction additionally requires validated state reconciliation and allocator ownership, a publication gate, and a session/report recovery policy. None is provided by this API; exactly-once delivery and authenticated reconnect remain unsupported.
