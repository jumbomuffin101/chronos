import { modeled } from "../paper-model";
import type { Ticker } from "../market";
import type { Observation } from "./history";

export type Intent = Readonly<{ side: "buy" | "sell"; quantity: number }>;
export type Order = Readonly<Intent & { id: number; at: string }>;
type Quote = Extract<Observation, { kind: "quote" }>;
export const costs = Object.freeze({ bps: 1, fee: "10000" });
export const opening = Object.freeze({
  cash: 100000000000n as bigint,
  shares: 0 as number,
  basis: 0n as bigint,
  realized: 0n as bigint,
});
type Balance = typeof opening;

export function mark(event: Observation, symbol: Ticker) {
  return event.symbol === symbol &&
    event.session === "regular" &&
    event.kind === "quote"
    ? event.bid
    : null;
}

export function view(b: Balance, pending: Order | null, bid: bigint | null) {
  // The next ask is unknown. A single outstanding buy locks its entire budget.
  const reservedCash = pending?.side === "buy" ? b.cash : 0n;
  const reservedShares = pending?.side === "sell" ? pending.quantity : 0;
  const value = !b.shares ? 0n : bid === null ? null : bid * BigInt(b.shares);
  return Object.freeze({
    ...b,
    reservedCash,
    reservedShares,
    buyingPower: b.cash - reservedCash,
    freeShares: b.shares - reservedShares,
    unrealized: value === null ? null : value - b.basis,
    equity: value === null ? null : b.cash + value,
  });
}
export type Portfolio = ReturnType<typeof view>;

export function settle(b: Balance, order: Order, q: Quote) {
  const buy = order.side === "buy",
    n = BigInt(order.quantity);
  const base = buy ? q.ask : q.bid;
  const { price, slip } = modeled(base, buy, costs);
  const fee = BigInt(costs.fee);
  const net = price * n + (buy ? fee : -fee);
  if (net <= 0n) return { error: "nonpositive proceeds" } as const;
  if (buy && net > b.cash) return { error: "insufficient cash" } as const;
  if (!buy && order.quantity > b.shares)
    return { error: "insufficient shares" } as const;
  // Same nonnegative half-up allocation as paper.divide, without importing SQLite.
  const release = buy
    ? 0n
    : (b.basis * n + BigInt(Math.floor(b.shares / 2))) / BigInt(b.shares);
  const balance = Object.freeze({
    cash: buy ? b.cash - net : b.cash + net,
    shares: b.shares + (buy ? order.quantity : -order.quantity),
    basis: buy ? b.basis + net : b.basis - release,
    realized: b.realized + (buy ? 0n : net - release),
  });
  if (
    balance.cash < 0n ||
    balance.shares < 0 ||
    balance.shares > 100000 ||
    balance.basis < 0n ||
    (!balance.shares && balance.basis !== 0n) ||
    balance.cash + balance.basis !== opening.cash + balance.realized
  )
    throw Error("accounting invariant");
  return {
    balance,
    fill: Object.freeze({ base, price, fee, slippage: slip * n }),
  } as const;
}
