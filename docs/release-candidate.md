# Chronos portfolio candidate

**Local validation build · December 19, 2026**
Simulated trading only. Safety and release review remain open.

## Explore the exchange

| Task | Starting point |
| --- | --- |
| Watch a trade, disconnect and recovery | [Recording](recovery-demo/recovery.webm) and [illustrated walkthrough](recovery-demo/README.md) |
| Explore the default two-session terminal | [Dashboard demo](dashboard-demo.md) |
| Trace an order through the system | [Architecture](architecture.md), [order rules](supported-orders.md) and [v3 protocol](phase5-protocol-spec.md) |
| Reproduce the recovery scenario | [v4 protocol and failure table](durable-gateway.md), [browser script](../web/e2e/recovery.mjs) and [sample results](recovery-demo/observations.csv) |
| Understand isolated storage | [Ownership and failure matrix](phase7c2a3b16c2-implementation-report.md) and [isolated restart](restart-preflight.md) |
| Compare measurements | [Stage and allocation samples](measurements/handoff.md) and [restart timing](measurements/live-restart.md) |
| Audit the candidate | [Ledger](autonomous-progress.md), [acceptance criteria](definition-of-done.md) and [workflow](../.github/workflows/ci.yml) |

## What changed

- The Linux storage experiment can verify and resume isolated histories.
  Separate v4 sessions support recovery on the live loopback gateway.
  Existing v3 clients and the default build retain their volatile behavior.
- The terminal exposes the session mode, feed readiness and unavailable
  state. An authenticated operator can reconnect after gateway restart.
  The adapter retains unresolved requests and reconciles duplicate reports.
- The experimental live journal binds the epoch, configuration, committed
  prefix and exact exchange state. Offline inspection verifies replay.
  Business rejections have stored results. Resubscription starts from a
  new best-book snapshot.
- The native suite exercises failures during journal and checkpoint writes,
  process exits, allocator exhaustion, risk, FIFO and contention. The
  browser demo drops a real committed reply and checks the journal against
  independently encoded requests.

## Verify a fresh candidate

Use a clean checkout in a native Linux filesystem. The project was exercised
on Ubuntu 24.04 under WSL2 with GCC 13.3, CMake 3.28.3, Make, Git, Python 3.12,
Node 22.22.3 and npm 10.9.8. Network access is needed for the pinned GoogleTest
revision, npm dependencies and Playwright browser downloads. Use Bash at
the checkout root. Keep generated files outside version control.

```bash
set -euo pipefail
git rev-parse HEAD
git status --short --branch -uall
test -z "$(git status --porcelain -uall)"
python3 scripts/check_handoff_measurements.py
cmake -S . -B build/default -DCMAKE_BUILD_TYPE=Debug -DCHRONOS_ENABLE_STORAGE_EXPERIMENT=OFF
cmake --build build/default -j 4
ctest --test-dir build/default --no-tests=error --output-on-failure
for p in debug release sanitizers; do
  cmake --preset "$p" -DCHRONOS_ENABLE_STORAGE_EXPERIMENT=ON
  cmake --build --preset "$p" -j 4
  ctest --preset "$p" --no-tests=error
  python3 scripts/check_durable_gateway.py "build/$p/chronos_gateway"
done
log=build/sanitizers/Testing/Temporary/LastTest.log
test -s "$log"
if grep -E 'AddressSanitizer|LeakSanitizer|UndefinedBehaviorSanitizer|runtime error:' "$log"; then
  exit 1
else
  test "$?" -eq 1
fi
cd web
npm ci
npx playwright install --with-deps chromium
npm run typecheck
npm run lint
npm run format:check
npm test
npm run build
npm run test:e2e
npm run test:recovery
cd ..
test -z "$(git status --porcelain -uall)"
```

The local reference inventory has 276 default native tests, 391 per
storage preset, 23 web unit tests, five v3 browser and launcher cases,
and a v4 browser case that compares two independent runs. Investigate
any changes to discovery. The current source-copy checks do not establish
a clean revision. Review and record the exact candidate SHA before release.

## Evidence to review

| Check | Implementation and fixtures |
| --- | --- |
| Price and time priority, position limits, exhaustion | [Differential matching](../tests/matching/test_differential.cpp), [participant effects](../tests/exchange/test_participant_effects.cpp) and [restarted orders](../tests/gateway/test_durable.cpp) |
| Allocation failures, reentry, confirmed prefix and installation | [Binding allocation](../tests/journal/test_binding_allocation.cpp) and [authority fault tests](../tests/journal/test_posix_authority.cpp) |
| Corruption, ambiguous writes and replay | [Storage format](../tests/journal/test_storage_format.cpp), [reopen](../tests/journal/test_storage_reopen.cpp) and [semantic replay](../tests/journal/test_semantic_replay.cpp) |
| No duplicate fills after a reply is lost | [Independent wire client](../scripts/check_durable_gateway.py), [adapter receipt tests](../web/adapter/recovery.test.ts) and [browser relay](../web/e2e/recovery.mjs) |
| Performance scope | [Allocation and timing audit](../scripts/check_handoff_measurements.py) and [live restart probe](../scripts/measure_live_restart.py) |

## Boundaries

This profile is intended for short demonstrations on one trusted machine.
Loopback bearer credentials are cleartext. Keep operator files, gateway
keys, trust directories, journals and browser caches private. The terminal
can recover across gateway restarts while its adapter survives. A failed
adapter, lost independent checkpoint or ambiguous storage result requires
operator intervention. The journal is limited to 128 operations and 64 MiB.
A simultaneous rollback of both trust and journal data across process exit
is outside the model. There is no exactly-once delivery or power-loss
certification. No production deployment, real-money use or release is
authorized by this document.
