# Chronos engineering contract

Start with docs/autonomous-progress.md, docs/autonomous-roadmap.md, docs/definition-of-done.md and .agent/PLANS.md. Check git status --short --branch -uall, git log -5 --oneline, git diff, git diff --cached and untracked contents before editing. Code, registration and reproducible runs outrank reports. Resolve discrepancies in the ledger.

## Boundaries

- Follow existing C++20 conventions. Preserve integer price and quantity rules, price/time priority, deterministic IDs, risk, participant effects and sequence ordering. Exercise rejects, overflow and exhaustion. Compare canonical bytes and observable outcomes against independent replay.
- Maintain exclusive owner and allocator scope through cleanup, including destructors and callbacks. Reject reentry. Prepare all fallible work privately. Bind the original request, configuration, state, payload and exact prior/next journal identity to one decision. Preview grants no authority.
- Require confirmed storage before durable installation and installation before outward effects. Keep publication allocation-free and noexcept. Retry only proven unchanged prewrite failures. On uncertain writes or inconsistent confirmation latch failure, suppress publication and require inspection. Never silently repair data or fall back to volatile operation.
- Keep diagnostic event logs, snapshots, standalone storage, isolated replay and live TCP ownership distinct. Version format changes and test old fixtures. Keep fault hooks test-only. Use disposable storage and loopback for tests.

## Verification

From repository root on Linux or WSL, prefer a native Linux filesystem for storage runs. Use Bash with CMake preset support and a C++20 compiler. Check discovery and investigate count changes.

~~~bash
set -e
cmake --preset release -DCHRONOS_ENABLE_STORAGE_EXPERIMENT=ON
cmake --build --preset release --target chronos_storage_format_tests -j 4
ctest --preset release -R PosixAuthority --no-tests=error
for p in debug release sanitizers; do
  cmake --preset "$p" -DCHRONOS_ENABLE_STORAGE_EXPERIMENT=ON
  cmake --build --preset "$p" -j 4
  ctest --preset "$p" --no-tests=error
done
~~~

Run focused regressions while iterating and the full matrix for native milestones. CI covers Debug only. For web or end-to-end changes build native dependencies first, follow README service setup and run in web with Node 22.13+ within 22.x and Playwright browser dependencies installed.

~~~bash
npm ci && npm run typecheck && npm run lint && npm run format:check &&
npm test && npm run build && npm run test:e2e
~~~

Never weaken tests, skip failures, relax sanitizer settings or count stale binaries as evidence. Preserve first failures and reproduction commands.

## Autonomy and Git

Proceed through reversible implementation, tests, diagnosis and documentation within the active milestone. Keep diffs narrow. Record decisions and next action before handoff. Continue independent safe work if blocked. Seek human judgment for unresolved safety semantics, incompatible formats, irreversible actions and release approval. Never automatically merge safety-critical changes.

Treat every existing edit as owned work. Preserve raw copies and checksums outside tracked paths before overlapping edits. Never clean, reset, restore over edits, stash away work, rewrite history, force-push or bulk stage. Do not delete build backups. Separate overlapping phases only with verified reconstruction in a disposable copy. Leave staging, commits, pushes, merges and publication to explicit authorization. Never use real journals as fixtures.
