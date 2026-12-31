# Chronos

[Website](https://chronos-eight-nu.vercel.app/) · [Architecture](docs/architecture.md) · [Research guide](docs/v1.5-replay.md)

Chronos is a C++20 exchange simulator, paper trading terminal and deterministic backtesting toolkit. It follows an order from the network boundary through risk checks and matching, then lets you inspect what happened and reproduce the result.

## What you can explore

- **Exchange simulation.** The matching engine uses integer ticks, price/time priority and deterministic order IDs. A framed TCP gateway separates order entry, private execution reports and public market data. Its low-latency networking design keeps matching independent of browser rendering.
- **Paper trading.** The local HTTPS terminal supports market, limit and stop-market orders. Each account has its own SQLite records for reservations, cash, positions and fills. Execution checks quote freshness, market hours and available funds.
- **Research.** Replay historical CSV observations in timestamp order, evaluate moving average strategies and compare results with buy-and-hold. Inspect trades, equity, drawdowns and missing valuations. SHA-256 fingerprints make it possible to compare repeated runs.

## Architecture

The local exchange uses a Node.js WebSocket adapter and a Next.js terminal. Authenticated paper trading runs separately from the C++ gateway. Research shares TypeScript accounting logic and React components with the [public interface](docs/public-website.md) and needs no trading account.

## Run locally

Use Linux or WSL2 with a C++20 compiler, CMake 3.20+, Git and Node.js 22.13+ within the 22.x line. From the repository root, build and test the engine.

```bash
cmake --preset debug
cmake --build --preset debug -j 4
ctest --preset debug --no-tests=error
```

For standalone Research, use a fresh checkout and open [localhost:8787](http://127.0.0.1:8787/).

```bash
cd web
npm ci
node --import tsx research/start.ts
```

See [local authentication](docs/v1.3-local-auth.md) and [paper execution](docs/v1.4-execution.md) for private setup.

## Data and limits

Public charts use historical European Central Bank reference rates. Simulator prices and bundled experiments are synthetic. Local paper trading can use authorized Alpaca IEX quotes. No orders reach a broker. Backtests assume available liquidity and cannot establish future profitability.
