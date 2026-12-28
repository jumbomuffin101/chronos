import { randomBytes, createHash, randomUUID } from "node:crypto";
import { DatabaseSync } from "node:sqlite";
import { openSync, closeSync, existsSync } from "node:fs";
import { hash, verify, argon2id } from "argon2";

export const token = () => randomBytes(32).toString("base64url");
export const digest = (s: string) =>
  createHash("sha256").update(s).digest("hex");
export const idle = 1800000,
  lifetime = 28800000;
const options = {
  type: argon2id,
  memoryCost: 19456,
  timeCost: 2,
  parallelism: 1,
} as const;
export function requireAccess(ok: unknown): asserts ok {
  if (!ok) throw Error("Access denied");
}
export type Owner = {
  account: string;
  user: string;
  name: string;
  sid: string;
};
export class Identity {
  readonly db: DatabaseSync;
  private busy = 0;
  private attempts = new Map<string, { end: number; count: number }>();
  private dummy?: Promise<string>;
  constructor(
    path: string,
    readonly now = Date.now,
    readonly version: 13 | 14 = 13,
  ) {
    const fresh = path === ":memory:" || !existsSync(path);
    if (fresh && path !== ":memory:") closeSync(openSync(path, "wx", 0o600));
    const db = (this.db = new DatabaseSync(path));
    try {
      db.exec(
        "PRAGMA foreign_keys=ON; PRAGMA synchronous=FULL; PRAGMA busy_timeout=500; PRAGMA trusted_schema=OFF",
      );
      if (fresh)
        db.exec(`BEGIN IMMEDIATE;
 CREATE TABLE invites(code TEXT PRIMARY KEY,expiry INTEGER NOT NULL) STRICT;
 CREATE TABLE users(id TEXT PRIMARY KEY,name TEXT UNIQUE NOT NULL,password TEXT NOT NULL,enabled INTEGER NOT NULL DEFAULT 1) STRICT;
 CREATE TABLE accounts(id TEXT PRIMARY KEY,owner TEXT UNIQUE NOT NULL REFERENCES users(id)) STRICT;
 CREATE TABLE sessions(sid TEXT PRIMARY KEY,user TEXT NOT NULL REFERENCES users(id),created INTEGER NOT NULL,seen INTEGER NOT NULL) STRICT;
 CREATE TRIGGER revoke_sessions AFTER UPDATE OF enabled,password ON users
 BEGIN DELETE FROM sessions WHERE user=old.id; END;
 CREATE TRIGGER immutable_owner BEFORE UPDATE OF owner,id ON accounts
 BEGIN SELECT RAISE(ABORT,'Immutable account'); END;

 ${
   version === 14
     ? `ALTER TABLE accounts ADD COLUMN seq INTEGER NOT NULL DEFAULT 0;
 ALTER TABLE accounts ADD COLUMN tail TEXT NOT NULL DEFAULT '';
 CREATE TABLE executions(account TEXT NOT NULL REFERENCES accounts(id),seq INTEGER NOT NULL,data TEXT NOT NULL,PRIMARY KEY(account,seq)) STRICT;`
     : `CREATE TABLE decisions(account TEXT NOT NULL REFERENCES accounts(id),seq INTEGER NOT NULL,id TEXT NOT NULL,decision TEXT NOT NULL,PRIMARY KEY(account,seq),UNIQUE(account,id)) STRICT;`
 }
 PRAGMA user_version=${version}; COMMIT`);
      if (version === 14) {
        db.prepare("SELECT id,owner,seq,tail FROM accounts LIMIT 0").all();
        db.prepare("SELECT account,seq,data FROM executions LIMIT 0").all();
      }
      requireAccess(
        db.prepare("PRAGMA user_version").get()?.user_version === version &&
          !db.prepare("PRAGMA foreign_key_check").get() &&
          db.prepare("PRAGMA quick_check").get()?.quick_check === "ok",
      );
    } catch (e) {
      db.close();
      throw e;
    }
  }
  transaction<T>(fn: () => T) {
    this.db.exec("BEGIN IMMEDIATE");
    try {
      const result = fn();
      this.db.exec("COMMIT");
      return result;
    } catch (e) {
      this.db.exec("ROLLBACK");
      throw e;
    }
  }
  invite() {
    const code = token();
    this.db
      .prepare("INSERT INTO invites VALUES(?,?)")
      .run(digest(code), this.now() + 900000);
    return code;
  }
  private limit(key: string, max: number) {
    const now = this.now();
    for (const [k, v] of this.attempts)
      if (v.end <= now) this.attempts.delete(k);
    const entry = this.attempts.get(key) ?? { end: now + 60000, count: 0 };
    this.attempts.set(key, entry);
    requireAccess(++entry.count <= max);
  }
  async enter(
    signup: boolean,
    input: Record<string, unknown>,
    previous: string,
  ) {
    this.limit("@loopback", 30);
    const { username, password, invitation } = input;
    requireAccess(
      typeof username === "string" &&
        /^[a-zA-Z0-9_]{3,32}$/.test(username) &&
        typeof password === "string" &&
        [...password].length >= 15 &&
        Buffer.byteLength(password) <= 256 &&
        Buffer.from(password).toString() === password,
    );
    const name = username.toLowerCase();
    this.limit(name, 6);
    requireAccess(this.busy < 2);
    this.busy++;
    try {
      let id = randomUUID() as string,
        encoded: string,
        code = "";
      if (signup) {
        requireAccess(typeof invitation === "string");
        code = digest(invitation);
        requireAccess(
          this.db
            .prepare("SELECT 1 FROM invites WHERE code=? AND expiry>?")
            .get(code, this.now()),
        );
        encoded = await hash(password, options);
      } else {
        const u = this.db
          .prepare("SELECT * FROM users WHERE name=? AND enabled=1")
          .get(name);
        encoded = u
          ? String(u.password)
          : await (this.dummy ??= hash(token(), options));
        requireAccess((await verify(encoded, password)) && u);
        id = String(u.id);
      }
      const raw = token();
      return this.transaction(() => {
        const now = this.now();
        if (signup) {
          requireAccess(
            this.db
              .prepare("DELETE FROM invites WHERE code=? AND expiry>?")
              .run(code, now).changes === 1,
          );
          this.db
            .prepare("INSERT INTO users(id,name,password) VALUES(?,?,?)")
            .run(id, name, encoded);
          this.db
            .prepare("INSERT INTO accounts(id,owner) VALUES(?,?)")
            .run(randomUUID(), id);
        } else
          requireAccess(
            this.db
              .prepare(
                "SELECT 1 FROM users WHERE id=? AND password=? AND enabled=1",
              )
              .get(id, encoded),
          );
        this.db
          .prepare("DELETE FROM sessions WHERE sid=? OR seen<=? OR created<=?")
          .run(digest(previous), now - idle, now - lifetime);
        this.db
          .prepare("INSERT INTO sessions VALUES(?,?,?,?)")
          .run(digest(raw), id, now, now);
        return raw;
      });
    } finally {
      this.busy--;
    }
  }
  owner(sid: string, touch = false): Owner {
    const now = this.now();
    const row = this.db
      .prepare(
        `SELECT a.id AS account,u.id AS user,u.name FROM sessions s JOIN users u ON u.id=s.user JOIN accounts a ON a.owner=u.id
 WHERE s.sid=? AND u.enabled=1 AND s.created>? AND s.seen>? AND s.seen<=?`,
      )
      .get(sid, now - lifetime, now - idle, now);
    requireAccess(row);
    if (touch)
      this.db.prepare("UPDATE sessions SET seen=? WHERE sid=?").run(now, sid);
    return {
      account: String(row.account),
      user: String(row.user),
      name: String(row.name),
      sid,
    };
  }
  logout(sid: string) {
    this.db.prepare("DELETE FROM sessions WHERE sid=?").run(sid);
  }
}
