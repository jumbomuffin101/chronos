import assert from "node:assert/strict";
import { test } from "node:test";
import { readFileSync } from "node:fs";
import ts from "typescript";
import { fromCsv, normalize, maxBytes, maxEvents } from "./research/history";
import { replay } from "./research/replay";

const origin = {
  dataset: "sample-1",
  source: "fixture",
  provenance: "synthetic",
  resolution: "ticks",
} as const;
const header = "id,at,symbol,kind,price_or_bid,size_or_ask";
const at = "2026-03-09T09:30:00.123456789-04:00";
const row = ["z", at, "AAPL", "quote", "100", "100.000001"];
const csv = [
  header,
  row.join(","),
  "a,2026-03-09T13:30:00.123456789Z,MSFT,trade,21,10",
  "b,2026-03-09T13:30:00.123456790Z,AAPL,trade,100,1",
].join("\n");
const bars = { ...origin, resolution: "minute" } as const;
const minute =
  "id,end,symbol,kind,open,high,low,close,volume\n1,2026-11-27T18:00:00Z,AAPL,bar,99,120,80,100,200\n2,2026-11-27T18:01:00Z,AAPL,bar,100,150,70,101,55";

test("synthetic CSV canonical UTC, precision, coverage and equal-time source ordering", () => {
  const h = fromCsv(origin, csv);
  assert.deepEqual(
    h,
    fromCsv(
      origin,
      csv
        .replace(at, h.manifest.first)
        .replace("quote,100,", "quote,100.00,")
        .replaceAll("\n", "\r\n") + "\r\n",
    ),
  );
  assert.equal(h.manifest.first, "2026-03-09T13:30:00.123456789Z");
  assert.equal(h.manifest.last, "2026-03-09T13:30:00.123456790Z");
  assert.deepEqual(h.manifest.counts, { quote: 1, trade: 2, bar: 0 });
  assert.deepEqual(
    h.events.map((e) => [e.sequence, e.id]),
    [
      [0, "z"],
      [1, "a"],
      [2, "b"],
    ],
  );
  const q = h.events[0];
  assert.ok(q.kind === "quote" && q.ask === 100000001n && q.bid === 100000000n);
  assert.ok(!("bid" in h.events[1]));
});
test("published synthetic example reproduces the versioned dataset and replay digests", () => {
  const h = fromCsv(
    origin,
    readFileSync("adapter/research/synthetic.csv", "utf8"),
  );
  assert.equal(
    h.manifest.sha256,
    "2455a72432eaa3c5f418b231fd677551f441b914e4cdef9b393a573e1da188d9",
  );
  const d = replay(h);
  for (const event of h.events)
    assert.deepEqual(d.step(), { now: event.at, observation: event });
  assert.equal(
    d.result().sha256,
    "61a76363ede61eafd4efc867c6f8f819c3eac1f0b3b69301ac78ee87dd38f0a9",
  );
});
test("changing future OHLC cannot change the prefix and duplicate minutes fail", () => {
  const a = replay(fromCsv(bars, minute)),
    b = replay(fromCsv(bars, minute.replace("150", "999")));
  assert.deepEqual(a.step(), b.step());
  assert.notDeepEqual(a.step(), b.step());
  assert.throws(
    () => fromCsv(bars, minute.replace("18:01", "18:00")),
    /duplicate minute/,
  );
});
test("fingerprint binds source, order and price", () => {
  const h = fromCsv(origin, csv);
  const [head, a, b, c] = csv.split("\n");
  for (const alt of [
    fromCsv({ ...origin, source: "other" }, csv),
    fromCsv(origin, [head, b, a, c].join("\n")),
    fromCsv(origin, csv.replace("21,10", "22,10")),
  ])
    assert.notEqual(h.manifest.sha256, alt.manifest.sha256);
});
test("reject malformed time, excess precision, reversals and duplicate IDs", () => {
  for (const t of [
    "2026-02-29T09:30:00Z",
    "2026-12-01T24:00:00Z",
    at.slice(0, -6),
    at.replace("-04:00", "-00:00"),
    at.replace("789", "7899"),
  ])
    assert.throws(() => fromCsv(origin, csv.replace(at, t)), /timestamp/);
  assert.throws(
    () => fromCsv(origin, csv.replace("790Z", "788Z")),
    /chronology/,
  );
  assert.throws(
    () => fromCsv(origin, csv.replace("\nb,", "\nz,")),
    /duplicate/,
  );
});
test("reject missing observations, invalid prices, symbols, quotes and quantities", () => {
  for (const bad of [
    header,
    "",
    csv + "\n\n",
    csv.replace("AAPL", "XYZ"),
    csv.replace("100.000001", "100"),
    csv.replace("100.000001", "99"),
    csv.replace("100.000001", "101.0000001"),
    csv.replace("100.000001", "10000001"),
    csv.replace("21,10", "0,10"),
    csv.replace("21,10", "21,"),
    csv.replace("21,10", "21,-1"),
    csv.replace("21,10", "21,9007199254740992"),
    csv.replace("21,10", "21,1.1"),
  ])
    assert.throws(() => fromCsv(origin, bad));
  assert.throws(() => fromCsv(bars, minute.replace("120", "98")), /OHLC/);
  assert.throws(
    () => fromCsv(bars, minute.replace("18:00:00", "18:00:01")),
    /minute end/,
  );
  assert.throws(() => normalize(bars, [row]), /resolution/);
});
test("regular hours, DST changes, holiday, gaps and unreviewed calendar", () => {
  const times = [
    "2025-12-01T15:00",
    "2026-03-06T14:29",
    "2026-03-06T14:30",
    "2026-03-09T13:30",
    "2026-03-09T20:00",
    "2026-11-02T13:30",
    "2026-11-02T14:30",
    "2026-12-25T15:00",
  ];
  const h = normalize(
    origin,
    times.map((t, i) => [String(i), t + ":00Z", ...row.slice(2)]),
  );
  assert.deepEqual(
    h.events.map((e) => e.session),
    [
      "unknown",
      "outside",
      "regular",
      "regular",
      "outside",
      "outside",
      "regular",
      "outside",
    ],
  );
  assert.equal(h.events.length, times.length);
});
test("completed bars only at end, no next candle or quote exposed, early close", () => {
  const d = replay(fromCsv(bars, minute));
  assert.equal(d.now, null);
  assert.throws(() => d.result(), /incomplete/);
  const first = d.step()!;
  assert.equal(first.now, "2026-11-27T18:00:00.000000000Z");
  assert.deepEqual(Object.keys(first), ["now", "observation"]);
  assert.deepEqual(first.observation, {
    id: "1",
    at: first.now,
    sequence: 0,
    symbol: "AAPL",
    session: "regular",
    kind: "bar",
    open: 99000000n,
    high: 120000000n,
    low: 80000000n,
    close: 100000000n,
    volume: 200,
  });
  assert.equal(d.step()!.observation.session, "outside");
  assert.equal(d.step(), null);
});
test("immutable frames, separate cursors, reset and wall clock independence", (t) => {
  const h = fromCsv(origin, csv);
  const a = replay(h),
    b = replay(h);
  t.mock.method(Date, "now", () => {
    throw Error("wall clock");
  });
  const first = a.step()!;
  assert.ok(
    Object.isFrozen(first) &&
      Object.isFrozen(first.observation) &&
      Object.isFrozen(h.events) &&
      Object.isFrozen(h.manifest.counts),
  );
  assert.equal(Reflect.set(first.observation, "at", "bad"), false);
  assert.equal(b.now, null);
  a.reset();
  const run = (d: ReturnType<typeof replay>) => {
    const frames = Array.from({ length: 3 }, () => d.step());
    assert.equal(d.step(), null);
    assert.deepEqual(d.result(), d.result());
    return { frames, result: d.result() };
  };
  const one = run(a);
  assert.equal(one.frames[0]?.observation.id, "z");
  assert.equal(one.frames[1]?.observation.id, "a");
  assert.deepEqual(run(b), one);
  a.reset();
  assert.deepEqual(run(a), one);
  assert.deepEqual(run(replay(fromCsv(origin, csv))), one);
});
test("bounded source adapters refuse overflow", () => {
  assert.throws(
    () => fromCsv(origin, "x".repeat(maxBytes + 1)),
    /byte capacity/,
  );
  function* overflow() {
    for (let i = 0; i <= maxEvents; i++) yield [String(i), ...row.slice(1)];
  }
  assert.throws(() => normalize(origin, overflow()), /event capacity/);
});
test("offline dependency boundary excludes identity, storage, transport and live execution", () => {
  for (const file of [
    "research/run",
    "research/history",
    "research/replay",
    "research/strategy",
    "research/experiment",
    "research/accounting",
    "research/analytics",
    "research/report",
    "market",
    "paper-model",
  ]) {
    // Inspect emitted imports so type-only references are not treated as dynamic code.
    const src = ts.transpileModule(
      readFileSync("adapter/" + file + ".ts", "utf8"),
      {
        compilerOptions: {
          module: ts.ModuleKind.ESNext,
          target: ts.ScriptTarget.ES2022,
        },
      },
    ).outputText;
    if (file === "research/strategy")
      assert.doesNotMatch(
        src,
        /\b(?:import|process|Date|performance|globalThis|WebSocket|fetch|require|eval|Function)\b|Math\.random/,
      );
    for (const [, name] of src.matchAll(
      /(?:from\s+|import\s*|require\s*\()\s*["']([^"']+)["']/g,
    ))
      assert.ok(
        [
          "node:crypto",
          "./history",
          "./replay",
          "./strategy",
          "./experiment",
          "./accounting",
          "./analytics",
          "./report",
          "../market",
          "../paper-model",
          "./market",
        ].includes(name),
        name,
      );
    assert.doesNotMatch(
      src,
      /process\.(env|getBuiltinModule)|\b(import|require|fetch)\s*\(/,
    );
  }
});
