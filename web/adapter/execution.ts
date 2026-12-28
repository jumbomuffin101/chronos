import { randomUUID } from "node:crypto";
import { Identity, digest, requireAccess } from "./identity";
import { supported, type Ticker } from "./market";
import {
  day,
  regular,
  parseOrder,
  reason,
  micros,
  modeled,
  type Decision,
  type Model,
  type Reference,
  type Request,
  type Kind,
} from "./paper-model";
import { empty, divide, portfolio } from "./paper";

type NewOrder = Request & { kind: Kind; level?: string };
type Cancel = { id: string; cancel: string };
type Command = NewOrder | Cancel;
type Input = {
  at: number;
  ref: Reference;
  ticker: Ticker;
  cmd?: Command;
  orderId?: string;
  model: Model;
  source: Decision["source"];
};
const same = (a: unknown, b: unknown) =>
  JSON.stringify(a) === JSON.stringify(b);
export function model(bps = 1, fee = "10000") {
  requireAccess(
    Number.isSafeInteger(bps) &&
      bps >= 0 &&
      bps <= 1000 &&
      /^(0|[1-9]\d{0,8})$/.test(fee),
  );
  return { bps, fee };
}
function parse(raw: unknown): Command {
  requireAccess(raw && typeof raw === "object" && !Array.isArray(raw));
  const { id, cancel, ...rest } = raw as Record<string, unknown>;
  requireAccess(typeof id === "string" && /^[-\w]{8,64}$/.test(id));
  if ("cancel" in raw) {
    requireAccess(
      !Object.keys(rest).length &&
        typeof cancel === "string" &&
        /^[a-f0-9-]{36}$/.test(cancel),
    );
    return { id, cancel };
  }
  const { kind = "market", level, ...base } = rest;
  const order = parseOrder({ id, ...base });
  if (kind === "market") {
    requireAccess(level === undefined);
    return { ...order, kind };
  }
  requireAccess(
    (kind === "stop" || kind === "limit") &&
      typeof level === "string" &&
      /^[1-9]\d{0,13}$/.test(level) &&
      BigInt(level) <= 10000000000000n,
  );
  return { ...order, kind, level };
}
class Capacity extends Error {}
class ExpiredCancel extends Error {}
export class ClockRollback extends Error {
  constructor() {
    super(
      "Clock moved backward. Check order status and retry after clock recovery.",
    );
  }
}
function initial() {
  const state = empty();
  return {
    state,
    opening: state,
    startDay: "",
    live: new Map<string, Decision>(),
    recent: [] as Decision[],
    count: 0,
    at: 0,
  };
}
type Book = ReturnType<typeof initial>;
function reserved(b: Book, t: Ticker) {
  let cash = 0n,
    shares = 0,
    incoming = 0;
  for (const r of b.live.values()) {
    cash += BigInt(r.hold ?? 0);
    if (r.ticker === t) {
      if (r.side === "sell") shares += r.quantity;
      else incoming += r.quantity;
    }
  }
  return { cash, shares, incoming };
}
function expired(r: Decision, now: number) {
  return day(r.created!) !== day(now) || !regular(now);
}
function reduce(prev: Book, input: Input) {
  const { at, ref, ticker, cmd, orderId, source } = input;
  requireAccess(
    Number.isSafeInteger(at) &&
      at >= prev.at &&
      supported(ticker) &&
      typeof ref.connected === "boolean",
  );
  const b = {
    ...prev,
    at,
    live: new Map(prev.live),
    state: { ...prev.state, lots: new Map(prev.state.lots) },
  };
  if (day(at) !== b.startDay) {
    b.opening = prev.state;
    b.startDay = day(at);
  }
  const rows: Decision[] = [];
  function emit(
    r: Decision,
    status: Decision["status"],
    message: string,
    details: Partial<Decision> = {},
  ) {
    const active = status === "pending" || status === "triggered";
    const next: Decision = {
      ...r,
      at,
      status,
      message,
      version: (r.version ?? 0) + 1,
      hold: active ? r.hold : "0",
      ...details,
    };
    if (active) b.live.set(r.orderId!, next);
    else b.live.delete(r.orderId!);
    rows.push(next);
    b.count++;
  }
  function evaluate(r: Decision, first: boolean) {
    const buy = r.side === "buy",
      n = BigInt(r.quantity),
      m = r.model!,
      fee = BigInt(m.fee);
    const lot = b.state.lots.get(ticker) ?? { quantity: 0, cost: 0n };
    const blocked = reason(ref, at);
    const info = { quote: ref.quote, connected: ref.connected };
    if (blocked) {
      if (first) emit(r, "rejected", blocked, info);
      return;
    }
    const q = ref.quote!,
      base = micros(buy ? q.ask : q.bid)!,
      level = BigInt(r.level ?? 0);
    if (
      !first &&
      (Date.parse(q.at) <= Date.parse(r.quote!.at) || Date.parse(q.at) < r.at)
    )
      return;
    const { price, slip } = modeled(base, buy, m);
    const cost = price * n + (buy ? fee : -fee);
    if (first) {
      const held = reserved(b, ticker);
      const cap =
        r.kind === "limit"
          ? level
          : r.kind === "stop"
            ? modeled(level, true, m).price
            : price;
      const hold = buy ? cap * n + fee : 0n;
      const why = buy
        ? hold + held.cash > b.state.cash
          ? "Insufficient buying power"
          : lot.quantity + held.incoming + r.quantity > 100000
            ? "Position limit exceeded"
            : ""
        : held.shares + r.quantity > lot.quantity
          ? "Insufficient free shares"
          : "";
      if (why) {
        emit(r, "rejected", why, info);
        return;
      }
      r = { ...r, hold: String(hold) };
    }
    if (r.kind === "stop" && r.status !== "triggered") {
      if (buy ? base >= level : base <= level)
        emit(r, "triggered", "Stop crossed · waiting for next quote", {
          ...info,
          trigger: q,
          triggerAt: at,
        });
      else if (first) emit(r, "pending", "Waiting for stop", info);
      return;
    }
    if (r.kind === "limit" && (buy ? price > level : price < level)) {
      if (first) emit(r, "pending", "Waiting for limit after slippage", info);
      return;
    }
    if (buy && cost > BigInt(r.hold!)) {
      emit(r, "rejected", "Stop gap exceeds reserved cash", info);
      return;
    }
    if (cost <= 0n) {
      emit(r, "rejected", "Fees or slippage exceed proceeds", info);
      return;
    }
    if (buy) {
      b.state.cash -= cost;
      b.state.lots.set(ticker, {
        quantity: lot.quantity + r.quantity,
        cost: lot.cost + cost,
      });
    } else {
      const released = divide(lot.cost * n, lot.quantity);
      b.state.cash += cost;
      b.state.realized += cost - released;
      if (lot.quantity === r.quantity) b.state.lots.delete(ticker);
      else
        b.state.lots.set(ticker, {
          quantity: lot.quantity - r.quantity,
          cost: lot.cost - released,
        });
    }
    emit(r, "filled", "Simulated paper fill", {
      ...info,
      price: String(price),
      fee: String(fee),
      slip: String(slip * n),
    });
  }
  if (cmd) {
    requireAccess(same(cmd, parse(cmd)));
    if ("cancel" in cmd) {
      const r = b.live.get(cmd.cancel);
      requireAccess(r && ticker === r.ticker);
      if (expired(r, at)) throw new ExpiredCancel();
      emit(r, "canceled", "Canceled by owner", { request: cmd.id });
    } else {
      requireAccess(
        orderId && /^[a-f0-9-]{36}$/.test(orderId) && cmd.ticker === ticker,
      );
      const r: Decision = {
        ...cmd,
        orderId,
        source,
        created: at,
        at,
        model: input.model,
        status: "pending",
        connected: false,
        quote: null,
        price: null,
        message: "",
      };
      evaluate(r, true);
    }
  } else {
    for (const r of prev.live.values()) {
      if (expired(r, at)) emit(r, "expired", "Day order expired");
      else if (r.ticker === ticker) evaluate(r, false);
    }
  }
  let capacity = b.count;
  for (const r of b.live.values())
    capacity += r.kind === "stop" && r.status === "pending" ? 2 : 1;
  // Verify the projection separately from admission, including batch fills.
  const outstanding = reserved(b, ticker);
  requireAccess(outstanding.cash <= b.state.cash);
  for (const [symbol, lot] of b.state.lots) {
    const held = reserved(b, symbol);
    requireAccess(
      lot.quantity >= held.shares &&
        lot.quantity + held.incoming <= 100000 &&
        lot.cost >= 0n,
    );
  }
  if (b.live.size > 16 || capacity > 10000)
    throw new Capacity("Order capacity reached");
  b.recent = [...rows.slice().reverse(), ...prev.recent].slice(0, 50);
  return { b, rows };
}

export class Execution {
  private book = initial();
  private seq = 0;
  private tail = "";
  private failed = false;
  private seen = new Map<Ticker, number>();
  private lastValid = new Map<Ticker, string>();
  private retries = new Map<string, { cmd: Command; result: Decision }>();
  private ids = new Set<string>();
  private started: number;
  private lastWall: number;
  constructor(
    private auth: Identity,
    private account: string,
    private reference: (t: Ticker) => Reference,
    private source: Decision["source"],
    private config: Model = model(),
  ) {
    this.started = auth.now();
    this.lastWall = this.started;
    this.config = model(config.bps, config.fee);
    requireAccess(auth.version === 14);
    const db = auth.db;
    for (const row of db
      .prepare("SELECT * FROM executions WHERE account=? ORDER BY seq")
      .iterate(account)) {
      const data = String(row.data),
        input = JSON.parse(data).input as Input;
      requireAccess(
        row.seq === this.seq + 1 &&
          input.source === source &&
          same(input.model, model(input.model.bps, input.model.fee)) &&
          (!input.cmd || !this.retries.has(input.cmd.id)) &&
          (!input.orderId || !this.ids.has(input.orderId)),
      );
      const next = this.prepare(input);
      requireAccess(next.data === data && next.rows.length > 0);
      this.install(next);
    }
    this.verify();
    this.lastWall = Math.max(this.lastWall, this.book.at);
  }
  // Live samples only. Replay validates the recorded chronology in reduce().
  // Never clamp a decision to the previous timestamp or shift provider time.
  private wallTime() {
    const now = this.auth.now();
    requireAccess(Number.isSafeInteger(now));
    if (now < this.lastWall) return null;
    this.lastWall = now;
    return now;
  }
  private verify(seq = this.seq, tail = this.tail) {
    const head = this.auth.db
      .prepare("SELECT seq,tail FROM accounts WHERE id=?")
      .get(this.account);
    requireAccess(head && head.seq === seq && head.tail === tail);
    const last = this.auth.db
      .prepare(
        "SELECT seq,data FROM executions WHERE account=? ORDER BY seq DESC LIMIT 1",
      )
      .get(this.account);
    requireAccess(
      seq === 0
        ? !last
        : last?.seq === seq && digest(String(last.data)) === tail,
    );
  }
  private prepare(input: Input) {
    const { b, rows } = reduce(this.book, input);
    const data = JSON.stringify({
      account: this.account,
      seq: this.seq + 1,
      prev: this.tail,
      input,
      rows,
      cash: String(b.state.cash),
      realized: String(b.state.realized),
      lots: [...b.state.lots].map(([t, l]) => [t, l.quantity, String(l.cost)]),
    });
    return { b, rows, data, tail: digest(data), input };
  }
  private install(next: ReturnType<Execution["prepare"]>) {
    this.book = next.b;
    this.seq++;
    this.tail = next.tail;
    const { cmd, orderId } = next.input;
    if (cmd) this.retries.set(cmd.id, { cmd, result: next.rows[0] });
    if (orderId) this.ids.add(orderId);
  }
  private run(
    ticker: Ticker,
    ref: Reference,
    cmd?: Command,
    authorize?: (active?: boolean) => string,
  ) {
    requireAccess(!this.failed);
    let writing = false;
    let rollback: ClockRollback | undefined;
    try {
      const next = this.auth.transaction(() => {
        if (cmd) requireAccess(authorize?.(true) === this.account);
        const db = this.auth.db;
        requireAccess(
          db
            .prepare(
              "SELECT 1 FROM users u JOIN accounts a ON u.id=a.owner WHERE a.id=? AND u.enabled=1",
            )
            .get(this.account),
        );
        writing = true;
        this.verify();
        const at = this.wallTime();
        if (at === null) {
          rollback = new ClockRollback();
          throw rollback;
        }
        const input = {
          at,
          // A provider may reuse its quote object. Keep committed decisions
          // and trigger timestamps independent of later feed updates.
          ref: {
            connected: ref.connected,
            quote: ref.quote ? { ...ref.quote } : null,
          },
          ticker,
          cmd,
          orderId: cmd && !("cancel" in cmd) ? randomUUID() : undefined,
          model: this.config,
          source: this.source,
        };
        const n = this.prepare(input);
        if (!n.rows.length) return;
        requireAccess(
          db
            .prepare("INSERT INTO executions VALUES(?,?,?)")
            .run(this.account, this.seq + 1, n.data).changes === 1,
        );
        requireAccess(
          db
            .prepare(
              "UPDATE accounts SET seq=?,tail=? WHERE id=? AND seq=? AND tail=?",
            )
            .run(this.seq + 1, n.tail, this.account, this.seq, this.tail)
            .changes === 1,
        );
        // Confirm the exact stored tail and head together before COMMIT.
        this.verify(this.seq + 1, n.tail);
        return n;
      });
      if (next) this.install(next);
      return next?.rows[0];
    } catch (e) {
      // Only our own prewrite refusal after a successful SQL rollback is safe.
      // A ROLLBACK failure replaces the exception and still latches the writer.
      if (rollback && e === rollback) {
        if (!cmd) return;
        throw e;
      }
      if (e instanceof ExpiredCancel) {
        this.expire();
        throw e;
      }
      if (writing && !(e instanceof Capacity)) this.failed = true;
      throw e;
    }
  }
  lookup(id: string) {
    requireAccess(!this.failed);
    return this.retries.get(id)?.result;
  }
  submit(raw: unknown, authorize?: (active?: boolean) => string) {
    requireAccess(authorize?.() === this.account && !this.failed);
    const cmd = parse(raw),
      retry = this.retries.get(cmd.id);
    if (retry) {
      requireAccess(same(retry.cmd, cmd));
      return retry.result;
    }
    this.expire();
    if ("cancel" in cmd) {
      const order = this.book.live.get(cmd.cancel);
      requireAccess(order);
      return this.run(
        order.ticker,
        { connected: false, quote: null },
        cmd,
        authorize,
      )!;
    }
    const ref = this.current(cmd.ticker);
    return this.run(cmd.ticker, ref, cmd, authorize)!;
  }
  private current(t: Ticker) {
    const ref = this.reference(t);
    if (!ref.quote) return ref;
    const ts = Date.parse(ref.quote.at);
    if (!Number.isFinite(ts) || ts < (this.seen.get(t) ?? 0))
      return { ...ref, quote: null };
    return ref;
  }
  expire() {
    if (this.failed) return;
    const now = this.wallTime();
    const first = this.book.live.values().next().value;
    if (now !== null && first && expired(first, now))
      this.run(first.ticker, { connected: false, quote: null });
  }
  observe(t: Ticker) {
    if (this.failed) return;
    const now = this.wallTime();
    const ref = this.reference(t),
      time = Date.parse(ref.quote?.at ?? "");
    if (
      !Number.isFinite(time) ||
      time < this.started ||
      time <= (this.seen.get(t) ?? 0)
    )
      return;
    this.seen.set(t, time);
    if (now === null || !this.book.live.size || reason(ref, now)) return;
    // Avoid acquiring a SQLite write lock for an ineligible price.
    for (const o of this.book.live.values()) {
      if (o.ticker !== t) continue;
      const buy = o.side === "buy",
        level = BigInt(o.level!),
        base = micros(buy ? ref.quote!.ask : ref.quote!.bid)!;
      const price = modeled(base, buy, o.model!).price;
      const eligible =
        o.status === "triggered" ||
        (o.kind === "limit"
          ? buy
            ? price <= level
            : price >= level
          : buy
            ? base >= level
            : base <= level);
      if (eligible) {
        this.run(t, ref);
        break;
      }
    }
  }
  view(t: Ticker) {
    requireAccess(!this.failed);
    const b = this.book;
    const now = this.wallTime();
    const v = portfolio(
      b.state,
      b.opening,
      b.startDay,
      (s) =>
        now === null ? { connected: false, quote: null } : this.current(s),
      this.lastWall,
      this.source,
      t,
      this.lastValid,
      b.recent,
      b.count,
    );
    for (const p of v.positions) p.reserved = reserved(b, p.ticker).shares;
    return {
      ...v,
      reason: now === null ? "Waiting for clock recovery" : v.reason,
      model: this.config,
      active: [...b.live.values()],
      reserved: String(reserved(b, t).cash),
    };
  }
}
