import { supported, type Quote, type Ticker } from "./market";
const zone = "America/New_York";
const parts = new Intl.DateTimeFormat("sv-SE", {
  timeZone: zone,
  year: "numeric",
  month: "2-digit",
  day: "2-digit",
  hour: "2-digit",
  minute: "2-digit",
  hourCycle: "h23",
});
export const day = (ms: number) => parts.format(ms).slice(0, 10);
// Use one zoned 24-hour source for both the displayed hour and meridiem.
const display = new Intl.DateTimeFormat("en-US", {
  timeZone: zone,
  hourCycle: "h23",
  month: "short",
  day: "numeric",
  hour: "2-digit",
  minute: "2-digit",
  second: "2-digit",
  timeZoneName: "short",
});
export function eastern(
  time: string | number,
  short = false,
  seconds = !short,
) {
  const date = new Date(time);
  if (!Number.isFinite(date.valueOf())) return "—";
  const p = Object.fromEntries(
    display.formatToParts(date).map(({ type, value }) => [type, value]),
  );
  const h = Number(p.hour);
  const clock = `${h % 12 || 12}:${p.minute}${seconds ? ":" + p.second : ""} ${h < 12 ? "AM" : "PM"}`;
  return short ? clock : `${p.month} ${p.day}, ${clock} ${p.timeZoneName}`;
}
// NYSE published core calendar. Refuse dates beyond this reviewed schedule.
const holidays = new Set(
  (
    "20260101 20260119 20260216 20260403 20260525 20260619 20260703 20260907 20261126 20261225 " +
    "20270101 20270118 20270215 20270326 20270531 20270618 20270705 20270906 20271125 20271224 " +
    "20280117 20280221 20280414 20280529 20280619 20280704 20280904 20281123 20281225"
  ).split(" "),
);
export function regular(ms: number) {
  const [date, time] = parts.format(ms).split(" "),
    key = date.replaceAll("-", "");
  const weekday = new Date(date).getUTCDay();
  const early = [
    "20261127",
    "20261224",
    "20271126",
    "20280703",
    "20281124",
  ].includes(key);
  return (
    key >= "20260101" &&
    key <= "20281231" &&
    weekday > 0 &&
    weekday < 6 &&
    !holidays.has(key) &&
    time >= "09:30" &&
    time < (early ? "13:00" : "16:00")
  );
}
export function micros(value: number | null) {
  if (!value || !Number.isFinite(value) || value <= 0 || value > 1e7)
    return null;
  const [whole, fraction = ""] = String(value).split(".");
  if (!/^\d+$/.test(whole) || fraction.length > 6) return null;
  return BigInt(whole) * 1000000n + BigInt(fraction.padEnd(6, "0"));
}
export function usd(raw: string | bigint | null | undefined) {
  if (raw == null) return "—";
  const n = BigInt(raw),
    a = n < 0n ? -n : n;
  const f = (a % 1000000n).toString().padStart(6, "0");
  return (
    (n < 0n ? "−" : "") +
    "$" +
    (a / 1000000n).toLocaleString("en-US") +
    "." +
    f.slice(0, 2) +
    f.slice(2).replace(/0+$/, "")
  );
}
export type Request = {
  id: string;
  ticker: Ticker;
  side: "buy" | "sell";
  quantity: number;
};
export function parseOrder(v: unknown): Request {
  if (!v || typeof v !== "object" || Object.keys(v).length !== 4)
    throw Error("Invalid market order");
  const { id, ticker, side, quantity } = v as Request;
  if (
    typeof id !== "string" ||
    !/^[-a-zA-Z0-9_]{8,64}$/.test(id) ||
    !supported(ticker) ||
    !["buy", "sell"].includes(side) ||
    !Number.isSafeInteger(quantity) ||
    quantity < 1 ||
    quantity > 100000
  )
    throw Error("Invalid market order");
  return { id, ticker, side, quantity };
}
export type Reference = {
  quote: Quote | null;
  connected: boolean;
  previous?: number | null;
};
export function reason(ref: Reference, now: number) {
  if (!regular(now)) return "Market closed";
  if (!ref.connected) return "Feed offline";
  const q = ref.quote;
  if (!q) return "Waiting for quote";
  const t = Date.parse(q.at);
  if (!Number.isFinite(t) || t > now || now - t > 10000 || !regular(t))
    return "Stale quote";
  if (!micros(q.ask) || !micros(q.bid) || q.bid! >= q.ask!)
    return "Invalid spread";
  return "";
}
// Decision strings are replayed byte for byte. Refine only the view.
export function referenceStatus(ref: Reference, now: number) {
  const blocked = reason(ref, now);
  if (blocked !== "Stale quote") return blocked;
  const time = Date.parse(ref.quote!.at);
  if (!Number.isFinite(time)) return "Invalid timestamp";
  if (time > now) return "Waiting for quote time";
  if (!regular(time)) return "Outside regular hours";
  return "Quote expired";
}
export type Decision = Request & {
  source: "Alpaca IEX" | "Synthetic fixture";
  at: number;
  quote: Quote | null;
  connected: boolean;
  status:
    "filled" | "rejected" | "pending" | "triggered" | "expired" | "canceled";
  orderId?: string;
  kind?: Kind;
  level?: string;
  created?: number;
  version?: number;
  hold?: string;
  fee?: string;
  slip?: string;
  trigger?: Quote;
  triggerAt?: number;
  request?: string;
  model?: Model;
  message: string;
  price: string | null;
};
export type Portfolio = {
  cash: string;
  realized: string;
  equity: string | null;
  unrealized: string | null;
  daily: string | null;
  positions: {
    ticker: Ticker;
    quantity: number;
    reserved?: number;
    average: string;
    mark: string | null;
    pnl: string | null;
    reason: string;
  }[];
  history: Decision[];
  count: number;
};
export type PaperView = Portfolio & {
  active?: Decision[];
  reserved?: string;
  model?: Model;
  lastValidAt: string | null;
  ticker: Ticker;
  quote: Quote | null;
  reason: string;
  source: Decision["source"];
  result?: Decision;
  error?: string;
  lookup?: string;
};
export type Kind = "market" | "limit" | "stop";
export type Model = { bps: number; fee: string };
export function level(raw: string) {
  const m = /^(0|[1-9]\d{0,7})(?:\.(\d{1,6}))?$/.exec(raw);
  if (!m) return null;
  const n = BigInt(m[1]) * 1000000n + BigInt((m[2] ?? "").padEnd(6, "0"));
  return n > 0n && n <= 10000000000000n ? n : null;
}
export function modeled(base: bigint, buy: boolean, m: Model) {
  const slip = (base * BigInt(m.bps) + 9999n) / 10000n;
  return { price: buy ? base + slip : base - slip, slip };
}
