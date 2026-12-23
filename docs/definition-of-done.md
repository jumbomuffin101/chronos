# Portfolio release acceptance

[Final M7 review and evidence](autonomous-progress.md#final-m7-review) · 2026-12-19
These checks apply only to `910f065a0fff2e1fd60c14458e513d3da4b3f223`
as a local-only experimental simulator. Release authorization remains separate.

Use this as a release checklist. Link each result to the same candidate revision, command, environment and retained output in autonomous-progress.md. Revalidate affected gates after changes. An unchecked item holds release.

- [x] M0–M7 have recorded passes and named human review for safety boundaries. Every required source, test and fixture is tracked and the candidate checkout is clean.
- [x] Linux Debug, Release and ASan/UBSan with storage enabled discover the expected suites including PosixAuthority. All pass with zero unexplained count changes, disabled required cases or sanitizer diagnostics. Default Debug CI also passes.
- [x] Deterministic order, priority, partial fill, cancellation, rejection, risk, session and exhaustion cases agree with reference outcomes. Seeded histories reproduce identical canonical bytes and participant effects across independent replay and restart.
- [x] Every documented writer and handoff fault point has an asserted result. Prewrite retry preserves state and files. Uncertain outcomes block further mutation and output. Process-exit inspection distinguishes persisted facts from unknown acknowledgments.
- [x] Corrupt, stale, mismatched and competing-owner fixtures are refused without repair. Valid continuation preserves terminal linkage and never reuses an ID. TCP retries cannot duplicate trades.
- [x] Typecheck, lint, formatting, unit, production build and browser checks pass. Two documented loopback demos show order entry, execution, rejection, disconnect, inspection and recovery with matching dashboard and engine results.
- [x] Benchmark artifacts include compiler, hardware, filesystem, workload, warmup, sample count, units, distributions, allocations and journal growth. Correctness checks occur outside timing. Any regression has a measured explanation and review decision.
- [x] A fresh checkout reproduces setup and demo using documented dependencies. README links architecture, protocol, failure matrix, recovery runbook, benchmark data and visual walkthrough. Scope distinguishes process crashes from power loss and identifies trust and deployment limits. No secrets, private journals or local build dependencies ship.

## v1.2 local stabilization

[Validation evidence](v1.2-stabilization.md) applies to the working tree. These results confer no release or authentication approval.

- [x] Streaming, future timestamps, genuine expiry and market closure are distinguishable. Missing, delayed, crossed and disconnected references block paper execution. Last valid is informational only.
- [x] New York times cover both DST transitions, noon, midnight and date rollover. UTC records remain intact.
- [x] Desktop, tablet and mobile captures support visual review. Pending orders and simulated decisions remain distinguishable from valuation pauses.
- [x] Disposable portfolios retain cash, holdings and unique decisions across browser and adapter restarts. Launcher, matching, cancellation, risk, recovery, native presets and web checks pass.
- [x] Authentication remains a proposal pending separate review.
