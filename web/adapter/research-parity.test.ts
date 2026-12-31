import { test } from "node:test";
import assert from "node:assert/strict";
import { Identity, digest, token } from "./identity";
import { Execution } from "./execution";
import { normalize } from "./research/history";
import { evaluate } from "./research/experiment";
import type { Intent } from "./research/accounting";

// The v1.4 oracle exists only in this test process. Feed each later executable
// quote to a fresh live-model market request, never a personal installation.
test("synthetic research fills match schema-14 market accounting through partial exits and rejects", async () => {
  const at = "2026-03-09T13:30:00Z";
  const auth = new Identity(":memory:", () => Date.parse(at), 14);
  try {
    const sid = digest(
      await auth.enter(
        true,
        { username: "fixture", password: token(), invitation: auth.invite() },
        "",
      ),
    );
    const guard = () => auth.owner(sid).account;
    const cases: [Intent, number, number][] = [
      [{ side: "buy", quantity: 3 }, 99, 100.000001],
      [{ side: "buy", quantity: 1 }, 102, 103.012345],
      [{ side: "sell", quantity: 2 }, 107.123456, 108],
      [{ side: "sell", quantity: 1 }, 0.001, 0.002],
      [{ side: "sell", quantity: 1 }, 88, 90],
      [{ side: "sell", quantity: 1 }, 100, 101],
      [{ side: "buy", quantity: 1000 }, 99, 100],
    ];
    const history = normalize(
      {
        dataset: "parity",
        source: "fixture",
        provenance: "synthetic",
        resolution: "ticks",
      },
      [
        ["start", at, "AAPL", "trade", "50", "1"],
        ...cases.map(([, bid, ask], i) => [
          String(i),
          at,
          "AAPL",
          "quote",
          String(bid),
          String(ask),
        ]),
      ],
    );
    const r = evaluate(history, "AAPL", {
      id: "parity",
      reset() {},
      onFrame({ observation }) {
        return cases[observation.sequence]?.[0] ?? null;
      },
    });
    const terminal = r.journal.filter((e) => e.status !== "pending");
    assert.equal(terminal.length, cases.length);
    let quote = { at, bid: 1, ask: 2 };
    const engine = new Execution(
      auth,
      guard(),
      () => ({ connected: true, quote }),
      "Synthetic fixture",
    );
    for (const [i, [intent, bid, ask]] of cases.entries()) {
      quote = { at, bid, ask };
      const d = engine.submit(
        { id: "fixture-" + i, ticker: "AAPL", ...intent },
        guard,
      );
      const v = engine.view("AAPL");
      const { portfolio: p, status, fill } = terminal[i];
      assert.equal(status, d.status);
      assert.equal(p.cash.toString(), v.cash);
      assert.equal(p.realized.toString(), v.realized);
      assert.equal(p.equity?.toString(), v.equity);
      assert.equal(p.unrealized?.toString(), v.unrealized);
      assert.equal(p.shares, v.positions[0]?.quantity ?? 0);
      assert.equal(p.reservedCash.toString(), v.reserved);
      const record = auth.db
        .prepare(
          "SELECT data FROM executions WHERE account=? ORDER BY seq DESC LIMIT 1",
        )
        .get(guard())!;
      assert.equal(
        p.basis.toString(),
        JSON.parse(String(record.data)).lots[0]?.[2] ?? "0",
      );
      if (d.status === "filled") {
        assert.equal(fill?.fee.toString(), d.fee);
        assert.equal(fill?.slippage.toString(), d.slip);
        assert.equal(fill?.price.toString(), d.price);
      } else assert.equal(fill, null);
    }
  } finally {
    auth.db.close();
  }
});
