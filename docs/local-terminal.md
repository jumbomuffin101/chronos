# Local terminal v1.2

**Paper Trading** opens by default on the normal launcher. Select a ticker, choose Buy or Sell and enter whole shares. Review the estimate before pressing the ticker-specific button. Check Activity for the decision and exact reference. This uses one local simulated account. Read the [paper policy and limitations](paper-trading.md) before trading. Without current IEX data, select **Exchange Simulation** to use the C++ book with no credentials.

Run from the repository root in Linux or a WSL2 Linux filesystem. Use Git, CMake 3.20+, Make, a C++20 compiler and Linux Node 22.13 or later within 22.x with npm. First setup needs network access for GoogleTest and npm. Avoid sharing node_modules or a CMake build tree across operating systems.

```bash
bash scripts/chronos-local.sh
```

Wait for **Chronos local simulation ready** and use the printed URL, normally http://127.0.0.1:3000. Ctrl+C stops the owned services. The wrapper builds the Debug gateway and runs npm ci if web/node_modules is absent. After a lockfile change run `cd web && npm ci` separately. The underlying `node scripts/chronos-dev.mjs` command still works for prepared trees. Use only trusted local code and networks. Never tunnel or forward these services.

On Windows drives mounted under /mnt in WSL, the wrapper automatically copies web sources and manifests into a private, content-addressed directory under ~/.cache/chronos-local. This avoids slow Next.js dependency scans on Windows filesystems. No credentials or existing dependencies are copied. The first run per source version installs its own dependencies. Restart after edits. Snapshots use disk space and are retained. For hot reload work directly in a Linux checkout or set CHRONOS_WEB_DIR to a separate Linux web tree. The launcher still reads configuration at the original repository root.

## Verify a trade without any keys

Select **Exchange Simulation** in each window.

Open two browser sessions. Wait for **EXCHANGE CONNECTED** and **SIM FEED LIVE** in both. Leave the numeric symbol at 1. In one session sell 5 units at 100 ticks with a limit order. Look for a resting order and a five-unit ask. In the other session buy 3 units with a market order. Look for a fill on the buyer, a partial fill on the seller, and two units still offered. Cancel the remainder from the seller. Private reports belong to their submitting session. A new session cannot recover an old v3 order.

The top strip, order book, simulated trade chart, ticket, risk decisions and executions all belong to the C++ simulation. The numeric uint32 symbol is the sole instrument identifier for orders. Changing the research ticker never loads an exchange symbol, seeds liquidity, adjusts a price or triggers a trade. There is no assumed ticker mapping. The default launcher uses volatile v3. The separate [v4 demonstration](recovery-demo/README.md) still requires its own operator, storage and restart procedure.

## Optional market research

Use a data account permitted to access IEX. Set both variables in the launching shell or copy the blank [.env.example](../.env.example) to a **new** private `.env` at repository root. Set permissions to owner only and edit locally. Shell values override the file. Restart the launcher. Never put values under web, use a NEXT_PUBLIC prefix, share recordings of configuration, or paste credentials into chat. The manual adapter command expects shell variables. Only the launcher reads the root file. The launcher passes keys to its adapter child and strips them from the dashboard and gateway environments.

- `ALPACA_API_KEY_ID`
- `ALPACA_API_SECRET_KEY`

With no credentials the panel reads **Market data not connected**. There is no automatic demo feed. Search AAPL, MSFT, NVDA, TSLA, AMZN or SPY. The panel shows IEX bid/ask, last trade and size, Eastern times, and the latest trade's dollar and percentage change against the snapshot's previous daily close where available. Prices are USD and volumes are shares. IEX is venue-specific. Access and redistribution remain subject to provider terms.

The adapter uses [Alpaca snapshots](https://docs.alpaca.markets/us/reference/stocksnapshotsingle) and [historical bars](https://docs.alpaca.markets/us/reference/stockbarsingle-1) with feed=iex. It requests up to 600 descending raw minute bars over seven days, then sorts chronologically. The 5m and 15m views group these minutes by UTC bucket. Missing minutes stay absent and boundary intervals can be partial. Pan or zoom for earlier candles. Quotes and trades update independently of published minute bars. Updated bars replace a minute without adding volume twice. A correction or cancellation invalidates the displayed trade until another trade or fresh snapshot.

A single lazy [IEX WebSocket](https://docs.alpaca.markets/us/docs/real-time-stock-pricing-data) covers the six symbols. The adapter shares one cache per ticker. It coalesces ticks over 150 ms, refreshes watched history roughly once per minute and drops the upstream after three idle seconds. Stream reconnect delays double from one to sixty seconds. A heartbeat detects silent disconnects. Frames and REST bodies are bounded at 256 KiB each, stream batches at 2,048 records and history at 600 minutes. REST requests time out after eight seconds and refuse redirects. This is a latest-value display, not a complete tape.

**Streaming** means the upstream subscription was acknowledged. Quote and trade freshness are checked separately against the local clock. A disconnected or older-than-60-second observation is marked stale. Market closures and quiet periods may leave old prices and gaps. Paper eligibility additionally checks the regular session and a ten-second freshness limit. Check the timestamps and history status before interpreting the change. Access denied requires checking keys and entitlements and restarting. For limited service check other open streams and allow at least a minute to retry. To verify live access locally during active hours, compare timestamps, latest prices and completed bars to the same IEX feed, switch tickers, and confirm the paper ticket follows your ticker while the exchange instrument stays unchanged. Do not publish licensed quotes or secrets.

## Diagnose a connection

| Check | Meaning and action |
| --- | --- |
| Dashboard /api/health on port 3000 | Confirms Next.js serves requests. Starting Next alone leaves both backend services missing. |
| Adapter /health on port 8090 | HTTP 200 means the adapter can connect to gateway TCP on 8088. HTTP 503 means gateway TCP failed. A probe sends no login or trading command. |
| Browser unavailable | Check launcher output and use the exact origin. localhost and 127.0.0.1 are distinct browser origins. A hosted page cannot supply the local stack. Failed initial WebSocket upgrades retry up to a 15-second delay. |
| Browser connected but exchange disconnected | Check gateway port and process output. The actual session and feed indicators require protocol messages. Review outstanding orders before choosing New session. Established sessions never automatically replay orders. V4 requires explicit reconciliation. |
| Port occupied | No existing owner is stopped. Use distinct CHRONOS_GATEWAY_PORT, CHRONOS_ADAPTER_PORT and CHRONOS_WEB_PORT values with the launcher. It sets CHRONOS_WEB_ORIGIN and NEXT_PUBLIC_ADAPTER_URL together. |

The browser uses origin-checked loopback /ws for exchange traffic, /market for read-only research and /paper for the local account. Each endpoint allows eight clients. A market socket accepts one allowlisted ticker and no orders. Trading credentials, brokerage URLs and public networking are outside this design.

## Reproducible evidence

With the storage-enabled Debug build and Playwright dependencies installed, run the web checks in [AGENTS.md](../AGENTS.md) and `npm run test:recovery` from web. Set CHRONOS_SCREENSHOTS to a private directory for browser captures. The seller's separate research adapter receives synthetic prices in the browser test. The execution adapter and C++ gateway remain real.

[Fixture chart and partial fill](terminal-v11/desktop-1440.png) · [Mobile](terminal-v11/mobile-375.png) · [No credentials](terminal-v11/simulation.png) · [Risk rejection](terminal-v11/risk.png)
