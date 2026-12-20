import test from "node:test";
import assert from "node:assert/strict";
import { once } from "node:events";
import { WebSocket, WebSocketServer } from "ws";
import { alpaca, backoff } from "./alpaca";
import {
  event,
  snapshot,
  history,
  readJson,
  AccessError,
  RateError,
} from "./alpaca-wire";
import { type Update, stale, groupBars, mergeBars, tickers } from "./market";
import { createAdapter } from "./server";
import type { AddressInfo } from "node:net";

const at = "2025-01-02T14:31:00Z";
const bar = { t: at, o: 100, c: 101, h: 102, l: 99, v: 31 };
const keys = {
  ALPACA_API_KEY_ID: "fixture-key-only",
  ALPACA_API_SECRET_KEY: "fixture-secret-only",
};
test("synthetic IEX candles, late replacements, bounded history and stale clock", () => {
  const newer = { ...bar, t: "2025-01-02T14:32:00Z", c: 102 };
  const bars = history("AAPL", { symbol: "AAPL", bars: [newer, bar] });
  const replacement = event({ ...newer, T: "u", v: 42 }).bars!;
  const result = groupBars(mergeBars(bars, replacement), 5);
  assert.deepEqual(result, [
    {
      time: Date.parse(at) / 1000 - 60,
      open: 100,
      close: 102,
      high: 102,
      low: 99,
      volume: 73,
    },
  ]);
  assert.equal(groupBars(bars, 1).length, 2);
  assert.equal(groupBars(bars, 15).length, 1);
  assert.equal(
    mergeBars(
      [],
      Array.from({ length: 650 }, (_, i) => ({ ...bars[0], time: i })),
    ).length,
    600,
  );
  assert.equal(stale(at, Date.parse(at) + 60001), true);
  assert.equal(stale(at, Date.parse(at)), false);
  assert.equal(stale(undefined, 0), true);
  assert.deepEqual([0, 1, 2, 12].map(backoff), [1000, 2000, 4000, 60000]);
});
test("reject malformed, oversized and cross-symbol responses", async () => {
  for (const bad of [
    { h: 90 },
    { o: Infinity },
    { v: 1.5 },
    { v: -1 },
    { t: "2025-02-30T00:00:00Z" },
    { t: "2099-01-01T00:00:00Z" },
  ])
    assert.throws(() => event({ ...bar, ...bad, T: "b" }));
  assert.throws(() => event({ T: "q", t: at, bp: -1, ap: 3 }));
  assert.equal(event({ T: "q", t: at, bp: 0, ap: 3 }).quote?.bid, null);
  assert.throws(() => snapshot("MSFT", { symbol: "TSLA" }));
  assert.throws(() =>
    history("SPY", { symbol: "SPY", bars: Array(601).fill(bar) }),
  );
  await assert.rejects(readJson(new Response(" ".repeat(262145))));
  await assert.rejects(
    readJson(new Response("", { status: 403 })),
    AccessError,
  );
  await assert.rejects(readJson(new Response("", { status: 429 })), RateError);
});
async function until(fn: () => boolean) {
  for (let i = 0; i < 160; i++) {
    if (fn()) return;
    await new Promise((r) => setTimeout(r, 25));
  }
  assert.fail("fixture timeout");
}
test("no keys and unauthorized origins never start an upstream", async () => {
  const adapter = createAdapter(1, "http://127.0.0.1:3000");
  adapter.server.listen(0, "127.0.0.1");
  await once(adapter.server, "listening");
  const url =
    "ws://127.0.0.1:" +
    (adapter.server.address() as AddressInfo).port +
    "/market";
  try {
    const denied = new WebSocket(url, { origin: "https://example.invalid" });
    await once(denied, "error");
    const ws = new WebSocket(url, { origin: "http://127.0.0.1:3000" });
    await once(ws, "open");
    ws.send("AAPL");
    const [response] = await once(ws, "message");
    assert.deepEqual(JSON.parse(response.toString()), {
      status: "unconfigured",
    });
    ws.send("MSFT");
    await once(ws, "close");
    const bad = new WebSocket(url, { origin: "http://127.0.0.1:3000" });
    await once(bad, "open");
    bad.send("../account");
    await once(bad, "close");
  } finally {
    adapter.close();
  }
});
test("loopback provider fixture shares auth, filters raw payloads and resubscribes", async () => {
  const server = new WebSocketServer({ host: "127.0.0.1", port: 0 });
  await once(server, "listening");
  let connections = 0,
    requests = 0,
    authorized = false,
    subscribed = false;
  server.on("connection", (ws) => {
    connections++;
    ws.send(JSON.stringify([{ T: "success", msg: "connected" }]));
    ws.on("message", (raw) => {
      const m = JSON.parse(raw.toString());
      if (m.action === "auth") {
        authorized =
          m.key === keys.ALPACA_API_KEY_ID &&
          m.secret === keys.ALPACA_API_SECRET_KEY;
        ws.send(JSON.stringify([{ T: "success", msg: "authenticated" }]));
      } else {
        subscribed = m.bars.join() === tickers.join();
        ws.send(
          JSON.stringify([
            { ...m, T: "subscription" },
            { T: "q", S: "AAPL", t: at, bp: 100, ap: 102 },
            {
              T: "t",
              S: "AAPL",
              p: 101,
              s: 4,
              t: "2025-01-02T14:31:00.000000001Z",
              extra: keys,
            },
          ]),
        );
      }
    });
  });
  const fixture = alpaca(
    keys,
    async (url, options) => {
      requests++;
      assert.equal(
        new Headers(options?.headers).get("APCA-API-KEY-ID"),
        keys.ALPACA_API_KEY_ID,
      );
      assert.equal(options?.redirect, "error");
      assert.match(String(url), /stocks\/AAPL\/(bars|snapshot)\?feed=iex/);
      return Response.json({
        symbol: "AAPL",
        bars: [bar],
        prevDailyBar: { c: 97 },
        latestTrade: { t: at, p: 99, s: 1 },
        extra: keys,
      });
    },
    () =>
      new WebSocket("ws://127.0.0.1:" + (server.address() as AddressInfo).port),
  );
  const seen: Update[] = [];
  const stop = fixture.watch("AAPL", (u) => seen.push(u)),
    stop2 = fixture.watch("AAPL", () => {});
  try {
    await until(
      () =>
        seen.some((u) => u.trade?.price === 101) &&
        seen.some((u) => u.history === "ready"),
    );
    assert.ok(authorized && subscribed);
    assert.equal(requests, 2);
    assert.equal(connections, 1);
    assert.ok(
      seen.some((u) => u.quote?.ask === 102) &&
        seen.some((u) => u.previous === 97) &&
        seen.some((u) => u.bars?.length === 1),
    );
    assert.doesNotMatch(JSON.stringify(seen), /fixture-|SECRET_KEY/);
    for (const c of server.clients)
      c.send(JSON.stringify([{ T: "x", S: "AAPL" }]));
    await until(() => seen.some((u) => u.trade === null));
    for (const c of server.clients) c.terminate();
    await until(
      () =>
        seen.some((u) => u.status === "reconnecting") &&
        connections === 2 &&
        seen.filter((u) => u.status === "streaming").length === 2,
    );
    for (const c of server.clients)
      c.send(
        JSON.stringify([
          { T: "error", code: 402, msg: keys.ALPACA_API_SECRET_KEY },
        ]),
      );
    await until(() => seen.some((u) => u.status === "access denied"));
    assert.doesNotMatch(JSON.stringify(seen), /fixture-/);
  } finally {
    stop();
    stop2();
    fixture.close?.();
    for (const c of server.clients) c.terminate();
    server.close();
  }
});

test("rate limits pause new requests and shutdown closes a shared upstream", async () => {
  const server = new WebSocketServer({ host: "127.0.0.1", port: 0 });
  await once(server, "listening");
  let calls = 0;
  const updates: Update[] = [];
  const provider = alpaca(
    keys,
    async () => {
      calls++;
      return new Response("fixture-only", { status: 429 });
    },
    () =>
      new WebSocket("ws://127.0.0.1:" + (server.address() as AddressInfo).port),
  );
  try {
    provider.watch("SPY", (u) => updates.push(u));
    await until(
      () =>
        updates.some((u) => u.history === "limited") &&
        server.clients.size === 1,
    );
    const peer = [...server.clients][0];
    provider.watch("MSFT", (u) => updates.push(u));
    assert.equal(updates.at(-1)?.history, "limited");
    await new Promise((r) => setTimeout(r, 320));
    assert.equal(calls, 2);
    const closed = once(peer, "close");
    provider.close?.();
    await closed;
    assert.doesNotMatch(JSON.stringify(updates), /fixture-/);
  } finally {
    provider.close?.();
    for (const c of server.clients) c.terminate();
    server.close();
  }
});
