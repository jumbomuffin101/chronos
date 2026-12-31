import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import { test } from "node:test";
import { demo } from "../research/server";
import { validate, pair, limit, readReport } from "../research/validate";
import { differences } from "../research/compare";
import { points, segments, usd } from "../research/plots";

const [primary, companion] = demo("trend");
test("file selection yields a frozen report without inventing a benchmark curve", async () => {
  const model = await readReport(new File([primary], "file.json"));
  assert.ok(
    Object.isFrozen(model) && Object.isFrozen(model.r.journal[0].portfolio),
  );
  assert.equal(Reflect.set(model.r.metrics, "fees", "0"), false);
  assert.ok(points(model).every((p) => p.benchmark === null));
  assert.equal(model.r.sha256, (await validate(demo("trend")[0])).sha256);
  assert.deepEqual(differences(model.r, await validate(companion)), []);
  assert.ok(
    differences(model.r, await validate(demo("gaps")[0])).includes(
      "valuation coverage",
    ),
  );
  await assert.rejects(
    readReport(new File([new Uint8Array([255])], "bad.json")),
    /UTF-8/,
  );
  await assert.rejects(
    readReport(new File([new Uint8Array(limit + 1)], "huge.json")),
    /MiB/,
  );
});
test("rehashed financial contradictions and benchmark substitutions are rejected", async () => {
  for (const [section, patch] of [
    ["metrics", { heldNs: "0" }],
    ["metrics", { returnPct: "99.000000000" }],
    ["metrics", { grossProfit: "123" }],
    ["metrics", { winRatePct: null }],
    ["ending", { reservedCash: "1" }],
    ["ending", { basis: "10" }],
    ["benchmark", { experimentId: "0".repeat(64) }],
    ["comparison", { percentagePoints: "0.000000000" }],
  ] as const)
    await assert.rejects(
      validate(signed((b) => Object.assign(b[section] as object, patch))),
      /Inconsistent|fingerprint/,
    );
  for (const field of ["price", "base", "slippage", "fee"])
    await assert.rejects(
      validate(
        signed((b) => {
          const rows = b.journal as { fill: Record<string, string> | null }[];
          rows.find((e) => e.fill)!.fill![field] = "9";
        }),
      ),
      /Inconsistent/,
    );
  await assert.rejects(
    validate(
      signed((b) => {
        const curve = b.curve as { cash: string; equity: string }[];
        curve[1].cash = curve[1].equity = "123";
      }),
    ),
    /Inconsistent/,
  );
});
test("benchmark gaps and the quote count must cover observable strategy evidence", async () => {
  const [gaps] = demo("gaps");
  const r = await validate(gaps);
  assert.ok(r.metrics.missing > 0);
  await assert.rejects(
    validate(
      signed(
        (body) => Object.assign(body.benchmark as object, { missing: 0 }),
        gaps,
      ),
    ),
    /Inconsistent/,
  );
  await assert.rejects(
    validate(
      signed((body) => {
        const d = body.dataset as typeof r.dataset;
        const { fills } = body.metrics as typeof r.metrics;
        Object.assign(d.counts, { quote: fills, trade: d.events - fills });
      }),
    ),
    /Inconsistent/,
  );
});
function signed(
  change: (body: Record<string, unknown>) => void,
  source = primary,
) {
  const body = JSON.parse(source);
  delete body.sha256;
  change(body);
  const sha256 = createHash("sha256")
    .update(JSON.stringify(body) + "\n")
    .digest("hex");
  return JSON.stringify({ ...body, sha256 });
}
test("dashboard verifies both immutable reports and exact microdollars", async () => {
  const [r, b] = await Promise.all([primary, companion].map(validate));
  const data = points(pair(r, b));
  assert.ok(Object.isFrozen(r.curve[0]) && Object.isFrozen(r.journal));
  assert.equal(data.at(-1)?.equity, BigInt(r.metrics.final!));
  assert.equal(data.at(-1)?.benchmark, BigInt(r.benchmark.final!));
  assert.equal(
    data.reduce(
      (min, p) => (p.drawdown !== null && p.drawdown < min ? p.drawdown : min),
      0n,
    ),
    -BigInt(r.metrics.drawdown.amount),
  );
  assert.equal(usd("100000000001", true), "$100,000.000001");
  assert.equal(usd("-1", true), "−$0.000001");
  assert.equal(usd(null), "Unavailable");
  assert.throws(() => pair(r, r), /Benchmark/);
});
test("dashboard rejects unknown versions, tampering, oversized or incomplete reports", async () => {
  await assert.rejects(
    validate(primary.replace("chronos.report/1", "chronos.report/9")),
    /version/,
  );
  await assert.rejects(
    validate(primary.replace("trend-01", "trend-02")),
    /fingerprint/,
  );
  await assert.rejects(validate("x".repeat(limit + 1)), /MiB/);
  await assert.rejects(validate(primary.slice(0, -6)), /incomplete/);
  await assert.rejects(
    validate(primary.replace('{"schema":', '{"schema":"shadow","schema":')),
    /fields/,
  );
});
test("even rehashed invalid objects cannot bypass financial and structural checks", async () => {
  for (const change of [
    (b: Record<string, unknown>) => delete b.metrics,
    (b: Record<string, unknown>) =>
      Object.assign(b.metrics as object, { fees: "0.01" }),
    (b: Record<string, unknown>) =>
      Object.assign(b.metrics as object, { net: 17 }),
    (b: Record<string, unknown>) =>
      Object.assign(b.metrics as object, { returnPct: "1e-6" }),
    (b: Record<string, unknown>) =>
      Object.defineProperty(b, "__proto__", {
        value: { unexpected: true },
        enumerable: true,
      }),
    (b: Record<string, unknown>) =>
      Object.assign(b.dataset as object, { constructor: "invalid" }),
    (b: Record<string, unknown>) => (b.curve as unknown[]).pop(),
  ])
    await assert.rejects(validate(signed(change)));
  assert.equal(Object.hasOwn(Object.prototype, "unexpected"), false);
});
test("untrusted warnings remain plain text", async () => {
  const value = "<script>bad()</script>";
  const r = await validate(
    signed((b) => {
      b.warnings = [value];
    }),
  );
  assert.deepEqual(r.warnings, [value]);
});
test("well-formed amounts cannot contradict the ledger, coverage or final comparison", async () => {
  for (const [section, patch] of [
    ["metrics", { net: "777" }],
    ["metrics", { fees: "0", costs: "0" }],
    ["metrics", { missing: 1 }],
    ["metrics", { completed: 0 }],
    ["ending", { shares: 42 }],
    ["comparison", { equityDifference: "1" }],
    ["dataset", { resolution: "minute" }],
    ["benchmark", { available: false, returnPct: null }],
  ] as const) {
    await assert.rejects(
      validate(signed((b) => Object.assign(b[section] as object, patch))),
      /Inconsistent/,
      section,
    );
  }
  await assert.rejects(
    validate(
      signed((b) => {
        const rows = b.journal as { at: string; order: { at: string } }[];
        rows[1].order.at = rows[1].at;
      }),
    ),
    /Inconsistent/,
  );
});
test("missing equity and drawdowns split plotted paths and unavailable references disappear", async () => {
  const [r, b] = await Promise.all(demo("gaps").map(validate));
  const data = points(pair(r, b));
  for (const key of ["drawdown", "equity"] as const) {
    const parts = segments(data, key);
    assert.ok(parts.length > 1);
    assert.equal(parts.flat().length, data.length - r.metrics.missing);
    for (const part of parts)
      assert.ok(part.every((p, i) => p.sequence === part[0].sequence + i));
  }
  const [a, c] = await Promise.all(demo("bars").map(validate));
  assert.equal(a.benchmark.available, false);
  assert.equal(segments(points(pair(a, c)), "benchmark").length, 0);
  assert.equal(a.journal.filter((e) => e.fill).length, 0);
});
