# Paper Trading · v1.2

Run `bash scripts/chronos-local.sh` from Linux or WSL with Linux Node 22.13+ within 22.x. Use the printed loopback address. [Setup and optional keys](local-terminal.md). Node 22 may print an experimental SQLite warning.

## Two modes

Paper Trading starts with $100,000 in a single local USD account shared by the adapter's browser clients. Choose AAPL, MSFT, NVDA, TSLA, AMZN or SPY. Search filters the list. Check the selected ticker, side, quantity, reference and estimate before submitting. Wait for a backend decision. Open Activity for the last 50 decisions, including rejections. Expand a row for its bid, ask, provider, quote UTC, decision UTC and request ID. Times elsewhere in the market view use America/New_York with daylight saving.

Exchange Simulation connects to the original C++ book. Its numeric symbol and integer ticks have no implied US equity identity. It retains its own order state when the view changes. Filter Open to cancel an eligible order and Completed for terminal outcomes. Market remainders are cancelled when simulated liquidity runs out. V3 is volatile. Experimental v4 requires explicit login and reconciliation and does not expose the paper account. Switching tabs does not cancel resting orders.

## What a paper fill means

A fill is a hypothetical valuation of the entire quantity at a reference price. An IEX observation gives no right to trade or assurance that even one share could actually fill. No broker, order routing, counterparty, depth simulation, fees, queueing or slippage model is involved.

- A market buy uses the ask and a sale uses the bid. Only authenticated [Alpaca IEX](https://docs.alpaca.markets/us/docs/real-time-stock-pricing-data) streaming quotes from the current connection qualify. The server checks the latest observation at decision time. It ignores the screen estimate. REST data, last trades, candles and the simulated book are never alternative execution sources. IEX is one venue.
- The server requires both sides, positive prices up to $10 million with at most six decimal places, bid strictly below ask, and a quote aged 0–10 seconds by the local clock. Disconnection, a missing side, future time, locked/crossed spread or stale quote prevents execution. Chart freshness uses a separate 60-second threshold. Streaming indicates subscription state, not execution eligibility.
- Both observation and decision must fall in the same regular session window. The model uses the [NYSE published core schedule](https://www.nyse.com/markets/hours-calendars) for 2026–2028, weekdays from 9:30 AM ET up to 4 PM ET, excluding holidays and closing at 1 PM ET on scheduled half days. Other years fail closed. The model has no real-time halt, extraordinary closure or corporate action service. Refresh the calendar before extending supported years.
- Only whole numbers from 1 to 100,000 are accepted. Maximum holding is 100,000 shares per ticker. Cash equals buying power. No borrowing, shorts or leverage. The server applies cash and holdings tests before every fill. Market orders resolve in one decision. No pending limit orders or cancellable paper orders exist.
- Cash, basis, proceeds and P&L use integer millionths of a dollar. Partial sales release proportional average basis rounded half up to a microdollar. The final sale releases the entire residual basis. Long positions are marked at valid bids. Equity is cash plus marked holdings. Unrealized P&L subtracts remaining cost. Realized P&L sums proceeds less released cost. Today compares equity against start-of-ET-day cash and start-of-day shares at available previous closes. Missing required references suppress dependent values. There is no dividend, split, tax or interest accounting.

## Restart and boundaries

The Linux adapter stores local decisions at `~/.local/share/chronos/paper-v1.sqlite`. Keep the same Linux user and home directory across restarts. The default ledger is separate from the WSL dashboard cache. A new path creates a new account, so preserve the original file and its SQLite sidecars. The launcher never resets an account on page refresh. Do not set CHRONOS_PAPER_PATH for ordinary use. Tests use disposable paths or :memory:.

The origin-checked /paper socket accepts a selected ticker, a bounded market command or a request-ID lookup. The adapter serializes decisions in a synchronous SQLite transaction with synchronous FULL. It checks the prior sequence, stores the request and decision, commits, installs and only then responds. Identical IDs return the recorded outcome. A different payload under an existing ID is refused. The browser keeps the pending ID in session storage and looks it up on reconnect without automatically submitting an order. If a decision is missing, inspect Activity before entering another order. There is no guarantee of exactly-once network delivery.

On startup the adapter reconstructs balances by replaying decisions and checks sequence, IDs, inputs and computed results. A malformed ledger stops startup. An uncertain transaction or competing write locks further mutation in that process. Stop other instances and inspect a preserved copy before restarting. There is a 10,000-decision cap, including recorded risk rejections. No automatic pruning or reset. SQLite is a local persistence mechanism with no v4 trust anchor, rollback detection, malicious storage protection or hardware power-loss certification. Use a single adapter and trusted machine. Origin checking does not authenticate local operators. Never expose the service publicly.

## Validation walkthrough

Run the web checks in [AGENTS.md](../AGENTS.md) including `npm run test:e2e`, then `npm run test:recovery`. The browser paper test injects a deterministic provider into the actual local account service. It purchases ten MSFT shares at $100, marks them at $105, sells four, refreshes and restarts the adapter against a temporary file. Expected cash is $99,420 with six shares, $20 realized, $30 unrealized and $100,050 equity. No live data was recorded for these images.

[Desktop](terminal-v12/paper-1440.png) · [Tablet](terminal-v12/paper-768.png) · [Mobile](terminal-v12/paper-390.png) · [Exchange Simulation](terminal-v12/desktop-1440.png)
