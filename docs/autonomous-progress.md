# Chronos execution ledger

## 2026-12-31 · Static Research samples hotfix

On merged main 59ba2f0, Next 16.4.6 produced ten valid responses but the sample handler's route.js.nft.json included a nonexistent route_client-reference-manifest.js. Vercel CLI 69.11.1 reproduced the packaging ENOENT locally. Retain both public page extensions for route isolation. A single extension separately failed webpack with pageExtensions.flatMap. Generate static files in the public production build instead of registering a sample route.

Isolated Node 22.22.3 checks passed production build, public Playwright at three widths, typecheck, lint, formatting and 105 web tests after supplying the omitted test gateway binary. Local Vercel packaging passed both with the default CLI builder and NEXT_ENABLE_ADAPTER=1 using unlinked test settings. All ten output files matched the previous response bodies byte for byte. No missing app trace files remained. Next steps are GitHub review and CI under deployment safeguards, then separate merge and deployment decisions.

## 2026-12-31 · Public website review

Local branch `codex/chronos-public-website` from main 8a229a5. [Hosting and verification](public-website.md) cover the public Next.js route selection, ECB provenance, private-service separation and preview commands. The existing deployment is unchanged. Next step is operator review before Git publication or any Vercel action.

WSL Node 22.22.3 with existing dependencies and the Debug gateway passed typecheck, lint, formatting, 105 web tests, 8 local end-to-end tests, 1 durable recovery test and the public Playwright test at 1440, 768 and 390 px. Both Next production modes and standalone Research built. The initial local end-to-end run failed on a temporary dependency symlink outside the Turbopack root. Reusing dependencies inside the isolated test root fixed discovery. The first CSV test exposed unsupported Hash.copy in the browser. Complete replay now finalizes once and caches the digest until reset. CLI and browser report hashes matched.

Windows Chrome loaded the existing trusted login and both Research listeners. The projected execution launcher digest including untracked files matched the previous digest. No personal account access or public data subscription was required.

## 2026-12-29 · v1.5 offline research

Active scope and evidence in the [v1.5 ledger](v1.5-progress.md) and [plan](../.agent/v1.5.md).
Remote main now includes PR #3 at fa01b8b. The December 28 submission notes below are historical.

5C passed 47 focused synthetic and regression checks on the unstaged working tree.
The [offline experiment](v1.5-replay.md) uses a later quote and assumed full size.
No live service or account changes.

5D now adds offline equity, drawdowns, closed trades, one-share comparison and reproducible reports.
58/58 focused tests passed including independent timezone runs. See the v1.5 ledger for
the initial duration defect, correction and synthetic evidence.

## 2026-12-30 · v1.5 Phase 5E checkpoint

Standalone [Research](v1.5-replay.md#5e--read-only-research-dashboard) passed the local inspection gate. The web suite passed 102/102 and the separate Research Playwright test passed at three widths. See [evidence and limitations](v1.5-progress.md). Personal port 8443 was already unavailable on resumption. Left it untouched. No deployment, account operation or Git publication. Hold for review.

## 2026-12-30 · v1.5 Phase 5F.2 checkpoint

Restored the approved existing personal terminal. Verified trusted Windows Chrome navigation and unchanged database evidence without a personal login. Local web validation passed 105/105, browser 8/8 and recovery 1/1. Research checks include observable quote coverage and benchmark gaps. The launcher excludes offline inputs to preserve the installed build identity. See the [validation ledger and PR draft](v1.5-progress.md). Hold for Git authorization. No hosted run or publication.

## 2026-12-30 · v1.5 Phase 5F.1 checkpoint

Local file imports and comparison passed 66 focused tests and one multi-viewport Playwright test. The [research ledger](v1.5-progress.md) records the bounded historical IEX replay, data rights limits, disk checks and offline 8443 diagnosis. No personal restart or publication. Hold for review.

## 2026-12-28 · PR #3 submission

The operator authorized the scoped branch update. `fc5383a` handles backward clock movement and `3d47b1f` covers the engine and authenticated socket. The four files matched the previously validated Linux copy. The independent audit reproduced the archived accounting again. A submission-time local rerun reached production build before WSL reported I/O errors under severe host disk pressure. The rerun is incomplete. Preserve the prior successful results separately and check both GitHub Actions workflows on the new head. The running installation was left in place. Verify local storage health before any installation.

## 2026-12-28 · Local clock correction on top of 7f183e0

Reproduced the original permanent latch. A verified prewrite clock refusal now rolls back without consuming a request ID or changing holds. The same authenticated tab canceled successfully after catch-up. Damaged storage still latched after time recovered. A separate in-memory probe that forced SQL ROLLBACK itself to fail also left the writer locked. See the [live report and local retest](v1.4-live-verification.md) for replay, performance and first failures.

Storage Debug, Release and ASan/UBSan passed 391/391 each, with no sanitizer diagnostics. POSIX authority passed 12/12 and three independent gateway checks agreed. Linux Node 22.22.3 passed npm ci, typecheck, lint, formatting, production build, 26 focused tests, 64 total web tests, seven browser/launcher tests and one two-run durable recovery test. Both runs reached LSN 44 with the same state digest. Four new execution cases account for the increase from 60 to 64. No skipped web tests.

The personal server continued running the original build. Verification used isolated storage and replayed a copy of the live evidence. No new provider connection was opened. Next, obtain Git authorization for the seven files and rerun hosted checks on the corrected head before merge review.

## 2026-12-28 · Live execution review

Both hosted workflows passed at `7f183e0`. [Live verification](v1.4-live-verification.md) reconciled five TSLA paper fills, both natural crossings and two disposable accounts across restart. The personal server is restored. Hold PR #3 for a reproduced account availability failure after a backward clock step. Next, review clock handling and verify cancellation and expiry across rollback without relaxing storage checks.

## 2026-12-26 · PR #3 follow-up

The operator confirmed personal registration, sign-in and the advanced ticket in Windows Chrome. The WSL launcher and active-store checks are in `3c63dc2`, entry proof renewal in `8991b6b` and root navigation in `8f7c8a9`. A Windows checkout with autocrlf enabled reproduced the LF launcher byte for byte.

An isolated Linux run with Node 22 passed 22 focused tests, two secure browser tests, typecheck, lint, formatting, 60 web tests, production build, seven browser/launcher tests and one durable recovery test with matching replay states. Focused counts overlap the full suites. The source and browser asset scan found no matching local provider credentials, key or database signatures. The running installation was left in place.

Next, check both hosted workflows on the updated branch. Live IEX execution remains a mandatory separate release gate.

## 2026-12-26 · Root navigation in Windows Chrome

Normal Chrome returned 403 twice for GET / with cross-site, navigate, document and user activation. The comparison Chrome profile sent site none and received 200. Both had valid loopback, SNI and Host, with no Origin or cookie. The served client matched the installed sources. The Fetch Metadata guard ran before the static HTML lookup.

Allow only that exact user-activated cross-site document GET without Origin or Upgrade. Isolate the opener and retain all private checks. Temporary diagnostics were removed from the final process. The first two new assertions failed because the HTTPS test server used an empty asset map. With the real assets, 22 focused tests and both HTTPS browser tests passed. Full web 60/60, browser and launcher 7/7, recovery 1/1, typecheck, lint, format and build passed. No skipped tests.

Verified direct navigation, reload and recovery of the original refusal tab in normal Windows Chrome. Installed Chrome with a disposable identity verified registration, login, secure cookie, portfolio, order controls, both WebSockets, refresh and logout. Matching navigation metadata now returns 200 for / and 403 for /session. Verified private backups before restarts, original database rows and v1.3 checksum afterward. One disposable identity was added and signed out. Leave v1.4 running locally. Changes await review and Git authorization. Live fills remain pending.

## 2026-12-26 · v1.4 invitation and Windows Chrome verification

The WSL repository CLI and the installed service resolved to the same Linux schema-14 database. An outstanding unexpired invitation existed at inspection. An anonymous form can outlive its ten-minute cookie even while a fifteen-minute invitation remains usable. In installed Windows Chrome 159, removing only that cookie reproduced HTTP 403 with the invitation still present. Reloading the form and submitting the same code returned 200. The original user's request was not captured, so its exact cause is unknown.

The client now obtains a same-origin entry proof immediately before posting login or signup, checks the pasted code shape and distinguishes registration errors. The server's checks are unchanged. The new invite-active launcher mode checks the running installation and its open SQLite file. A private SQLite backup was verified before each restart. Two disposable identities were created during the before/after checks. All prior user, account, invitation and execution rows remained intact. No new sessions remained after logout. The v1.3 database checksum from this investigation, installation, TLS files and provider configuration were unchanged.

Installed Chrome verified trusted HTTPS, active-database invitation creation and redemption, login after entry cookie loss, revocation, authenticated paper and market sockets, $100,000 initial cash, ticket controls and persistence across refresh and restart. Focused tests passed 22/22 and authenticated browsers 2/2. Full web passed 60/60, browser/launcher 7/7 and recovery 1/1, with typecheck, lint, formatting and build passing. The first CLI probe failed to extract a code from formatted terminal output. Subsequent checks stripped terminal formatting in memory and verified membership in SQLite without logging secrets.

Leave v1.4 on loopback. Use the [private registration procedure](v1.4-execution.md) for personal enrollment. These local changes remain outside the hosted PR. Live-market execution is still pending.

## 2026-12-24 · Windows and WSL startup investigation

Started at `80bc1f278de9cb8e285a459dfe3ddfdf981cd9d0` on the v1.4 feature branch. Both native Windows commands failed the directory-mode guard before database access. The Windows home lacked the Linux TLS pair and the shared npm tree contained Windows esbuild. Added a [WSL launcher and troubleshooting guide](v1.4-execution.md) and stage-specific startup errors. Installed the private Linux copy. Backup checksums and regression logs are under ignored `build/v14/startup.M9Vpkm/`.

Linux Node 22.22.3 passed typecheck, lint, format, build, 60 web tests, seven browser/launcher tests and one recovery test with two matching LSN 44 results. Disposable CLI tests verified invitation output in a private TTY, refusal without a TTY, missing TLS diagnostics and port contention. Windows TLS 1.3 with the correct SNI reached v1.3 over loopback. Normal Chrome reached HTTPS but automated navigation received an application refusal. Direct-origin probes returned 200 and cross-site probes returned 403. W32Time reported unsynchronized. IEX snapshot access succeeded after the early close. No live fills.

Next obtain explicit approval for clock resynchronization and the exclusive handoff from v1.3. Verify v1.4 in Windows Chrome after handoff. Keep live execution pending synchronized clocks and a fresh regular-session stream.

## 2026-12-24 · v1.4 deterministic verification passed, live session pending

Resumed clean at `4d747be5f653d39af0603eb58f2f269e02368e85`. The operator accepted buy-stop gap rejection and continued DAY instructions after logout. Updated the ticket and contract. A reused synthetic quote changed an in-memory trigger timestamp. Copying quote fields at the decision boundary resolved the browser failure. Added direct retry/replay and freshness boundary regressions.

Default Debug passed 276/276. Storage Debug, Release and ASan/UBSan each passed 391/391, POSIX authority 12/12 and independent clients 3/3. Web passed 60/60 including 18 focused tests, browser 7/7 and recovery 1/1. Build, static checks and local scans passed. See the [verification report](v1.4-validation.md) for first failures, screenshots and evidence.

The market had closed early. IEX snapshot access succeeded and the disposable account rejected a closed-session order. Verify Windows and WSL synchronization and exclusive feed access before live testing. Leave v1.3 running.

The operator authorized checkpointing the seven verification edits, pushing the feature branch and opening a PR for hosted CI. The backup checksums matched, the tested web sources matched the workspace and the focused recheck passed 18/18. The two code checkpoints are:

- `98f396836e905fdd59088c8c775345759cee4d01` — Copy quote values and verify retry, chronology, replay and freshness boundaries.
- `21806f7dbeeca342c25a3e4b66c487d6ef7f7d01` — Explain DAY instructions and exercise two isolated browser profiles across restart.

Review the hosted checks on the PR against main (`db0af4f215a7ffae73f15544f47bef774de7f34c` at checkpoint). This record covers local evidence only. Merge, deployment, migration and release remain outside the approval.

## 2026-12-23 · v1.4 authenticated paper execution · Local checkpoint PASS

The user authorized local checkpoints only. All 15 modified and four untracked inputs were backed up with SHA-256 checksums under `build/v14/precommit-1798065960389/`. This ledger update follows five scoped commits.

- `e56993d9e2a8188e5109c0e5d48188a6c7f64505` — Implement fixed-point paper orders, reservations and verified SQLite replay
- `e5e7e73ec9205ccec2bbf29f116f0d919c6c18a6` — Evaluate DAY orders on IEX observations behind authenticated loopback sockets
- `084ad30d965637896d8f74f9af30bff414ce0a5b` — Show advanced paper tickets, holds and cancelable orders in the terminal
- `3850f1fddd82b4951778b4528d1ed3319e10ad51` — Exercise paper lifecycle, storage faults, calendar boundaries and tenant isolation
- `7a13b3116b28bc6cc7d03fc1ad3a55346b8a4994` — Document v1.4 execution policy, isolated setup and checkpoint validation

Review reproduced a missing execution insert with SQLite RAISE(IGNORE). The writer now verifies the prior tail, exactly one new row, the account head and the persisted payload digest before commit. The three added tests cover skipped writes, changed or missing rows and DAY holds at early, summer and winter closes. The first expiry assertion incorrectly treated the last valid quote timestamp as durable. The corrected test checks its reset and compares all other fields.

Final WSL rerun passed 58/58 web, 16/16 focused execution and HTTPS, 7/7 browser and 1/1 recovery with no skips. npm ci, typecheck, lint, formatting and build passed. Each storage preset passed 391/391, PosixAuthority 12/12 and independent clients 3/3. The [report](v1.4-validation.md) identifies logs and screenshots. Reviewed files and browser assets passed the local credential scan. No native changes, portfolio migration or live order placement.

Next verify live-session behavior using disposable accounts and an exclusive local feed window. Keep the existing service running until the operator schedules the window. No push, merge, deployment or release authorization.

### Original implementation evidence

Started on merged PR #2 at `db0af4f215a7ffae73f15544f47bef774de7f34c` on the new local branch `codex/chronos-v1.4-execution`. Clean Windows index and worktree at branch creation. All ten WSL differences matched the index after CRLF normalization. No reset, normalization or existing account cutover. The running v1.3 service remains separate.

The [execution contract](v1.4-execution.md) records DAY orders, post-logout processing, reservations, costs, recovery and schema isolation. [Validation and release checklist](v1.4-validation.md) records the first fixture failure and resolution, timings, screenshots and local limitations. WSL Node 22.22.3 passed 55 web, 7 browser and one two-run recovery test. Storage Debug, Release and ASan/UBSan passed 391/391 each, PosixAuthority 12/12 and independent clients 3/3. Evidence stays under ignored `build/v14/`.

Reproduce the focused checks with `cd web && node --import tsx --test adapter/execution.test.ts adapter/secure.test.ts` (13 tests originally, 16 after review). Only a read-only IEX snapshot and closed-market refusal were checked against the real provider environment. No live v1.4 fill, migration, staging, hosted CI or release. Keep the v1.3 service and real portfolio untouched.

## 2026-12-22 · v1.3 live integration · PASS locally

Started clean at `d3f8195de70e463b0835e442454631eb0abf724d` on `codex/chronos-v1.3-auth`. [Verification report, screenshots and evidence](v1.3-live-verification.md). A dedicated WSL browser trust store accepted the loopback HTTPS service with normal validation. Two disposable profiles traded against live IEX observations. Identical IDs remained isolated, retries were idempotent, private state persisted and both streams reconnected after a process restart. Verified idle expiry by aging only a disposable session record. The v1.2 ledger was outside the test homes.

The user authorized local commits for the five reviewed paths only. Four tracked edits and one untracked report were preserved with SHA-256 checksums in `build/v13-live/precommit-1797973060293/`. The following commits precede this ledger update.

- `c9b815a1b52c081298be6bc0ad3a647272f74e8c` — mask invitations and improve form layout, quantity focus and Sell contrast
- `9d77d5407496ecf1f7ec188122e87bf224d8991f` — Chromium regression coverage
- `bbad072d43aefdb05f8112d2fb8564f8d73b570f` — trusted browser and live paper verification report

Checkpoint rerun in WSL with Node 22.22.3 used a fresh Linux web copy matching the reviewed sources. The live IEX results above are from the earlier trusted browser run. This rerun used disposable fixtures. Evidence under `build/v13-live/` includes

- `gate-web.rHpac5` — npm ci, typecheck, lint, format:check, production build and marker check passed. npm test 43/43, test:e2e 6/6 and test:recovery 1/1 passed with zero skips. Both recovery runs matched the report at LSN 44 and high-water 3.
- `gate-focused1` and `gate-focused2` — combined identity and HTTPS suites passed 5/5 twice, including CSRF, origin, ticket replay, revocation and account isolation.
- `gate-release.dAZL6a`, `gate-debug.Be41mi` and `gate-sanitizers.mkSmiH` — storage-enabled CTest 391/391 on each preset, including ASan/UBSan on sanitizers. Release PosixAuthority 12/12. Three independent Python clients agreed at LSN 27, high-water 2 and one trade.

Reviewed exact loopback Host, SNI and Origin checks, one-use session-bound WSS tickets and account checks inside paper writes. Configured credential values and PEM headers were absent from scanned inputs and browser assets. The local driver generates passwords and obtains invitations at runtime. It stays ignored with the logs, screenshots and test outputs. The v1.2 database modification time was unchanged. No native changes.

**REVIEW** — inspect `git diff d3f8195..HEAD --stat` for the two UI paths, one browser test and two documents. Everyday browser trust and renewal require operator setup. No hosted validation of this revision. Stop for release-readiness review. No publication, shared C++ access or real account cutover authorized.

## 2026-12-22 · v1.3 local identity · Local checkpoint verified

The user authorized scoped local commits only. All 20 original paths were accounted for. The additional .gitignore change protects TLS keys, certificate bundles and the local authentication directory. The ledger-only commit follows these revisions.

- `7d7c99dc5ed6d0621a4df13df8c055cbe9f8deda` — account-scoped paper writes, replay and terminal connections
- `2c0ab93399f22cdf6658d21b4099f8ff1c81ed0f` — identity, HTTPS and authenticated WebSockets
- `52b799b7156cf059398ad279b2ac6c733cc773a8` — security, isolation, restart and disposable migration tests
- `60462eec41ac875d9d4fb594ee862b7fc51c65c8` — local operator guide and architecture scope

Checkpoint rerun in WSL before staging. The fresh Linux web copy matched the workspace. npm ci, typecheck, lint, format, production build and bundle checks passed. Web 43/43, E2E 6/6 and recovery 1/1 passed with no skips. Two durable runs agreed at LSN 44, high-water 3. The five focused cases passed twice more. A disposable home verified refusal without TLS, interactive invitation issuance and certificate-verified HTTPS. The credential scan and Git ignore probes passed. The review confirmed session and CSRF checks, single-use ticket binding, authorization on private sends and account verification inside the write transaction.

Storage-enabled Debug, Release and ASan/UBSan each passed 391/391. PosixAuthority passed 12/12. All three independent clients matched the state below at LSN 27. Logs under build/v13-auth include checkpoint-web.WMqJOr, checkpoint-debug.qN5NFS, checkpoint-release.1eCiEP and checkpoint-sanitizers.HPZhEm. Raw precommit copies and SHA-256 hashes remain under precommit-661a46b307cb411e85e1b48069edba05 in that directory.

Review remains local to a trusted workstation. Operator TLS provisioning is required. Throttles reset on restart and browser profiles share session cookies across tabs. No live Alpaca verification, real account migration, shared C++ exchange authorization, hosted validation or publication was performed for this checkpoint.

### Original implementation evidence

Conditional user approval covers [implementation and disposable testing](../.agent/v1.3.md). Branch `codex/chronos-v1.3-auth` at `0393a276636b65930f3e3afb9748eb909e307586` plus unstaged work. See the [private terminal guide](v1.3-local-auth.md). Tested on WSL Linux storage with Node 22.22.3. Local evidence is under ignored `build/v13-auth/`.

- HTTPS and enrollment passed. A disposable HOME refused startup without TLS material, issued an invitation on a terminal and served the UI to curl with explicit CA verification. No trust store changed. Exact SNI, Host, Origin, CSRF and single-use session-bound WSS tickets protect the separate loopback entry. No C++ route.
- Account and session checks passed. Distinct users competed for one invitation. Duplicate names rolled back redemption. Tests exercised rotation, guessing limits, expiry, disable, concurrent tabs, hostile requests and logout. A separate concurrent-login probe confirmed revoking one session leaves the other usable. The two-user ticket test used identical order IDs and distinct fills, refused cancellation and forged ownership and kept lookups and holdings separate.
- Recovery and rehearsal passed. A trigger interrupted insertion and a child exited with an uncommitted transaction. Reopening retained initial cash. Repeating a committed request after reopening produced one fill with $99,800 remaining. A generated two-decision legacy fixture was backed up and replayed into an explicitly owned disposable account. Corruption, missing owner and repeat import failed. No real migration or live provider test.
- Fresh npm ci, typecheck, lint, format:check, npm test 43/43, production build, test:e2e 6/6 and test:recovery 1/1 passed without skips (`ci`, `matrix`). Five focused security and rehearsal tests passed twice more (`repeat1`, `repeat2`). Two durable browser runs reached LSN 44 and high-water 3 with identical state. Tested web sources matched the workspace. Scans found no configured Alpaca credential values in repository inputs, local evidence or browser assets.
- Storage-enabled CMake configure, build and CTest passed Debug, Release and ASan/UBSan 391/391 each. Release PosixAuthority 12/12. Independent Python client passed all three presets with LSN 27, high-water 2 and state `9ae4efb2994790d8e8599b581e32949ea66d05fa608a21ffe260f2e0b7310702` (`debug`, `release`, `sanitizers`). No native source edits.
- First failures retained. After WSL I/O trouble the earlier dependency copy was unreadable. Fresh installation loaded Argon2. TypeScript required an ES2022-compatible password round-trip check and typed socket options (`types`, `types2`). The initial socket assertion could consume a periodic snapshot, so tests identify replies explicitly (`tls`, `tls2`). The first browser loader added a namespace suffix to the esbuild executable path. Scoped tsx registration fixed loading (`browser`, `browser2`).

Stop for review. To repeat the focused checks run `node --import tsx --test adapter/identity.test.ts adapter/secure.test.ts` from web, expecting five passes. Shared C++ gateway participation, real portfolio cutover, publication and deployment remain blocked.

## 2026-12-21 · v1.2 stabilization checkpoint

Local commits on `codex/chronos-v1.2-paper` from `a5287d74220eb7f6d1ec295bf7808628f1b7261f`

- `1ecc8e37b5f6d72fa07af4562cffae717bfe3cfb` — quote status and Eastern formatting
- `55ee55b6496a3b72506258000fea9ed176ac0240` — terminal and chart presentation
- `92a9efa0b1620edb652a1c052df2580f9688ee2a` — freshness, time and browser regressions
- `3b377fbcf4de82c8880c24de0021872a830c6894` — stabilization report, captures and design-only handoff

Precommit rerun against matching sources in WSL passed all 391 tests in each storage-enabled preset. All three independent gateway clients reached LSN 27 and high-water 2 with identical state. Typecheck, lint, formatting, production build and bundle marker scan passed. Web 38/38, E2E 5/5 and recovery 1/1 passed without skips. Both recovery runs reached LSN 44 and high-water 3 with matching state. Local logs under `build/v12-stability/` include `check-debug.N5vYsZ`, `check-release.C3nCfs`, `check-sanitizers.E7eOS8` and `checkpoint.BEuoJ1`. Tests reject future quotes even one millisecond ahead and expired quotes at 10,001 ms. A skewed adapter clock can still interrupt eligibility. Authentication implementation awaits architectural approval.

[Plan](../.agent/v1.2-stabilization.md). Started clean at a5287d7. [Stabilization review and screenshots](v1.2-stabilization.md). Sampled 88 future-time transitions across three IEX symbols and zero expiries in 65 seconds. Separated clock skew from genuine expiry without changing the ten-second decision rule. Verified Eastern display, account persistence and exchange behavior. PosixAuthority 12/12, Debug, Release and sanitizers 391/391 each, three independent clients, web 38/38, E2E 5/5, recovery 1/1. Local working tree only. Next decision is [v1.3 architecture approval](v1.3-authentication-proposal.md).

## 2026-12-21 · v1.2 PASS for local testing

[Plan](../.agent/v1.2.md). The C++ book requires a counterparty. Preserve it for Exchange Simulation. Paper mode uses the same local origin boundary and provider with separate command IDs, risk checks, decisions and restart records. Never assign an IEX quote a book order ID or v4 storage guarantee.

Clean starting point 87166fae6b2c2734c9d8667290b930aea6a4478b. Local branch codex/chronos-v1.2-paper. Explicit permission for named staging and local commits only. M1–4 account and provider checkpoint b96030877b13a7312542b7cd33633820a8e8c1cb. M5–6 UI and browser checkpoint ad912b13dddf6479db9715bafcec6bb10381bcc3. [Account policy, screenshots and limits](paper-trading.md).

M7 evidence under ignored build/v12-check. Disposable WSL Linux archive plus working web files, Node 22.22.3, npm ci and Chromium. Compared changed web files to the validation copy byte for byte. Native sources, tests, launcher and contracts unchanged.

- CMake debug, release and sanitizers with storage ON using the existing GoogleTest source and fresh builds. CTest 391/391 each including 19 DurableGateway cases per preset. Release focused PosixAuthority 12/12. No sanitizer diagnostics observed. Independent python3 scripts/check_durable_gateway.py against all three reached LSN 27, high-water 2, one trade, identical final state 9ae4efb2994790d8e8599b581e32949ea66d05fa608a21ffe260f2e0b7310702.
- Focused paper tests 4/4 initially. Final matrix2 passed typecheck, lint, format:check, npm test 36/36, production build, static bundle synthetic-key scan, test:e2e 5/5 and test:recovery 1/1 with two independent runs agreeing to LSN 44, high-water 3 and state f1261020b7aea6171793a77d463eda068c934bd47e9e4ffccdb17f31d5813b53. No skipped web tests. Early ui1 typecheck found implicit chart time types, then matrix reported a second formatting pass needed in paper.mjs. Fixed and reran. No relaxed checks.
- Browser fixtures confirmed two paper decisions across refresh and adapter restart with $99,420 cash, six MSFT shares, $20 realized and $30 unrealized. Checked quote loss, cash and quantity feedback, duplicate lookup, cancellation rejection, original C++ trades and risk rejection. Reviewed Playwright desktop, tablet and phone captures, added mobile navigation and refined chart and order states. Axe checks passed on the tested mobile views.
- Read-only authenticated probe saw MSFT subscription, bars, quotes and trades. The actual WSL bash scripts/chronos-local.sh run with CHRONOS_PAPER_PATH=:memory: used the existing private configuration, with no credentials or quotes recorded. Chromium confirmed a live-reference simulated MSFT buy and sale, then placed and cancelled an independent resting C++ order. Both HTTP services ready, SIGINT released 8088, 8090 and 3000. See live12. No persistent user trades or brokerage orders.

Next command for local use is `bash scripts/chronos-local.sh`. Regular-session calendar coverage is 2026–2028. SQLite paper storage is experimental, separate from v4. No hosted CI, publication, merge, deployment or new release safety approval is implied.

## 2026-12-20 · v1.1 · local tests PASS · authenticated IEX unverified

[Execution plan](../.agent/v1.1.md) · [Setup and captures](local-terminal.md). Clean release base 858858b827eeec7f6c05b7fcd2c37e346fb44c93. Local branch codex/chronos-v1.1-terminal. No push, merge, Vercel change, release or deployment. V1.0.0 approvals remain scoped to that release.

### Reproduction and checkpoints

- Chromium against Next alone reproduced ERR_CONNECTION_REFUSED on 8090. Starting the adapter later did not reconnect the page. The old adapter returned ok without a gateway. A reload then showed browser connected and exchange disconnected. This reproduces the symptom without claiming to know the original machine state.
- 183c1bd1035d6cad7204485ec7c0714a292540ca added the Linux launcher, gateway-aware adapter health and initial retries. An opened socket is never automatically resumed by the trading UI. V4 login and reconciliation stay explicit.
- cf6e5c5cb57e9897754813dde047c3554e7c94e0 isolated IEX behind a separate origin-checked read-only socket and hardened startup and shutdown. e5f74ef82e7adf3d986a030f35b9104b41e19e26 added the research view, independent numeric ticket and fixture browser assertions. All changed web and launcher files at these checkpoints compared byte-for-byte with the Linux validation tree.

### Local validation

WSL Linux, Node 22.22.3, Chromium via Playwright, npm ci. Disposable archive of the release plus working sources. Unchanged C++ sources. Logs and disposable tree pointer under ignored build/v11-check.

- Storage ON using the AGENTS.md CMake commands. Focused Release PosixAuthority 12/12. Full Debug, Release and ASan/UBSan each 391/391. Independent python3 scripts/check_durable_gateway.py against each gateway reached LSN 27, high-water 2 and one trade with identical final state 9ae4efb2994790d8e8599b581e32949ea66d05fa608a21ffe260f2e0b7310702.
- npm run typecheck, lint, format:check, npm test 29/29 and npm run build passed. A scan of .next/static found neither synthetic build markers nor Alpaca credential variable names. Synthetic adapter tests cover request headers, auth denial, 429 cooldown, shared connection, malformed inputs, replacement bars, stale data, correction invalidation, reconnect and shutdown. No actual Alpaca credentials were available. Live access, entitlements and provider behavior remain unverified.
- npm run test:e2e 5/5. Real browser sessions matched 3 of 5 units at 100 ticks, cancelled, rejected a market buy above its risk bound and marked interrupted outcomes uncertain. Separate synthetic research adapter for chart assertions, no-key buyer, 375/768/1440/1920 widths and axe checks. npm run test:recovery 1/1 with two independent runs agreeing through LSN 44, high-water 3, one trade, final state f1261020b7aea6171793a77d463eda068c934bd47e9e4ffccdb17f31d5813b53. No web tests skipped.
- First failures retained locally. A single refused upgrade was consumed on development remount, so the test now holds the refusal until observed. A late Playwright route missed selection, then socket interception triggered closed-socket console errors. An independent fixture adapter fixed both. Axe rejected the chart image role with a focusable descendant. A labeled region passed. Typechecking caught a ProcessEnv mismatch and missing Candle import. Final reruns passed. The Linux one-command smoke confirmed both HTTP health responses and SIGINT released all three ports.

### Mounted WSL follow-up

The Windows-mounted dashboard announced Next readiness after 59 seconds but failed the HTTP check at the 120-second deadline. See mounted in build/v11-check. Checkpoint 50576c3787be50bab5dbaee9fcac25ab9c28e5ab changes only the Bash wrapper. It verifies a Linux-native web source snapshot for Windows drive paths. The focused rerun from the actual Windows project directory rebuilt the gateway, installed the isolated web dependencies and reached Next readiness in 516 ms after Next started. Both health endpoints returned ready. Chromium saw the simulated feed live, rested and cancelled an order, and SIGINT closed ports 8088, 8090 and 3000. See mounted-fixed. Earlier matrix results cover identical application sources.

Next command is `bash scripts/chronos-local.sh` from Linux or WSL. Expect the local URL and functioning simulator without keys. For authenticated evidence configure the private root environment locally and check the same venue during active trading. The synthetic captures establish UI behavior only. Keep deployment and release decisions separate.

## 2026-12-18 · M0 PASS · M1 open

Local main and cached origin/main at ed7f5f85c523674c2fa73546852afe4c1bed6274. Inspected the 335 tracked file inventory and 44 reachable commit subjects. Index initially clean. No fetch or branch change. Nine unstaged files (+429/-72) and three untracked files preceded the five setup documents.

Local ignored snapshot **build/preserve-ed7f5f8-20261218165802** holds raw copies, SHA256SUMS and tracked.patch. All twelve hashes matched on copy. Git diff --check passed for tracked changes. The patch alone omits new files. This backup is local and vulnerable to build cleanup. Keep it until changes are independently secured. In PowerShell from root, before further source edits run

~~~powershell
$d = 'build/preserve-ed7f5f8-20261218165802'
$rows = Get-Content "$d/SHA256SUMS"
if ($rows.Count -ne 12) { throw 'Incomplete inventory' }
foreach ($row in $rows) {
  $hash, $path = $row -split '  ', 2
  foreach ($file in @($path, "$d/$path")) {
    if ((Get-FileHash -LiteralPath $file -ErrorAction Stop).Hash -ne $hash) { throw $file }
  }
}
~~~

After intentional edits compare drift with the snapshot and record a new baseline. Never overwrite newer work.

| Original state | Paths relative to root |
| --- | --- |
| Modified | benchmarks/prepared_handoff_probe.cpp, docs/phase7c2a3b16c1-implementation-report.md |
| Modified | include/chronos/exchange/prepared_handoff.hpp, include/chronos/journal/posix_storage.hpp |
| Modified | src/journal/posix_storage.cpp, src/journal/prepared_handoff.cpp |
| Modified | tests/CMakeLists.txt, tests/journal/test_binding_allocation.cpp, tests/journal/test_storage_format.cpp |
| Untracked | docs/phase7c2a3b16c2-implementation-report.md, docs/phase7c2a3b16c2-posix-authority-design.md, tests/journal/test_posix_authority.cpp |

## What exists

Order book and matching feed the exchange, risk and session logic and loopback TCP gateway. The web adapter and terminal are separate clients. Simulation, event logs and snapshots provide diagnostic tooling. Journal code separately implements POSIX storage, reopen, canonical verification, semantic replay and prepared binding. See docs/phase7c2-durable-recovery-design.md and docs/phase7c2a3b16c2-posix-authority-design.md.

5511200 introduced isolated prepared handoff. Despite wording in the 16c.1 report, ed7f5f8 already committed cleanup guards and regressions. Review residual audit changes by hunk. The mixed tree adds FreshPosix and a shared preview/append planner. CMake references the new test by name. Omitting untracked sources breaks the storage build.

## Evidence and blockers

The 16c.2 report records 356/356 each Debug, Release and sanitizers and 11/11 focused Release on mixed sources. Historical only. No new full matrix or performance run in M0.

Setup run on Windows and WSL Linux with CMake 3.28.3 and GCC 13.3. Default Release configuration succeeded but the storage target was absent because CHRONOS_ENABLE_STORAGE_EXPERIMENT defaults OFF. A temporary copy attempt failed on shell path expansion before building. Retried with explicit /tmp/chronos-ed7f5f8-165802, copied native sources and cached GoogleTest f8d7d77, using the AGENTS.md focused recipe with FETCHCONTENT_SOURCE_DIR_GOOGLETEST pointing to that copy.

Fresh genesis only. Independent restart trust, owner attach, allocator reconciliation and client acknowledgment recovery remain unresolved. A visible commit can precede failed installation. Never infer safe retry from missing output. No live durable gateway or power-loss proof.

**M0 final check** — Release storage target built. ctest --preset release -R PosixAuthority --no-tests=error passed 11/11 in 3.53 s. Temporary log at /tmp/chronos-ed7f5f8-165802/build/release/Testing/Temporary/LastTest.log. Compiler emitted a sign-conversion warning in test_storage_reopen.cpp:206. Rechecked all 12 originals and copies against SHA256SUMS. Index still clean and git diff --check passed.

## M1 REVIEW · 2026-12-18

2026-12-18 [M1 execution plan](../.agent/M1.md). Reverified all 12 pairs.
Additional raw snapshot build/m1-input-20261218 includes the setup documents
and restricted_replay.hpp. Sandbox WSL access initially failed with E_ACCESSDENIED.
Approved WSL access succeeded. The M0 Linux temporary copy was absent, so
the new native run uses /tmp/chronos-m1.RFy0yWRQ and a copy of
build/release/_deps/googletest-src.

The initial Release focused run passed 11/11 in 3.09 s on WSL2 Linux
6.6.87.2, GCC 13.3.0, CMake 3.28.3, GoogleTest f8d7d77c. Before production
edits, built chronos_binding_allocation_tests with the two new regressions
and ran `ctest --preset release -R "SnapshotsCaller|WriterRejectsAppend" --no-tests=error`.
Both failed in 0.08 s. Recorded Open args[0] was 2 instead of 1 with different
canonical state. The nested append succeeded and the held LSN was 2 versus
returned 1. See the two implementation reports for fixes and coverage.

WSL cleared /tmp before the incremental rebuild. The original run logs expired.
The /var/tmp reconstruction attempted the later test source against the
original headers and failed at test_binding_allocation.cpp:299 (missing
confirmed_hook_for_test). Automatic review rejected removing newer test
logic from the disposable reproduction. See build/m1-evidence/repro-build.log.
The candidate uses all current tests in /var/tmp/chronos-m1-candidate-20261218.

Candidate native manifest build/m1-evidence/sources.log SHA-256
`bcc12325044c83963a8df55ac888010c15d22ae5921b7c6d8d8961b7a4999ca2`
matched workspace via sha256sum -c. Release storage and allocation targets
rebuilt. `ctest --preset release -R "PosixAuthority|PreparedHandoffAllocation|BindingAllocation" --no-tests=error`
passed 20/20 (3.36 s, build/m1-evidence/fix.log). Expected full count
359 = 356 + SnapshotsCallerBeforeClone, WriterRejectsAppendDuringPlanCleanup
and InconsistentWriterRefusesBeforeAppend. [Reader audit and M2 plan](../.agent/M2.md)
records the opaque-tail distinction for the subsequent review.

- [x] Run the hash block above, then git show ed7f5f8 and git diff HEAD -- src/journal include/chronos tests. Map cleanup guards, prewrite exceptions and postwrite failure transitions to named tests, including the untracked test. Keep the combined working tree intact.
- [x] Run the focused AGENTS.md recipe and build chronos_binding_allocation_tests. Exercise allocation and cleanup tests as part of the full matrix. Add failing coverage for uncovered transitions before fixing them in the isolated path.
- [x] Run all three storage-enabled presets per AGENTS.md. Check discovery against historical counts, investigate differences and record exact logs. Reconcile both reports and request safety review against M1 in autonomous-roadmap.md. No gateway changes in M1.

### M1 technical checkpoint · human decision pending

Base ed7f5f8 plus the mixed tree above, the new restricted_replay.hpp edit,
and .agent/M1.md and .agent/M2.md. Index clean. Local review copies and
checksums in build/m1-review-20261218. Reverified both preserved input sets
(12 and 18 files). Native manifest matched again after the matrix.

From the WSL candidate directory, for each p in debug, release, sanitizers:

~~~bash
cmake --preset "$p" -DCHRONOS_ENABLE_STORAGE_EXPERIMENT=ON -DFETCHCONTENT_SOURCE_DIR_GOOGLETEST="$PWD/googletest-src"
cmake --build --preset "$p" -j 4
ctest --preset "$p" --no-tests=error
~~~

| Preset | Passed | Seconds | Local evidence |
| --- | ---: | ---: | --- |
| Debug | 359/359 | 32.14 | [CTest](../build/m1-evidence/debug-test.log) |
| Release | 359/359 | 17.01 | [CTest](../build/m1-evidence/release-test.log) |
| ASan/UBSan | 359/359 | 77.31 | [CTest](../build/m1-evidence/sanitizers-test.log) |

All three sorted name lists have identical SHA-256 c4d7014cd4cd75ec68a6c5a426a6164f6fa9055f55dcb22113c3116ff640f678.
Each includes 12 PosixAuthority cases. Full LastTest copies (*-full.log)
showed no sanitizer diagnostics or disabled-test notices. Confirmed address
and undefined instrumentation on storage tests and their implementation.
Build logs retain GCC warnings including SHA padding bounds (update keeps
used_ below 64), test allocation overrides, aggregate initialization and
signed conversions. No warning or sanitizer settings were relaxed.

Review [16c.1](phase7c2a3b16c1-implementation-report.md) and
[16c.2](phase7c2a3b16c2-implementation-report.md) for operation capture,
guard lifetime, exact confirmation and retry classification. A visible
commit may lack installation or acknowledgment. Process exit only.
Reviewer pending. Require named safety acceptance before relying on M1.
Next after review: add M2 disposable preflight fixtures per .agent/M2.md,
build chronos_storage_format_tests and run the Preflight filter. Keep the
candidate local. M2–M7 and release acceptance remain open.

## M2 independent reader work · 2026-12-18

Plan adjustment: the roadmap requires review before reliance on M1 authority.
The standalone Writer and in-memory Archive fixture can exercise the reader
independently. M1 remains REVIEW. No writer attachment or M1 acceptance is
inferred. Rechecked all 20 M1 checkpoint pairs. Same base and index.
Follow [M2 plan](../.agent/M2.md) using apps/storage_inspect/main.cpp,
canonical_transaction and semantic_replay. Retain logs in build/m2-evidence.

Native candidate /var/tmp/chronos-m2-20261218 uses the M1 toolchain and a
fresh build with the same cached GoogleTest. Manifest sources.log SHA-256
5a9be1e0ef2ce7508ae563eb7bed97bdde30f4f9ea5c565c68b4e7f775b01424
matched the workspace before the matrix. Built chronos_storage_format_tests
in Release. The first `ctest --preset release -R Preflight --no-tests=error`
failed 1/1 in 0.26 s because the old CLI returned usage (2) for a valid
checkpoint. See [initial-test.log](../build/m2-evidence/initial-test.log).
After implementing the [operator procedure](restart-preflight.md), rebuilt
and ran `ctest --preset release -R "Preflight|SemanticReplay|PosixAuthority|CanonicalTransaction" --no-tests=error`.
Passed [27/27](../build/m2-evidence/focused-test.log) in 10.50 s. Four
Preflight tests bring expected storage-enabled discovery to 363.

Review findings: archival verification accepts a valid prefix followed by
opaque bytes. CleanSnapshot checks the tail, temporary name and directory
permissions under the existing shared lock. The inspector consumes externally
supplied expectations and replays the copied prefix after releasing the lock.
The test CLI invokes the production binary and compares directory file names
and SHA-256 values around every invocation. A structurally valid gated record
with recomputed request and state hashes failed semantic replay as intended.
Freshness of the external record remains an operator trust assumption.
README's earlier claim that the standalone writer was absent contradicted
CMake and the running tests. The experimental reader and writer are separate
from the live TCP owner.

### M2 REVIEW · 2026-12-18

Ran the M1 matrix commands in the M2 candidate with the same CMake, GCC,
WSL and GoogleTest versions. Rechecked the candidate source manifest against
the workspace. Each storage suite discovered the same names (sorted list
SHA-256 4037a9da1300b5f877df171834b55d056ace2d362420dc07c6065b4a61458043).
The exact delta from M1 was the four Preflight tests. No disabled-test or
ASan, UBSan or leak diagnostics in the three full logs.

| Build | Passed | Seconds | Evidence |
| --- | ---: | ---: | --- |
| Storage Debug | 363/363 | 35.40 | [CTest](../build/m2-evidence/debug-test.log) |
| Storage Release | 363/363 | 21.53 | [CTest](../build/m2-evidence/release-test.log) |
| Storage sanitizers | 363/363 | 83.32 | [CTest](../build/m2-evidence/sanitizers-test.log) |
| Default Debug local | 276/276 | 5.65 | [CTest](../build/m2-evidence/default-test.log) |

Default Debug used /var/tmp/chronos-default-20261218 with the same source
manifest, dependency override, no storage option and -j 3. All 276 names
are present in the storage suite. The 87 additional names belong to the
storage and binding allocation targets. Build logs and LastTest copies
are local in build/m2-evidence. Review snapshot build/m2-review-20261218
includes the prior mixed tree and the new reader, tests and documentation.

Independent M6 work while awaiting safety review: .github/workflows/ci.yml
now defines a storage matrix alongside default Debug. Parsed the workflow
with PyYAML, checked the shell steps with bash -n and ran its discovery and
sanitizer checks locally on all three builds (see
[ci-check.log](../build/m2-evidence/ci-check.log)). Hosted Actions and
artifact upload remain unverified. M6 remains open.

**Next decision** — named reviewer pending for M1 isolated authority and
M2 external trust assumptions. M3 relies on both and requires approval
before using them for writable restart. After acceptance, start with a
disposable split-history test against uninterrupted execution. Inspect
the existing ContinueClean path and run
`ctest --preset release -R "StorageContinuation|Preflight" --no-tests=error`
before wiring reconstruction. No merge or release decision has been made.

## Independent M6 verification work · 2026-12-18

M1 and M2 remain in review. [Execution plan](../.agent/M6.md) covers
offline histories, malformed inputs and the existing experimental probe
without depending on a writable restart. Verified 29 M2 raw copies and
all workspace counterparts. Base, index and environment as above.

Same WSL directory as M2, with updated probe and test sources, separate
logs in build/m6-evidence and fresh benchmark directories. Native sources.log
SHA-256 c45df304e1ea273b1dd26a643515c6983edee4e4bed25ddf59e96ef3be504db2.
Both Release probe targets rebuilt. The uninstrumented default invocation
succeeded. See [commands, raw samples and analysis](measurements/handoff.md)
for six instrumented runs. Baseline used the M2 checkpoint probe source.
The first raw export verification looked for samples-journals instead of
sample-journals and stopped before writing CSV. Correcting the lookup
verified 558 file pairs. All three workloads reproduced their bytes.
Trading median of run p50s rose 135.54 to 147.51 ms with higher sync times.
Review of that variance is pending.

Rebuilt chronos_storage_format_tests and chronos_binding_allocation_tests,
then ran `ctest --preset release -R "SeededHistory|MalformedCorpus|PosixAuthority" --no-tests=error`.
[14/14 passed](../build/m6-evidence/focused-test.log) in 5.92 s. Seeds
17, 20261218 and 4294967295 drive three 38-operation histories against
a separate directly invoked isolated Exchange. Verified results and exact
canonical state per operation, stored payloads, replay state and unchanged
file hashes. These paths share the matching implementation. The corpus
exercises all truncations of a gated Open and flips each request byte
individually with the recorder and outer digests recomputed. All refused.

### Independent checks · REVIEW

Same storage matrix commands as M1, native manifest verified against
workspace after testing. Sorted discovery SHA-256 across the three builds
4c33bb85773b074932178435c8df7df67b5132c88f74f057ea12824a16430c8a.
Only SeededHistory and MalformedCorpus added since M2. No disabled-test
notices or sanitizer diagnostics found in full logs. The updated CI discovery
and sanitizer steps passed locally ([output](../build/m6-evidence/ci-check.log)).

| Build | Passed | Seconds | Evidence |
| --- | ---: | ---: | --- |
| Debug | 365/365 | 46.24 | [CTest](../build/m6-evidence/debug-test.log) |
| Release | 365/365 | 22.07 | [CTest](../build/m6-evidence/release-test.log) |
| ASan/UBSan | 365/365 | 95.06 | [CTest](../build/m6-evidence/sanitizers-test.log) |

Review snapshot build/m6-independent-20261218 includes the prior mixed
tree, the probe, test and workflow changes, report, two CSV files and
plan. No staging, commits or publication. M6 remains open for performance
review, hosted CI and final candidate validation.

**BLOCKED at M3 dependency** — the roadmap requires human safety review
before relying on changed authority and recovery semantics. The outstanding
decision is acceptance of M1 isolated confirmation and M2 checkpoint trust
for writable isolated restart. Reviewer pending. Once accepted, record
reviewer and scope and run the StorageContinuation and Preflight command
above before building the split-history M3 reproducer. Gateway integration,
restart demos, final web checks and release packaging depend on that work.

## M3 REVIEW · 2026-12-18

Approval from the project requester (explicit “Yes” in this thread).
M1 and M2 PASS for implementing and testing isolated writable recovery.
Approval covers the M1 authority and M2 trust assumptions for M3.
Merge, live publication and release remain separate decisions.
Reverified all 33 build/m6-independent-20261218 pairs on the same dirty
ed7f5f8 base and clean index. M6 native manifest matched before editing.
The [M3 plan](../.agent/M3.md) follows the
[12/12 baseline](../build/m3-evidence/baseline.log) in 2.23 s using
`ctest --preset release -R "StorageContinuation|Preflight" --no-tests=error`.

First Release build with SplitHistoriesMatchEveryRecordAndNextAllocation
failed because PreparedHandoff had no resume API (initial-build.log).
After implementing it the split test passed in 0.64 s. The expanded
`ctest --preset release -R "PosixResume|PosixAuthority|Preflight|StorageContinuation|Exhaustion" --no-tests=error`
passed 38/38 in 6.05 s. Extended SeededHistory to restart at LSN 20 and
compare all remaining outcomes, payloads, canonical bytes and both final
files. Rebuilt Release and ran `ctest --preset release -R "PosixResume|SeededHistory|PosixAuthority" --no-tests=error`
with [20/20 passing](../build/m3-evidence/seed-test.log) in 7.05 s.

The [restart runbook](restart-preflight.md) documents the operator assertion,
private replay, pinned paths and exclusive lock. V1 supports at most 128
operations from a zero allocator. OrderIdAllocator.PrivateExhaustionIsCheckedWithoutWrapping
exercises the real final private ID separately. The resume tests reject a
structurally consistent maximum high-water that contradicts execution and
refuse further appends at sequence capacity. No promotion to live scope.

The M1 matrix commands ran on /var/tmp/chronos-m2-20261218 with updated
sources and the same toolchain. Native build/m3-evidence/sources.log SHA-256
748b67825faac2e622e71254c75e76beffc0aa03fad5ff633a92604a25c45a62
matched the workspace. Sorted names across presets SHA-256
de808d0f45f96ce1af1dc41344612f37101b589f288146e65a137411384497c4.
The seven PosixResume tests account for the full increase. Local workflow
discovery and sanitizer checks passed. No disabled-test notices or sanitizer
diagnostics found in the complete logs.

| Build | Passed | Seconds | Evidence |
| --- | ---: | ---: | --- |
| Debug | 372/372 | 50.00 | [CTest](../build/m3-evidence/debug-test.log) |
| Release | 372/372 | 20.30 | [CTest](../build/m3-evidence/release-test.log) |
| ASan/UBSan | 372/372 | 104.05 | [CTest](../build/m3-evidence/sanitizers-test.log) |

Review snapshot build/m3-review-20261218 includes earlier work, updated
reader, handoff, tests, CI discovery, runbook and plans. Exclusive ownership
was tested with a process winning between verification and attachment.
Byte-identical replacements failed the pinned inode check. Process exits
around lock acquisition left exact file contents. A failed directory sync
after restart left a visible later terminal while installation was suppressed.
An older checkpoint could not authorize retry.

**Next decision** — review M3 and the [M4 live mutation inventory and
proposed semantics](../.agent/M4.md). V3 currently accepts an empty Hello,
assigns connection-local IDs and dequeues reports on socket writes. The
isolated v1 schema cannot represent live allocation, kill controls or public
subscriptions. Require a decision on the versioned live profile, principal
credentials, retention of orders on transport loss, request replay and report
acknowledgment before integrating. After approval run
`ctest --preset release -R "Gateway|Protocol|OrderIdAllocator" --no-tests=error`
to establish the default baseline. M4–M7 remain open. No merge authorization.

### Independent gateway and web baseline · 2026-12-18

The gateway baseline requires no change to live semantics, so it ran while
the M4 decision was pending. All 35 M3 checkpoint pairs and the native
manifest matched first. Rebuilt Debug chronos_gateway and Release in the
M3 WSL directory. The Gateway, Protocol and OrderIdAllocator filter above
passed [45/45](../build/m4-baseline/gateway.log) in 1.62 s.

Copied all 25 tracked web files into a new web directory there. The
web-sources.log digest is 8be8e60590a896f5f6cf161f05cea572a78f8856cfdcb05b4822ccc878e94354.
Node 22.22.3 (the installed 22.x patch, .nvmrc pins 22.22.2), npm 10.9.8,
cached Chromium 1208. Used NEXT_TELEMETRY_DISABLED=1. In web ran
`npm ci --prefer-offline --no-audit --no-fund`, then npm run for typecheck,
lint, format:check, test, build and test:e2e in order. All commands passed.
The install warned about deprecated ESLint 9.39.5. Retained logs in
build/m4-baseline including [20/20 unit](../build/m4-baseline/test.log),
[Next.js build](../build/m4-baseline/build.log) and
[5/5 end-to-end](../build/m4-baseline/test-e2e.log) with zero skips.
The browser test exercises a real loopback trade, report isolation,
partial fill, cancellation, risk rejection, accessibility, responsive layout
and the existing uncertain disconnect state. Two durable recovery demos
remain dependent on M4. Updated the [architecture map](architecture.md) and
README to reflect the current implementation. Revalidate after integration.

### M4 BLOCKED · human safety decision

The requester approved the M1 and M2 assumptions for isolated recovery.
The roadmap requires a separate decision before the live gateway relies on
M3. Awaiting review of the [M4 proposal](../.agent/M4.md), particularly the
new live format, exclusive global ID publication, authenticated reconnect,
request deduplication, explicit report acknowledgments and the lifetime of
resting orders across transport loss. The volatile baseline above is complete.
On acceptance record scope and reviewer, then add startup refusal and
protocol compatibility tests before enabling durable admission. M5 depends
on that mode. Final measurements and release validation need that candidate.

Rechecked all six preserved inventories, all 150 native and 25 web source
hashes, the clean index and git diff --check. Documentation updates after
the M3 snapshot are preserved in build/m4-baseline/pre-review.

## M4 active · 2026-12-18

The requester approved M3 and the [M4 live design](../.agent/M4.md) with
“yes” in this thread. M3 PASS for M4 implementation and tests. No merge
or release approval. Rechecked six preserved inventories and recorded all
36 dirty paths in build/m4-input-20261218 on ed7f5f8, index clean.
The 45-test v3 baseline above applies. Start with version isolation and
startup refusal tests, then add the separately versioned live journal.

### M4 implementation and verification · 2026-12-18

Unstaged on ed7f5f8. [Protocol and runbook](durable-gateway.md),
[live replay and checkpoint](../src/gateway/durable.cpp),
[owner loop](../src/gateway/tcp.cpp) and [tests](../tests/gateway/test_durable.cpp).
The default v3 service and adapter remain volatile. V4 is an explicit option
in the Linux storage build. It uses a stable principal as session ID, retains
orders on disconnect, persists business rejects as retry decisions and
requires acknowledgments for private reports. A second synced directory
holds the independently retained live anchor. Startup after transport loss
records outstanding disconnects before listening. The CLI exposes shutdown
failures. All fallible candidate work and response buffer reservation precede
installation. No live test-hook symbols appeared in the Release gateway
check with nm -C.

Evidence is in [build/m4-evidence](../build/m4-evidence) on this machine.
The initial Release chronos_durable_gateway_tests build failed on missing
DurableConfig (red.log) and subsequently missing constructor linkage
(first.log). After implementing startup the first 2 tests passed. Loopback
and fault runs passed 7, then 12 cases. Adding feed gap and checkpoint
failure tests produced 386/386 in both Debug and Release. The final three
fixtures independently encode genesis for scope and uint64 exhaustion and
pause before installation to assert zero premature output. Their addition
accounts for 389 total, all 372 M3 cases plus 17 DurableGateway cases.

Used Ubuntu 24.04 WSL, native Linux filesystem, GCC 13.3, CMake 3.28.3,
cached googletest-src and /var/tmp/chronos-m2-20261218. Native inventory
final/sources.log SHA-256
bc16598f47023d8f3bdf3bc8be8bf9c78fc9fe85ce49ced6de7f7ba1ad02c43d
covers 153 paths. The independent Python client was added after native
builds and is identified separately in final/trace-source.log. Ran the
AGENTS.md commands with the cached FetchContent source override. Release
filter DurableGateway|PosixAuthority|GatewayGate passed
[29/29](../build/m4-evidence/final/focused.log). Gateway|Protocol|OrderIdAllocator
passed [62/62](../build/m4-evidence/final/gateway.log). Also ran the durable
executable unfiltered in one process, 17/17. Storage-disabled Debug in
/var/tmp/chronos-default-20261218 passed [276/276](../build/m4-evidence/default-test.log).
Storage Debug passed [389/389](../build/m4-evidence/final/debug-test.log)
and Release [389/389](../build/m4-evidence/final/release-test.log).

Reproduced the manual CLI sequence on disposable files. Inspection left
hashes unchanged and an empty restart matched the initial digest (cli.log).
Ran [the Python wire client](../scripts/check_durable_gateway.py) against
all three builds. It verified both participants' execution bytes, market
events, command and terminal linkage, replay at LSN 19 and 27, high-water 2,
one trade and an unchanged resting bid after duplicate accepted and rejected
requests. See [Release trace](../build/m4-evidence/final/release-trace.log).
The three presets used separate random epochs and credentials.

Rechecked the 25 unchanged web sources and repeated the M4 baseline web
commands with Node 22.22.3 and cached Chromium. npm ci again warned about
ESLint 9.39.5. Typecheck, lint, formatting, production build,
[20 unit tests](../build/m4-evidence/web-test.log) and
[5 browser cases](../build/m4-evidence/web-test-e2e.log) passed on v3.
These checks do not count toward the two v4 browser recovery demos.

[ASan/UBSan](../build/m4-evidence/sanitizers-test.log) passed 389/389 in
127.23 s. All three name inventories have SHA-256
1523b8871554502a856aabee41a7bcd7dce02ac37e7ef19b4aa5680c2dfc42dd.
Ran the updated CI discovery, wire trace and sanitizer diagnostic checks
locally on all applicable presets. No disabled cases, sanitizer diagnostics
or unexpected name changes. Compared traces after masking only the random
epoch. The bytes matched. Source and web manifests rechecked. See
[validation](../build/m4-evidence/final/validation.log). Hosted CI has
not run. Review snapshot build/m4-review-20261218 includes the dirty tree,
tracked.patch and raw SHA256SUMS. Seven earlier inventories verified.

### M4 REVIEW · safety gate before M5

The gateway passed the technical checks. The roadmap requires human review
before relying on changed recovery, allocator identity and live publication.
Review the [v4 contract](durable-gateway.md) and the [M5 plan](../.agent/M5.md).
Decide whether to use this checkpoint for the two browser demos on a trusted
single-operator machine. The proposed adapter keeps v4 credentials server-side,
uses a dedicated pair of principals and requires a browser session bound to
the operator for reconnect. Origin alone cannot prove that identity.

The experimental local bearer token is clear on loopback. A coordinated
rollback of the journal and independent trust data across process restart
cannot be detected. The 128-operation budget includes all live mutations.
No compaction or automatic resolution of ambiguous writes is supported.
No merge, release or external publication authorized. After approval rerun
`python3 scripts/check_durable_gateway.py build/release/chronos_gateway`
on Linux and expect the verified trade and snapshot above before adapter
integration. Final M6 live measurements and M7 clean candidate, recording
and sign-offs remain open.

### Independent M6 evidence check during M4 review · 2026-12-18

Verified the 51 raw M4 checkpoint copies against the working tree on
ed7f5f8 before editing. The M4 decision above remains pending. Added
[an offline measurement check](../scripts/check_handoff_measurements.py)
and a CI step to the default build. The first run identified a reporting
error in the growing workload. Run 6 p50 was 691,224,811 ns, which rounds
to 691.22 ms. Corrected the table and preserved both original CSV files.

Ran `python3 scripts/check_handoff_measurements.py` via the workflow step
in WSL. The local YAML harness initially assumed every step had a name.
After fixing the lookup, all 1,080 observations, 198 summary rows and
three published rows passed. Five temporary edits were refused, covering
the old table entry, duplicate sample, allocation bytes, p50 and stage name.
See [first failure](../build/m6-report-audit-20261218/first.log) and
[checks](../build/m6-report-audit-20261218/verified.log).
Only candidate mode statistics can be recomputed from the published raw
data. The performance review remains open. No native or web source changed.
The next dependent action remains M4 safety approval before M5 integration.

## M5 active · 2026-12-19

The requester explicitly approved the M4 contract for M5 implementation and
testing. M4 PASS for this use only. No merge or release. Verified nine
earlier inventories and saved 52 dirty paths plus tracked.patch in
build/m5-input-20261219 on ed7f5f8, index clean. Rechecked M4 native source
hashes, rebuilt the Release gateway and ran the independent Python client
in the existing Linux build. LSN 19 and 27 matched the prior state digests,
one trade and two IDs (build/m5-evidence/baseline.log). Follow
[the recovery demo plan](../.agent/M5.md). Keep the default v3 path.
Use a separate private operator code for the browser, dedicated v4
principals and explicit reconnect to the pinned epoch. Preserve the client
session in memory across gateway process restarts. Do not persist secrets
in web storage or infer operator authority from the Origin header.

### M5 technical PASS · 2026-12-19 · implementation and tests only

[Walkthrough, screenshots and recording](recovery-demo/README.md) and
[script](../web/e2e/recovery.mjs). Added the opt-in browser profile,
authenticated access, exact intent retries, report receipt after UI
application, duplicate suppression, live snapshot gating and explicit
reconnection. The adapter must survive the gateway. An exclusive empty
marker beside the operator code prevents accidental reuse of a session by
a second adapter. It cannot grant recovery authority. No change to the
approved storage or wire format. Browser net fills are session-derived.
M5 review snapshot build/m5-review-20261219 includes overlapping work,
raw hashes and tracked.patch. Index clean, no commits or publication.

Local logs under build/m5-evidence on WSL as for M4. Initial v4 adapter test
failed with invalid frame in red.log. The first native two-restart test
expected a new order acknowledgment before an outstanding report. Retained
focused.log and added exact request and internal ID checks for redelivery.
The initial adapter restart regression failed in client-red.log. After the
marker fix, web1/typecheck.log exposed an overly broad ProcessEnv parameter.
Restricted the input type to environment strings. web2 passed the suite.
web3 includes the additional independent journal audit and video capture.

Ran AGENTS.md with the same GoogleTest override, storage enabled, building
both focused executables. Release PosixAuthority|DurableGateway
[31/31](../build/m5-evidence/retry-focused.log). Full [Debug](../build/m5-evidence/debug-test.log),
[Release](../build/m5-evidence/release-test.log) and
[ASan/UBSan](../build/m5-evidence/sanitizers-test.log) each passed 391/391.
Identical discovery, two additions for corruption refusal and FIFO with
risk reservations through two restarts. Repeated local workflow discovery,
independent client and sanitizer checks. No disabled tests or sanitizer
diagnostics. See [CI checks](../build/m5-evidence/final/ci-check.log).
Native and script inventory final/native.log SHA-256
3181815496b3b6143f9ee07dae26c6f5096704f3cf0a109ebb1d0655c4bf98d4.
Web inventory final/web.log SHA-256
959f534c1697fe3f71c69cd9f9f3bd1e85fdaa3a15e51b097e36af7c9b0bfaa3.

Ran npm ci --prefer-offline --no-audit --no-fund, typecheck, lint,
format:check, test, build, test:e2e and test:recovery with Node 22.22.3.
[23/23 unit](../build/m5-evidence/web3/test.log),
[5/5 v3 browser and launcher](../build/m5-evidence/web3/test-e2e.log),
[2/2 recovery histories](../build/m5-evidence/web3/test-recovery.log)
in one browser test. Chromium played the 1440×1360 recording and sought
to 2, 8 and 14 seconds. Each run stopped and inspected four times,
restarted three times, denied a second browser, dropped an installed order
reply and reconciled a single order ID 3. All four state digests matched
between independent epochs. The Python reader checked five exact decisions
and checkpoint links. Native process exits before install and reply remain
covered. Hosted CI and release review are outstanding. Continue independent
M6 measurement and M7 packaging without merging.

### M6 REVIEW · 2026-12-19

The [independent work](../.agent/M6.md) now includes a
[restart and retry benchmark](measurements/live-restart.md). The verified
M4 source inventory was reconstructed on Linux, with tests off for the
baseline build. The two storage-enabled Release gateway executables were
byte-identical (build/m67-evidence/binaries.log). Ran
`python3 -B scripts/measure_live_restart.py M4_GATEWAY M5_GATEWAY`.
44 histories including warmups produced matching byte counts and replay
state per workload. Verified all four table rows against the raw CSV.
A duplicate request consumed zero additional trading decisions. Reopening
the session added 652 journal bytes for connect and disconnect. Baseline
and candidate timings varied despite identical executable bytes.

Correctness includes the seeded, malformed, contention, capacity and
process-exit suites in the 391-case native matrix. Performance acceptance
remains a review decision, particularly the previously recorded isolated
handoff sync variation. No performance guarantee. Review checkpoint
build/m6-review-20261219. Continue M7 packaging and fresh validation.
No change to ownership, the storage profile or the network contract.

## M7 active · 2026-12-19

[Plan](../.agent/M7.md) and [candidate notes](release-candidate.md).
On WSL created a separate Linux source directory from git ls-files -co
--exclude-standard with a NUL-separated inventory. SHA-256 of
build/m67-evidence/source-inventory.log is
63768457579b38b3f5dce1da9a047fbece826b3368e7525e7e17133732798183.
All 369 paths matched after copying and after the browser tests. This
copy has no Git metadata. Subsequent packaging edits cover documentation,
captured observations and measurements only. No clean commit is implied.

Used GCC 13.3, CMake 3.28.3 and fresh FetchContent checkouts, without
the M5 source override. The separate default build used -j 2. Storage
builds used -j 4. Fresh [default](../build/m67-evidence/fresh-default-test.log)
passed 276/276, [Debug](../build/m67-evidence/fresh-debug.log) and
[Release](../build/m67-evidence/fresh-release.log) each passed 391/391.
The shared filename fresh-build.log now contains the Next build output.
The first fresh native Debug build stdout was overwritten by that log.
The Debug configure, full test output and client results remain available.

Set npm_config_cache and PLAYWRIGHT_BROWSERS_PATH to new directories.
Ran npm ci --no-audit --no-fund, npx playwright install chromium, typecheck,
lint, format:check, test, build, test:e2e and test:recovery. System browser
libraries were already installed. New downloads included 381 packages and
Chromium 1208. [23 unit](../build/m67-evidence/fresh-test.log),
[5 v3 end-to-end](../build/m67-evidence/fresh-test-e2e.log) and
[both recovery runs](../build/m67-evidence/fresh-test-recovery.log) passed.
All eight inspections matched the M5 recorded state digests, LSNs, trade
counts and order ID high-water values. [Sample results](recovery-demo/observations.csv)
exclude credentials and epochs.

## M7 REVIEW · 2026-12-19

Fresh [ASan/UBSan](../build/m67-evidence/fresh-sanitizers.log) passed
391/391 with no sanitizer diagnostics. All three storage discovery lists
matched M5. The independent gateway client passed on
[Debug](../build/m67-evidence/fresh-client.log),
[Release](../build/m67-evidence/fresh-release-client.log) and
[sanitizers](../build/m67-evidence/fresh-sanitizers-client.log).
A separate [incremental Debug rebuild](../build/m67-evidence/fresh-debug-recheck-build.log)
completed successfully. See the [reproduction commands](release-candidate.md)
and [demo](recovery-demo/README.md).

Local checkpoint build/m7-review-20261219 preserves raw copies and
SHA256SUMS for 36 modified and 39 untracked paths. The binary Git patch
covers tracked edits only. The 374-path inventory passed the private path
screen and local links resolved in seven entry documents. Only plans,
documentation and measurement or observation tables differ from the
369-file tested copy.

AGENTS.md requires explicit authorization to stage and commit. Next,
review the manifest, obtain authorization for scoped local commits on a
review branch and rerun the candidate procedure from a clean checkout.
Hosted CI, named safety review, a decision on M6 timing variation and
release approval remain open. No staging, commit, push, merge or release.

## M7 local Git checkpoints · 2026-12-19

The project owner authorized local branch creation, scoped staging and
commits, clean-checkout tests, safe validation fixes and this ledger.
No authorization for remote changes, merge, public access or release.
Branch `codex/chronos-release-candidate` starts at unchanged main
`ed7f5f85c523674c2fa73546852afe4c1bed6274`.

| Checkpoint | Commit |
| --- | --- |
| POSIX authority, preflight, replay and isolated restart | `f50eba030f4d87444c2e83be8eb35d9b5818fb1b` |
| Durable loopback gateway and wire checks | `429aed4331fa5cc0e5ee33cc264b849b011e9875` |
| Terminal reconciliation and browser recovery | `62d2cff0056d96ad28b91b0f1da3d1b37c0b8d37` |
| CI and performance evidence | `88ca24ba2b186d0c6225e3be96a1c88a8fba5714` |
| Portfolio, demo and original review record | `c4078212231b8e5ce183730efc99fdd21ba71918` |
| Development lockfile correction | `66570266ccf72eff6742a366d9034007199e46a6` |

The first five commits reproduce all 36 modifications and 39 additions
in build/m7-review-20261219. SHA256SUMS digest
`9dbc35989f90ffadcb8b0deff5a95f123e5adf336c52411746c727cecd3fd1c4`.
Compared the archive at c407821 against each raw copy with CRLF normalized
for text and exact binary bytes. Split tests/CMakeLists.txt by suite.
Verified the staged paths and whitespace per commit. The subsequent
lockfile correction adds one path outside the original 75. This ledger
and the plan are follow-up edits to previously recorded paths.

### Validation and correction

The c407821 local clone passed the native matrix, independent clients
and terminal tests below. Its full npm audit exited 1 with one critical
and seven moderate findings in the development dependency graph.
The production-only audit passed. First reports are under
[initial evidence](../build/m7-c4078212231b8e5ce183730efc99fdd21ba71918/verified.log)
in audit-full.json and audit-production.json. A log checker initially
matched “Skipped” in a passing event-log test name. After correcting
the parser and a quoting error, counting explicit Passed rows confirmed
the totals. No test or compiler settings changed.

In a disposable copy of web/package*.json ran
`npm update --package-lock-only --ignore-scripts --no-audit --no-fund cross-spawn @typescript-eslint/typescript-estree typescript-eslint`.
Reviewed all 16 changed development entries, including cross-spawn
7.1.2, typescript-eslint 8.76.0 and its nested minimatch 11.0.19.
Verified integrity fields, registry URLs, engine requirements, unchanged
package.json and unchanged production entries. Retained the original
lockfile with checksum. ESLint 9.39.5 still emits a deprecation notice.

### Clean candidate validation · 6657026

The [reproduction steps](release-candidate.md) ran on a second fresh
WSL2 Linux clone from a verified local Git bundle. HEAD was
`66570266ccf72eff6742a366d9034007199e46a6` and the tree was
`6a5db126d0962d3c1b2fc68121700ba13ddc5501` with 374 tracked files.
No local source overlay. Used GCC 13.3, CMake 3.28.3, Python 3.12.3,
Node 22.22.3 and npm 10.9.8. New build directories, freshly fetched
GoogleTest, empty npm and Playwright cache paths, existing system browser
libraries. Default used -j 2 and storage presets -j 4.

Local logs under `build/m7-66570266ccf72eff6742a366d9034007199e46a6/`
are excluded from Git. See [environment](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/start.log),
[default commands](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/commands-default.log),
[native commands](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/commands-native.log),
[terminal commands](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/commands-web.log),
[verified results](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/verified.log), [final Git status](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/finish.log)
and [checksums](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/SHA256SUMS).

| Gate | Evidence |
| --- | --- |
| Default Debug, storage off | [276/276](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/default-test.log) |
| Focused Release PosixAuthority | [12/12](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/focused.log) |
| Storage on | [Debug](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/debug-test.log), [Release](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/release-test.log), [ASan/UBSan](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/sanitizers-test.log) each 391/391 including 19 DurableGateway cases |
| Independent gateway client | [Debug](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/debug-client.log), [Release](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/release-client.log), [sanitizers](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/sanitizers-client.log) matched at LSN 27, high-water 2 and one trade |
| Development and production graph | [Full](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/full-audit.log) and [production](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/prod-audit.log) npm audits reported zero findings |
| Terminal | Typecheck, lint, format, production build, [23 unit](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/web-test.log), [5 v3](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/web-test-e2e.log) and [v4 recovery](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/web-test-recovery.log) passed |
| Measurements | [1,080 samples, 198 summaries and three report rows](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/handoff.log) verified |

Storage discovery matched the previous names exactly. [Linkage](../build/m7-66570266ccf72eff6742a366d9034007199e46a6/sanitizer-libraries.log) confirmed both sanitizer runtimes. No disabled or
skipped cases or sanitizer diagnostics. GCC warnings remain in the build
logs, including the previously reviewed array bound, allocation overrides,
aggregate initialization, sign conversion and an unbraced GoogleTest
expectation in the FIFO test. Both independent browser histories matched
[all eight inspections](recovery-demo/observations.csv) after three
gateway restarts each. The adapter stayed alive. A lost committed reply
did not cause another fill or ID allocation.

**M7 local validation PASS, release REVIEW.** The subsequent record commit
is documentation only. Hosted CI has not run on this branch. The next
decision requires named safety review of storage, recovery, allocator
identity, gateway publication and security, plus performance review of
[handoff sync variation](measurements/handoff.md) and
[live results](measurements/live-restart.md). No release approval.
Keep service on trusted loopback. Preserve the independent anchor and
observe the [bounded recovery contract](durable-gateway.md). No push,
merge, deployment or public access. To revalidate, start with
`git status --porcelain -uall` (expect empty), then follow the candidate
commands above.

## M7 hosted CI PASS · 2026-12-19 · release REVIEW

The owner authorized a non-force candidate push and hosted validation.
[Push run 50551959431](https://github.com/jumbomuffin101/chronos/actions/runs/50551959431) completed successfully on
`codex/chronos-release-candidate` at
`910f065a0fff2e1fd60c14458e513d3da4b3f223`.
Each hosted checkout log contains that SHA. Main remained at
`ed7f5f85c523674c2fa73546852afe4c1bed6274`. The outgoing review
matched all 76 paths against the 75-file inventory plus the lockfile.
Gitleaks found no leaks across seven commits. Backups, secrets, journals,
trust files and local build outputs stayed out of the push.

| Ubuntu 24.04 job | Hosted results |
| --- | --- |
| [Default Debug](https://github.com/jumbomuffin101/chronos/actions/runs/50551959431/job/155982835412) | 276/276 CTest cases. Verified 1,080 measurement samples, 198 summaries and three report rows. |
| [Storage Debug](https://github.com/jumbomuffin101/chronos/actions/runs/50551959431/job/155982835207) | 391/391, independent gateway client and full web workflow passed. |
| [Storage Release](https://github.com/jumbomuffin101/chronos/actions/runs/50551959431/job/155982835407) | 391/391 and independent gateway client passed. |
| [Storage sanitizers](https://github.com/jumbomuffin101/chronos/actions/runs/50551959431/job/155982835449) | 391/391, independent gateway client and ASan/UBSan diagnostic scan passed. |

Read the job logs and step conclusions for the [committed workflow](https://github.com/jumbomuffin101/chronos/blob/910f065a0fff2e1fd60c14458e513d3da4b3f223/.github/workflows/ci.yml).
All native pass lists matched the corresponding local discovery by name.
Each storage job checked discovery and disabled cases, including 12
PosixAuthority, 19 DurableGateway, seven PosixResume, eight StorageContinuation,
six OrderIdAllocator and four Protocol cases. All three wire checks ended
at LSN 27 with high-water 2 and one trade. Discovery and CTest artifacts
were retained as storage-debug, storage-release and storage-sanitizers.

Storage Debug used Node 22.22.3, npm ci and Chromium. Typecheck, ESLint,
Prettier, 23 unit cases, production build, five browser/launcher cases and
one recovery case with two independent epochs passed. All eight hosted
inspections matched [the recorded observations](recovery-demo/observations.csv)
for LSN, high-water, trades and digest. No test skips or CI failures.
No fixes or reruns were required.

Only the sanitizer preset runs the diagnostic scan. Release and sanitizers
skip Node setup and terminal validation. The default job has no storage or
web steps. CI checks published measurements without timing new performance
runs. Standalone npm audits and native static analysis are outside this
workflow. Action runtime and ESLint deprecation warnings remain.

This evidence entry stays local so the remote tip remains the tested SHA.
Next, review safety for durability, recovery, allocator identity, gateway
publication and security. Separately decide whether to accept the
[handoff timing variation](measurements/handoff.md) and
[restart measurements](measurements/live-restart.md). No safety,
performance, merge or release approval is implied.

## Final M7 review

**2026-12-19 · READY FOR FINAL RELEASE AUTHORIZATION**

Reviewer for both decisions was the Chronos project owner, by explicit
instruction in “CHRONOS — M7 FINAL SAFETY AND PERFORMANCE REVIEW”.
The sole reviewed revision is
[910f065a0fff2e1fd60c14458e513d3da4b3f223](https://github.com/jumbomuffin101/chronos/commit/910f065a0fff2e1fd60c14458e513d3da4b3f223).
This decision closes the prior technical REVIEW entries for this scope.
The [release-readiness report](release-readiness.md) includes the demo,
benchmarks, remaining limitations and links to the four hosted jobs.

- **SAFETY APPROVED** for the documented local-only experimental simulator.
  Storage, recovery, allocator identity, gateway publication and security
  remain subject to the [gateway contract](durable-gateway.md) and
  [restart trust requirements](restart-preflight.md).
- **PERFORMANCE APPROVED** with the documented synchronization and restart
  timing variation accepted. No latency guarantee.
- Neither decision establishes production exchange safety, hardware
  power-loss durability, malicious-storage resistance, authenticated
  public networking or exactly-once network delivery.

The remote candidate and clean Linux checkout matched the approved SHA.
Local `9956534953bba72419253091250a3bcf463d5b76` only recorded the
hosted results here. Neither that commit nor the final review documentation
extends the approvals to another revision.

### Acceptance evidence for the approved revision

All eight [definition-of-done items](definition-of-done.md) passed in the
stated scope. The links below identify the evidence for each item in order.
The local logs live under ignored build directories. The
[hosted run](https://github.com/jumbomuffin101/chronos/actions/runs/50551959431)
and [workflow](https://github.com/jumbomuffin101/chronos/blob/910f065a0fff2e1fd60c14458e513d3da4b3f223/.github/workflows/ci.yml)
record the independent Ubuntu 24.04 checks. Local runs used WSL2 Linux,
ext4, GCC 13.3, CMake 3.28.3, Python 3.12.3, Node 22.22.3 and npm 10.9.8.
See [default commands](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/commands-default.log),
[storage commands](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/commands-native.log), [web commands](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/commands-web.log)
and [48 log checksums](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/SHA256SUMS).

1. **Milestones and review.** M0 preservation PASS (12 originals and 75
   review copies rechecked). M1 authority, M2 preflight, M3 resume, M4
   durable gateway, M5 recovery, M6 hardening and M7 packaging PASS under
   the decisions above. Verified [clean start](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/start.log),
   [finish](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/finish.log) and [seven checkpoints](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/checkpoints.log).
2. **Build matrix.** [Default](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/default-test.log) 276/276,
   [focused Release](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/focused.log) 12/12 and
   [Debug](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/debug-test.log), [Release](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/release-test.log) and
   [ASan/UBSan](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/sanitizers-test.log) each 391/391. Hosted names
   matched. No disabled required tests, skips or sanitizer diagnostics.
3. **Determinism.** [Native results](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/debug-full.log) cover
   MatchingDifferential, ParticipantEffects, SeededHistory, SemanticReplay
   and split histories in PosixResume. See [reference comparisons](../tests/journal/test_semantic_replay.cpp).
4. **Writer and handoff.** [Fault table](phase7c2a3b16c2-implementation-report.md),
   [POSIX exit and failure cases](../tests/journal/test_posix_authority.cpp)
   and [allocation tests](../tests/journal/test_binding_allocation.cpp)
   cover unchanged prewrite retry, sticky uncertainty, confirmation before
   installation and suppression of premature output. See [results](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/release-full.log).
5. **Recovery integrity.** Preflight, StorageReopen, PosixResume,
   OrderIdAllocator and [DurableGateway](../tests/gateway/test_durable.cpp)
   passed. The [independent wire trace](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/release-client.log) reached
   LSN 27, high-water 2 and one trade, matching both other presets.
6. **Terminal.** [Checks](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/commands-web.log), [23 unit](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/web-test.log),
   [five browser and launcher](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/web-test-e2e.log) and
   [two v4 histories](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/web-test-recovery.log) passed. All eight stops
   matched the [observations](recovery-demo/observations.csv).
7. **Performance.** [Handoff methodology](measurements/handoff.md),
   [1,080 sample audit](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/handoff.log) and [restart methodology](measurements/live-restart.md).
   Repeated the same-binary control on this SHA. Its Release executable
   [matched the historical digest](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/restart-control/environment.txt).
   All [44 histories](../build/m7-910f065a0fff2e1fd60c14458e513d3da4b3f223/restart-control/results.txt) matched state and size.
   The owner accepted the variation.
8. **Reproducibility.** [Setup](release-candidate.md), [README](../README.md)
   and [walkthrough](recovery-demo/README.md) cover the clean demo.
   Fresh hosted runners checked out this SHA. Local validation reused
   the fresh 6657026 dependencies after verifying only the M7 plan and
   ledger differed. The inventory and seven-commit secret scan passed.

No remaining technical acceptance blockers. The next decision is separate
final Git and release authorization for the exact reviewed revision.
This record stays local. No further push, merge, auto-merge, deployment
or publication is authorized.
