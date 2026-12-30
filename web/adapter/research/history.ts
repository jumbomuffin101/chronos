import { createHash } from "node:crypto";
import { supported, type Ticker } from "../market";
import { level, regular, day } from "../paper-model";

export const maxEvents = 50_000;
export const maxBytes = 8 * 1024 * 1024;
export type Origin = Readonly<{
  dataset: string;
  source: string;
  provenance: "synthetic" | "local";
  resolution: "ticks" | "minute";
}>;
type Fields =
  | { kind: "quote"; bid: bigint; ask: bigint }
  | { kind: "trade"; price: bigint; size: number }
  | {
      kind: "bar";
      open: bigint;
      high: bigint;
      low: bigint;
      close: bigint;
      volume: number;
    };

export type Observation = Readonly<
  Fields & {
    id: string;
    symbol: Ticker;
    sequence: number;
    at: string;
    session: "regular" | "outside" | "unknown";
  }
>;

// Canonical UTC strings retain nanoseconds and sort lexicographically.
function utc(raw: string) {
  const match =
    /^(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d)(?:\.(\d{1,9}))?(Z|[+-](?:0\d|1[0-4]):[0-5]\d)$/.exec(
      raw,
    );
  if (!match || match[3] === "-00:00" || /^[+-]14:(?!00)/.test(match[3]))
    throw Error("timestamp");
  const [, base, fraction = "", offset] = match;
  const local = new Date(base + "Z");
  if (!Number.isFinite(+local) || local.toISOString().slice(0, 19) !== base)
    throw Error("timestamp");
  const instant = new Date(base + offset).toISOString();
  if (instant.length !== 24) throw Error("timestamp");
  return instant.slice(0, 19) + "." + fraction.padEnd(9, "0") + "Z";
}
function label(value: string) {
  if (
    typeof value !== "string" ||
    !/^[A-Za-z0-9][A-Za-z0-9._:-]{0,63}$/.test(value)
  )
    throw Error("identifier");
  return value;
}
function price(raw: string) {
  const n = level(raw);
  if (n === null) throw Error("price");
  return n;
}
function quantity(raw: string) {
  if (!/^[1-9]\d{0,15}$/.test(raw) || !Number.isSafeInteger(Number(raw)))
    throw Error("quantity");
  return Number(raw);
}
function fields(
  kind: string,
  values: string[],
  resolution: Origin["resolution"],
): Fields {
  if (resolution === "minute" && kind === "bar" && values.length === 5) {
    const [open, high, low, close] = values.slice(0, 4).map(price);
    if (low > open || low > close || high < open || high < close)
      throw Error("OHLC range");
    return { kind, open, high, low, close, volume: quantity(values[4]) };
  }
  if (resolution === "ticks" && values.length === 2) {
    if (kind === "quote") {
      const [bid, ask] = values.map(price);
      if (bid >= ask) throw Error("locked or crossed quote");
      return { kind, bid, ask };
    }
    if (kind === "trade")
      return { kind, price: price(values[0]), size: quantity(values[1]) };
  }
  throw Error("resolution or fields");
}

export function canonical(value: unknown) {
  return (
    JSON.stringify(value, (_, v) =>
      typeof v === "bigint" ? v.toString() : v,
    ) + "\n"
  );
}

// A spread copy can pair a genuine digest with altered events. Accept only
// the immutable object issued by this normalizer in this process.
const validated = new WeakSet<object>();
export function assertHistory(history: History) {
  if (!validated.has(history)) throw Error("unvalidated history");
}

// Adapters must emit rows in publication order. Never sort a broken feed into compliance.
export function normalize(input: Origin, rows: Iterable<readonly string[]>) {
  const { dataset, source, provenance, resolution } = input;
  if (
    (provenance !== "synthetic" && provenance !== "local") ||
    (resolution !== "ticks" && resolution !== "minute")
  )
    throw Error("origin");
  const origin = Object.freeze({
    schema: "chronos.history/1",
    dataset: label(dataset),
    source: label(source),
    provenance,
    resolution,
  });
  const hash = createHash("sha256").update(canonical(origin));
  const events: Observation[] = [];
  const ids = new Set<string>();
  const lastBar = new Map<Ticker, string>();
  const counts = { quote: 0, trade: 0, bar: 0 };
  for (const row of rows) {
    if (events.length >= maxEvents) throw Error("event capacity");
    if (!Array.isArray(row) || row.length > 9 || row.length < 6)
      throw Error("row");
    for (const field of row)
      if (
        typeof field !== "string" ||
        field.length > 64 ||
        !/^[!-~]+$/.test(field)
      )
        throw Error("field");
    const [rawId, rawAt, symbol, kind, ...values] = row;
    const id = label(rawId);
    if (ids.has(id)) throw Error("duplicate event");
    ids.add(id);
    if (!supported(symbol)) throw Error("symbol");
    const at = utc(rawAt);
    if (events.length && events[events.length - 1].at > at)
      throw Error("chronology");
    const data = fields(kind, values, resolution);
    // A completed minute belongs to the session just before its exclusive end.
    if (data.kind === "bar") {
      if (!at.endsWith(":00.000000000Z")) throw Error("minute end");
      if (lastBar.get(symbol) === at) throw Error("duplicate minute");
      lastBar.set(symbol, at);
    }
    const ms =
      Date.parse(at.slice(0, 23) + "Z") - (data.kind === "bar" ? 1 : 0);
    const date = day(ms);
    const session =
      date < "2026-01-01" || date > "2028-12-31"
        ? "unknown"
        : regular(ms)
          ? "regular"
          : "outside";
    const event: Observation = Object.freeze({
      id,
      at,
      symbol,
      sequence: events.length,
      session,
      ...data,
    });
    counts[data.kind]++;
    events.push(event);
    hash.update(canonical(event));
  }
  if (!events.length) throw Error("empty history");
  const manifest = Object.freeze({
    ...origin,
    sha256: hash.digest("hex"),
    events: events.length,
    counts: Object.freeze(counts),
    first: events[0].at,
    last: events[events.length - 1].at,
    validation: "passed" as const,
  });
  const history = Object.freeze({ manifest, events: Object.freeze(events) });
  validated.add(history);
  return history;
}
export type History = ReturnType<typeof normalize>;

export function fromCsv(origin: Origin, text: string) {
  if (text.length > maxBytes || Buffer.byteLength(text) > maxBytes)
    throw Error("byte capacity");
  const header =
    origin.resolution === "minute"
      ? "id,end,symbol,kind,open,high,low,close,volume"
      : "id,at,symbol,kind,price_or_bid,size_or_ask";
  function* rows() {
    let start = 0;
    do {
      const newline = text.indexOf("\n", start);
      const end = newline < 0 ? text.length : newline;
      if (end - start > 600) throw Error("line capacity");
      const line = text.slice(
        start,
        newline >= 0 && text[end - 1] === "\r" ? end - 1 : end,
      );
      if (!start) {
        if (line !== header) throw Error("header");
      } else yield line.split(",");
      start = end + 1;
    } while (start < text.length);
  }
  return normalize(origin, rows());
}
