import assert from "node:assert/strict";
import test from "node:test";
import { Decoder, Type, frame, submit } from "./protocol";
import { Recovery, loadRecovery, type Notice } from "./recovery";
import { mkdtempSync, writeFileSync, chmodSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

test("v4 distinguishes login and receipt frames from v3", () => {
  const data = Buffer.alloc(56, 1);
  const bytes = frame(Type.Hello, 0n, data, 4);
  assert.equal(bytes[4], 4);
  assert.throws(() => new Decoder().push(bytes, () => assert.fail()));
  assert.throws(() => frame(Type.Hello, 0n, data));
  assert.throws(() => frame(Type.ReportAck, 1n, Buffer.alloc(8)));
  const decoder = new Decoder(4);
  let count = 0;
  for (const b of frame(Type.ReportAck, 3n, Buffer.alloc(8), 4))
    decoder.push(Buffer.of(b), (f) => {
      assert.equal(f.type, 24);
      count++;
    });
  assert.equal(count, 1);
  assert.throws(() => decoder.push(frame(Type.Hello, 0n), () => assert.fail()));
});

test("a second adapter cannot start over with the same epoch and operator file", () => {
  const root = mkdtempSync(join(tmpdir(), "chronos-client-"));
  const env = {
    CHRONOS_KEYS: join(root, "keys"),
    CHRONOS_EPOCH: "e".repeat(32),
    CHRONOS_ACCESS_FILE: join(root, "operator"),
  };
  writeFileSync(
    env.CHRONOS_KEYS,
    "1 " + "a".repeat(64) + "\n2 " + "b".repeat(64),
    { mode: 0o600 },
  );
  writeFileSync(env.CHRONOS_ACCESS_FILE, "c".repeat(64), { mode: 0o600 });
  assert.throws(() => loadRecovery({ ...env, CHRONOS_EPOCH: "" }));
  chmodSync(env.CHRONOS_ACCESS_FILE, 0o644);
  assert.throws(() => loadRecovery(env));
  chmodSync(env.CHRONOS_ACCESS_FILE, 0o600);
  const session = loadRecovery(env)!;
  assert.equal(session.acquire("a".repeat(64)), false);
  assert.equal(session.acquire("c".repeat(64)), true);
  assert.equal(session.acquire("c".repeat(64)), false);
  assert.throws(() => loadRecovery(env));
});

test("retries preserve bytes and only the browser receipt retires a report", () => {
  const session = new Recovery("a".repeat(32), new Map(), Buffer.alloc(32));
  const sent: Buffer[] = [],
    events: Notice[] = [];
  const send = (b: Buffer) => {
    sent.push(b);
  };
  const emit = (n: Notice) => {
    events.push(n);
  };
  const place = () =>
    session.submit(
      {
        type: "order.submit",
        browserId: "order_1",
        clientOrderId: "1",
        symbol: 1,
        side: "buy",
        orderType: "limit",
        price: "100",
        quantity: "5",
      },
      (id) => submit(id, 1n, 1, "buy", "limit", 100n, 5n),
      send,
    );
  assert.throws(place);
  session.market({ type: "market.snapshot", symbol: 1 });
  session.market({ type: "market.gap", symbol: 1 });
  assert.throws(place);
  session.market({ type: "market.snapshot", symbol: 1 });
  place();
  session.resetTransport();
  session.retry(send);
  assert.equal(sent[0][4], 4);
  assert.deepEqual(sent[0], sent[1]);
  const report = {
    type: Type.Execution,
    requestId: 1n,
    payload: Buffer.alloc(69),
  };
  report.payload.writeBigUInt64BE(7n);
  report.payload.writeBigUInt64BE(1n, 16);
  session.handle(report, emit, send);
  assert.equal(events.length, 1);
  assert.equal(sent.length, 2);
  assert.throws(() => session.ack(8n, send));
  session.ack(7n, send);
  assert.equal(sent[2][5], 24);
  session.resetTransport();
  session.retry(send);
  session.handle(report, emit, send);
  assert.deepEqual(sent[4], sent[2]);
  assert.equal(events.length, 1);
  session.handle(
    { type: Type.ReportAck, requestId: 7n, payload: sent[4].subarray(16) },
    emit,
    send,
  );
  const decision = Buffer.alloc(17);
  decision.writeBigUInt64BE(1n);
  session.handle(
    { type: Type.OrderAck, requestId: 1n, payload: decision },
    emit,
    send,
  );
  assert.equal(session.busy(), false);
  session.resetTransport();
  session.retry(send);
  assert.equal(sent.length, 5);
  const altered = Buffer.from(report.payload);
  altered[44] = 1;
  assert.throws(() =>
    session.handle({ ...report, payload: altered }, emit, send),
  );
});
