"use client";
import { useEffect, useRef, useState } from "react";
import {
  eastern,
  referenceStatus,
  micros,
  usd,
  type PaperView,
  type Decision,
} from "../adapter/paper-model";
import type { Ticker } from "../adapter/market";
import MarketPanel from "./market-panel";

import { useConnection } from "./connection-context";
const decisionMessage = (r: Decision) =>
  r.message === "Stale quote" ? referenceStatus(r, r.at) : r.message;
const shares = (n: number) => n.toLocaleString("en-US");
const signed = (v?: string | null) => (v && BigInt(v) > 0n ? "+" : "") + usd(v);
const tone = (v?: string | null) =>
  !v || v === "0" ? "" : v.startsWith("-") ? "sell" : "buy";
export function Icon({
  name,
}: {
  name: "chart" | "book" | "wallet" | "clock" | "arrow" | "swap";
}) {
  const path = {
    chart: "M4 19h16M6 15V8m6 9V4m6 10V6M4 10h4m2-2h4m2 2h4",
    book: "M3 6h12M3 12h18M3 18h8M19 4v4M15 16v4",
    wallet: "M20 7H4a1 1 0 0 1 0-2l12-2v4M3 6v13a1 1 0 0 0 1 1h16V7m0 5h-6v4h6",
    clock: "M12 3a9 9 0 1 0 .01 0M12 7v5l3 2",
    arrow: "M5 12h14m-6-6 6 6-6 6",
    swap: "M4 8h15l-4-4M20 16H5l4 4",
  }[name];
  return (
    <svg
      aria-hidden="true"
      width="19"
      height="19"
      viewBox="0 0 24 24"
      fill="none"
      stroke="currentColor"
      strokeWidth="1.65"
      strokeLinecap="round"
      strokeLinejoin="round"
    >
      <path d={path} />
    </svg>
  );
}
function History({ data }: { data?: PaperView }) {
  const [tab, setTab] = useState("Positions");
  return (
    <section id="paper-positions" className="panel holdings">
      <div className="subnav">
        {["Positions", "Open orders", "Activity"].map((n) => (
          <button key={n} onClick={() => setTab(n)} aria-pressed={tab === n}>
            {n}
            {n === "Positions" && data && (
              <small>{data.positions.length}</small>
            )}
          </button>
        ))}
      </div>
      {!data ? (
        <p>Waiting for the local account…</p>
      ) : tab === "Positions" ? (
        data.positions.length ? (
          <div className="lots">
            {data.positions.map((p) => (
              <div key={p.ticker}>
                <b>{p.ticker}</b>
                <span>
                  Shares<strong>{shares(p.quantity)}</strong>
                </span>
                <span>
                  Avg. cost<strong>{usd(p.average)}</strong>
                </span>
                <span>
                  Bid mark<strong>{p.reason || usd(p.mark)}</strong>
                </span>
                <span>
                  Unrealized
                  <strong className={tone(p.pnl)}>{signed(p.pnl)}</strong>
                </span>
              </div>
            ))}
          </div>
        ) : (
          <p>Your first paper purchase will appear here.</p>
        )
      ) : tab === "Open orders" ? (
        <p>
          No open orders. Paper market orders fill in full or are rejected
          immediately. Only resting exchange orders can be canceled.
        </p>
      ) : (
        <>
          <p>
            Latest {data.history.length} of {data.count} paper decisions ·
            Eastern time
          </p>
          {data.history.map((r) => (
            <details className="decision" key={r.id}>
              <summary>
                <b>{r.ticker}</b>
                <span className={r.side}>
                  {r.side} · {shares(r.quantity)}
                </span>
                <span>{r.price ? usd(r.price) : "—"}</span>
                <strong className={r.status === "filled" ? "buy" : "warn"}>
                  {r.status === "filled" ? "Paper fill" : "Rejected"}
                </strong>
                <time
                  dateTime={new Date(r.at).toISOString()}
                  title={new Date(r.at).toISOString()}
                >
                  {eastern(r.at)}
                </time>
              </summary>
              <p>
                {decisionMessage(r)} · {r.source} · Bid{" "}
                {usd(micros(r.quote?.bid ?? null))} / Ask{" "}
                {usd(micros(r.quote?.ask ?? null))} · Quote{" "}
                {r.quote ? (
                  <time dateTime={r.quote.at} title={r.quote.at}>
                    {eastern(r.quote.at)}
                  </time>
                ) : (
                  "unavailable"
                )}{" "}
                · Request {r.id}
              </p>
            </details>
          ))}
        </>
      )}
    </section>
  );
}
function summary(r: Decision) {
  return r.status === "filled"
    ? "Paper fill · " +
        r.side +
        " " +
        shares(r.quantity) +
        " " +
        r.ticker +
        " at " +
        usd(r.price)
    : "Rejected · " + r.ticker + " · " + decisionMessage(r);
}
export default function PaperTerminal() {
  const { connectSocket, pendingKey } = useConnection();
  const [ticker, select] = useState<Ticker>("MSFT"),
    [account, setAccount] = useState<PaperView>(),
    [side, setSide] = useState<"buy" | "sell">("buy"),
    [qty, setQty] = useState("1"),
    [notice, setNotice] = useState(""),
    [busy, setBusy] = useState(false),
    [skew, setSkew] = useState(false),
    [locked, setLocked] = useState(false),
    [online, setOnline] = useState(false);
  const socket = useRef<WebSocket | null>(null);
  useEffect(() => {
    let disposed = false,
      timer: ReturnType<typeof setTimeout>,
      attempt = 0;
    async function connect() {
      let ws: WebSocket;
      try {
        ws = await connectSocket("/paper");
      } catch {
        if (!disposed) timer = setTimeout(connect, 3000);
        return;
      }
      if (disposed) {
        ws.close();
        return;
      }
      socket.current = ws;
      ws.onopen = () => {
        if (disposed) return;
        ws.send(JSON.stringify(ticker));
        const id = sessionStorage.getItem(pendingKey);
        if (id) ws.send(JSON.stringify({ lookup: id }));
      };
      ws.onmessage = (e) => {
        if (disposed) return;
        const v = JSON.parse(e.data) as PaperView & { locked?: boolean };
        if (v.locked) {
          setLocked(true);
          setOnline(false);
          setAccount(undefined);
          setBusy(false);
          setNotice("Account locked. Inspect the local ledger.");
          return;
        }
        const id = sessionStorage.getItem(pendingKey);
        if (v.result?.id === id || v.lookup === id || v.error) {
          setNotice(
            v.result
              ? summary(v.result)
              : (v.error ??
                  "No decision found. Check Activity before placing another order."),
          );
          sessionStorage.removeItem(pendingKey);
          setBusy(false);
        }
        if (v.ticker === ticker) {
          setLocked(false);
          if (v.reason === "Waiting for quote time") setSkew(true);
          attempt = 0;
          setAccount(v);
          setOnline(true);
        }
      };
      ws.onclose = () => {
        if (disposed) return;
        setOnline(false);
        setAccount(undefined);
        timer = setTimeout(connect, Math.min(15000, 1000 * 2 ** attempt++));
      };
    }
    connect();
    return () => {
      disposed = true;
      clearTimeout(timer);
      socket.current?.close();
      socket.current = null;
    };
  }, [ticker, connectSocket, pendingKey]);
  const data = account?.ticker === ticker && online ? account : undefined;
  const buy = side === "buy",
    held = data?.positions.find((p) => p.ticker === ticker)?.quantity ?? 0;
  const price =
    data && !data.reason
      ? micros((buy ? data.quote?.ask : data.quote?.bid) ?? null)
      : null;
  const quantity =
    /^[1-9]\d{0,5}$/.test(qty) && Number(qty) <= 100000 ? Number(qty) : 0;
  const total = price && quantity ? price * BigInt(quantity) : null;
  const error = !data
    ? "Connecting to local account…"
    : data.reason ||
      (!quantity
        ? "Enter 1–100,000 whole shares"
        : !buy && quantity > held
          ? "Insufficient shares"
          : buy && total && total > BigInt(data.cash)
            ? "Insufficient buying power"
            : buy && quantity + held > 100000
              ? "Position limit exceeded"
              : "");
  function submit(e: React.FormEvent) {
    e.preventDefault();
    const ws = socket.current;
    if (
      !data ||
      error ||
      busy ||
      sessionStorage.getItem(pendingKey) ||
      ws?.readyState !== WebSocket.OPEN
    )
      return;
    const id = crypto.randomUUID();
    sessionStorage.setItem(pendingKey, id);
    setBusy(true);
    setNotice("");
    ws.send(JSON.stringify({ id, side, ticker, quantity }));
  }
  return (
    <div className="paper-shell">
      <section className="account" aria-label="Paper account">
        <div className="equity">
          <span>
            <Icon name="wallet" /> Portfolio equity
          </span>
          <strong>{usd(data?.equity)}</strong>
          <small className={tone(data?.daily)}>
            {data?.equity === null ? (
              "Valuation paused · awaiting valid bids"
            ) : data?.daily === null ? (
              "Daily change unavailable"
            ) : (
              <>Today {signed(data?.daily)}</>
            )}
          </small>
        </div>
        {(
          [
            ["Available cash", data?.cash],
            ["Buying power", data?.cash],
            ["Unrealized P&L", data?.unrealized],
            ["Realized P&L", data?.realized],
          ] as const
        ).map(([label, n], i) => (
          <div key={label}>
            <span>{label}</span>
            <strong className={i > 1 ? tone(n) : ""}>
              {i > 1 ? signed(n) : usd(n)}
            </strong>
          </div>
        ))}
      </section>
      <div className="mobile-jumps">
        <a href="#order-ticket">Trade {ticker} ↓</a>
        <a href="#paper-positions">Portfolio ↓</a>
      </div>
      <div className="desk">
        <MarketPanel
          selected={ticker}
          choose={(t) => {
            if (!busy && ticker !== t) {
              select(t);
              setQty("1");
              setNotice("");
            }
          }}
        />
        <form id="order-ticket" className="panel ticket" onSubmit={submit}>
          <div className="ticket-title">
            <h2>Order ticket</h2>
            <span>{ticker}</span>
          </div>
          <div className="seg">
            {(["buy", "sell"] as const).map((s) => (
              <button
                key={s}
                type="button"
                className={s}
                disabled={busy}
                aria-pressed={s === side}
                onClick={() => {
                  setSide(s);
                  setNotice("");
                }}
              >
                {s === "buy" ? "Buy" : "Sell"}
              </button>
            ))}
          </div>
          <div className="pair">
            Order type <b>Market</b>
          </div>
          <label>
            Quantity
            <div className="amount">
              <input
                aria-label="Shares"
                inputMode="numeric"
                maxLength={7}
                value={qty}
                disabled={busy}
                onChange={(e) => setQty(e.target.value)}
              />
              shares
            </div>
          </label>
          <div className="shortcuts">
            {[1, 5, 10, 25].map((n) => (
              <button
                type="button"
                disabled={busy}
                key={n}
                onClick={() => setQty(String(n))}
              >
                {n}
              </button>
            ))}
          </div>
          <div className="pair">
            Reference {buy ? "ask" : "bid"} <b>{usd(price)}</b>
          </div>
          <div className="quote-state" id="quote-state">
            <div>
              <span>Paper quote</span>
              <b>
                {locked
                  ? "Account locked"
                  : !data
                    ? "Account offline"
                    : data.reason || "Eligible"}
              </b>
            </div>
            <div>
              <span>Last valid</span>
              <time dateTime={data?.lastValidAt ?? undefined}>
                {data?.lastValidAt ? eastern(data.lastValidAt) : "—"}
              </time>
            </div>
          </div>
          <div className="pair">
            {buy ? "Buying power" : "Shares held"}{" "}
            <b>{buy ? usd(data?.cash) : data ? shares(held) : "—"}</b>
          </div>
          <div className="pair estimate">
            Est. {buy ? "cost" : "proceeds"} <strong>{usd(total)}</strong>
          </div>
          <button
            className={"execute " + side}
            aria-describedby="quote-state"
            onClick={(e) => {
              if (e.detail > 1) e.preventDefault();
            }}
            disabled={!!error || busy || !total}
          >
            {busy ? "Pending confirmation" : (buy ? "Buy " : "Sell ") + ticker}
            <Icon name="arrow" />
          </button>
          <div className="feedback" role="status">
            {busy
              ? online
                ? "Awaiting account confirmation"
                : "Checking the pending order on reconnect…"
              : notice}
            {!locked && error && error !== data?.reason && (
              <div className="warn">{error}</div>
            )}
          </div>
          <p>
            {data?.source === "Synthetic fixture"
              ? "Synthetic fixture"
              : "Alpaca IEX"}{" "}
            · Simulated fills require a regular-session quote aged 0–10 seconds.
            {skew &&
              " Ahead-of-clock timestamps pause trading. Check the system and WSL clocks."}
          </p>
        </form>
        <History data={data} />
      </div>
    </div>
  );
}
