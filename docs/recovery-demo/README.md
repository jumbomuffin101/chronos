# Recover a simulated trading session

[Watch the browser recording](recovery.webm) · [Mobile view](mobile.png) ·
[Gateway and failure contract](../durable-gateway.md)

This experiment runs the real Linux gateway, Node adapter and Next.js
terminal on loopback. Two independent histories each go through **three
gateway restarts**. Each run has a fresh journal, trust directory, epoch,
operator code and credentials. The adapter stays alive.

## Reproduce the walkthrough

Use a Linux or WSL native filesystem, CMake with preset support, GCC 13 or a
compatible C++20 compiler, Python 3.10+ and Node 22.13+ within 22.x.
Use a fresh repository checkout with the candidate files present. From root
in Bash run the following commands.

```bash
set -e
cmake --preset debug -DCHRONOS_ENABLE_STORAGE_EXPERIMENT=ON
cmake --build --preset debug --target chronos_gateway chronos_durable_gateway_tests -j 4
ctest --preset debug -R DurableGateway --no-tests=error
python3 scripts/check_durable_gateway.py build/debug/chronos_gateway
cd web
npm ci
npx playwright install --with-deps chromium
out=$(mktemp -d)
CHRONOS_SCREENSHOTS="$out" CHRONOS_RECORDING="$out/recovery.webm" npm run test:recovery
echo "$out"
```

Run separately from any other Next development server in this checkout.
The [script](../../web/e2e/recovery.mjs) uses temporary directories and
ephemeral ports. Keep the private fixtures out of version control. Run again
with a new output directory for a second capture. Without the two environment
variables the test runs without the recording delays.

## What to look for

1. Only the operator can unlock the session. A second browser is refused.
   Buy five units of symbol 1 at 100 ticks. The independent counterparty
   sells two units. A quantity of 2⁶³ is then rejected by risk. The first
   order still has three units available, and the operator has two net fills.

![Partially filled bid and quantity rejection](partial.png)

2. Stop the gateway. The terminal removes the old quote, disables entry
   and marks open orders uncertain. The offline inspector verifies the
   journal, manifest, trust anchor and replayed state before the test
   starts the gateway again.

![Offline session and disabled order entry](offline.png)

3. Reconnect to the same epoch. A new snapshot shows three bid units at
   100 ticks, feed sequence 3. Report 4 appears once. Confirm the risk
   rejection survived, then cancel the remainder. The next restart shows
   an empty book. Public chart history starts over with each subscription.

![Fresh snapshot after recovery](recovered.png)

4. Submit one unit. A test-only TCP relay drops the committed OrderAck
   before it reaches the adapter. The terminal shows uncertainty again.
   After inspection and a third restart the adapter retries the retained
   bytes. Order ID 3 is still the latest issued ID, and reports 7 and 8
   show the acceptance and resting order. No duplicate order appears.

The independent Python reader reconstructs the expected command bytes
and outcomes, checks the prefix chain and compares the inspector result
at each stop. The two runs must have matching replay state digests.
The observed checkpoints on 2026-12-19 were as follows. Delivery attempts
also consume log records, so use state and results to reconcile sessions.

| Stop | LSN | High-water | Trades | State digest prefix |
| --- | ---: | ---: | ---: | --- |
| Partial fill and rejection | 19 | 2 | 1 | 5dd7a55f0246 |
| Cancel installed | 28 | 2 | 1 | 14a8f25b6f60 |
| Reply lost | 36 | 3 | 1 | 5187a1ddb888 |
| Retry reconciled | 44 | 3 | 1 | f1261020b7ae |

## Operate a disposable session manually

Use a trusted, single-operator machine. Follow the [create instructions](../durable-gateway.md)
with principals 1 and 2, a fresh private directory and a fixed loopback
port such as 8088. Keep the same port and epoch on every resume. Use a
new private operator directory outside journal and trust storage. In a
second Bash shell under web, set the three values below for your own run.

```bash
umask 077
operator=$(mktemp -d)
python3 -c 'import secrets; print(secrets.token_hex(32))' > "$operator/code"
export CHRONOS_EPOCH='replace-with-printed-32-hex-epoch'
export CHRONOS_KEYS='/absolute/path/to/keys'
export CHRONOS_ACCESS_FILE="$operator/code"
npm run adapter
```

In a separate shell under web without those environment variables, run
`npm run dev`. Open the terminal on 127.0.0.1 port 3000. Enter the code
from the private operator file into the password field. Keep this code
private. It is separate from the two gateway tokens. Use the original
adapter throughout the experiment. Stop the gateway with Ctrl+C, inspect
and reconcile according to the gateway runbook, then resume it and choose
**Reconnect and reconcile**. Never point the demo at real journals.

## Limits and troubleshooting

- **Adapter locked** — Check the allowed loopback origin, the separate
  0600 operator file and whether another tab owns the session. Gateway
  credentials stay on the server. The browser sends the operator code
  over local WebSocket and never writes it to web storage.
- **Adapter process lost** — Browser mappings, receipts and unresolved
  intent bytes live in adapter memory. A refusal marker beside the code
  file prevents a second adapter using that path and epoch from starting
  request numbering over. Preserve it. It contains no recovery authority.
  Inspect the gateway separately. Do not bypass the marker, create a new
  operator file for the old epoch or try to rebuild missing intents.
- **Gateway unavailable** — Check the printed epoch and port. Preserve
  storage after any unexpected failure. Resolve ambiguity before resume.
  A missing acknowledgment does not prove rejection. The client deduplicates
  reports after applying them in the terminal. Network delivery can repeat.
- **Reconciling** — Trading waits for the private stream and fresh feed.
  The displayed position is the signed sum of this session's fills.
  Separate native tests verify risk reservations and FIFO through restarts.
- The experiment is limited to 128 operations, including feed deliveries,
  acknowledgments and connections. There is no compaction or automatic
  repair. These tests exercise process failure, not hardware power loss.
