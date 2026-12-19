# Chronos release readiness · 19 December 2026

**READY FOR FINAL RELEASE AUTHORIZATION** for the local-only experimental simulator.

The Chronos project owner approved safety and accepted the documented
synchronization and restart timing variation in the **M7 Final Safety and
Performance Review**. Both decisions apply exclusively to
[910f065a0fff2e1fd60c14458e513d3da4b3f223](https://github.com/jumbomuffin101/chronos/commit/910f065a0fff2e1fd60c14458e513d3da4b3f223).
There are no outstanding technical acceptance blockers within that scope.
Publication, deployment, merge and further pushes remain unauthorized.

## What was tested

The remote branch `codex/chronos-release-candidate` and the clean Linux
checkout matched the approved commit and tree
`41359d3af0baefe3208cef13f7226a66b4a20cc2` (374 tracked files).
Local commit `9956534953bba72419253091250a3bcf463d5b76` added hosted
results to the ledger only. That commit and this review record are outside
the approved revision. Select the exact approved SHA for any future release
decision. The [ledger](autonomous-progress.md#final-m7-review) records the
evidence and [completed checklist](definition-of-done.md).

[GitHub Actions push run 50551959431](https://github.com/jumbomuffin101/chronos/actions/runs/50551959431)
passed all four Ubuntu 24.04 jobs. No test failures, disabled required cases
or skipped tests were reported. The workflow assigns browser checks to
storage Debug and the sanitizer log scan to the sanitizer job.

| Hosted job | Verified outcome |
| --- | --- |
| [Default Debug](https://github.com/jumbomuffin101/chronos/actions/runs/50551959431/job/155982835412) | 276/276 native tests. Measurement checker verified 1,080 samples, 198 summaries and three report rows. |
| [Storage Debug](https://github.com/jumbomuffin101/chronos/actions/runs/50551959431/job/155982835207) | 391/391 native tests, wire client, typecheck, lint, formatting, production build, 23 unit tests, five v3 browser and launcher cases, one v4 case with two runs. |
| [Storage Release](https://github.com/jumbomuffin101/chronos/actions/runs/50551959431/job/155982835407) | 391/391 native tests and wire client. |
| [Storage ASan/UBSan](https://github.com/jumbomuffin101/chronos/actions/runs/50551959431/job/155982835449) | 391/391 native tests, wire client and clean diagnostic scan. |

The same native and browser counts passed locally. Each storage preset
included 12 POSIX authority, seven POSIX resume and 19 durable gateway
cases. Each independent wire client ended at LSN 27, order-ID high-water
2 and one trade. Full and production-only local npm audits reported zero
findings. Compiler warnings and ESLint and Actions runtime deprecations
remain documented in the ledger.

## Watch or reproduce the demo

[Recording](recovery-demo/recovery.webm) · [Illustrated guide](recovery-demo/README.md) · [Expected observations](recovery-demo/observations.csv)

From a clean checkout of the approved SHA, use Bash on native Linux storage
or WSL2, CMake with presets, a C++20 compiler, Python 3.10+ and Node 22.13+
within 22.x. The validated setup used GCC 13.3, CMake 3.28.3, Python 3.12,
Node 22.22.3 and npm 10.9.8. Use disposable data and keep other Next servers
out of this checkout. Browser dependencies may require administrator access.

```bash
set -euo pipefail
test "$(git rev-parse HEAD)" = 910f065a0fff2e1fd60c14458e513d3da4b3f223
test -z "$(git status --porcelain -uall)"
cmake --preset debug -DCHRONOS_ENABLE_STORAGE_EXPERIMENT=ON
cmake --build --preset debug --target chronos_gateway chronos_durable_gateway_tests -j 4
ctest --preset debug -R DurableGateway --no-tests=error
python3 scripts/check_durable_gateway.py build/debug/chronos_gateway
cd web
npm ci
npx playwright install --with-deps chromium
npm run test:recovery
```

Each run places a five-unit bid, fills two units, rejects an excessive quantity,
reconnects to a fresh book snapshot and cancels the remainder. A relay
drops a committed reply. Across three gateway restarts per run, the
adapter reconciles the retry without another fill or order ID. The two
runs matched all eight stored observations. The final inspection in each
run showed LSN 44, high-water 3 and one trade.

## Accepted performance limits

The [isolated handoff probe](measurements/handoff.md) measured 12-operation
trading histories. The median of the three run p50s rose from 135.54 to
147.51 ms per history. Journal, manifest and directory sync times varied.
The measured trading history used 829 intercepted scalar allocations and
78,372 committed journal bytes. Allocation counts exclude aligned and
external allocators. File sizes exclude the manifest and write amplification.

The [live restart control](measurements/live-restart.md) used identical
gateway executable bytes. The final SHA repeated the control on WSL2 ext4.
All 44 histories including warmups matched state digests and byte counts.
After warmups, 20 observations per length gave median restart times of
4.206 ms for four rejected requests and 11.597 ms for 48. Median identical
retries took 0.291 and 0.310 ms respectively. Reconnection and disconnect
added 652 journal bytes per history. These are short local experiments.
Host load, virtual disk scheduling and instrumentation affect timing.
The review accepts the variation without attributing a cause or guaranteeing
latency. Hosted CI verified published data and did not rerun the timing probe.

## Operating boundary

The [gateway contract](durable-gateway.md) and [isolated preflight
procedure](restart-preflight.md) remain in force. Use disposable simulation
data on one trusted machine. Default v3 is volatile. Opt-in v4 uses
cleartext loopback bearer credentials without server authentication.
Keep credentials and the independent trust anchor private. The terminal
demo requires the adapter to survive gateway restarts. Resubscribe for a
fresh feed. Preserve ambiguous storage for inspection. Never fabricate an
anchor, auto-repair, truncate or silently fall back to volatile operation.
Reserve shutdown capacity within 128 operations or 64 MiB, including
connections, acknowledgments, controls, feed deliveries and disconnects.

The approval excludes production exchange safety, hardware power-loss
durability, malicious-storage resistance, authenticated public networking,
exactly-once network delivery and guaranteed latency. Simultaneous rollback
of both the journal and independent trust data is outside the model.
