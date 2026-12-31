import { test } from "node:test";
import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import { execFileSync } from "node:child_process";
import { readFileSync } from "node:fs";
import { analyze, percent } from "./research/analytics";
import { opening } from "./research/accounting";
import { normalize, fromCsv } from "./research/history";
import { report, summary } from "./research/report";
import { buyAndHold, type Strategy } from "./research/strategy";

const origin = {
  dataset: "cross-1",
  source: "fixture",
  resolution: "ticks",
  provenance: "synthetic",
} as const;
const csv = readFileSync("adapter/research/synthetic-cross.csv", "utf8");
const h = fromCsv(origin, csv);
const q = (bid = 99, ask = bid + 1) => ["quote", String(bid), String(ask)];
const trade = ["trade", "100", "1"];
const time = (i: number) => "2026-03-09T13:30:0" + i + "Z";
function tape(...rows: string[][]) {
  return normalize(
    origin,
    rows.map((r, i) => [String(i), time(i), "AAPL", ...r]),
  );
}
function orders(...counts: number[]): Strategy {
  return {
    id: "test",
    reset() {},
    onFrame({ observation }) {
      const n = counts[observation.sequence];
      return n ? { side: n > 0 ? "buy" : "sell", quantity: Math.abs(n) } : null;
    },
  };
}
const cash = opening.cash;
test("flat uninvested curve, no closed trades and no spurious benchmark return", () => {
  const r = report(tape(trade, trade), "AAPL", { name: "hold" });
  assert.equal(r.curve.length, 3);
  assert.ok(
    r.curve.every((x) => x.equity === cash && x.value === 0n && x.costs === 0n),
  );
  assert.equal(r.metrics.net, 0n);
  assert.equal(r.metrics.drawdown.amount, 0n);
  assert.equal(r.metrics.completed, 0);
  assert.equal(r.metrics.winRatePct, null);
  assert.equal(r.metrics.profitFactor, null);
  assert.equal(r.benchmark.available, false);
  assert.equal(r.benchmark.final, null);
  assert.equal(r.comparison.percentagePoints, null);
  assert.match(summary(r), /Benchmark unavailable/);
});
test("bar-only benchmark cannot execute", () => {
  const bars = normalize({ ...origin, resolution: "minute" }, [
    [
      "1",
      "2026-03-09T13:31:00Z",
      "AAPL",
      "bar",
      "100",
      "110",
      "90",
      "101",
      "4",
    ],
  ]);
  const r = report(bars, "AAPL", { name: "hold" });
  assert.equal(r.metrics.fills, 0);
  assert.equal(r.benchmark.reason, "bars have no quotes");
  assert.equal(r.metrics.exposurePct, null);
  assert.equal(percent(1n, 0n), null);
});
test("partial exits are one profitable round trip with exact cost reconciliation", () => {
  const a = analyze(tape(q(), q(), q(110), q(120)), "AAPL", orders(2, -1, -1));
  assert.equal(a.metrics.completed, 1);
  assert.equal(a.metrics.wins, 1);
  assert.equal(a.metrics.winRatePct, "100.000000000");
  assert.equal(a.metrics.profitFactor, null);
  assert.equal(a.metrics.grossProfit, 29927000n);
  assert.equal(a.metrics.fees, 30000n);
  assert.equal(a.metrics.slippage, 43000n);
  assert.equal(a.metrics.net, 30000000n - a.metrics.costs);
  assert.equal(a.metrics.heldNs, 2000000000n);
  assert.equal(a.metrics.exposurePct, "66.666666667");
  assert.equal(a.curve[3].shares, 1);
  assert.equal(a.curve[3].realized, 9964000n);
  assert.equal(a.curve.at(-1)?.equity, a.experiment.portfolio.equity);
});
test("closed losses, breakeven and winners use net realized changes", () => {
  const { metrics: m } = analyze(
    tape(q(), q(), q(110), q(), q(90), q(99, 99.960003), q(100)),
    "AAPL",
    orders(1, -1, 1, -1, 1, -1),
  );
  assert.deepEqual([m.completed, m.wins, m.losses, m.breakeven], [3, 1, 1, 1]);
  assert.equal(m.grossProfit, 9959000n);
  assert.equal(m.grossLoss, 10039000n);
  assert.equal(m.profitFactor, "0.992031079");
  assert.equal(m.winRatePct, "33.333333333");
  assert.equal(m.net, m.grossProfit - m.grossLoss);
});
test("largest dollar and percentage drops can occur on different observations", () => {
  const { metrics: m } = analyze(
    tape(q(), q(), q(1), q(200000), q(199800)),
    "AAPL",
    buyAndHold(),
  );
  assert.equal(m.drawdown.amount, 200000000n);
  assert.equal(m.drawdown.dollarTrough, 4);
  assert.equal(m.drawdown.percentTrough, 2);
  assert.equal(m.drawdown.percentPeak, -1);
});
test("mixed second and nanosecond intervals weight the preceding position", () => {
  const rows = ["00.900000000", "00.999999999", "01.000000000"].map((s, i) => [
    String(i),
    "2026-03-09T13:30:" + s + "Z",
    "AAPL",
    ...q(),
  ]);
  const { metrics: m } = analyze(normalize(origin, rows), "AAPL", buyAndHold());
  assert.equal(m.elapsedNs, 100000000n);
  assert.equal(m.heldNs, 1n);
  assert.equal(m.exposurePct, "0.000001000");
});
test("bid valuation includes interim peaks and troughs with no executions", () => {
  const { metrics: m, curve } = analyze(
    tape(q(), q(), q(120), trade, q(90), q(105)),
    "AAPL",
    buyAndHold(),
  );
  assert.equal(m.drawdown.amount, 30000000n);
  assert.deepEqual(
    [
      m.drawdown.dollarPeak,
      m.drawdown.dollarTrough,
      m.drawdown.percentPeak,
      m.drawdown.percentTrough,
    ],
    [2, 4, 2, 4],
  );
  assert.equal(m.drawdown.percent, "0.029994007");
  assert.equal(m.missing, 1);
  assert.equal(curve[4].equity, null);
  assert.equal(curve[5].value, 90000000n);
  assert.equal(curve[5].unrealized, -10020000n);
  assert.equal(m.net, 4980000n);
  assert.equal(m.completed, 0);
});
test("a missing last mark leaves net, valuation and comparison unavailable", () => {
  const r = report(tape(q(), q(), trade), "AAPL", { name: "hold" });
  assert.equal(r.ending.shares, 1);
  assert.equal(r.metrics.final, null);
  assert.equal(r.metrics.returnPct, null);
  assert.equal(r.metrics.net, null);
  assert.equal(r.curve.at(-1)?.unrealized, null);
  assert.equal(r.benchmark.reason, "missing ending bid");
  assert.equal(r.comparison.equityDifference, null);
  assert.equal(r.metrics.heldNs, 1000000000n);
});
test("equal timestamps add no time and nanosecond exposure stays exact", () => {
  const events = ["000000000", "000000000", "000000001"].map((f, i) => [
    String(i),
    time(0).replace("Z", "." + f + "Z"),
    "AAPL",
    ...q(),
  ]);
  const r = report(normalize(origin, events), "AAPL", { name: "hold" });
  assert.equal(r.metrics.heldNs, 1n);
  assert.equal(r.metrics.exposurePct, "100.000000000");
  assert.equal(r.comparison.percentagePoints, "0.000000000");
  assert.equal(r.metrics.final, r.benchmark.final);
});
test("future changes never revise earlier points and reset repeats the entire report", () => {
  const a = report(h, "AAPL", { name: "cross" });
  const b = report(
    fromCsv(
      origin,
      csv.replace(
        "e12,2026-03-09T13:30:12Z,AAPL,quote,7,8",
        "e12,2026-03-09T13:30:12Z,AAPL,quote,17,18",
      ),
    ),
    "AAPL",
    { name: "cross" },
  );
  assert.deepEqual(a.curve.slice(0, -1), b.curve.slice(0, -1));
  assert.notEqual(a.sha256, b.sha256);
  assert.deepEqual(report(h, "AAPL", { name: "cross", slow: 8, fast: 3 }), a);
  assert.equal(
    a.experimentId,
    "f798931a2f960c7714664da5aa186c87c3a5f36f1b759327e595e9adafb491a1",
  );
  assert.equal(a.metrics.net, -5021900n);
  assert.equal(a.benchmark.final, cash - 3011000n);
  assert.equal(a.comparison.percentagePoints, "-0.002010900");
  assert.equal(a.metrics.profitFactor, "0.000000000");
  assert.equal(a.metrics.exposurePct, "25.000000000");
  assert.equal(a.curve[0].sequence, -1);
  assert.equal(a.curve[0].cash, cash);
  assert.equal(a.curve.at(-1)?.costs, 21900n);
  assert.ok(Object.isFrozen(a.curve[1]));
});
test("CLI produces byte-identical JSON in separate timezones with a verifiable hash", () => {
  const run = (TZ: string) =>
    execFileSync(
      process.execPath,
      [
        "--import",
        "tsx",
        "adapter/research/run.ts",
        "cross-1",
        "fixture",
        "synthetic",
        "ticks",
        "cross",
        "AAPL",
        "--json",
      ],
      { input: csv, encoding: "utf8", env: { ...process.env, TZ } },
    );
  const out = run("UTC");
  assert.equal(out, run("America/Los_Angeles"));
  const { sha256, ...body } = JSON.parse(out);
  assert.equal(
    sha256,
    createHash("sha256")
      .update(JSON.stringify(body) + "\n")
      .digest("hex"),
  );
  assert.equal(sha256, report(h, "AAPL", { name: "cross" }).sha256);
  assert.equal(body.schema, "chronos.report/1");
  assert.equal(body.metrics.net, "-5021900");
  assert.doesNotMatch(
    out,
    /identity.sqlite|chronos-v14|password|sessionToken|[A-Z]:\\/,
  );
});
