import { useState } from "react";
import { level, modeled } from "../adapter/paper-model";
import {
  costs,
  opening,
  settle,
  view,
  type Order,
} from "../adapter/research/accounting";
import { usd } from "../research/plots";
import { Series } from "./chart";
export type Tick = { at: string; bid: string; ask: string };
type Ticket = Order & { limit: bigint | null };
type State = {
  cursor: number;
  balance: typeof opening;
  pending: Ticket | null;
  notice: string;
  fills: {
    time: string;
    order: Ticket;
    price: bigint;
    fee: bigint;
    slip: bigint;
  }[];
};
const initial: State = {
  cursor: 42,
  balance: opening,
  pending: null,
  notice: "Choose a side and size to simulate an order.",
  fills: [],
};
function advance(s: State, tape: Tick[], order = s.pending): State {
  if (s.cursor >= tape.length - 1) return s;
  const cursor = s.cursor + 1,
    t = tape[cursor];
  const next = { ...s, cursor, pending: null };
  if (!order) return { ...next, notice: "Advanced one synthetic quote." };
  const buy = order.side === "buy";
  const { price } = modeled(level(buy ? t.ask : t.bid)!, buy, costs);
  if (
    order.limit !== null &&
    (order.side === "buy" ? price > order.limit : price < order.limit)
  ) {
    return cursor === tape.length - 1
      ? { ...next, notice: "Limit expired at end of replay." }
      : {
          ...next,
          pending: order,
          notice: "Limit pending · Advance to the next quote or cancel.",
        };
  }
  const result = settle(s.balance, order, {
    kind: "quote",
    symbol: "NVDA",
    id: "s" + cursor,
    sequence: cursor,
    session: "regular",
    at: t.at,
    bid: level(t.bid)!,
    ask: level(t.ask)!,
  });
  if (!result.fill) return { ...next, notice: "Rejected · " + result.error };
  const { fee, slippage } = result.fill;
  return {
    ...next,
    balance: result.balance,
    notice: "Simulated fill · " + order.quantity + " at " + usd(price, true),
    fills: [
      { time: t.at.slice(11, 19), order, price, fee, slip: slippage },
      ...s.fills,
    ],
  };
}
export function Trade({ tape }: { tape: Tick[] }) {
  const [state, set] = useState(initial),
    [side, change] = useState<"buy" | "sell">("buy"),
    [kind, type] = useState("Market"),
    [size, quantity] = useState("1"),
    [price, limit] = useState("");
  const { cursor, balance, pending } = state;
  const q = tape[cursor],
    data = tape
      .slice(0, cursor + 1)
      .map((t) => ({ value: Number(t.bid), label: t.at.slice(11, 16) })),
    end = cursor === tape.length - 1;
  const portfolio = view(balance, pending, level(q.bid));
  const n = /^[1-9]\d{0,5}$/.test(size) ? Number(size) : 0,
    cap = kind === "Market" ? null : level(price);
  const invalid =
    !n || n > 100000
      ? "Enter 1–100,000 whole shares."
      : side === "sell" && n > balance.shares
        ? "Insufficient shares."
        : kind === "Limit" && !cap
          ? "Enter a positive limit price."
          : null;
  return (
    <main className="shell">
      <div className="pageIntro">
        <div>
          <small className="overline">Synthetic quotes · Browser only</small>
          <h1>Trading simulator</h1>
        </div>
        <button
          className="secondary"
          onClick={() => {
            set(initial);
            quantity("1");
            limit("");
            change("buy");
            type("Market");
          }}
        >
          Reset simulation
        </button>
      </div>
      <div className="columns simulator">
        <div className="stack">
          <section className="panel chartPanel">
            <div className="split">
              <div>
                <h2>NVDA / USD</h2>
                <small>Simulated bid · {q.at.slice(11, 19)} UTC</small>
              </div>
              <button
                className="secondary"
                disabled={end}
                onClick={() => set(advance(state, tape))}
              >
                {end ? "Replay ended" : "Next quote →"}
              </button>
            </div>
            <div className="headline">
              <b>${q.bid}</b>
              <small>Bid</small>
              <b>${q.ask}</b>
              <small>Ask</small>
            </div>
            <Series data={data} digits={2} title="Simulated bid" />
            <div className="facts">
              {[
                ["Cash", usd(balance.cash)],
                ["Equity", usd(portfolio.equity)],
                ["Shares", balance.shares],
                ["Realized P&L", usd(balance.realized)],
              ].map(([k, v]) => (
                <div key={k}>
                  <small>{k}</small>
                  <b>{v}</b>
                </div>
              ))}
            </div>
          </section>
          <section className="panel trades">
            <h2>Simulated executions</h2>
            {!state.fills.length ? (
              <p>No fills yet. Orders use the next synthetic bid or ask.</p>
            ) : (
              state.fills.map((f) => (
                <div key={f.order.id}>
                  <small>{f.time}</small>
                  <b className={f.order.side === "buy" ? "pos" : "neg"}>
                    {f.order.side} × {f.order.quantity}
                  </b>
                  <span>{usd(f.price, true)}</span>
                  <small>
                    Fee {usd(f.fee)} · Slip {usd(f.slip, true)}
                  </small>
                </div>
              ))
            )}
          </section>
        </div>
        <aside className="stack">
          <section className="panel order">
            <h2>Order ticket</h2>
            <small>Virtual USD · No brokerage connection</small>
            {pending ? (
              <>
                <p>
                  Pending {pending.side} · {pending.quantity} shares at{" "}
                  {usd(pending.limit, true)}
                </p>
                <button
                  className="secondary"
                  onClick={() =>
                    set({
                      ...state,
                      pending: null,
                      notice: "Simulated order canceled.",
                    })
                  }
                >
                  Cancel limit
                </button>
              </>
            ) : (
              <>
                <div className="segments">
                  {(["buy", "sell"] as const).map((k) => (
                    <button
                      key={k}
                      aria-pressed={side === k}
                      onClick={() => change(k)}
                    >
                      {k === "buy" ? "Buy" : "Sell"}
                    </button>
                  ))}
                </div>
                <div className="segments">
                  {["Market", "Limit"].map((k) => (
                    <button
                      key={k}
                      aria-pressed={kind === k}
                      onClick={() => type(k)}
                    >
                      {k}
                    </button>
                  ))}
                </div>
                <label>
                  Quantity
                  <input
                    inputMode="numeric"
                    value={size}
                    maxLength={6}
                    onChange={(e) => quantity(e.target.value)}
                  />
                </label>
                {kind === "Limit" && (
                  <label>
                    Limit price · USD
                    <input
                      inputMode="decimal"
                      value={price}
                      maxLength={15}
                      onChange={(e) => limit(e.target.value)}
                    />
                  </label>
                )}
                <div className="split">
                  <small>At current {side === "buy" ? "ask" : "bid"}</small>
                  <b>
                    {n
                      ? usd(level(side === "buy" ? q.ask : q.bid)! * BigInt(n))
                      : "—"}
                  </b>
                </div>
                <div className="split">
                  <small>Slippage / fee</small>
                  <b>1 bp / $0.01</b>
                </div>
                {invalid && <small>{invalid}</small>}
                <button
                  className={"primary " + (side === "sell" ? "sellBtn" : "")}
                  disabled={!!invalid || end}
                  onClick={() =>
                    set(
                      advance(state, tape, {
                        at: q.at,
                        id: cursor + 1,
                        quantity: n,
                        side,
                        limit: cap,
                      }),
                    )
                  }
                >
                  Simulate {side}
                </button>
              </>
            )}
            <p role="status">{state.notice}</p>
          </section>
          <section className="panel explainer">
            <h2>How fills work</h2>
            <p>
              Submitting advances one minute. A market order uses the next
              quote. Limits wait until the price after slippage meets your
              bound. Only one order can wait at a time.
            </p>
            <small>Assumes full size. Refresh clears this simulation.</small>
          </section>
        </aside>
      </div>
    </main>
  );
}
