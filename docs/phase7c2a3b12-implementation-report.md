# Owner-scoped authority integration report

Part A was committed and pushed as `664b1a55634719ca04b085a3fa1c602d3f3604fa`. Its review fixed unknown model decisions falling through as permits and prevented shutdown from overwriting a failed-stop state. Debug and Release each passed 269/269 tests; ASan/UBSan passed 269/269.

The integration adds a private owner-bound synchronous authority, noncopyable/nonmovable decision and one-shot session inside the actual `RestrictedReplay` gated path. The request binds the actual candidate's captured record and canonical state, operation and outcome, owner/context identity, configuration, initial-state digest, sequence and prior prefix; the owner validates the decision source, request length and digest before installing. Direct mode remains the default. The in-memory authority is not storage, and its supported C++ interface is not a security boundary against arbitrary in-process code. See [the design](phase7c2a3b12-owner-authority-integration-design.md).

The implementation retains no external mutable candidate or callback in production. Test-only injection covers a different authority instance, altered identity/configuration/sequence/prefix/command/record digest/candidate digest/initial state/length, a prior decision, session double use, refusal, pre-invocation unavailability, ambiguous or unavailable post-invocation outcomes, and an exception/reentrant attempt during the authority call. The authority invocation is synchronous; there is no production shutdown or asynchronous completion interface at its decision boundary. The test hook is not evidence of safe asynchronous shutdown or future external-authority behavior. A preparation exception unwinds without installation; an authority exception sets sticky fail-stop first.

## Validation

WSL2 Ubuntu 24.04: full Debug **271/271** (2.37 s), Release **271/271** (1.66 s), and ASan/UBSan **271/271** (14.89 s). The full suites include gateway and protocol regressions. The review added cross-recorder substitution with identical configured identity and corrected the canonical-state corruption test to alter the actual state bytes. Matching CLI produced two fills and a 30-unit remainder. Seed-42 simulation admitted five commands and produced two trades; Phase 7B replay verified 12 records. CHROVIEW comparison passed and the 9,348-byte CHRSTATE image restored with exact state and follow-on commands matching. No gateway or browser contract changed.

## Exploratory performance

On WSL2 with GCC 13.3.0 and an Intel i7-13620H, the existing Release probe used 20 warmups and 300 samples for each empty-state open, with setup and replay verification outside timing. Ordinary measured `operator new` calls averaged 16 / 2,007 bytes for direct and 17 / 2,999 bytes for gated; aligned/external allocations are not counted. Times are nanoseconds:

| Run | Direct p50 / p95 / p99 | Owner-scoped gated p50 / p95 / p99 |
| --- | --- | --- |
| 1 | 1,285 / 1,664 / 2,866 | 17,502 / 39,688 / 70,651 |
| 2 | 1,243 / 2,140 / 2,427 | 18,779 / 35,870 / 58,748 |
| 3 | 1,110 / 1,859 / 3,610 | 17,832 / 29,199 / 46,659 |

A subsequent final-review run of the same probe gave direct p50 1,187 / 1,049 / 1,035 ns and gated p50 16,765 / 16,763 / 16,759 ns; p95 were 2,058 / 1,395 / 1,511 ns direct and 28,299 / 20,237 / 22,014 ns gated. Each run had 300 samples, with 16 / 2,007 bytes versus 17 / 2,999 bytes measured ordinary allocations. Standalone 832-byte SHA-256 p50 values were 3,676 / 3,672 / 3,639 ns across 1,000 samples per run. WSL reported a failed systemd user session at command startup; the benchmark executable itself completed successfully.

The earlier `CHRAUTH2` gate measured p50 15.04–28.69 µs on WSL in three comparable 300-sample runs; variation prevents attributing a difference to the authority change. A separate 832-byte SHA-256 probe with 1,000 samples gave p50 3.73–3.82 µs. The new request additionally hashes configuration, original record and candidate state and still hashes the full request for owner expectation, authority decision and revalidation. No checks were removed. Clone, encoding, request construction, invocation, validation and the two publication steps were **not individually timed**; the total and standalone hash are not a stage breakdown. These observations are not network, filesystem or production trading latency.

Reproduce from a Release build: `c++ -O3 -DNDEBUG -std=c++20 -Iinclude tests/exchange/recorder_authorization_benchmark.cpp build/release/libchronos_core.a -pthread -o /tmp/owner-authority-probe`, then run the executable three times.

Remaining work includes separately instrumented stages, authority-response and shutdown interleavings for any future asynchronous implementation, an independently trusted authority/terminal contract, a stable storage format, journal/manifest write and sync protocol, crash recovery, allocator reservation and high-water reconciliation, and safe live-gateway publication. The in-memory session is not a durable capability and has no external authentication.
