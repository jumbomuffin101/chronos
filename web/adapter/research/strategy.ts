import type { Intent, Order, Portfolio } from "./accounting";
import type { Observation } from "./history";
import type { Frame } from "./replay";

export type Context = Readonly<
  Frame & {
    previous: readonly Observation[];
    portfolio: Portfolio;
    openOrders: readonly Order[];
  }
>;
export type Strategy = {
  readonly id: string;
  reset(): void;
  onStart?(portfolio: Portfolio): void;
  onFrame(context: Context): Intent | "cancel" | null;
  onFinish?(portfolio: Portfolio): void;
};
export const windowSize = 64;

export function buyAndHold(): Strategy {
  let sent = false;
  return {
    id: "buy-and-hold/1",
    reset() {
      sent = false;
    },
    onFrame({ observation }) {
      if (sent || observation.session !== "regular") return null;
      sent = true;
      return { side: "buy", quantity: 1 };
    },
  };
}

function signal(o: Observation) {
  // Use twice the price so a midpoint never loses half a microdollar.
  return o.kind === "quote"
    ? o.bid + o.ask
    : 2n * (o.kind === "trade" ? o.price : o.close);
}

export function crossover(fast = 3, slow = 8): Strategy {
  if (
    !Number.isInteger(fast) ||
    !Number.isInteger(slow) ||
    fast < 1 ||
    slow <= fast ||
    slow > windowSize
  )
    throw Error("moving average windows");
  let prior: bigint | null = null;
  return {
    id: "crossover/1/" + fast + "/" + slow,
    reset() {
      prior = null;
    },
    onFrame({ observation, previous, portfolio, openOrders }) {
      if (observation.session !== "regular" || previous.length < slow - 1)
        return null;
      const prices = [...previous.slice(1 - slow), observation].map(signal);
      const sum = (count: number) =>
        prices.slice(-count).reduce((a, b) => a + b, 0n);
      const spread = sum(fast) * BigInt(slow) - sum(slow) * BigInt(fast);
      const last = prior;
      prior = spread;
      if (last === null || openOrders.length) return null;
      if (last <= 0n && spread > 0n && !portfolio.shares)
        return { side: "buy", quantity: 1 };
      if (last >= 0n && spread < 0n && portfolio.freeShares)
        return { side: "sell", quantity: portfolio.freeShares };
      return null;
    },
  };
}
