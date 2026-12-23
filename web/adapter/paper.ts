import { DatabaseSync } from "node:sqlite";
import { existsSync, mkdirSync } from "node:fs";
import { dirname } from "node:path";
import { tickers, type Ticker } from "./market";
import {
  day,
  micros,
  parseOrder,
  reason,
  referenceStatus,
  type Decision,
  type Request,
  type Portfolio,
  type Reference,
  type PaperView,
} from "./paper-model";

const initial = 100000000000n;
export function empty() {
  return {
    cash: initial,
    realized: 0n,
    lots: new Map<Ticker, { quantity: number; cost: bigint }>(),
  };
}
type State = ReturnType<typeof empty>;
export const divide = (n: bigint, d: number) =>
  (n + BigInt(Math.floor(d / 2))) / BigInt(d);

function decide(
  state: State,
  r: Request,
  ref: Reference,
  now: number,
  source: Decision["source"],
) {
  const { ticker, quantity, side } = r;
  const lot = state.lots.get(ticker) ?? { quantity: 0, cost: 0n };
  const price = micros(
    (side === "buy" ? ref.quote?.ask : ref.quote?.bid) ?? null,
  );
  const value = (price ?? 0n) * BigInt(quantity);
  const message =
    reason(ref, now) ||
    (side === "buy"
      ? value > state.cash
        ? "Insufficient buying power"
        : quantity + lot.quantity > 100000
          ? "Position limit exceeded"
          : ""
      : quantity > lot.quantity
        ? "Insufficient shares"
        : "");
  const record: Decision = {
    ...r,
    source,
    at: now,
    quote: ref.quote,
    connected: ref.connected,
    status: message ? "rejected" : "filled",
    message: message || "Simulated paper fill",
    price: message ? null : price!.toString(),
  };
  const next = { ...state, lots: new Map(state.lots) };
  if (!message) {
    if (side === "buy") {
      next.cash -= value;
      next.lots.set(ticker, {
        quantity: lot.quantity + quantity,
        cost: lot.cost + value,
      });
    } else {
      const released = divide(lot.cost * BigInt(quantity), lot.quantity);
      next.cash += value;
      next.realized += value - released;
      if (lot.quantity === quantity) next.lots.delete(ticker);
      else
        next.lots.set(ticker, {
          quantity: lot.quantity - quantity,
          cost: lot.cost - released,
        });
    }
  }
  return { next, record };
}

export class PaperAccount {
  private db: DatabaseSync;
  private state = empty();
  private events = new Map<string, Decision>();
  private lastValid = new Map<Ticker, string>();
  private recent: Decision[] = [];
  private failed = false;
  private startDay = "";
  private opening = empty();
  constructor(
    path: string | { db: DatabaseSync; account: string },
    readonly reference: (t: Ticker) => Reference,
    readonly source: Decision["source"] = "Alpaca IEX",
    readonly clock = Date.now,
  ) {
    const scoped = typeof path !== "string";
    const fresh = !scoped && (path === ":memory:" || !existsSync(path));
    if (!scoped && path !== ":memory:")
      mkdirSync(dirname(path), { recursive: true, mode: 0o700 });
    this.db = scoped ? path.db : new DatabaseSync(path);
    if (scoped) this.account = path.account;
    try {
      if (!scoped)
        this.db.exec("PRAGMA synchronous=FULL; PRAGMA busy_timeout=500;");
      if (fresh)
        this.db.exec(
          "BEGIN IMMEDIATE; CREATE TABLE paper_v1(seq INTEGER PRIMARY KEY, id TEXT UNIQUE NOT NULL, decision TEXT NOT NULL); COMMIT;",
        );
      const rows = scoped
        ? this.db
            .prepare(
              "SELECT * FROM decisions WHERE account=? ORDER BY seq LIMIT 10001",
            )
            .all(path.account)
        : this.db
            .prepare("SELECT * FROM paper_v1 ORDER BY seq LIMIT 10001")
            .all();
      for (const row of rows) {
        const d = JSON.parse(String(row.decision)) as Decision;
        const r = parseOrder({
          id: d.id,
          ticker: d.ticker,
          side: d.side,
          quantity: d.quantity,
        });
        if (
          row.seq !== this.events.size + 1 ||
          row.id !== r.id ||
          this.events.size >= 10000 ||
          !Number.isSafeInteger(d.at)
        )
          throw Error();
        const replay = decide(
          this.state,
          r,
          { quote: d.quote, connected: d.connected },
          d.at,
          source,
        );
        if (JSON.stringify(replay.record) !== row.decision) throw Error();
        this.install(replay.next, replay.record);
      }
    } catch {
      this.close();
      throw Error("Paper ledger unavailable. Inspect local storage.");
    }
  }
  private install(next: State, record: Decision) {
    if (this.startDay !== day(record.at)) {
      this.opening = this.state;
      this.startDay = day(record.at);
    }
    this.events.set(record.id, record);
    this.recent = [record, ...this.recent.slice(0, 49)];
    this.state = next;
  }
  lookup(id: string) {
    return this.events.get(id);
  }
  private readonly account?: string;
  submit(value: unknown, authorize?: () => string) {
    const order = parseOrder(value);
    if (this.account !== undefined && authorize?.() !== this.account)
      throw Error("Access denied");
    const old = this.events.get(order.id);
    if (old) {
      if (
        old.side !== order.side ||
        old.quantity !== order.quantity ||
        old.ticker !== order.ticker
      )
        throw Error("Conflicting request ID");
      return old;
    }
    if (this.failed || this.events.size >= 10000)
      throw Error("Paper account locked");
    try {
      this.db.exec("BEGIN IMMEDIATE");
      if (this.account !== undefined && authorize?.() !== this.account)
        throw Error("Access denied");
      const last =
        this.account !== undefined
          ? this.db
              .prepare("SELECT max(seq) AS seq FROM decisions WHERE account=?")
              .get(this.account)
          : this.db.prepare("SELECT max(seq) AS seq FROM paper_v1").get();
      if (Number(last?.seq) !== this.events.size) throw Error();
      const { next, record } = decide(
        this.state,
        order,
        this.reference(order.ticker),
        this.clock(),
        this.source,
      );
      if (this.account !== undefined)
        this.db
          .prepare("INSERT INTO decisions VALUES(?,?,?,?)")
          .run(
            this.account,
            this.events.size + 1,
            order.id,
            JSON.stringify(record),
          );
      else
        this.db
          .prepare("INSERT INTO paper_v1 VALUES(?,?,?)")
          .run(this.events.size + 1, order.id, JSON.stringify(record));
      this.db.exec("COMMIT");
      this.install(next, record);
      return record;
    } catch {
      this.failed = true;
      try {
        this.db.exec("ROLLBACK");
      } catch {
        /* unknown commit outcome */
      }
      throw Error("Inspect the paper account before retrying");
    }
  }
  view(ticker: Ticker): PaperView {
    if (this.failed) throw Error("Paper account locked");
    return portfolio(
      this.state,
      this.opening,
      this.startDay,
      this.reference,
      this.clock(),
      this.source,
      ticker,
      this.lastValid,
      this.recent,
      this.events.size,
    );
  }
  close() {
    if (this.account === undefined) this.db.close();
  }
}
export function portfolio(
  state: State,
  start: State,
  startDay: string,
  reference: (t: Ticker) => Reference,
  now: number,
  source: Decision["source"],
  ticker: Ticker,
  lastValid: Map<Ticker, string>,
  recent: Decision[],
  count: number,
): PaperView {
  const positions: Portfolio["positions"] = [];
  const { cash, lots, realized } = state;
  const opening = day(now) === startDay ? start : state;
  let equity = cash,
    unrealized = 0n,
    prior = opening.cash,
    valid = true,
    daily = true;
  for (const symbol of tickers) {
    const lot = lots.get(symbol),
      before = opening.lots.get(symbol);
    if (!lot && !before) continue;
    const ref = reference(symbol),
      why = referenceStatus(ref, now);
    if (before) {
      const prev = micros(ref.previous ?? null);
      if (!prev || why) daily = false;
      else prior += prev * BigInt(before.quantity);
    }
    if (!lot) continue;
    const mark = why ? null : micros(ref.quote!.bid);
    const value = mark === null ? null : mark * BigInt(lot.quantity);
    if (value === null) valid = false;
    else {
      equity += value;
      unrealized += value - lot.cost;
    }
    positions.push({
      ticker: symbol,
      quantity: lot.quantity,
      average: String(divide(lot.cost, lot.quantity)),
      mark: mark?.toString() ?? null,
      pnl: value === null ? null : String(value - lot.cost),
      reason: why,
    });
  }
  const ref = reference(ticker);
  const blocked = referenceStatus(ref, now);
  if (!blocked && ref.quote) lastValid.set(ticker, ref.quote.at);
  return {
    ticker,
    lastValidAt: lastValid.get(ticker) ?? null,
    source: source,
    cash: String(cash),
    realized: String(realized),
    positions,
    equity: valid ? String(equity) : null,
    unrealized: valid ? String(unrealized) : null,
    daily: valid && daily ? String(equity - prior) : null,
    history: recent,
    count: count,
    quote: ref.quote,
    reason: blocked,
  };
}
