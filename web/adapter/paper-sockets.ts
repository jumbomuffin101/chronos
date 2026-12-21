import { WebSocketServer, WebSocket } from "ws";
import { supported, tickers, type MarketProvider, type Ticker } from "./market";
import type { PaperAccount } from "./paper";
import { parseOrder, type PaperView } from "./paper-model";

export function paperSockets(provider: MarketProvider, account?: PaperAccount) {
  const server = new WebSocketServer({
    noServer: true,
    maxPayload: 512,
    perMessageDeflate: false,
  });
  server.on("connection", (ws) => {
    if (!account) return ws.terminate();
    let ticker: Ticker = "AAPL",
      last = "",
      count = 0;
    const stop = tickers.map((t) => provider.watch(t, () => {}));
    const send = (extra: Partial<PaperView> = {}) => {
      if (ws.readyState !== WebSocket.OPEN) return;
      let payload;
      try {
        payload = JSON.stringify({ ...account.view(ticker), ...extra });
      } catch {
        payload = JSON.stringify({ locked: true });
      }
      if (payload === last && !Object.keys(extra).length) return;
      if (ws.bufferedAmount + Buffer.byteLength(payload) > 131072)
        return ws.terminate();
      ws.send(payload);
      last = payload;
    };
    send();
    const timer = setInterval(() => {
      count = 0;
      send();
    }, 500);
    ws.on("error", () => ws.terminate());
    ws.on("close", () => {
      clearInterval(timer);
      for (const off of stop) off();
    });
    ws.on("message", (raw, binary) => {
      if (binary || ++count > 12) return ws.terminate();
      try {
        const command = JSON.parse(raw.toString());
        if (supported(command)) {
          ticker = command;
          send();
          return;
        }
        if (
          typeof command?.lookup === "string" &&
          command.lookup.length <= 64
        ) {
          send({
            lookup: command.lookup,
            result: account.lookup(command.lookup),
          });
          return;
        }
        const order = parseOrder(command);
        if (order.ticker !== ticker) throw Error();
        send({ result: account.submit(order) });
      } catch {
        send({
          error: "Request refused. Verify ticker, quantity and request ID.",
        });
      }
    });
  });
  return server;
}
