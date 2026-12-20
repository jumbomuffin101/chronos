import { type Candle, type Data, type Ticker } from "./market";

export type RecordValue = Record<string, unknown>;
export function object(v: unknown): RecordValue {
  if (!v || typeof v !== "object" || Array.isArray(v)) throw Error();
  return v as RecordValue;
}
function timestamp(v: unknown) {
  if (
    typeof v !== "string" ||
    !/^20\d\d-\d\d-\d\dT\d\d:\d\d:\d\d(?:\.\d{1,9})?Z$/.test(v)
  )
    throw Error();
  const ms = Date.parse(v);
  if (
    !Number.isFinite(ms) ||
    ms > Date.now() + 5000 ||
    new Date(ms).toISOString().slice(0, 19) !== v.slice(0, 19)
  )
    throw Error();
  // Keep nanosecond ordering when snapshot and stream overlap.
  return v.slice(0, 19) + "." + v.slice(20, -1).padEnd(9, "0") + "Z";
}
function price(n: unknown) {
  if (typeof n !== "number" || !(n > 0 && n <= 1e7)) throw Error();
  return n;
}
function count(n: unknown) {
  if (typeof n !== "number" || !Number.isSafeInteger(n) || n < 0 || n > 1e12)
    throw Error();
  return n;
}
function candle(v: unknown): Candle {
  const b = object(v),
    at = timestamp(b.t),
    time = Date.parse(at) / 1000;
  const open = price(b.o),
    close = price(b.c),
    high = price(b.h),
    low = price(b.l);
  if (
    !at.endsWith(":00.000000000Z") ||
    high < Math.max(open, close) ||
    low > Math.min(open, close)
  )
    throw Error();
  return { time, open, high, low, close, volume: count(b.v) };
}
function quote(v: unknown) {
  const q = object(v);
  return {
    at: timestamp(q.t),
    bid: q.bp === 0 ? null : price(q.bp),
    ask: q.ap === 0 ? null : price(q.ap),
  };
}
function trade(v: unknown) {
  const t = object(v),
    size = count(t.s);
  if (!size) throw Error();
  return { at: timestamp(t.t), price: price(t.p), size };
}
export function event(m: RecordValue): Data {
  switch (m.T) {
    case "q":
      return { quote: quote(m) };
    case "t":
      return { trade: trade(m) };
    case "b":
    case "u":
      return { bars: [candle(m)] };
    default:
      throw Error();
  }
}
export function snapshot(symbol: Ticker, value: unknown): Data {
  const s = object(value);
  if (s.symbol !== symbol) throw Error();
  return {
    previous: s.prevDailyBar == null ? null : price(object(s.prevDailyBar).c),
    ...(s.latestQuote ? { quote: quote(s.latestQuote) } : {}),
    ...(s.latestTrade ? { trade: trade(s.latestTrade) } : {}),
  };
}
export function history(symbol: Ticker, value: unknown) {
  const s = object(value);
  if (s.symbol !== symbol || !Array.isArray(s.bars) || s.bars.length > 600)
    throw Error();
  const bars = s.bars.map(candle).reverse();
  if (bars.some((b, i) => i > 0 && bars[i - 1].time >= b.time)) throw Error();
  return bars;
}
export class AccessError extends Error {}
export class RateError extends Error {}
export async function readJson(res: Response): Promise<unknown> {
  if (!res.ok || !res.body) {
    await res.body?.cancel();
    if (res.status === 401 || res.status === 403) throw new AccessError();
    if (res.status === 429) throw new RateError();
    throw Error();
  }
  const reader = res.body.getReader(),
    chunks: Uint8Array[] = [];
  let length = 0;
  for (;;) {
    const { value, done } = await reader.read();
    if (done) break;
    length += value.length;
    if (length > 262144) {
      await reader.cancel();
      throw Error();
    }
    chunks.push(value);
  }
  return JSON.parse(Buffer.concat(chunks).toString("utf8"));
}
