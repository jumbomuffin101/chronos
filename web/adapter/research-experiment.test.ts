import { test } from "node:test";
import assert from "node:assert/strict";
import { normalize } from "./research/history";
import { evaluate } from "./research/experiment";
import { buyAndHold, crossover, type Strategy } from "./research/strategy";
import { opening } from "./research/accounting";

const origin = {
  dataset: "signals",
  source: "fixture",
  provenance: "synthetic",
  resolution: "ticks",
} as const;
const at = "2026-03-09T13:30:00Z";
const q = (ask = 100, bid = ask - 1, time = at, symbol = "AAPL") => [
  time,
  symbol,
  "quote",
  String(bid),
  String(ask),
];
const trade = [at, "AAPL", "trade", "20", "1"];
test("altered histories and excess transitions fail without poisoning a subsequent run", () => {
  const h = tape(q(), q());
  assert.throws(
    () =>
      evaluate({ ...h, events: [...h.events].reverse() }, "AAPL", buyAndHold()),
    /unvalidated/,
  );
  const tooMany = tape(...Array(10001).fill(trade));
  const noisy: Strategy = {
    id: "noisy",
    reset() {},
    onFrame() {
      return sell;
    },
  };
  assert.throws(() => evaluate(tooMany, "AAPL", noisy), /transition capacity/);
  assert.equal(evaluate(h, "AAPL", buyAndHold()).portfolio.shares, 1);
});
function tape(...rows: string[][]) {
  return normalize(
    origin,
    rows.map((r, i) => [String(i), ...r]),
  );
}
const buy = { side: "buy", quantity: 2 } as const;
const sell = { side: "sell", quantity: 1 } as const;
function script(...actions: ReturnType<Strategy["onFrame"]>[]): Strategy {
  return {
    id: "fixture",
    reset() {},
    onFrame({ observation }) {
      return actions[observation.sequence] ?? null;
    },
  };
}

test("synthetic equal-time source ordering, distinct quote and deterministic reset", (t) => {
  const h = tape(q(5), trade, q(40, 39, at, "MSFT"), q());
  t.mock.method(Date, "now", () => {
    throw Error("wall time");
  });
  const strategy = buyAndHold();
  const a = evaluate(h, "AAPL", strategy);
  assert.deepEqual(a, evaluate(h, "AAPL", strategy));
  assert.deepEqual(
    a.journal.map((x) => [x.sequence, x.status]),
    [
      [0, "pending"],
      [3, "filled"],
    ],
  );
  assert.equal(a.journal[1].fill?.base, 100000000n);
  assert.equal(a.portfolio.cash, opening.cash - 100020000n);
  assert.equal(a.portfolio.unrealized, -1020000n);
  assert.equal(evaluate(h, "MSFT", buyAndHold()).portfolio.cash, opening.cash);
});
test("synthetic lifecycle only sees a frozen rolling prefix and private holdings", () => {
  const log: string[] = [];
  const strategy: Strategy = {
    id: "test",
    reset() {
      log.push("reset");
    },
    onStart(v) {
      assert.equal(v.cash, opening.cash);
      log.push("start");
    },
    onFrame(c) {
      assert.equal(c.now, c.observation.at);
      assert.deepEqual(Object.keys(c), [
        "now",
        "observation",
        "previous",
        "portfolio",
        "openOrders",
      ]);
      assert.equal(c.previous.length, Math.min(64, c.observation.sequence));
      assert.ok(c.previous.every((p) => p.sequence < c.observation.sequence));
      assert.ok(
        [
          c,
          c.portfolio,
          c.previous,
          c.observation,
          c.openOrders,
          ...c.openOrders,
        ].every(Object.isFrozen),
      );
      assert.equal(Reflect.set(c.portfolio, "cash", 1n), false);
      if (!c.observation.sequence) return buy;
      assert.equal(c.openOrders.length, 1);
      assert.equal(c.portfolio.buyingPower, 0n);
      return null;
    },
    onFinish(v) {
      log.push("finish");
      assert.equal(v.buyingPower, opening.cash);
    },
  };
  const r = evaluate(tape(...Array(70).fill(trade)), "AAPL", strategy);
  assert.deepEqual(log, ["reset", "start", "finish"]);
  assert.equal(r.journal[1].reason, "end of data");
});
test("later prices cannot leak into signals, bars and trades never supply fills", () => {
  const a = evaluate(tape(q(), q(50)), "AAPL", buyAndHold());
  const b = evaluate(tape(q(), q(200)), "AAPL", buyAndHold());
  assert.deepEqual(a.journal[0], b.journal[0]);
  assert.notEqual(a.sha256, b.sha256);
  for (const h of [tape(q()), tape(trade, trade), tape(q(), trade)]) {
    const r = evaluate(h, "AAPL", buyAndHold());
    assert.equal(r.portfolio.cash, opening.cash);
    assert.deepEqual(
      r.journal.map((x) => x.status),
      ["pending", "expired"],
    );
  }
  const h = normalize({ ...origin, resolution: "minute" }, [
    ["1", "2026-03-09T13:31:00Z", "AAPL", "bar", "10", "12", "8", "11", "23"],
  ]);
  assert.equal(
    evaluate(h, "AAPL", buyAndHold()).journal[0].reason,
    "bars have no quotes",
  );
});
test("no overnight crossing, closed or unknown session execution", () => {
  for (const time of [
    "2026-03-09T20:00:00Z",
    "2026-03-10T13:30:00Z",
    "2029-01-03T15:00:00Z",
  ]) {
    const later = q(20, 19, time);
    const r = evaluate(tape(q(), later), "AAPL", buyAndHold());
    assert.equal(r.journal[1].reason, "session ended");
    assert.equal(r.portfolio.buyingPower, opening.cash);
  }
});
test("rejections and cancellation release only the matching hold", () => {
  const a = evaluate(
    tape(trade, trade, trade, q()),
    "AAPL",
    script(buy, buy, "cancel"),
  );
  assert.equal(a.journal[1].reason, "order already open");
  assert.equal(a.journal[1].portfolio.reservedCash, opening.cash);
  assert.equal(a.journal[2].status, "canceled");
  assert.equal(a.portfolio.buyingPower, opening.cash);
  const b = evaluate(
    tape(q(), q(), trade, q()),
    "AAPL",
    script(buy, sell, "cancel"),
  );
  assert.equal(b.journal[2].portfolio.freeShares, 1);
  assert.equal(b.journal[2].portfolio.reservedShares, 1);
  assert.equal(b.portfolio.freeShares, 2);
  assert.equal(b.portfolio.reservedShares, 0);
  assert.equal(b.portfolio.basis, 200030000n);
});
test("no borrowing, shorting, position overflow or nonpositive proceeds", () => {
  const r = evaluate(tape(q(), q(50000), q()), "AAPL", script(buy, sell));
  assert.deepEqual(
    r.journal.map((e) => e.reason),
    ["", "insufficient cash", "insufficient shares"],
  );
  assert.equal(r.portfolio.cash, opening.cash);
  const b = evaluate(
    tape(q(), q(), q(0.002, 0.001)),
    "AAPL",
    script(buy, sell),
  );
  assert.equal(b.journal.at(-1)?.reason, "nonpositive proceeds");
  assert.equal(b.portfolio.shares, 2);
  assert.equal(b.portfolio.reservedShares, 0);
  assert.equal(
    evaluate(
      tape(q(), q()),
      "AAPL",
      script(buy, { ...buy, quantity: 100000 }),
    ).journal.at(-1)?.reason,
    "position limit",
  );
  for (const quantity of [0, 1.2, 100001, NaN])
    assert.throws(
      () => evaluate(tape(q()), "AAPL", script({ ...buy, quantity })),
      /invalid intent/,
    );
});
test("exact buy, partial sale, bid mark, fee, slippage and realized result", () => {
  const r = evaluate(tape(q(), q(), q(111)), "AAPL", script(buy, sell));
  assert.deepEqual(r.journal[1].fill, {
    base: 100000000n,
    price: 100010000n,
    fee: 10000n,
    slippage: 20000n,
  });
  assert.deepEqual(r.journal[3].fill, {
    base: 110000000n,
    price: 109989000n,
    fee: 10000n,
    slippage: 11000n,
  });
  assert.equal(r.portfolio.basis, 100015000n);
  assert.equal(r.portfolio.realized, 9964000n);
  assert.equal(r.portfolio.unrealized, 9985000n);
  assert.equal(r.portfolio.equity, opening.cash + 19949000n);
  const stale = evaluate(tape(q(), q(), trade), "AAPL", script(buy));
  assert.equal(stale.portfolio.equity, null);
});
test("moving-average fixture crosses in both directions and resets", () => {
  const h = tape(...[11, 10, 12, 13, 9, 8].map((p) => q(p)));
  const s = crossover(1, 2);
  const r = evaluate(h, "AAPL", s);
  assert.deepEqual(r, evaluate(h, "AAPL", s));
  assert.deepEqual(
    r.journal.map((e) => [e.sequence, e.order.side, e.status]),
    [
      [2, "buy", "pending"],
      [3, "buy", "filled"],
      [4, "sell", "pending"],
      [5, "sell", "filled"],
    ],
  );
  assert.equal(r.portfolio.shares, 0);
  assert.throws(() => crossover(2, 65));
  assert.throws(() => crossover(2, 2));
});
