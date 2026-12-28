# Chronos

Chronos is a C++20 **simulated exchange** with a local trading terminal.
It matches limit and market orders, checks account risk and publishes
private execution reports and public best-book updates. It handles no
real financial transactions.

**v1.4 execution preview** adds simulated DAY limits, stop-market orders, cancellation and reservations on a separate authenticated ledger. Read the [execution contract and operator instructions](docs/v1.4-execution.md) before starting. Existing launchers keep their original accounting rules.

**v1.3 local authentication preview** uses a separate HTTPS-only paper terminal, invitation-only accounts and isolated storage. Follow the [private terminal guide](docs/v1.3-local-auth.md). The original v1.2 launcher below remains a separate single-account simulator.

**Local terminal v1.2** separates a $100,000 paper account using Alpaca IEX reference quotes from the original C++ Exchange Simulation.
From Linux or WSL run `bash scripts/chronos-local.sh` and open the printed
127.0.0.1 URL. [Setup and troubleshooting](docs/local-terminal.md) · [Paper fill rules and account storage](docs/paper-trading.md)

![Local paper account with controlled fixture prices](docs/terminal-v12/paper-1440.png)

[Watch a restart](docs/recovery-demo/recovery.webm) ·
[Run the recovery demo](docs/recovery-demo/README.md) ·
[Candidate notes and setup](docs/release-candidate.md)

![Chronos terminal after reconnecting to a partially filled order](docs/recovery-demo/recovered.png)

The default v3 service runs in memory. The experimental Linux build adds
[isolated preflight and restart](docs/restart-preflight.md) and a separate
[v4 gateway and recovery runbook](docs/durable-gateway.md).
Review the [failure matrix](docs/phase7c2a3b16c2-implementation-report.md)
and [restart measurements](docs/measurements/live-restart.md).

The Next.js dashboard connects through a Node adapter. Each browser connection gets separate TCP sessions for private orders and public market data. The matching core processes commands on the gateway owner thread. See [architecture](docs/architecture.md) and [supported orders](docs/supported-orders.md).

## Status and roadmap

1. **Foundation:** C++ models, CLI demonstration, CMake, tests, and CI.
2. **Complete:** in-memory resting limit order book.
3. **Complete:** deterministic matching and in-memory execution reports.
4. **Complete:** benchmark baseline and initial transaction optimization; further profiling remains planned.
5. **Complete** — loopback order routing, in-memory account risk and public market data. Durable recovery is experimental.
6. **Terminal** — Next.js and Node use separate order and market sessions. The [v3 adapter](docs/phase6a-adapter-design.md) is the default. The experimental v4 profile supports gateway restart with a surviving adapter.

The stack is C++20, CMake 3.20+, GoogleTest, optional Google Benchmark, and GitHub Actions. Linux with GCC or Clang is the target; Windows development uses WSL2 Ubuntu. See the [matching design](docs/phase3-matching-design.md) for API and limitations.

Phase 7A adds an isolated deterministic market simulator. After a Release
build, try `./build/release/chronos_sim --scenario liquidity-sweep --seed 42 --participants 4 --commands 10`.

For isolated simulation replay, add `--record session.chronos` (the file must
not already exist), then run `./build/release/chronos_replay --verify session.chronos`.
These logs are bounded verification artifacts, not durable recovery journals;
see [Phase 7B](docs/phase7b-implementation-report.md).

The Phase 7C.1 `CHROVIEW` diagnostic checkpoint cannot restore an exchange.
See [the checkpoint design](docs/phase7c1-snapshot-design.md) for its limits.

The separate `chronos_snapshot_demo --image NEW_FILE` demonstrates restricted
restoration of a completed isolated simulation from its full verification log;
it does not publish a live exchange or provide crash durability. See the
[restoration design](docs/phase7c1b-restoration-design.md).
See the [simulation design](docs/phase7a-simulation-design.md) and
[implementation report](docs/phase7a-implementation-report.md); simulated
results are not durable event replay or real trading.

## Build and run

Install a C++20 compiler, CMake 3.20+, Make, Git, and network access to fetch the version-pinned test dependency. From the repository root:

```sh
cmake --preset debug
cmake --build --preset debug --parallel
ctest --preset debug
./build/debug/chronos_cli
```

On Linux/WSL, run `./build/debug/chronos_gateway 8088` in one terminal and `./build/debug/chronos_gateway_client 8088` in another for the handshake and echo demo; stop the server with Ctrl+C. Port `0` requests an ephemeral port and prints the selected value. The [protocol specification](docs/phase5-protocol-spec.md) describes version 3 order entry, risk rejections and public feed messages; the [risk and feed design](docs/phase5c-risk-marketdata-design.md) describes policy and transaction limits. The service has no authentication and is intended only for local development.

For an optimized build use `cmake --preset release` and `cmake --build --preset release`. For AddressSanitizer and UndefinedBehaviorSanitizer use `cmake --preset sanitizers`, `cmake --build --preset sanitizers`, and `ctest --preset sanitizers` on a supported Linux GCC/Clang toolchain. See [development](docs/development.md) for formatting and dependency details.

The experimental `chronos_journal_inspect JOURNAL MANIFEST` checks a bounded
provisional record envelope only. See the [inspection design](docs/phase7c2a3b-journal-design.md).
For CHSTOR01 journals, use `chronos_storage_inspect` with the
[external checkpoint procedure](docs/restart-preflight.md).
See [isolated handoff measurements and raw samples](docs/measurements/handoff.md)
for the cost of each execution mode.

### Local dashboard (volatile v3)

Use Linux Node.js 22.13+ within 22.x, npm, Git, CMake 3.20+, Make and a C++20 compiler.
This builds the Debug gateway, installs missing web dependencies on first run and starts all three services:

```sh
bash scripts/chronos-local.sh
```

Press Ctrl+C to stop the services started by the launcher. Startup allows 120 seconds per service by default; set `CHRONOS_STARTUP_TIMEOUT_MS` to adjust it. Next.js may compile the dashboard on the first page request after the launcher is ready. If the web dependencies live in a WSL-native copy, set `CHRONOS_WEB_DIR` to its absolute path; see [development](docs/development.md). Alternatively, start these in separate Linux/WSL terminals:

```sh
./build/debug/chronos_gateway 8088
cd web && npm ci && npm run adapter
cd web && npm run dev
```

Open `http://127.0.0.1:3000`. The adapter listens on `127.0.0.1:8090` and checks the exact browser origin. V3 is an unauthenticated local simulation. Outstanding orders and reports cannot be recovered after disconnect. The exchange feed provides best bid/ask and observed trades. Historical candles come exclusively from the separate external research feed. See [development](docs/development.md) for WSL filesystem guidance and checks.

The [dashboard demo](docs/dashboard-demo.md) walks through a two-session simulated trade. The [Phase 6C report](docs/phase6c-implementation-report.md) describes browser tests, screenshots and limitations.

Optional performance benchmarks and their limitations are described in the [benchmark methodology](docs/phase4-benchmark-methodology.md); the measured WSL2 baseline is in the [report](docs/phase4-benchmark-report.md). The [Phase 4B design](docs/phase4-optimization-design.md) explains the planned transaction path and retained clone reference.

## Repository structure

```text
apps/exchange_cli/    Demonstration executable
include/chronos/core/ Foundation data models
include/chronos/orderbook/ and src/orderbook/  Resting order book
include/chronos/matching/ and src/matching/    Matching engine
tests/core/           GoogleTest tests
benchmarks/           Replay, storage, allocation and gateway probes
web/                  Local Node adapter and Next.js terminal
docs/                 Architecture, development, and decisions
scripts/              Developer utilities
.github/workflows/    CI
```

Subsystem source directories are created when implementation begins; empty directories are not tracked by Git.
