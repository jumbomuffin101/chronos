# Portfolio release acceptance

Use this as a release checklist. Link each result to the same candidate revision, command, environment and retained output in autonomous-progress.md. Revalidate affected gates after changes. An unchecked item holds release.

- [ ] M0–M7 have recorded passes and named human review for safety boundaries. Every required source, test and fixture is tracked and the candidate checkout is clean.
- [ ] Linux Debug, Release and ASan/UBSan with storage enabled discover the expected suites including PosixAuthority. All pass with zero unexplained count changes, disabled required cases or sanitizer diagnostics. Default Debug CI also passes.
- [ ] Deterministic order, priority, partial fill, cancellation, rejection, risk, session and exhaustion cases agree with reference outcomes. Seeded histories reproduce identical canonical bytes and participant effects across independent replay and restart.
- [ ] Every documented writer and handoff fault point has an asserted result. Prewrite retry preserves state and files. Uncertain outcomes block further mutation and output. Process-exit inspection distinguishes persisted facts from unknown acknowledgments.
- [ ] Corrupt, stale, mismatched and competing-owner fixtures are refused without repair. Valid continuation preserves terminal linkage and never reuses an ID. TCP retries cannot duplicate trades.
- [ ] Typecheck, lint, formatting, unit, production build and browser checks pass. Two documented loopback demos show order entry, execution, rejection, disconnect, inspection and recovery with matching dashboard and engine results.
- [ ] Benchmark artifacts include compiler, hardware, filesystem, workload, warmup, sample count, units, distributions, allocations and journal growth. Correctness checks occur outside timing. Any regression has a measured explanation and review decision.
- [ ] A fresh checkout reproduces setup and demo using documented dependencies. README links architecture, protocol, failure matrix, recovery runbook, benchmark data and visual walkthrough. Scope distinguishes process crashes from power loss and identifies trust and deployment limits. No secrets, private journals or local build dependencies ship.
