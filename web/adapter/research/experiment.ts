import { createHash } from "node:crypto";
import { supported, type Ticker } from "../market";
import { day } from "../paper-model";
import {
  costs,
  mark,
  opening,
  settle,
  view,
  type Order,
  type Portfolio,
} from "./accounting";
import { canonical, type History, type Observation } from "./history";
import { replay } from "./replay";
import { windowSize, type Strategy } from "./strategy";

type Transition = Readonly<{
  sequence: number;
  at: string;
  order: Order;
  status: "pending" | "filled" | "rejected" | "expired" | "canceled";
  reason: string;
  fill: Readonly<{
    base: bigint;
    price: bigint;
    fee: bigint;
    slippage: bigint;
  }> | null;
  portfolio: Portfolio;
}>;
const dateOf = (at: string) => day(Date.parse(at.slice(0, 23) + "Z"));

// Only trusted synchronous strategies. No history or experiment handle crosses the callback boundary.
export function evaluate(history: History, symbol: Ticker, strategy: Strategy) {
  if (!supported(symbol)) throw Error("symbol");
  const id = strategy.id;
  if (typeof id !== "string" || !/^[-a-zA-Z0-9._/]{1,64}$/.test(id))
    throw Error("strategy id");
  const driver = replay(history);
  const previous: Observation[] = [];
  const journal: Transition[] = [];
  let pending: Order | null = null;
  let balance = opening;
  let bid: bigint | null = null;
  let last: Observation | null = null;
  const snapshot = () => view(balance, pending, bid);

  function record(
    event: Observation,
    order: Order,
    status: Transition["status"],
    reason = "",
    fill: Transition["fill"] = null,
  ) {
    if (journal.length >= 10000) throw Error("transition capacity");
    journal.push(
      Object.freeze({
        sequence: event.sequence,
        at: event.at,
        order,
        status,
        reason,
        fill,
        portfolio: snapshot(),
      }),
    );
  }
  function close(
    event: Observation,
    status: "expired" | "canceled" | "rejected",
    reason: string,
  ) {
    if (!pending) throw Error("no open order");
    const order = pending;
    pending = null;
    record(event, order, status, reason);
  }
  function match(event: Observation) {
    if (!pending) return;
    if (
      event.session !== "regular" ||
      dateOf(event.at) !== dateOf(pending.at)
    ) {
      close(event, "expired", "session ended");
      return;
    }
    if (event.symbol !== symbol || event.kind !== "quote") return;
    const next = settle(balance, pending, event);
    if (!next.balance) {
      close(event, "rejected", next.error);
      return;
    }
    const order = pending;
    pending = null;
    balance = next.balance;
    record(event, order, "filled", "", next.fill);
  }
  function decide(event: Observation) {
    const intent = strategy.onFrame(
      Object.freeze({
        now: event.at,
        observation: event,
        previous: Object.freeze(previous.slice()),
        portfolio: snapshot(),
        openOrders: Object.freeze(pending ? [pending] : []),
      }),
    );
    if (intent === null) return;
    if (intent === "cancel") {
      close(event, "canceled", "strategy");
      return;
    }
    const { side, quantity } = intent;
    if (
      (side !== "buy" && side !== "sell") ||
      !Number.isSafeInteger(quantity) ||
      quantity < 1 ||
      quantity > 100000
    )
      throw Error("invalid intent");
    const order = Object.freeze({
      id: event.sequence + 1,
      at: event.at,
      side,
      quantity,
    });
    if (event.kind === "bar")
      return record(event, order, "rejected", "bars have no quotes");
    if (pending) return record(event, order, "rejected", "order already open");
    if (side === "sell" && quantity > balance.shares)
      return record(event, order, "rejected", "insufficient shares");
    if (side === "buy" && quantity + balance.shares > 100000)
      return record(event, order, "rejected", "position limit");
    pending = order;
    record(event, order, "pending");
  }
  strategy.reset();
  strategy.onStart?.(snapshot());
  for (let frame = driver.step(); frame; frame = driver.step()) {
    const event = frame.observation;
    last = event;
    // Mark only with this frame's eligible bid. No carry across gaps.
    bid = mark(event, symbol);
    // Consume earlier instructions before requesting a new decision, even on ties.
    match(event);
    if (event.symbol !== symbol || event.session !== "regular") continue;
    decide(event);
    previous.push(event);
    if (previous.length > windowSize) previous.shift();
  }
  if (pending && last) close(last, "expired", "end of data");
  const portfolio = snapshot();
  strategy.onFinish?.(portfolio);
  const result = Object.freeze({
    schema: "chronos.experiment/1",
    liquidity: "next quote, assumed full size, no depth",
    provenance: history.manifest.provenance,
    strategy: id,
    symbol,
    costs,
    dataset: history.manifest.sha256,
    replay: driver.result(),
    journal: Object.freeze(journal),
    portfolio,
  });
  const hash = createHash("sha256").update(canonical(result)).digest("hex");
  return Object.freeze({ ...result, sha256: hash });
}
