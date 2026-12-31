import type { report } from "../adapter/research/report";
import { audit } from "./audit";
type Wire<T> = T extends bigint
  ? string
  : T extends object
    ? { readonly [K in keyof T]: Wire<T[K]> }
    : T;
export type Report = Wire<ReturnType<typeof report>>;
export const limit = 2 * 1024 * 1024;

type Rule = (value: unknown) => boolean;
const obj =
  (fields: Record<string, Rule>): Rule =>
  (v) => {
    if (!v || typeof v !== "object" || Array.isArray(v)) return false;
    const keys = Object.keys(v);
    return (
      keys.length === Object.keys(fields).length &&
      keys.every(
        (k) =>
          Object.hasOwn(fields, k) &&
          fields[k]((v as Record<string, unknown>)[k]),
      )
    );
  };
const list =
  (rule: Rule, max: number): Rule =>
  (v) =>
    Array.isArray(v) && v.length <= max && v.every(rule);
const nullable =
  (rule: Rule): Rule =>
  (v) =>
    v === null || rule(v);
const one =
  (...options: unknown[]): Rule =>
  (v) =>
    options.includes(v);
const pattern =
  (re: RegExp): Rule =>
  (v) =>
    typeof v === "string" && re.test(v);
const uint: Rule = (v) =>
  typeof v === "number" && Number.isSafeInteger(v) && v >= 0 && v <= 100000;
const seq: Rule = (v) => v === -1 || uint(v);
const usd = pattern(/^(0|[1-9]\d{0,21})$/),
  signed = pattern(/^(0|-?[1-9]\d{0,21})$/);
const decimal = pattern(/^-?(0|[1-9]\d{0,21})\.\d{9}$/);
const ratio = nullable(decimal),
  hash = pattern(/^[a-f0-9]{64}$/);
const text = pattern(/^[^\x00-\x1f\u202a-\u202e\u2066-\u2069]{0,160}$/);
const label = pattern(/^[a-zA-Z0-9][a-zA-Z0-9.:_-]{0,63}$/);
const at: Rule = (v) =>
  typeof v === "string" &&
  /^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\.\d{9}Z$/.test(v) &&
  Number.isFinite(Date.parse(v)) &&
  new Date(v).toISOString().slice(0, 23) === v.slice(0, 23);
const money = {
  cash: usd,
  shares: uint,
  realized: signed,
  unrealized: nullable(signed),
  equity: nullable(usd),
};
const portfolio = obj({
  ...money,
  basis: usd,
  reservedCash: usd,
  reservedShares: uint,
  buyingPower: usd,
  freeShares: uint,
});
const costs = { fees: usd, slippage: usd, costs: usd };
const journal = list(
  obj({
    sequence: uint,
    at,
    order: obj({ id: uint, at, side: one("buy", "sell"), quantity: uint }),
    status: one("pending", "filled", "rejected", "expired", "canceled"),
    reason: text,
    fill: nullable(obj({ base: usd, price: usd, fee: usd, slippage: usd })),
    portfolio,
  }),
  10000,
);
const params = obj({ quantity: one(1) }),
  windows = obj({ fast: uint, slow: uint, quantity: one(1) });
const valid = obj({
  schema: one("chronos.report/1"),
  experimentId: hash,
  sha256: hash,
  symbol: one("AAPL", "MSFT", "NVDA", "TSLA", "AMZN", "SPY"),
  strategy: obj({ name: text, parameters: (v) => params(v) || windows(v) }),
  dataset: obj({
    schema: one("chronos.history/1"),
    dataset: label,
    source: label,
    provenance: one("synthetic", "local"),
    resolution: one("ticks", "minute"),
    sha256: hash,
    events: uint,
    counts: obj({ quote: uint, trade: uint, bar: uint }),
    first: at,
    last: at,
    validation: one("passed"),
  }),
  replay: obj({ processed: uint, now: at, sha256: hash }),
  model: obj({
    execution: one("chronos.experiment/1"),
    accounting: one("chronos.single-long/1"),
    unit: one("USD micros"),
    capital: usd,
    costs: obj({ bps: uint, fee: usd }),
    liquidity: text,
    valuation: one("current regular bid"),
  }),
  journal,
  ending: portfolio,
  curve: list(
    obj({ at, sequence: seq, ...money, value: nullable(usd), ...costs }),
    50001,
  ),
  metrics: obj({
    initial: usd,
    final: nullable(usd),
    net: nullable(signed),
    returnPct: ratio,
    drawdown: obj({
      amount: usd,
      dollarPeak: seq,
      dollarTrough: seq,
      percent: decimal,
      percentPeak: seq,
      percentTrough: seq,
    }),
    missing: uint,
    fills: uint,
    completed: uint,
    wins: uint,
    losses: uint,
    breakeven: uint,
    winRatePct: ratio,
    grossProfit: usd,
    grossLoss: usd,
    profitFactor: ratio,
    ...costs,
    heldNs: usd,
    elapsedNs: usd,
    exposurePct: ratio,
  }),
  benchmark: obj({
    strategy: one("buy-and-hold/1"),
    quantity: one(1),
    experimentId: hash,
    available: one(true, false),
    reason: nullable(text),
    final: nullable(usd),
    returnPct: ratio,
    missing: uint,
    journal,
  }),
  comparison: obj({
    equityDifference: nullable(signed),
    percentagePoints: ratio,
  }),
  warnings: list(text, 32),
});
function freeze(v: unknown) {
  if (v && typeof v === "object") {
    for (const child of Object.values(v)) freeze(child);
    Object.freeze(v);
  }
}
async function fingerprint(body: unknown) {
  const digest = await crypto.subtle.digest(
    "SHA-256",
    new TextEncoder().encode(JSON.stringify(body) + "\n"),
  );
  return Array.from(new Uint8Array(digest), (n) =>
    n.toString(16).padStart(2, "0"),
  ).join("");
}

// Check recorded endpoints and totals without settling trades or replacing metrics.
function reconciles(r: Report) {
  const { metrics: m, ending, benchmark: b, curve, comparison } = r;
  const end = curve.at(-1)!;
  const hasDifference = b.final !== null && m.final !== null;
  const net =
    m.final === null ? null : String(BigInt(m.final) - BigInt(m.initial));
  return (
    m.net === net &&
    (m.returnPct === null) === (net === null) &&
    end.cash === ending.cash &&
    end.shares === ending.shares &&
    end.realized === ending.realized &&
    end.unrealized === ending.unrealized &&
    m.missing === curve.filter((p) => p.equity === null).length &&
    m.completed === m.wins + m.losses + m.breakeven &&
    m.fees === end.fees &&
    m.slippage === end.slippage &&
    m.costs === end.costs &&
    BigInt(m.heldNs) <= BigInt(m.elapsedNs) &&
    b.available === (b.reason === null) &&
    b.available === (b.final !== null) &&
    b.available === (b.returnPct !== null) &&
    (comparison.percentagePoints !== null) === hasDifference &&
    comparison.equityDifference ===
      (hasDifference ? String(BigInt(m.final!) - BigInt(b.final!)) : null)
  );
}
export async function validate(raw: string): Promise<Report> {
  const encoder = new TextEncoder();
  if (raw.length > limit || encoder.encode(raw).length > limit)
    throw Error("Report exceeds 2 MiB.");
  let parsed;
  try {
    parsed = JSON.parse(raw);
  } catch {
    throw Error("Invalid or incomplete report JSON.");
  }
  if (parsed?.schema !== "chronos.report/1")
    throw Error("Unsupported report version.");
  if (!valid(parsed) || JSON.stringify(parsed) !== raw.trim())
    throw Error("Invalid report fields, precision or encoding.");
  const r = parsed as Report;
  const { sha256, ...body } = r;
  if ((await fingerprint(body)) !== sha256)
    throw Error("Report fingerprint mismatch.");
  const { curve, dataset: d, metrics: m } = r;
  const end = curve.at(-1);
  if (
    !d.events ||
    d.events !== r.replay.processed ||
    curve.length !== d.events + 1 ||
    d.events !== d.counts.quote + d.counts.trade + d.counts.bar ||
    (d.resolution === "minute"
      ? d.counts.bar !== d.events
      : d.counts.bar !== 0) ||
    curve[0].at !== d.first ||
    curve[1].at !== d.first ||
    end?.at !== d.last ||
    d.last !== r.replay.now ||
    curve[0].equity !== m.initial ||
    m.initial !== r.model.capital ||
    end.equity !== m.final ||
    end.equity !== r.ending.equity ||
    curve.some(
      (p, i) =>
        p.sequence !== i - 1 ||
        (i && p.at < curve[i - 1].at) ||
        (p.value === null) !== (p.equity === null) ||
        (p.equity === null) !== (p.unrealized === null) ||
        BigInt(p.costs) !== BigInt(p.fees) + BigInt(p.slippage) ||
        (!p.shares && (p.value !== "0" || p.unrealized !== "0")) ||
        (p.equity !== null &&
          BigInt(p.cash) + BigInt(p.value!) !== BigInt(p.equity)),
    ) ||
    [r.journal, r.benchmark.journal].some((rows) =>
      rows.some(
        (e, i) =>
          !e.order.quantity ||
          !e.order.id ||
          e.order.at !== curve[e.order.id]?.at ||
          (e.fill && (e.sequence < e.order.id || d.resolution === "minute")) ||
          e.at !== curve[e.sequence + 1]?.at ||
          e.order.at > e.at ||
          (i && e.sequence < rows[i - 1].sequence) ||
          (e.status === "filled") !== !!e.fill,
      ),
    ) ||
    r.journal.filter((e) => e.fill).length !== m.fills ||
    !reconciles(r)
  )
    throw Error("Inconsistent report coverage or records.");
  const endpoint = audit(r);
  const identity = {
    schema: r.model.execution,
    liquidity: r.model.liquidity,
    provenance: d.provenance,
    strategy: r.strategy.name,
    symbol: r.symbol,
    costs: r.model.costs,
    dataset: d.sha256,
    replay: r.replay,
  };
  const experiment = await fingerprint({
    ...identity,
    journal: r.journal,
    portfolio: r.ending,
  });
  if (experiment !== r.experimentId)
    throw Error("Experiment fingerprint mismatch.");
  if (
    (await fingerprint({
      ...identity,
      strategy: r.benchmark.strategy,
      journal: r.benchmark.journal,
      portfolio: endpoint,
    })) !== r.benchmark.experimentId
  )
    throw Error("Benchmark fingerprint mismatch.");
  freeze(r);
  return r;
}
export function pair(r: Report, b: Report) {
  if (
    b.experimentId !== r.benchmark.experimentId ||
    b.strategy.name !== r.benchmark.strategy ||
    r.symbol !== b.symbol ||
    JSON.stringify(r.dataset) !== JSON.stringify(b.dataset) ||
    r.replay.sha256 !== b.replay.sha256 ||
    JSON.stringify(r.model) !== JSON.stringify(b.model) ||
    JSON.stringify(r.benchmark.journal) !== JSON.stringify(b.journal) ||
    r.benchmark.missing !== b.metrics.missing ||
    r.benchmark.available !==
      (b.metrics.fills > 0 && b.metrics.final !== null) ||
    r.curve.some(
      (p, i) =>
        p.at !== b.curve[i].at ||
        (p.shares && b.curve[i].shares && p.value !== b.curve[i].value),
    ) ||
    r.journal.some(
      (e) =>
        e.fill &&
        b.curve[e.sequence + 1].shares &&
        (b.curve[e.sequence + 1].value === null ||
          (e.order.side === "sell" &&
            b.curve[e.sequence + 1].value !== e.fill.base)),
    ) ||
    (r.benchmark.available &&
      (r.benchmark.final !== b.metrics.final ||
        r.benchmark.returnPct !== b.metrics.returnPct))
  )
    throw Error("Benchmark does not match this experiment.");
  return Object.freeze({ r, b });
}
export type Pair = Readonly<{ r: Report; b?: Report }>;

export async function readReport(file: File): Promise<Pair> {
  if (file.size > limit) throw Error("Report exceeds 2 MiB.");
  let raw: string;
  try {
    raw = new TextDecoder("utf-8", { fatal: true }).decode(
      await file.arrayBuffer(),
    );
  } catch {
    throw Error("Cannot read file as UTF-8.");
  }
  return Object.freeze({ r: await validate(raw) });
}
