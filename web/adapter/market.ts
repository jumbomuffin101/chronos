// Data-only contract. No order, account, session or simulator instrument fields.
export const tickers = ["AAPL", "MSFT", "NVDA", "TSLA", "AMZN", "SPY"] as const;
export type Ticker = (typeof tickers)[number];
export function supported(s: unknown): s is Ticker {
  return typeof s === "string" && tickers.some((t) => t === s);
}
export type Candle = {
  time: number;
  open: number;
  high: number;
  low: number;
  close: number;
  volume: number;
};
export type Trade = { at: string; price: number; size: number };
export type Quote = { at: string; bid: number | null; ask: number | null };
export type Data = {
  bars?: Candle[];
  trade?: Trade | null;
  quote?: Quote;
  previous?: number | null;
};
export type Status =
  | "connecting"
  | "streaming"
  | "offline"
  | "unconfigured"
  | "access denied"
  | "limited"
  | "reconnecting";
export type Update = Data & {
  status?: Status;
  history?: Status | "ready";
  fixture?: boolean;
};
export interface MarketProvider {
  observe?(send: (t: Ticker) => void): () => void;
  reference?(ticker: Ticker): import("./paper-model").Reference;
  watch(ticker: Ticker, send: (update: Update) => void): () => void;
  close?(): void;
}
export function mergeBars(old: Candle[], incoming: Candle[]) {
  const byTime = new Map(old.map((b) => [b.time, b]));
  for (const bar of incoming) byTime.set(bar.time, bar);
  return [...byTime.values()].sort((a, b) => a.time - b.time).slice(-600);
}
export function groupBars(bars: Candle[], minutes: 1 | 5 | 15) {
  const result: Candle[] = [];
  for (const b of bars) {
    const time = b.time - (b.time % (60 * minutes));
    const last = result.at(-1);
    if (last?.time === time) {
      last.high = Math.max(last.high, b.high);
      last.low = Math.min(last.low, b.low);
      last.close = b.close;
      last.volume += b.volume;
    } else result.push({ ...b, time });
  }
  return result;
}
export function stale(at: string | undefined, now: number) {
  return (
    !at ||
    !Number.isFinite(Date.parse(at)) ||
    now - Date.parse(at) > 60000 ||
    Date.parse(at) > now + 5000
  );
}
