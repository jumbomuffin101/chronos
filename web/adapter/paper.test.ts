import test from "node:test";
import { once } from "node:events";
import { WebSocket } from "ws";
import type { AddressInfo } from "node:net";
import { createAdapter } from "./server";
import assert from "node:assert/strict";
import { mkdtempSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { PaperAccount } from "./paper";
import {
  regular,
  eastern,
  micros,
  reason,
  parseOrder,
  usd,
  type Reference,
} from "./paper-model";
const now = Date.parse("2026-12-21T18:00:00Z");
const quote = { at: new Date(now).toISOString(), ask: 100.125, bid: 100 };
const buy = { ticker: "MSFT", id: "test-order", side: "buy", quantity: 10 };
test(
  "paper socket enforces selection, rejects cancels and reconciles a repeated request",
  { timeout: 10000 },
  async () => {
    const account = new PaperAccount(
      ":memory:",
      () => ({ connected: true, quote }),
      "Synthetic fixture",
      () => now,
    );
    const origin = "http://127.0.0.1:3000";
    const adapter = createAdapter(1, origin, undefined, undefined, account);
    adapter.server.listen(0, "127.0.0.1");
    await once(adapter.server, "listening");
    const url =
      "ws://127.0.0.1:" +
      (adapter.server.address() as AddressInfo).port +
      "/paper";
    try {
      await once(
        new WebSocket(url, { origin: "http://localhost:3000" }),
        "error",
      );
      for (let i = 0; i < 2; i++) {
        const socket = new WebSocket(url, { origin });
        await once(socket, "message");
        const send = async (command: unknown) => {
          socket.send(JSON.stringify(command));
          const [raw] = await once(socket, "message");
          return JSON.parse(raw.toString());
        };
        assert.ok((await send(buy)).error);
        assert.ok((await send({ type: "cancel", id: buy.id })).error);
        assert.equal((await send("MSFT")).ticker, "MSFT");
        if (i)
          assert.equal(
            (await send({ lookup: buy.id })).result.status,
            "filled",
          );
        const v = await send(buy);
        assert.equal(v.result.status, "filled");
        assert.equal(v.count, 1);
        assert.equal(v.positions[0].ticker, "MSFT");
        assert.equal(v.positions[0].quantity, 10);
        socket.close();
        await once(socket, "close");
      }
    } finally {
      adapter.close();
    }
  },
);
test("mixed entries, next day valuation and cost conservation through liquidation", () => {
  let time = now,
    price = 100;
  const a = new PaperAccount(
    ":memory:",
    () => ({
      connected: true,
      quote: { at: new Date(time).toISOString(), bid: price - 1, ask: price },
      previous: 101,
    }),
    "Synthetic fixture",
    () => time,
  );
  try {
    a.submit({ ...buy, quantity: 2 });
    price = 101;
    a.submit({ ...buy, id: "second-buy", quantity: 1 });
    assert.equal(usd(a.view("MSFT").positions[0].average), "$100.333333");
    time += 86400000;
    price = 105;
    assert.equal(usd(a.view("MSFT").daily), "$9.00");
    for (let i = 0; i < 3; i++)
      a.submit({ ...buy, side: "sell", quantity: 1, id: "sale-part-" + i });
    const result = a.view("MSFT");
    assert.equal(result.positions.length, 0);
    assert.equal(usd(result.realized), "$11.00");
    assert.equal(usd(result.cash), "$100,011.00");
    time = Date.parse("2026-12-25T18:00:00Z");
    assert.equal(a.submit({ ...buy, id: "holiday1" }).message, "Market closed");
  } finally {
    a.close();
  }
});
function path() {
  return join(mkdtempSync(join(tmpdir(), "chronos-paper-")), "fixture.sqlite");
}
test("ET sessions include DST, holidays and shortened days", () => {
  assert.match(eastern(now), /1:00:00 PM EST/);
  assert.match(eastern("2026-07-01T18:00:00Z"), /2:00:00 PM EDT/);
  for (const t of [
    "2026-12-25T18:00",
    "2026-12-24T18:00",
    "2026-12-21T14:29",
    "2026-12-21T21:00",
    "2026-12-20T17:00",
    "2029-01-02T18:00",
  ])
    assert.equal(regular(Date.parse(t + "Z")), false);
  assert.ok(regular(now) && regular(Date.parse("2026-07-01T13:30:00Z")));
});
test("paper quote safety and exact decimal boundaries", () => {
  assert.equal(micros(0.000001), 1n);
  assert.equal(usd(-10n), "−$0.00001");
  for (const n of [NaN, 0, -1, 1e-7, 1e8, Infinity])
    assert.equal(micros(n), null);
  for (const q of [
    null,
    { ...quote, bid: null },
    { ...quote, bid: 101 },
    { ...quote, ask: 100 },
    { ...quote, ask: Infinity },
    { ...quote, at: "invalid" },
    ...[-10001, 1000].map((d) => ({
      ...quote,
      at: new Date(now + d).toISOString(),
    })),
  ])
    assert.ok(reason({ connected: true, quote: q }, now));
  for (const quantity of [0, -1, 1.1, 100001, "2", Number.MAX_SAFE_INTEGER])
    assert.throws(() => parseOrder({ ...buy, quantity }));
  for (const extra of [
    { ticker: "BAD" },
    { side: "cancel" },
    { limit: 100 },
    { id: "" },
  ])
    assert.throws(() => parseOrder({ ...buy, ...extra }));
});
test("ledger replays buy, partial sale and rejects without re-executing an ID", () => {
  let ref: Reference = { quote, connected: true };
  const file = path();
  const start = () =>
    new PaperAccount(
      file,
      () => ref,
      "Synthetic fixture",
      () => now,
    );
  let a = start();
  assert.equal(usd(a.view("MSFT").cash), "$100,000.00");
  const fill = a.submit(buy);
  assert.equal(fill.quote?.at, quote.at);
  assert.equal(fill.source, "Synthetic fixture");
  assert.equal(usd(a.view("MSFT").cash), "$98,998.75");
  ref = { ...ref, connected: false };
  assert.equal(a.view("MSFT").equity, null);
  const denied = { ...buy, id: "lost-feed" };
  assert.equal(a.submit(denied).status, "rejected");
  ref = { quote: { ...quote, bid: 110, ask: 111 }, connected: true };
  assert.equal(usd(a.view("MSFT").unrealized), "$98.75");
  assert.equal(
    a.submit({ ...buy, id: "sale-0001", side: "sell", quantity: 4 }).price,
    "110000000",
  );
  a.close();
  a = start();
  assert.deepEqual(a.submit(buy), fill);
  assert.equal(a.submit(denied).status, "rejected");
  assert.throws(() => a.submit({ ...buy, quantity: 3 }));
  const v = a.view("MSFT");
  assert.equal(v.count, 3);
  assert.equal(v.positions[0].quantity, 6);
  assert.equal(usd(v.realized), "$39.50");
  assert.equal(usd(v.unrealized), "$59.25");
  assert.equal(usd(v.daily), "$98.75");
  assert.equal(
    a.submit({ ...buy, id: "sell-more", side: "sell" }).status,
    "rejected",
  );
  assert.equal(
    a.submit({ ...buy, id: "buy-more1", quantity: 1000 }).status,
    "rejected",
  );
  assert.equal(a.view("MSFT").cash, v.cash);
  a.close();
});
test("invalid existing ledger and competing writer never reset balances", () => {
  const file = path(),
    open = () =>
      new PaperAccount(
        file,
        () => ({ connected: true, quote }),
        "Synthetic fixture",
        () => now,
      );
  writeFileSync(file, "");
  assert.throws(open);
  const f = path(),
    make = () =>
      new PaperAccount(
        f,
        () => ({ connected: true, quote }),
        "Synthetic fixture",
        () => now,
      );
  const a = make(),
    b = make();
  a.submit(buy);
  assert.throws(() => b.submit({ ...buy, id: "conflict" }));
  b.close();
  a.close();
});
