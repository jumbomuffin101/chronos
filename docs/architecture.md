# Architecture

## Paper account boundary

The v1.2 adapter owns a [separate cash account](paper-trading.md). A browser connects to /paper for ticker selection, decisions and portfolio views. The adapter reads its authenticated IEX stream synchronously, validates the order against local cash and holdings, stores a decision, installs the computed state and responds. Paper records share the exchange concepts of command identity, integer validation, risk rejection and private reporting. They have their own identifier space and SQLite database. The C++ matcher needs actual resting orders and cannot interpret an IEX observation as liquidity. Switching views leaves existing exchange sessions intact. Experimental v4 runs only the exchange workflow.

## Loopback trading

The default v3 gateway owns a volatile exchange. Each browser WebSocket creates two
TCP sessions. An order's execution reports return on its private session.
Subscribed sessions receive public book and trade events. The market feed
can show the effect of an order without disclosing the submitter's private
orders. See the [protocol](phase5-protocol-spec.md) and
[two-session demo](dashboard-demo.md).

```mermaid
flowchart LR
    Browser[Next.js terminal] <-->|WebSocket| Adapter[Node adapter]
    Adapter <-->|Private TCP session| Gateway[Loopback gateway]
    Adapter <-->|Public TCP session| Gateway
    Gateway --> Owner[LiveExchangeOwner]
    Owner --> Risk[Session and risk checks]
    Risk --> Matching[Matching engine]
    Matching --> Book[Price-time order book]
    Owner --> Reports[Private report queues]
    Owner --> Feed[Per-symbol feed queues]
    Reports --> Gateway
    Feed --> Gateway
```

- **Core and matching engine:** C++20 domain types and deterministic single-threaded processing of submitted orders. Matching decides executions and produces in-memory reports.
- **Limit order book:** owns per-instrument resting orders and price-time priority, supports checked fills, mutations and value snapshots, and is independent of networking. It does not decide matches.
- **TCP gateway and exchange:** parse bounded versioned frames and route simulated orders on one owner thread. Exchange transactions stage state and private reports before publication; delivery is volatile and subject to bounded capacity. See the [integration design](phase5b-exchange-integration-design.md).
- **Market-data publisher:** stages bounded per-symbol snapshots, trade and top-of-book events separately from private execution reports, with gap and resnapshot behavior.
- **Risk validation:** checks local session-account limits before acceptance and stages positions with the book; open-order reservations are derived from book-owned orders. It is not production authentication or portfolio risk.
- **Dashboard and adapter** use browser command IDs to correlate orders with adapter requests. The adapter validates the browser origin and routes public subscriptions separately. Protocol v3 session numbers identify local connections. After a disconnect, the terminal marks outstanding orders uncertain.

## Offline tools and isolated storage

| Entry point | Source of state | Result |
| --- | --- | --- |
| `chronos_sim --record` and `chronos_replay --verify` | Seeded simulation and bounded event log | Deterministic simulation verification |
| `chronos_snapshot_demo` | Restricted simulation image and verification history | Isolated demonstration of restoration |
| `chronos_storage_inspect DIRECTORY` | Manifest and committed journal prefix | Structural inspection including opaque tail length |
| `chronos_storage_inspect --preflight` | Independent checkpoint and clean committed journal | Semantic verification of a private snapshot |
| `PreparedHandoff::resume` | Operator-approved checkpoint, gated replay and exclusive revalidation | One writable isolated owner with private order IDs |

The experimental POSIX handoff stages a candidate, canonical bytes and the
original request. Its writer synchronizes the journal, replaces the synced
manifest and synchronizes the directory. The owner checks confirmation
against the prepared terminal before installing the candidate. A visible
commit can survive an installation failure. Recovery requires independent
checkpoint freshness and reconciliation of unknown outcomes. See the
[failure table](phase7c2a3b16c2-implementation-report.md),
[restart runbook](restart-preflight.md) and [measurements](measurements/handoff.md).

The gateway uses the process allocator. The isolated recorder reconstructs
its own allocator from genesis and cannot transfer ownership to a TCP
session. The separate [v4 gateway](durable-gateway.md) reconstructs a private
candidate under exclusive process registration. It validates the independent
checkpoint and allocator history before installation. Live recovery and
authenticated reconnects are approved for local experimentation.

In the [v4 terminal profile](recovery-demo/README.md), a separate
operator code unlocks one WebSocket. The adapter pins the gateway epoch,
authenticates two principals and retains commands and report history
in memory. The terminal confirms report application through the WebSocket
before the adapter sends ReportAck. A lost gateway connection invalidates
the feed. An explicit reconnect retries outstanding requests and subscribes
again. Loss of the adapter itself requires offline reconciliation.
