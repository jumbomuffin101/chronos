import test from "node:test";
import assert from "node:assert/strict";
import { mkdtempSync } from "node:fs";
import { spawnSync } from "node:child_process";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { backup, DatabaseSync } from "node:sqlite";
import { Identity, idle, lifetime, digest, token } from "./identity";
import { PaperAccount } from "./paper";

const password = token(),
  now = Date.parse("2026-12-21T18:00:00Z");
const order = {
  id: "same-order-001",
  ticker: "MSFT",
  quantity: 2,
  side: "buy",
};
const quote = () => ({
  connected: true,
  quote: { at: new Date(now).toISOString(), bid: 99, ask: 100 },
});
const directory = () => mkdtempSync(join(tmpdir(), "chronos-isolation-"));
const signup = (a: Identity, username: string, invitation = a.invite()) =>
  a.enter(true, { username, password, invitation }, "");

test("one invitation cannot create two distinct identities and disabling invalidates every session", async (t) => {
  const a = new Identity(":memory:", () => now);
  t.after(() => a.db.close());
  const invite = a.invite();
  const results = await Promise.allSettled(
    ["alice", "bob"].map((name) => signup(a, name, invite)),
  );
  assert.equal(results.filter((r) => r.status === "fulfilled").length, 1);
  const winner = results.find(
    (r) => r.status === "fulfilled",
  ) as PromiseFulfilledResult<string>;
  const sid = digest(winner.value),
    owner = a.owner(sid);
  const other = digest(
    await a.enter(false, { username: owner.name, password }, ""),
  );
  assert.throws(() =>
    a.db.prepare("UPDATE accounts SET owner=?").run("missing"),
  );
  a.db.exec("UPDATE users SET enabled=0; UPDATE users SET enabled=1");
  assert.throws(() => a.owner(sid));
  assert.throws(() => a.owner(other));
});

test("single use invitation, atomic creation, rotation, guessing limits, idle and absolute expiry", async (t) => {
  let clock = now;
  const a = new Identity(":memory:", () => clock);
  t.after(() => a.db.close());
  const invite = a.invite();
  const results = await Promise.allSettled([
    signup(a, "alice", invite),
    signup(a, "alice", invite),
  ]);
  assert.equal(results.filter((r) => r.status === "fulfilled").length, 1);
  const raw = (
    results.find(
      (r) => r.status === "fulfilled",
    ) as PromiseFulfilledResult<string>
  ).value;
  assert.equal(a.db.prepare("SELECT count(*) n FROM accounts").get()?.n, 1);
  assert.match(
    String(a.db.prepare("SELECT password FROM users").get()?.password),
    /^\$argon2id\$v=19\$m=19456,t=2,p=1\$/,
  );
  await assert.rejects(signup(a, "other", invite));
  const second = a.invite();
  await assert.rejects(signup(a, "ALICE", second));
  await signup(a, "bob", second);
  const rotated = await a.enter(false, { username: "Alice", password }, raw);
  assert.notEqual(raw, rotated);
  assert.throws(() => a.owner(digest(raw)));
  const expired = a.invite();
  clock += idle;
  assert.throws(() => a.owner(digest(rotated)));
  await assert.rejects(signup(a, "charlie", expired));
  for (let i = 0; i < 6; i++)
    await assert.rejects(
      a.enter(false, { username: "alice", password: token() }, ""),
    );
  await assert.rejects(a.enter(false, { username: "alice", password }, ""));
  clock += 61000;
  const session = digest(
    await a.enter(false, { username: "alice", password }, ""),
  );
  for (let i = 1; i < 32; i++) {
    clock += lifetime / 32;
    a.owner(session, true);
  }
  clock += lifetime / 32;
  assert.throws(() => a.owner(session));
});

test("serialized scoped writes roll back on interruption and replay after lost acknowledgement", async () => {
  const path = join(directory(), "test.sqlite");
  let a = new Identity(path, () => now);
  const sid = digest(await signup(a, "alice")),
    other = digest(await signup(a, "bob"));
  const guard = () => a.owner(sid).account;
  const open = () =>
    new PaperAccount(
      { db: a.db, account: guard() },
      quote,
      "Synthetic fixture",
      () => now,
    );
  let book = open();
  assert.throws(() => book.submit(order, () => a.owner(other).account));
  a.db.exec(
    "CREATE TRIGGER interrupt BEFORE INSERT ON decisions BEGIN SELECT RAISE(ABORT,'interrupt'); END",
  );
  assert.throws(() => book.submit(order, guard));
  assert.equal(a.db.prepare("SELECT count(*) n FROM decisions").get()?.n, 0);
  a.db.exec("DROP TRIGGER interrupt");
  a.db.close();
  const crash = spawnSync(process.execPath, [
    "-e",
    `
   const db=new (require("node:sqlite").DatabaseSync)(process.argv[1])
   db.exec("BEGIN IMMEDIATE; INSERT INTO decisions SELECT id,1,'uncommitted','{}' FROM accounts")
   process.exit(73)
  `,
    path,
  ]);
  assert.equal(crash.status, 73);
  a = new Identity(path, () => now);
  book = open();
  assert.equal(book.view("MSFT").cash, "100000000000");
  book.submit(order, guard);
  a.db.close();
  a = new Identity(path, () => now);
  book = open();
  assert.equal(book.submit(order, guard).status, "filled");
  assert.throws(() => book.submit({ ...order, quantity: 3 }, guard));
  assert.equal(book.view("MSFT").cash, "99800000000");
  assert.equal(book.view("MSFT").count, 1);
  a.db.close();
});

test("offline disposable backup and explicit owner import preserve canonical decisions and reject ambiguity", async () => {
  const dir = directory(),
    path = join(dir, "fixture.sqlite"),
    copy = join(dir, "copy.sqlite");
  const legacy = new PaperAccount(path, quote, "Synthetic fixture", () => now);
  legacy.submit(order);
  legacy.submit({ ...order, id: "sell-test", quantity: 1, side: "sell" });
  const expected = legacy.view("MSFT");
  legacy.close();
  const original = new DatabaseSync(path, { readOnly: true });
  await backup(original, copy);
  const saved = new DatabaseSync(copy, { readOnly: true });
  assert.equal(
    saved.prepare("PRAGMA integrity_check").get()?.integrity_check,
    "ok",
  );
  const rows = saved.prepare("SELECT * FROM paper_v1 ORDER BY seq").all();
  assert.deepEqual(
    rows,
    original.prepare("SELECT * FROM paper_v1 ORDER BY seq").all(),
  );
  const a = new Identity(join(dir, "new.sqlite"), () => now);
  const owner = a.owner(digest(await signup(a, "alice"))),
    other = a.owner(digest(await signup(a, "bob")));
  function rehearse(user: string, records: typeof rows) {
    a.transaction(() => {
      const account = a.db
        .prepare("SELECT id FROM accounts WHERE owner=?")
        .get(user)?.id;
      assert.ok(typeof account === "string");
      assert.equal(
        a.db.prepare("SELECT 1 FROM decisions WHERE account=?").get(account),
        undefined,
      );
      for (const r of records)
        a.db
          .prepare("INSERT INTO decisions VALUES(?,?,?,?)")
          .run(account, r.seq, r.id, r.decision);
      const replay = new PaperAccount(
        { db: a.db, account },
        quote,
        "Synthetic fixture",
        () => now,
      );
      assert.deepEqual(replay.view("MSFT"), expected);
      assert.deepEqual(replay.lookup(order.id), expected.history[1]);
      assert.equal(a.db.prepare("PRAGMA foreign_key_check").get(), undefined);
    });
  }
  assert.throws(() => rehearse("", rows));
  assert.throws(() =>
    rehearse(owner.user, [rows[0], { ...rows[1], decision: "{}" }]),
  );
  rehearse(owner.user, rows);
  assert.throws(() => rehearse(owner.user, rows));
  assert.equal(
    a.db.prepare("SELECT 1 FROM decisions WHERE account=?").get(other.account),
    undefined,
  );
  assert.deepEqual(
    original.prepare("SELECT * FROM paper_v1 ORDER BY seq").all(),
    rows,
  );
  a.db.close();
  original.close();
  saved.close();
});
