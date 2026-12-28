import { spawnSync } from "node:child_process";
import test from "node:test";
import assert from "node:assert/strict";
import { backup, DatabaseSync } from "node:sqlite";
import { mkdtempSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { Identity, token, digest } from "./identity";
import { ClockRollback, Execution, model } from "./execution";
import { modeled, type Reference } from "./paper-model";

const start = Date.parse("2026-12-21T18:00:00Z");
const buy = { id: "test-buy", ticker: "MSFT", side: "buy", quantity: 2 };
const limit = { ...buy, kind: "limit", level: "100000000" };
const stop = { ...buy, kind: "stop", level: "105000000" };
async function setup(startAt = start) {
  const path = join(mkdtempSync(join(tmpdir(), "v14-")), "test.sqlite");
  let now = startAt,
    auth = new Identity(path, () => now, 14);
  const sid = digest(
    await auth.enter(
      true,
      { username: "owner", password: token(), invitation: auth.invite() },
      "",
    ),
  );
  const guard = () => auth.owner(sid).account,
    account = guard();
  const ref: Reference = {
    connected: true,
    quote: { ask: 100, bid: 99, at: new Date(now).toISOString() },
  };
  const open = () =>
    new Execution(auth, account, () => ref, "Synthetic fixture");
  let engine = open();
  const view = () => engine.view("MSFT");
  return {
    path,
    ref,
    guard,
    sid,
    open,
    view,
    get db() {
      return auth.db;
    },
    get engine() {
      return engine;
    },
    submit: (cmd: unknown) => engine.submit(cmd, guard),
    logout: () => auth.logout(sid),
    restart() {
      auth.db.close();
      auth = new Identity(path, () => now, 14);
      engine = open();
    },
    quote(ask: number, bid = ask - 1, age = 0, connected = true) {
      now += 100;
      ref.connected = connected;
      ref.quote = { ask, bid, at: new Date(now - age).toISOString() };
      engine.observe("MSFT");
    },
    advanceTo(ms: number) {
      now = ms;
      engine.expire();
    },
    setClock(ms: number) {
      now = ms;
    },
    close() {
      now = start + 4 * 3600000;
      engine.expire();
    },
  };
}
test("rollback refuses commands without spending, releasing holds or consuming retries", async () => {
  for (const step of [1, 1229]) {
    const f = await setup();
    try {
      const at = start + 3000;
      f.advanceTo(at);
      f.submit(buy);
      const r = f.submit({ ...limit, id: "held-limit" });
      f.submit({ ...stop, id: "held-stop", side: "sell", level: "90000000" });
      const cancel = { id: "rollback-cancel", cancel: r.orderId };
      const before = f.view();
      const batches = () =>
        f.db.prepare("SELECT * FROM executions ORDER BY seq").all();
      const original = batches();
      f.advanceTo(at - step);
      assert.throws(() => f.submit(cancel), ClockRollback);
      assert.throws(() => f.submit({ ...buy, id: "new-order" }), ClockRollback);
      assert.equal(f.engine.lookup(cancel.id), undefined);
      assert.deepEqual(f.submit({ ...limit, id: "held-limit" }), r);
      assert.throws(() => f.engine.submit(cancel, () => "other"));
      const v = f.view();
      assert.equal(v.reason, "Waiting for clock recovery");
      assert.equal(v.cash, before.cash);
      assert.equal(v.reserved, "200010000");
      assert.equal(v.positions[0].reserved, 2);
      assert.deepEqual(v.active, before.active);
      assert.deepEqual(batches(), original);
      f.advanceTo(at);
      const result = f.submit(cancel);
      assert.equal(result.status, "canceled");
      assert.deepEqual(f.submit(cancel), result);
      assert.equal(f.view().reserved, "0");
      assert.equal(f.view().positions[0].reserved, 2);
      assert.equal(batches().length, original.length + 1);
    } finally {
      f.db.close();
    }
  }
});

test("replay restores the time floor and a triggered stop needs a newer eligible quote", async () => {
  const f = await setup();
  try {
    f.advanceTo(start + 2000);
    f.submit({ ...stop, id: "rollback-stop" });
    f.quote(105);
    const before = f.view();
    assert.equal(before.active[0].status, "triggered");
    f.setClock(start + 500);
    f.restart();
    f.quote(102);
    assert.throws(() => f.submit(buy), ClockRollback);
    assert.deepEqual(f.view().active, before.active);
    assert.equal(f.view().reserved, before.reserved);
    f.advanceTo(start + 2100);
    f.quote(104, 103, -1);
    assert.equal(f.submit(buy).message, "Stale quote");
    f.advanceTo(start + 13000);
    f.quote(104, 103, 10001);
    assert.equal(f.submit({ ...buy, id: "late-after" }).message, "Stale quote");
    assert.equal(f.view().cash, before.cash);
    f.quote(104);
    f.engine.observe("MSFT");
    f.restart();
    const after = f.view();
    assert.equal(after.active.length, 0);
    assert.equal(after.history.filter((r) => r.status === "filled").length, 1);
    assert.equal(after.positions[0].quantity, 2);
    assert.equal(after.reserved, "0");
  } finally {
    f.db.close();
  }
});

test("a rollback above the last commit defers crossing and DAY expiry until recovery", async () => {
  const close = Date.parse("2026-12-28T21:00:00Z");
  const f = await setup(close - 5000);
  try {
    f.submit(limit);
    f.advanceTo(close - 1);
    f.advanceTo(close - 1230);
    f.quote(90);
    assert.equal(f.view().count, 1);
    f.advanceTo(close - 86400000);
    assert.equal(f.view().active.length, 1);
    f.advanceTo(close);
    assert.equal(f.view().history[0].status, "expired");
    assert.equal(f.view().reserved, "0");
    f.advanceTo(close - 1);
    f.quote(90);
    f.restart();
    assert.equal(f.view().count, 2);
    assert.equal(f.view().cash, "100000000000");
  } finally {
    f.db.close();
  }
});

test("a step during authorization rolls back, while a damaged tail still latches", async () => {
  const f = await setup();
  try {
    f.advanceTo(start + 3000);
    const cancel = { id: "race-cancel", cancel: f.submit(limit).orderId };
    assert.throws(
      () =>
        f.engine.submit(cancel, (active) => {
          if (active) f.setClock(start + 2000);
          return f.guard();
        }),
      ClockRollback,
    );
    f.advanceTo(start + 3000);
    assert.equal(f.view().count, 1);
    f.db.exec("DELETE FROM executions WHERE seq=1");
    f.setClock(start + 2000);
    assert.throws(() => f.submit(cancel));
    f.advanceTo(start + 4000);
    assert.throws(f.view);
    assert.throws(() => f.submit(cancel));
    assert.throws(f.open);
  } finally {
    f.db.close();
  }
});
test("adverse rounding, fixed fee, cost basis and exact retry after restart", async () => {
  const f = await setup();
  assert.deepEqual(modeled(1000001n, true, model()), {
    price: 1000102n,
    slip: 101n,
  });
  assert.throws(() => model(-1));
  assert.throws(() => model(0, "-2"));
  const r = f.submit(buy);
  assert.equal(r.price, "100010000");
  assert.equal(r.slip, "20000");
  assert.equal(r.fee, "10000");
  assert.equal(f.view().cash, "99799970000");
  assert.equal(f.view().equity, "99997970000");
  assert.equal(f.view().unrealized, "-2030000");
  f.restart();
  assert.deepEqual(f.submit(buy), r);
  assert.throws(() => f.submit({ ...buy, quantity: 1 }));
  const sale = f.submit({ ...buy, side: "sell", id: "test-sell" });
  assert.equal(sale.price, "98990100");
  assert.equal(f.view().realized, "-2059800");
  assert.equal(f.view().cash, "99997940200");
  assert.deepEqual(f.view().positions, []);
  f.db.close();
});
test("limit protection, free cash and shares, cancellation and terminal retry", async () => {
  const f = await setup();
  const r = f.submit({ ...limit, quantity: 999 });
  assert.equal(r.status, "pending");
  assert.equal(f.view().reserved, "99900010000");
  assert.equal(
    f.submit({ ...limit, id: "competing" }).message,
    "Insufficient buying power",
  );
  assert.equal(f.submit({ ...buy, id: "market-2" }).status, "rejected");
  f.restart();
  const cancel = { id: "cancel-1", cancel: r.orderId };
  assert.equal(f.submit(cancel).status, "canceled");
  assert.equal(f.view().reserved, "0");
  f.quote(98);
  assert.equal(f.view().positions.length, 0);
  assert.equal(f.submit(cancel).status, "canceled");
  assert.throws(() => f.submit({ ...cancel, id: "cancel-2" }));
  assert.equal(f.submit({ ...limit, id: "immediate" }).status, "filled");
  const sell = { ...limit, side: "sell", id: "sell-limit" };
  f.submit(sell);
  assert.equal(f.view().positions[0].reserved, 2);
  assert.equal(
    f.submit({ ...sell, id: "sell-again" }).message,
    "Insufficient free shares",
  );
  f.quote(101);
  assert.equal(f.view().active.length, 1);
  f.quote(102);
  assert.equal(f.view().positions.length, 0);
  assert.throws(() =>
    f.submit({ id: "too-late", cancel: f.engine.lookup(sell.id)!.orderId }),
  );
  f.restart();
  assert.equal(f.view().active.length, 0);
  f.db.close();
});
test("stop requires a second fresh quote, survives disconnect and refuses buy gap", async () => {
  const f = await setup();
  assert.equal(f.submit(stop).status, "pending");
  assert.equal(f.view().reserved, "210031000");
  f.quote(105);
  assert.equal(f.view().active[0].status, "triggered");
  f.engine.observe("MSFT");
  assert.equal(f.view().count, 2);
  f.restart();
  f.quote(106, 105, 0, false);
  assert.equal(f.view().count, 2);
  f.quote(108);
  assert.equal(f.view().history[0].message, "Stop gap exceeds reserved cash");
  assert.equal(f.view().reserved, "0");
  assert.equal(f.submit({ ...stop, id: "instant-stop" }).status, "triggered");
  f.quote(104);
  assert.equal(f.view().positions[0].quantity, 2);
  f.submit({ ...stop, id: "sell-stop", side: "sell", level: "99000000" });
  f.quote(99);
  assert.equal(f.view().active[0].status, "triggered");
  f.quote(96);
  assert.equal(f.view().history[0].price, "94990500");
  assert.equal(f.view().positions.length, 0);
  f.db.close();
});
test("reused provider objects cannot change retries, stop chronology or replay", async () => {
  const f = await setup();
  try {
    const original = structuredClone(f.submit(stop));
    const quote = f.ref.quote!;
    for (const [ms, ask] of [
      [100, 105],
      [200, 107],
    ]) {
      f.advanceTo(start + ms);
      Object.assign(quote, {
        ask,
        bid: ask - 1,
        at: new Date(start + ms).toISOString(),
      });
      f.engine.observe("MSFT");
      f.engine.observe("MSFT");
      assert.deepEqual(f.submit(stop), original);
    }
    const history = f.view().history;
    assert.deepEqual(
      history.map((r) => r.quote?.ask),
      [107, 105, 100],
    );
    assert.equal(history[0].message, "Stop gap exceeds reserved cash");
    assert.equal(f.view().reserved, "0");
    assert.equal(f.view().cash, "100000000000");
    f.restart();
    assert.deepEqual(f.view().history, history);
    assert.deepEqual(f.submit(stop), original);
  } finally {
    f.db.close();
  }
});

test("market execution accepts exactly ten seconds of age and rejects even one millisecond outside the window", async () => {
  const f = await setup();
  try {
    for (const age of [10001, -1]) {
      f.quote(100, 99, age);
      const result = f.submit({ ...buy, id: "quote-age-" + age });
      assert.equal(result.status, "rejected");
      assert.equal(result.message, "Stale quote");
      assert.equal(f.view().cash, "100000000000");
      assert.deepEqual(f.view().positions, []);
    }
    f.quote(100, 99, 10000);
    assert.equal(
      f.submit({ ...buy, id: "older-than-seen" }).message,
      "Waiting for quote",
    );
    f.advanceTo(start + 11000);
    f.quote(100, 99, 10000);
    assert.equal(f.submit(buy).status, "filled");
  } finally {
    f.db.close();
  }
});

test("quote chronology, stale, crossed, duplicate, logout and offline expiry", async () => {
  const f = await setup();
  f.submit({ ...limit, level: "95000000" });
  f.quote(99);
  f.quote(90, 89, 160);
  f.quote(90, 91);
  f.quote(90, 89, 12000);
  f.quote(90, 89, -200);
  assert.equal(f.view().count, 1);
  f.logout();
  assert.throws(() => f.submit(buy));
  f.quote(90);
  assert.equal(f.view().count, 1);
  f.quote(91);
  assert.equal(f.view().count, 1);
  f.quote(92);
  assert.equal(f.view().history[0].status, "filled");
  f.quote(90, 89, 0, false);
  assert.equal(f.view().equity, null);
  f.db.close();
  const g = await setup();
  g.submit(stop);
  g.close();
  g.restart();
  assert.equal(g.view().history[0].status, "expired");
  assert.equal(g.view().reserved, "0");
  g.db.close();
});
test("interrupted transition rolls back, stale writer and damaged chain refuse access", async () => {
  const f = await setup(),
    other = f.open();
  f.submit(limit);
  assert.throws(() => other.submit(buy, f.guard));
  f.db.exec(
    "CREATE TEMP TRIGGER fail BEFORE UPDATE OF tail ON accounts BEGIN SELECT RAISE(ABORT,'fault');END",
  );
  assert.throws(() => f.quote(90));
  assert.throws(f.view);
  f.restart();
  assert.equal(f.view().active.length, 1);
  assert.equal(f.view().cash, "100000000000");
  f.quote(90);
  const v = f.view();
  f.restart();
  assert.deepEqual(f.view(), v);
  assert.equal(f.submit(limit).status, "pending");
  assert.equal(f.view().count, 2);
  f.db.exec(
    "UPDATE executions SET data=replace(data,'Simulated paper fill','modified') WHERE seq=2",
  );
  assert.throws(f.open);
  f.db.exec("DELETE FROM executions WHERE seq=2");
  assert.throws(f.open);
  f.db.close();
});
test("v13 backup stays separate and fails closed on incompatible schema", async () => {
  const dir = mkdtempSync(join(tmpdir(), "rehearse14-")),
    path = join(dir, "v13"),
    copy = join(dir, "copy");
  const a = new Identity(path);
  await a.enter(
    true,
    { username: "legacy", password: token(), invitation: a.invite() },
    "",
  );
  await backup(a.db, copy);
  a.db.close();
  assert.throws(() => new Identity(copy, Date.now, 14));
  for (const f of [path, copy]) {
    const db = new DatabaseSync(f, { readOnly: true });
    assert.equal(
      db.prepare("PRAGMA integrity_check").get()?.integrity_check,
      "ok",
    );
    assert.equal(db.prepare("SELECT count(*) n FROM accounts").get()?.n, 1);
    assert.equal(db.prepare("PRAGMA user_version").get()?.user_version, 13);
    db.close();
  }
});
test("active capacity refusal leaves cancellation and expiry available", async () => {
  const f = await setup();
  for (let i = 0; i < 16; i++) f.submit({ ...limit, id: "resting-" + i });
  assert.throws(() => f.submit(limit), /capacity/);
  assert.equal(f.view().active.length, 16);
  f.submit({ id: "cancel-full", cancel: f.view().active[0].orderId });
  assert.equal(f.view().active.length, 15);
  f.close();
  assert.equal(f.view().reserved, "0");
  f.db.close();
});
test("exit inside a quote commit and after commit before acknowledgement", async () => {
  const f = await setup();
  f.submit(limit);
  f.db.close();
  for (const crash of [true, false]) {
    const child = spawnSync(
      process.execPath,
      [
        "--import",
        "tsx",
        "-e",
        `
 const {Identity}=require("./adapter/identity.ts"),{Execution}=require("./adapter/execution.ts")
 const now=${start}+100
 const a=new Identity(process.argv[1],()=>now,14),account=a.db.prepare("SELECT id FROM accounts").get().id
 const b=new Execution(a,account,()=>({connected:true,quote:{at:new Date(now).toISOString(),bid:89,ask:90}}),"Synthetic fixture")
 const write=a.transaction.bind(a)
 a.transaction=fn=>{write(()=>{fn();if(${crash})process.exit(71)});process.exit(72)}
 b.observe("MSFT");process.exit(73)
 `,
        f.path,
      ],
      { timeout: 10000 },
    );
    assert.equal(child.status, crash ? 71 : 72, child.stderr.toString());
    const auth = new Identity(f.path, () => start + 101, 14);
    const b = new Execution(
      auth,
      String(auth.db.prepare("SELECT id FROM accounts").get()!.id),
      () => ({ quote: null, connected: false }),
      "Synthetic fixture",
    );
    const v = b.view("MSFT");
    assert.equal(v.active.length, crash ? 1 : 0);
    assert.equal(v.count, crash ? 1 : 2);
    assert.equal(v.cash, crash ? "100000000000" : "99819972000");
    auth.db.close();
  }
});
test("offline, malformed and non-session input never substitutes a bar or consumes holdings", async () => {
  const f = await setup();
  assert.throws(() => f.submit({ ...limit, owner: "other" }));
  assert.throws(() => f.submit({ ...limit, level: "12.34" }));
  f.ref.quote = null;
  assert.equal(f.submit(limit).message, "Waiting for quote");
  f.quote(100, 100);
  assert.equal(f.submit({ ...buy, id: "crossed-1" }).message, "Invalid spread");
  f.quote(100, 99, -50);
  assert.equal(f.submit({ ...stop, id: "future-1" }).message, "Stale quote");
  assert.equal(f.view().cash, "100000000000");
  f.db.close();
});
test("recheck authority within transaction and protect simultaneous cash holds", async () => {
  const f = await setup();
  let called = 0;
  assert.throws(() =>
    f.engine.submit(limit, () => (++called === 1 ? f.guard() : "foreign")),
  );
  assert.equal(f.view().count, 0);
  f.submit({ ...limit, quantity: 500 });
  f.submit({ ...limit, id: "other-limit", quantity: 499 });
  assert.equal(f.view().reserved, "99900020000");
  assert.equal(
    f.submit({ ...limit, id: "over-limit", quantity: 1 }).status,
    "rejected",
  );
  f.quote(90);
  assert.equal(f.view().positions[0].quantity, 999);
  assert.equal(f.view().reserved, "0");
  f.restart();
  assert.equal(f.view().positions[0].quantity, 999);
  f.db.close();
});
test("missing executable quote after a stop, revoked owner, market close and restart", async () => {
  const f = await setup();
  f.submit(stop);
  f.quote(106);
  f.ref.quote = null;
  f.engine.observe("MSFT");
  assert.equal(f.view().active[0].status, "triggered");
  f.db.exec("UPDATE users SET enabled=0");
  assert.throws(() => f.quote(99));
  assert.equal(f.view().positions.length, 0);
  f.db.exec("UPDATE users SET enabled=1");
  f.close();
  f.restart();
  assert.equal(f.view().active.length, 0);
  assert.equal(f.view().history[0].status, "expired");
  f.db.close();
});
test("a silently skipped execution insert cannot publish a fill or advance the head", async () => {
  const f = await setup();
  f.db.exec(
    "CREATE TEMP TRIGGER skip BEFORE INSERT ON executions BEGIN SELECT RAISE(IGNORE); END",
  );
  assert.throws(() => f.submit(buy));
  assert.throws(f.view);
  assert.equal(f.db.prepare("SELECT seq FROM accounts").get()?.seq, 0);
  f.restart();
  assert.equal(f.view().count, 0);
  assert.equal(f.view().cash, "100000000000");
  assert.equal(f.submit(buy).status, "filled");
  f.db.close();
});
test("DAY orders release both holds at the New York close including early close and EDT", async () => {
  for (const date of [
    "2026-12-24T18:00:00Z",
    "2026-07-08T20:00:00Z",
    "2026-12-21T21:00:00Z",
  ]) {
    const close = Date.parse(date),
      f = await setup(close - 1000);
    f.submit(buy);
    f.submit({ ...limit, id: "hold-cash", level: "85000000" });
    f.submit({ ...limit, id: "hold-shares", side: "sell", level: "110000000" });
    f.advanceTo(close - 1);
    assert.equal(f.view().positions[0].reserved, 2);
    assert.equal(f.view().reserved, "170010000");
    f.advanceTo(close);
    assert.equal(f.view().reserved, "0");
    assert.equal(f.view().positions[0].reserved, 0);
    assert.equal(f.view().active.length, 0);
    assert.deepEqual(
      f
        .view()
        .history.slice(0, 2)
        .map((o) => o.status),
      ["expired", "expired"],
    );
    assert.equal(
      f.submit({ ...buy, id: "closed-order" }).message,
      "Market closed",
    );
    const before = f.view();
    assert.equal(before.lastValidAt, new Date(close - 1000).toISOString());
    f.restart();
    assert.deepEqual(f.view(), { ...before, lastValidAt: null });
    f.db.close();
  }
});
test("readback refuses changed execution bytes and a missing prior tail", async () => {
  const f = await setup();
  f.db.exec(
    "CREATE TEMP TRIGGER alter_event AFTER INSERT ON executions BEGIN UPDATE executions SET data='{}' WHERE seq=new.seq; END",
  );
  assert.throws(() => f.submit(buy));
  assert.equal(f.db.prepare("SELECT count(*) n FROM executions").get()?.n, 0);
  f.restart();
  f.submit(buy);
  f.db.exec("DELETE FROM executions");
  assert.throws(() => f.submit({ ...buy, id: "another-buy" }));
  assert.throws(f.view);
  assert.equal(f.db.prepare("SELECT seq FROM accounts").get()?.seq, 1);
  f.db.close();
});
