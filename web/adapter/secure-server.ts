import { createServer } from "node:https";
import { X509Certificate } from "node:crypto";
import type { IncomingMessage } from "node:http";
import type { TLSSocket } from "node:tls";
import { WebSocketServer, type WebSocket } from "ws";
import { Identity, token, digest, requireAccess, type Owner } from "./identity";
import { Execution, model } from "./execution";
import { tickers, type Ticker } from "./market";
import { PaperAccount } from "./paper";
import { bindPaper } from "./paper-sockets";
import { supported, type MarketProvider } from "./market";

export const host = "chronos.localhost";
const cookie = "__Host-chronos";
function session(req: IncomingMessage) {
  const entries =
    req.headers.cookie
      ?.split(/; */)
      .filter((v) => v.startsWith(cookie + "=")) ?? [];
  requireAccess(entries.length <= 1);
  return entries[0]?.slice(cookie.length + 1) ?? "";
}
const attrs = "; Path=/; Secure; HttpOnly; SameSite=Strict";
const csrf = (raw: string) => digest("csrf/" + raw);
async function body(req: IncomingMessage) {
  requireAccess(
    req.headers["content-type"] === "application/json" &&
      !req.headers["transfer-encoding"] &&
      Number(req.headers["content-length"]) <= 2048,
  );
  let data = "";
  req.setEncoding("utf8");
  for await (const part of req) data += part;
  const input = JSON.parse(data);
  requireAccess(input && typeof input === "object" && !Array.isArray(input));
  return input;
}

export function secureServer(
  auth: Identity,
  provider: MarketProvider,
  tls: { key: Buffer; cert: Buffer },
  assets: Map<string, { type: string; data: string }>,
  source: "Alpaca IEX" | "Synthetic fixture" = "Alpaca IEX",
  config = model(),
) {
  const cert = new X509Certificate(tls.cert);
  requireAccess(
    cert.checkHost(host, { wildcards: false }) === host &&
      Date.parse(cert.validFrom) <= Date.now() &&
      Date.now() < Date.parse(cert.validTo),
  );
  const sockets = new Map<WebSocket, Owner>();
  const tickets = new Map<
    string,
    { sid: string; path: string; expiry: number }
  >();
  const books = new Map<string, PaperAccount | Execution>();
  const advanced = auth.version === 14;
  const reference = (t: Ticker) =>
    provider.reference?.(t) ?? { connected: false, quote: null };
  function load(account: string) {
    const b = new Execution(auth, account, reference, source, config);
    books.set(account, b);
    return b;
  }
  if (advanced)
    auth.transaction(() => {
      for (const row of auth.db.prepare("SELECT id FROM accounts").all())
        load(String(row.id));
    });
  const stops: (() => void)[] = [];
  function evaluate(t?: Ticker) {
    for (const b of books.values())
      if (b instanceof Execution) {
        try {
          if (t) b.observe(t);
          else b.expire();
        } catch {
          /* Disabled owners cannot execute. Failed writers latch closed. */
        }
      }
  }

  function authorize(owner: Owner, active = false) {
    const current = auth.owner(owner.sid, active);
    requireAccess(
      current.account === owner.account && current.user === owner.user,
    );
    return current.account;
  }
  function sweep() {
    for (const [id, t] of tickets)
      if (t.expiry <= auth.now()) tickets.delete(id);
    for (const [ws, o] of sockets)
      try {
        authorize(o);
      } catch {
        ws.terminate();
      }
  }
  let start = 0,
    hits = 0;
  function check(req: IncomingMessage) {
    const socket = req.socket as TLSSocket;
    const authority = host + ":" + socket.localPort;
    requireAccess(
      socket.remoteAddress === "127.0.0.1" &&
        socket.servername === host &&
        req.headers.host === authority &&
        req.headersDistinct.host?.length === 1,
    );
    if (
      req.method !== "GET" ||
      req.headers.upgrade ||
      req.headers.origin !== undefined
    )
      requireAccess(req.headers.origin === "https://" + authority);
    // Chrome may classify opening a link as cross-site, even on reload.
    // Only the fixed, session-independent HTML shell is a navigation target.
    const site = req.headers["sec-fetch-site"];
    const openShell =
      site === "cross-site" &&
      req.method === "GET" &&
      req.url === "/" &&
      req.headers.origin === undefined &&
      req.headers.upgrade === undefined &&
      req.headers["sec-fetch-mode"] === "navigate" &&
      req.headers["sec-fetch-dest"] === "document" &&
      req.headers["sec-fetch-user"] === "?1";
    requireAccess(
      !site || site === "same-origin" || site === "none" || openShell,
    );
    if (Date.now() - start >= 1000) {
      start = Date.now();
      hits = 0;
    }
    requireAccess(++hits <= 80);
  }
  const server = createServer(
    {
      ...tls,
      minVersion: "TLSv1.2",
      maxHeaderSize: 8192,
      requestTimeout: 10000,
      headersTimeout: 5000,
      handshakeTimeout: 5000,
    },
    async (req, res) => {
      res.setHeader("Cache-Control", "no-store");
      res.setHeader("X-Content-Type-Options", "nosniff");
      res.setHeader("Referrer-Policy", "no-referrer");
      res.setHeader(
        "Content-Security-Policy",
        "default-src 'none'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src data:; connect-src 'self' wss://" +
          host +
          ":" +
          req.socket.localPort +
          "; frame-ancestors 'none'; base-uri 'none'; form-action 'self'",
      );
      const reply = (obj: unknown) => {
        res.setHeader("Content-Type", "application/json");
        res.end(JSON.stringify(obj));
      };
      try {
        check(req);
        const path = req.url ?? "";
        const file = assets.get(path);
        if (file && req.method === "GET") {
          if (path === "/")
            res.setHeader("Cross-Origin-Opener-Policy", "same-origin");
          res.setHeader("Content-Type", file.type);
          res.end(file.data);
          return;
        }
        const raw = session(req),
          sid = digest(raw);
        if (req.method === "GET" && path === "/session") {
          let name = "";
          try {
            name = auth.owner(sid).name;
          } catch {
            /* anonymous bootstrap */
          }
          if (name)
            return reply({
              name,
              csrf: csrf(raw),
              cache: digest("cache/" + raw),
            });
          const previous = req.headers.cookie
            ?.split(/; */)
            .find((v) => /^__Host-entry=[\w-]{43}$/.test(v));
          const nonce = previous?.slice("__Host-entry=".length) ?? token();
          res.setHeader(
            "Set-Cookie",
            "__Host-entry=" + nonce + attrs + "; Max-Age=600",
          );
          return reply({ csrf: nonce });
        }
        requireAccess(req.method === "POST");
        const input = await body(req);
        const proof = req.headers["x-csrf"];
        if (path === "/signup" || path === "/login") {
          requireAccess(
            typeof proof === "string" &&
              /^[\w-]{43}$/.test(proof) &&
              req.headers.cookie
                ?.split(/; */)
                .includes("__Host-entry=" + proof),
          );
          const next = await auth.enter(path === "/signup", input, raw);
          sweep();
          res.setHeader("Set-Cookie", [
            cookie + "=" + next + attrs,
            "__Host-entry=" + attrs + "; Max-Age=0",
          ]);
          return reply({ ok: true });
        }
        requireAccess(raw && proof === csrf(raw));
        auth.owner(sid);
        if (path === "/logout") {
          auth.logout(sid);
          sweep();
          res.setHeader("Set-Cookie", cookie + "=" + attrs + "; Max-Age=0");
          return reply({ ok: true });
        }
        requireAccess(
          path === "/ticket" &&
            (input.path === "/paper" || input.path === "/market"),
        );
        sweep();
        requireAccess(tickets.size < 128);
        const id = token();
        tickets.set(digest(id), {
          sid,
          path: input.path,
          expiry: auth.now() + 15000,
        });
        reply({ ticket: id });
      } catch {
        res.statusCode = 403;
        reply({ error: "Request refused" });
      }
    },
  );
  if (advanced)
    server.once("listening", () => {
      evaluate();
      if (provider.observe) stops.push(provider.observe(evaluate));
      for (const t of tickers)
        stops.push(
          provider.watch(t, () => {
            if (!provider.observe) evaluate(t);
          }),
        );
    });
  server.maxConnections = 64;
  server.setTimeout(15000);
  const wss = new WebSocketServer({
    noServer: true,
    maxPayload: 512,
    perMessageDeflate: false,
    handleProtocols: () => "chronos",
  });
  server.on("upgrade", (req, socket, head) => {
    try {
      check(req);
      requireAccess(
        req.method === "GET" &&
          req.headers.origin === "https://" + host + ":" + req.socket.localPort,
      );
      const match = /^chronos, *([\w-]{43})$/.exec(
        req.headers["sec-websocket-protocol"] ?? "",
      );
      requireAccess(match);
      const key = digest(match[1]),
        ticket = tickets.get(key),
        sid = digest(session(req));
      requireAccess(
        ticket &&
          ticket.path === req.url &&
          ticket.sid === sid &&
          ticket.expiry > auth.now(),
      );
      tickets.delete(key);
      const owner = auth.owner(sid);
      requireAccess(
        sockets.size < 32 &&
          Array.from(sockets.values()).filter((o) => o.user === owner.user)
            .length < 8,
      );
      wss.handleUpgrade(req, socket, head, (ws) => {
        ws.on("error", () => ws.terminate());
        sockets.set(ws, owner);
        ws.once("close", () => {
          sockets.delete(ws);
          if (
            !advanced &&
            !Array.from(sockets.values()).some(
              (o) => o.account === owner.account,
            )
          )
            books.delete(owner.account);
        });
        try {
          const guard = (active = false) => authorize(owner, active);
          const account = guard();
          if (ticket.path === "/paper") {
            let book = books.get(account);
            if (!book) {
              book = auth.transaction(() => {
                guard();
                if (advanced) return load(account);
                return new PaperAccount(
                  { db: auth.db, account },
                  (t) =>
                    provider.reference?.(t) ?? {
                      connected: false,
                      quote: null,
                    },
                  source,
                  auth.now,
                );
              });
              books.set(account, book);
            }
            guard();
            bindPaper(ws, provider, book, guard);
          } else {
            const timeout = setTimeout(() => ws.terminate(), 5000);
            let stop: (() => void) | undefined;
            ws.once("close", () => {
              clearTimeout(timeout);
              stop?.();
            });
            ws.on("message", (raw, binary) => {
              try {
                guard();
                const ticker = raw.toString();
                requireAccess(!binary && !stop && supported(ticker));
                clearTimeout(timeout);
                stop = provider.watch(ticker, (update) => {
                  try {
                    guard();
                    const frame = JSON.stringify(update);
                    requireAccess(
                      ws.readyState === 1 &&
                        ws.bufferedAmount + Buffer.byteLength(frame) <= 262144,
                    );
                    ws.send(frame);
                  } catch {
                    ws.terminate();
                  }
                });
              } catch {
                ws.terminate();
              }
            });
          }
        } catch {
          ws.terminate();
        }
      });
    } catch {
      socket.destroy();
    }
  });
  const timer = setInterval(() => {
    sweep();
    if (advanced) evaluate();
  }, 500).unref();
  return {
    server,
    close() {
      clearInterval(timer);
      for (const stop of stops) stop();
      for (const ws of sockets.keys()) ws.terminate();
      wss.close();
      server.close();
      server.closeAllConnections();
      provider.close?.();
    },
  };
}
