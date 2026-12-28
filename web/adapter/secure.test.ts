import test from "node:test";
import assert from "node:assert/strict";
import { once } from "node:events";
import { request } from "node:https";
import { execFileSync } from "node:child_process";
import { mkdtempSync, readFileSync, unlinkSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { setTimeout as delay } from "node:timers/promises";
import { WebSocket } from "ws";
import { Identity, idle, token } from "./identity";
import { host, secureServer } from "./secure-server";
import { assets } from "./secure-assets";
import type { PaperView } from "./paper-model";

for (const version of [13, 14] as const)
  test(
    "v" +
      version +
      " HTTPS origin, CSRF, ticket replay, isolation across two accounts and revocation",
    async (t) => {
      let now = Date.parse("2026-12-21T18:00:00Z");
      const dir = mkdtempSync(join(tmpdir(), "chronos-tls-"));
      execFileSync(
        "openssl",
        [
          "req",
          "-x509",
          "-newkey",
          "rsa:2048",
          "-nodes",
          "-days",
          "1",
          "-subj",
          "/CN=" + host,
          "-addext",
          "subjectAltName=DNS:" + host,
          "-out",
          "cert",
          "-keyout",
          "key",
        ],
        { cwd: dir, stdio: "ignore" },
      );
      const cert = readFileSync(join(dir, "cert")),
        key = readFileSync(join(dir, "key"));
      unlinkSync(join(dir, "key"));
      // OpenSSL sets notBefore to the current second. Let the disposable
      // certificate age past the observed 1.229 s WSL step before TLS checks.
      await delay(1500);
      const auth = new Identity(":memory:", () => now, version);
      let ask = 100;
      let observe: ((t: "AAPL") => void) | undefined;
      const app = secureServer(
        auth,
        {
          observe(send) {
            observe = send;
            return () => {
              observe = undefined;
            };
          },
          watch: () => () => {},
          reference: () => ({
            connected: true,
            quote: { at: new Date(now).toISOString(), bid: ask - 1, ask },
          }),
        },
        { cert, key },
        await assets(),
        "Synthetic fixture",
        { bps: 0, fee: "0" },
      );
      t.after(() => {
        app.close();
        auth.db.close();
      });
      app.server.listen(0, "127.0.0.1");
      await once(app.server, "listening");
      const addr = app.server.address();
      assert.ok(
        addr && typeof addr === "object" && addr.address === "127.0.0.1",
      );
      const port = addr.port,
        authority = host + ":" + port,
        origin = "https://" + authority;
      function client() {
        let cookie = "",
          csrf = "";
        const call = (path: string, data?: object, headers = {}) =>
          new Promise<{
            status: number;
            proof: string;
            ticket: string;
            attributes: string;
          }>((resolve, reject) => {
            const payload = data ? JSON.stringify(data) : "";
            const req = request(
              {
                hostname: "127.0.0.1",
                servername: host,
                port,
                ca: cert,
                path,
                method: data ? "POST" : "GET",
                headers: {
                  Host: authority,
                  Origin: origin,
                  Cookie: cookie,
                  "Content-Type": "application/json",
                  "Content-Length": Buffer.byteLength(payload),
                  "X-CSRF": csrf,
                  ...headers,
                },
              },
              (res) => {
                let body = "";
                res.on("data", (b) => (body += b));
                res.on("end", () => {
                  const attributes = res.headers["set-cookie"]?.[0] ?? "";
                  if (attributes) cookie = attributes.split(";")[0];
                  const json = JSON.parse(body);
                  if (json.csrf) csrf = json.csrf;
                  resolve({
                    status: res.statusCode!,
                    proof: csrf,
                    ticket: json.ticket,
                    attributes,
                  });
                });
              },
            );
            req.on("error", reject);
            req.end(payload);
          });
        const ticket = async (path = "/paper") =>
          (await call("/ticket", { path })).ticket;
        const open = (id: string, path = "/paper", site = origin) => {
          const options = {
            ca: cert,
            servername: host,
            origin: site,
            headers: { Host: authority, Cookie: cookie },
            handshakeTimeout: 2500,
          };
          return new WebSocket(
            "wss://127.0.0.1:" + port + path,
            ["chronos", id],
            options,
          );
        };
        return { call, ticket, open };
      }
      const alice = client(),
        bob = client();
      const navigation = {
        "Sec-Fetch-Site": "cross-site",
        "Sec-Fetch-Mode": "navigate",
        "Sec-Fetch-Dest": "document",
        "Sec-Fetch-User": "?1",
      };
      async function documentRequest(path: string, headers = {}) {
        return new Promise<number>((resolve, reject) => {
          const req = request(
            {
              hostname: "127.0.0.1",
              servername: host,
              port,
              ca: cert,
              path,
              headers: { Host: authority, ...navigation, ...headers },
            },
            (res) => {
              res.resume();
              if (res.statusCode === 200) {
                assert.match(res.headers["content-type"] ?? "", /^text\/html/);
                assert.equal(res.headers["set-cookie"], undefined);
                assert.equal(
                  res.headers["cross-origin-opener-policy"],
                  "same-origin",
                );
              }
              resolve(res.statusCode!);
            },
          );
          req.on("error", reject);
          req.end();
        });
      }
      assert.equal(await documentRequest("/"), 200);
      for (const path of [
        "/session",
        "/client.js",
        "/terminal.css",
        "/paper",
        "/market",
        "/?next=/session",
      ]) {
        assert.equal(await documentRequest(path), 403);
      }
      for (const headers of [
        { "Sec-Fetch-User": "?0" },
        { "Sec-Fetch-Mode": "cors" },
        { "Sec-Fetch-Dest": "iframe" },
        { Origin: "https://evil.test" },
        { Host: "other.localhost:" + port },
      ])
        assert.equal(await documentRequest("/", headers), 403);
      assert.equal(
        (
          await alice.call("/session", undefined, {
            Host: "other.localhost:" + port,
          })
        ).status,
        403,
      );
      assert.equal(
        (
          await alice.call("/session", undefined, {
            Origin: "https://evil.test",
          })
        ).status,
        403,
      );
      assert.equal(
        (await alice.call("/ticket", { path: "/paper" })).status,
        403,
      );
      for (const [name, c] of [
        ["alice", alice],
        ["bob", bob],
      ] as const) {
        await c.call("/session");
        const signup = await c.call("/signup", {
          username: name,
          password: token(),
          invitation: auth.invite(),
        });
        assert.equal(signup.status, 200);
        assert.match(
          signup.attributes,
          /^__Host-chronos=.+; Path=\/; Secure; HttpOnly; SameSite=Strict$/,
        );
        await c.call("/session");
        assert.equal(
          (await c.call("/logout", {}, { "X-CSRF": "forged" })).status,
          403,
        );
        assert.equal((await c.call("/ticket", { path: "/ws" })).status, 403);
      }
      const refused = async (ws: WebSocket) => {
        await assert.rejects(once(ws, "open"));
      };
      const expired = await alice.ticket();
      now += 15000;
      await refused(alice.open(expired));
      const ticket = await alice.ticket();
      await refused(bob.open(ticket));
      await refused(alice.open(ticket, "/market"));
      await refused(alice.open(ticket, "/paper", "https://other.localhost"));
      const read = async (ws: WebSocket) =>
        JSON.parse(
          (
            await once(ws, "message", { signal: AbortSignal.timeout(3000) })
          )[0].toString(),
        ) as PaperView;
      const a = alice.open(ticket);
      assert.equal((await read(a)).count, 0);
      await refused(alice.open(ticket));
      const tid = await alice.ticket(),
        bid = await bob.ticket(),
        tab = alice.open(tid),
        b = bob.open(bid);
      // Wait for both initial frames before sending any orders.
      const initial = await Promise.all([read(tab), read(b)]);
      assert.deepEqual(
        initial.map((v) => v.count),
        [0, 0],
      );
      const order = {
        ticker: "AAPL",
        side: "buy",
        quantity: 1,
        id: "same-request",
      };
      const send = (ws: WebSocket, data: object) =>
        new Promise<PaperView>((resolve, reject) => {
          const deadline = setTimeout(
            () => reject(Error("No command reply")),
            3000,
          );
          function receive(frame: Buffer) {
            const view = JSON.parse(frame.toString()) as PaperView;
            if (!view.lookup && !view.result && !view.error) return;
            clearTimeout(deadline);
            ws.off("message", receive);
            resolve(view);
          }
          ws.on("message", receive);
          ws.send(JSON.stringify(data));
        });
      const observed = read(tab);
      assert.equal((await send(a, order)).cash, "99900000000");
      assert.equal((await observed).count, 1);
      assert.equal((await send(tab, order)).count, 1);
      const missing = await send(b, { lookup: order.id });
      assert.equal(missing.lookup, order.id);
      assert.equal(missing.result, undefined);
      assert.equal(missing.count, 0);
      assert.deepEqual(missing.positions, []);
      assert.ok((await send(b, { cancel: order.id })).error);
      assert.ok((await send(b, { ...order, owner: "alice" })).error);
      const own = await send(b, { ...order, quantity: 4 });
      assert.equal(own.history.length, 1);
      assert.equal(own.cash, "99600000000");
      assert.equal(own.positions[0].quantity, 4);
      assert.equal((await send(a, { lookup: order.id })).result?.quantity, 1);
      const closed = Promise.all([once(a, "close"), once(tab, "close")]);
      if (version === 14) {
        const r = await send(a, {
          ...order,
          id: "pending-id",
          kind: "limit",
          level: "90000000",
        });
        assert.equal(r.reserved, "90000000");
        const cancel = { id: "cancel-id", cancel: r.active![0].orderId };
        assert.ok((await send(b, cancel)).error);
        assert.equal(
          (await send(b, { lookup: "pending-id" })).result,
          undefined,
        );
        // The session is still valid, but the engine observed a later wall time.
        now += 2000;
        observe!("AAPL");
        now -= 1229;
        const deferred = await send(tab, cancel);
        assert.match(deferred.error ?? "", /Clock moved backward/);
        assert.equal(deferred.reason, "Waiting for clock recovery");
        assert.equal(deferred.count, r.count);
        assert.equal(deferred.reserved, r.reserved);
        assert.equal(deferred.result, undefined);
        now += 1229;
        assert.equal((await send(tab, cancel)).reserved, "0");
        assert.equal((await send(a, cancel)).result?.status, "canceled");
        const rest = await send(a, {
          ...order,
          id: "after-logout",
          kind: "limit",
          level: "88000000",
        });
        assert.equal(rest.active?.length, 1);
      }
      assert.equal((await alice.call("/logout", {})).status, 200);
      await closed;
      if (version === 14) {
        now += 1000;
        ask = 87;
        observe!("AAPL");
        observe!("AAPL");
        const last = auth.db
          .prepare(
            "SELECT data FROM executions WHERE data LIKE '%after-logout%' ORDER BY seq DESC",
          )
          .get();
        const record = JSON.parse(String(last?.data));
        assert.equal(record.rows[0].status, "filled");
        assert.equal(record.cash, "99813000000");
        assert.equal(
          (await send(b, { lookup: "after-logout" })).result,
          undefined,
        );
      }
      assert.equal((await send(b, { lookup: order.id })).result?.quantity, 4);
      const timeout = once(b, "close");
      now += idle;
      await timeout;
      assert.equal((await bob.call("/ticket", { path: "/paper" })).status, 403);
    },
  );
