import http from "node:http";
import net from "node:net";
import { homedir } from "node:os";
import { join } from "node:path";
import { PaperAccount } from "./paper";
import { paperSockets } from "./paper-sockets";
import { alpaca } from "./alpaca";
import { supported, type MarketProvider } from "./market";
import { pathToFileURL } from "node:url";
import { WebSocket, WebSocketServer } from "ws";
import { ExchangeConnection } from "./connection";
import { loadRecovery, type Recovery, type Notice } from "./recovery";
import { I64_MAX, symbol, uint } from "./protocol";

const MAX_CLIENTS = 8;
const MAX_WS_BUFFER = 65536;
const MAX_COMMAND_IDS = 1024;
function port(value: string | undefined, fallback: number): number {
  const n = value === undefined ? fallback : Number(value);
  if (!Number.isInteger(n) || n < 1 || n > 65535)
    throw new Error("invalid port");
  return n;
}
function plain(value: unknown): Record<string, unknown> {
  if (!value || typeof value !== "object" || Array.isArray(value))
    throw new Error("expected object");
  return value as Record<string, unknown>;
}
function durableSession(
  ws: WebSocket,
  port: number,
  session: Recovery,
  send: (n: Notice) => void,
) {
  let authorized = false,
    closed = false;
  let pair:
    { orders: ExchangeConnection; feed: ExchangeConnection } | undefined;
  const timeout = setTimeout(() => {
    if (!authorized) ws.terminate();
  }, 60000);
  function disconnect() {
    const previous = pair;
    pair = undefined;
    previous?.orders.stop();
    previous?.feed.stop();
    if (authorized) session.resetTransport();
  }
  function connect() {
    if (pair || closed || !authorized) throw Error("invalid reconnect");
    const emit = (msg: Notice) => {
      if (!pair || closed) return;
      if (msg.type === "connection.status" && msg.state === "disconnected") {
        disconnect();
        send({ type: "recovery.offline" });
        return;
      }
      session.market(msg);
      send(msg);
    };
    pair = {
      orders: new ExchangeConnection(port, "private", emit, session),
      feed: new ExchangeConnection(port, "public", emit, session),
    };
    session.restore(send);
    pair.orders.start();
    pair.feed.start();
  }
  const stop = () => {
    if (closed) return;
    closed = true;
    clearTimeout(timeout);
    disconnect();
    if (authorized) session.release();
  };
  ws.once("error", stop);
  ws.once("close", stop);
  send({ type: "recovery.login" });
  ws.on("message", (data, binary) => {
    if (closed) return;
    let browserId: string | undefined;
    try {
      if (binary) throw Error();
      const c = plain(JSON.parse(data.toString()));
      if (!authorized) {
        if (c.type !== "login" || !session.acquire(c.code)) {
          ws.close(1008, "Operator login refused");
          return;
        }
        authorized = true;
        clearTimeout(timeout);
        connect();
        return;
      }
      if (c.type === "reconnect") {
        connect();
        return;
      }
      if (!pair) throw Error();
      if (c.type === "report.received") {
        pair.orders.receipt(uint(c.sequence));
        return;
      }
      if (c.type === "subscribe") {
        pair.feed.subscribe(symbol(c.symbol));
        return;
      }
      if (c.type === "unsubscribe") {
        pair.feed.unsubscribe(symbol(c.symbol));
        return;
      }
      if (
        typeof c.browserId !== "string" ||
        !/^[A-Za-z0-9_-]{1,64}$/.test(c.browserId)
      )
        throw Error();
      browserId = c.browserId;
      const clientOrderId = uint(c.clientOrderId).toString();
      if (c.type === "order.cancel")
        pair.orders.durableOrder({ type: c.type, browserId, clientOrderId });
      else if (
        c.type === "order.submit" &&
        (c.side === "buy" || c.side === "sell") &&
        (c.orderType === "market" || c.orderType === "limit")
      ) {
        pair.orders.durableOrder({
          type: c.type,
          browserId,
          clientOrderId,
          side: c.side,
          orderType: c.orderType,
          symbol: symbol(c.symbol),
          price: uint(c.price, I64_MAX).toString(),
          quantity: uint(c.quantity).toString(),
        });
      } else throw Error();
    } catch {
      if (browserId)
        send({
          type: "command.error",
          browserId,
          message: "Request refused locally. Check session and order fields.",
        });
      else if (authorized) {
        disconnect();
        send({ type: "recovery.offline" });
      } else ws.close(1008);
    }
  });
}
export function createAdapter(
  gatewayPort: number,
  allowedOrigin: string,
  recovery?: Recovery,
  provider: MarketProvider = alpaca({}),
  account?: PaperAccount,
) {
  let checking: Promise<boolean> | undefined;
  const server = http.createServer(async (req, res) => {
    if (req.method === "GET" && req.url === "/health") {
      // Never log in or send protocol bytes during a health check.
      checking ??= new Promise<boolean>((resolve) => {
        const probe = net.connect(gatewayPort, "127.0.0.1");
        const done = (ok: boolean) => {
          probe.destroy();
          resolve(ok);
        };
        probe.setTimeout(750, () => done(false));
        probe.once("connect", () => done(true));
        probe.once("error", () => done(false));
      }).finally(() => {
        checking = undefined;
      });
      const ok = await checking;
      res.writeHead(ok ? 200 : 503, {
        "Content-Type": "application/json",
        "Cache-Control": "no-store",
      });
      res.end(
        JSON.stringify({
          service: "chronos-adapter",
          status: ok ? "ready" : "degraded",
          gatewayTcp: ok,
        }),
      );
    } else {
      res.writeHead(404);
      res.end();
    }
  });
  const wss = new WebSocketServer({
    noServer: true,
    maxPayload: 8192,
    perMessageDeflate: false,
  });
  const market = new WebSocketServer({
    noServer: true,
    maxPayload: 32,
    perMessageDeflate: false,
  });
  market.on("connection", (ws) => {
    let stop: (() => void) | undefined;
    const timer = setTimeout(() => ws.terminate(), 5000);
    ws.on("error", () => ws.terminate());
    ws.once("close", () => {
      clearTimeout(timer);
      stop?.();
    });
    ws.on("message", (data, binary) => {
      const t = data.toString();
      if (binary || stop || !supported(t)) return ws.terminate();
      clearTimeout(timer);
      stop = provider.watch(t, (update) => {
        if (ws.readyState !== WebSocket.OPEN) return;
        const json = JSON.stringify(update);
        if (ws.bufferedAmount + Buffer.byteLength(json) > 262144)
          return ws.terminate();
        ws.send(json, (err) => {
          if (err) ws.terminate();
        });
      });
    });
  });
  const paper = paperSockets(provider, account);
  server.on("upgrade", (req, socket, head) => {
    const target =
      req.url === "/market" ? market : req.url === "/paper" ? paper : wss;
    const remote = req.socket.remoteAddress;
    if (
      (req.url !== "/ws" &&
        req.url !== "/market" &&
        (req.url !== "/paper" || !!recovery || !account)) ||
      req.headers.origin !== allowedOrigin ||
      (remote !== "127.0.0.1" &&
        remote !== "::1" &&
        remote !== "::ffff:127.0.0.1") ||
      target.clients.size >= MAX_CLIENTS
    ) {
      socket.destroy();
      return;
    }
    target.handleUpgrade(req, socket, head, (ws) =>
      target.emit("connection", ws, req),
    );
  });
  wss.on("connection", (ws) => {
    let closed = false;
    const commandIds = new Set<string>();
    const send = (message: Record<string, string | number | boolean>) => {
      if (closed || ws.readyState !== WebSocket.OPEN) return;
      const payload = JSON.stringify(message);
      if (ws.bufferedAmount + Buffer.byteLength(payload) > MAX_WS_BUFFER) {
        ws.terminate();
        return;
      }
      ws.send(payload, (error) => {
        if (error) ws.terminate();
      });
    };
    if (recovery) {
      durableSession(ws, gatewayPort, recovery, send);
      return;
    }
    const privateFlow = new ExchangeConnection(gatewayPort, "private", send);
    const publicFlow = new ExchangeConnection(gatewayPort, "public", send);
    privateFlow.start();
    publicFlow.start();
    ws.on("message", (data, binary) => {
      let browserId: string | undefined;
      try {
        if (binary)
          throw new Error("binary browser messages are not supported");
        const command = plain(JSON.parse(data.toString()));
        if (
          typeof command.browserId === "string" &&
          /^[A-Za-z0-9_-]{1,64}$/.test(command.browserId)
        )
          browserId = command.browserId;
        if (command.type === "subscribe") {
          publicFlow.subscribe(symbol(command.symbol));
          return;
        }
        if (command.type === "unsubscribe") {
          publicFlow.unsubscribe(symbol(command.symbol));
          return;
        }
        if (command.type !== "order.submit" && command.type !== "order.cancel")
          throw new Error("unknown command");
        if (
          typeof command.browserId !== "string" ||
          !/^[A-Za-z0-9_-]{1,64}$/.test(command.browserId) ||
          commandIds.has(command.browserId) ||
          commandIds.size >= MAX_COMMAND_IDS
        )
          throw new Error("invalid or duplicate browser ID");
        const orderId = uint(command.clientOrderId);
        if (command.type === "order.cancel") {
          privateFlow.cancel(command.browserId, orderId);
        } else {
          if (command.side !== "buy" && command.side !== "sell")
            throw new Error("invalid side");
          if (command.orderType !== "limit" && command.orderType !== "market")
            throw new Error("invalid order type");
          const price = uint(command.price, I64_MAX),
            quantity = uint(command.quantity);
          privateFlow.submit(
            command.browserId,
            orderId,
            symbol(command.symbol),
            command.side,
            command.orderType,
            price,
            quantity,
          );
        }
        commandIds.add(command.browserId);
      } catch (error) {
        send({
          type: "command.error",
          message: error instanceof Error ? error.message : "invalid command",
          ...(browserId ? { browserId } : {}),
        });
      }
    });
    const stop = () => {
      if (closed) return;
      closed = true;
      privateFlow.stop();
      publicFlow.stop();
    };
    ws.on("error", stop);
    ws.on("close", stop);
  });
  return {
    server,
    wss,
    close: () => {
      for (const client of paper.clients) client.terminate();
      paper.close();
      account?.close();
      provider.close?.();
      for (const client of market.clients) client.terminate();
      market.close();
      for (const client of wss.clients) client.terminate();
      wss.close();
      server.close();
    },
  };
}

if (
  process.argv[1] &&
  import.meta.url === pathToFileURL(process.argv[1]).href
) {
  const gatewayPort = port(process.env.CHRONOS_GATEWAY_PORT, 8088);
  const adapterPort = port(process.env.CHRONOS_ADAPTER_PORT, 8090);
  const origin = process.env.CHRONOS_WEB_ORIGIN ?? "http://127.0.0.1:3000";
  const recovery = loadRecovery(process.env);
  const provider = alpaca(process.env);
  const account = recovery
    ? undefined
    : new PaperAccount(
        process.env.CHRONOS_PAPER_PATH ??
          join(homedir(), ".local", "share", "chronos", "paper-v1.sqlite"),
        (t) => provider.reference?.(t) ?? { connected: false, quote: null },
      );
  const adapter = createAdapter(
    gatewayPort,
    origin,
    recovery,
    provider,
    account,
  );
  adapter.server.listen(adapterPort, "127.0.0.1", () =>
    console.log(`Chronos adapter: 127.0.0.1:${adapterPort}`),
  );
  const stop = () => adapter.close();
  process.once("SIGINT", stop);
  process.once("SIGTERM", stop);
}
