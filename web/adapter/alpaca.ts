import { WebSocket } from "ws";
import {
  tickers,
  supported,
  mergeBars,
  type Data,
  type Candle,
  type Update,
  type MarketProvider,
  type Status,
  type Ticker,
} from "./market";
import {
  object,
  event,
  readJson,
  history,
  snapshot,
  AccessError,
  RateError,
} from "./alpaca-wire";

type Sink = (u: Update) => void;
class Book {
  listeners = new Set<Sink>();
  data: Data = {};
  dirty: Data = {};
  next = 0;
  history: Update["history"] = "connecting";
  loading = false;
  // Snapshot requests may finish after an updated bar or a correction.
  duringRefresh: Candle[] = [];
  corrected = false;
  send(update: Update) {
    for (const listener of this.listeners) listener(update);
  }
  apply(update: Data) {
    if (
      update.trade &&
      (!this.data.trade || update.trade.at >= this.data.trade.at)
    )
      this.dirty.trade = this.data.trade = update.trade;
    if (
      update.quote &&
      (!this.data.quote || update.quote.at >= this.data.quote.at)
    )
      this.dirty.quote = this.data.quote = update.quote;
    if (update.previous !== undefined)
      this.dirty.previous = this.data.previous = update.previous;
    if (update.bars) {
      this.data.bars = mergeBars(this.data.bars ?? [], update.bars);
      this.dirty.bars = mergeBars(this.dirty.bars ?? [], update.bars);
    }
  }
}
export const backoff = (attempt: number) =>
  Math.min(60000, 1000 * 2 ** attempt);
export function alpaca(
  env: Record<string, string | undefined>,
  request = fetch,
  dial = () =>
    new WebSocket("wss://stream.data.alpaca.markets/v2/iex", {
      maxPayload: 262144,
      handshakeTimeout: 8000,
      perMessageDeflate: false,
    }),
): MarketProvider {
  const key = env.ALPACA_API_KEY_ID,
    secret = env.ALPACA_API_SECRET_KEY;
  if (
    !key ||
    !secret ||
    !/^[!-~]{1,256}$/.test(key) ||
    !/^[!-~]{1,256}$/.test(secret)
  )
    return {
      watch(_, send) {
        send({ status: "unconfigured" });
        return () => {};
      },
    };
  const headers = { "APCA-API-KEY-ID": key, "APCA-API-SECRET-KEY": secret };
  const books = new Map(tickers.map((t) => [t, new Book()]));
  const shutdown = new AbortController();
  const observers = new Set<(t: Ticker) => void>();
  const streamQuotes = new Map<Ticker, NonNullable<Data["quote"]>>();
  let socket: WebSocket | undefined,
    status: Status = "connecting",
    attempts = 0,
    retry = 0,
    restPause = 0;
  let interval: ReturnType<typeof setInterval> | undefined,
    idle = 0;
  function announce(next: Status) {
    status = next;
    for (const b of books.values()) b.send({ status });
  }
  function connect() {
    streamQuotes.clear();
    const ws = (socket = dial());
    let alive = true,
      subscribed = false,
      authenticated = false;
    const deadline = setTimeout(() => ws.terminate(), 10000);
    const heartbeat = setInterval(() => {
      if (!alive) return ws.terminate();
      if (ws.readyState === WebSocket.OPEN) {
        alive = false;
        ws.ping();
      }
    }, 20000);
    ws.on("pong", () => {
      alive = true;
    });
    ws.on("error", () => ws.terminate());
    ws.on("close", () => {
      clearTimeout(deadline);
      clearInterval(heartbeat);
      if (socket !== ws) return;
      socket = undefined;
      if (status === "access denied") return;
      if (status !== "limited") announce("reconnecting");
      retry = Date.now() + (status === "limited" ? 60000 : backoff(attempts++));
    });
    ws.on("message", (raw) => {
      if (ws !== socket || ws.readyState !== WebSocket.OPEN) return;
      try {
        const batch: unknown = JSON.parse(raw.toString());
        if (!Array.isArray(batch) || batch.length > 2048) throw Error();
        for (const item of batch) {
          const m = object(item);
          if (m.T === "error") {
            if ([401, 402, 409].includes(Number(m.code)))
              announce("access denied");
            else if ([405, 406, 429].includes(Number(m.code)))
              announce("limited");
            ws.terminate();
            return;
          }
          if (m.T === "success" && m.msg === "connected" && !authenticated) {
            ws.send(JSON.stringify({ action: "auth", key, secret }));
            continue;
          }
          if (m.T === "success" && m.msg === "authenticated") {
            authenticated = true;
            ws.send(
              JSON.stringify({
                action: "subscribe",
                quotes: tickers,
                trades: tickers,
                bars: tickers,
                updatedBars: tickers,
              }),
            );
            continue;
          }
          if (m.T === "subscription" && authenticated) {
            for (const field of ["quotes", "trades", "bars", "updatedBars"]) {
              const list = m[field];
              if (
                !Array.isArray(list) ||
                list.length !== tickers.length ||
                !tickers.every((t) => list.includes(t))
              )
                throw Error();
            }
            clearTimeout(deadline);
            subscribed = true;
            attempts = 0;
            announce("streaming");
            continue;
          }
          if (!subscribed || !supported(m.S)) throw Error();
          const b = books.get(m.S)!;
          if (m.T === "c" || m.T === "x") {
            // Without a complete tape, invalidate until another trade or fresh snapshot.
            b.data.trade = b.dirty.trade = null;
            b.corrected = true;
            continue;
          }
          const update = event(m);
          if (update.quote) {
            const prior = streamQuotes.get(m.S);
            if (!prior || prior.at <= update.quote.at) {
              streamQuotes.set(m.S, update.quote);
              for (const send of observers) send(m.S);
            }
          }
          if (b.loading && update.bars)
            b.duringRefresh = mergeBars(b.duringRefresh, update.bars);
          b.apply(update);
        }
      } catch {
        ws.terminate();
      }
    });
  }
  async function refresh(t: Ticker, b: Book) {
    b.loading = true;
    b.corrected = false;
    b.duringRefresh = [];
    const get = async (path: string) =>
      readJson(
        await request(
          "https://data.alpaca.markets/v2/stocks/" + t + "/" + path,
          {
            headers,
            redirect: "error",
            signal: AbortSignal.any([
              shutdown.signal,
              AbortSignal.timeout(8000),
            ]),
          },
        ),
      );
    const start = new Date(Date.now() - 7 * 86400000).toISOString();
    const results = await Promise.allSettled([
      get(
        "bars?feed=iex&timeframe=1Min&limit=600&sort=desc&adjustment=raw&start=" +
          encodeURIComponent(start),
      ).then((v) =>
        b.apply({ bars: mergeBars(history(t, v), b.duringRefresh) }),
      ),
      get("snapshot?feed=iex")
        .then((v) => {
          const data = snapshot(t, v);
          if (b.corrected) delete data.trade;
          b.apply(data);
        })
        .catch((err) => {
          b.apply({ previous: null });
          throw err;
        }),
    ]);
    b.history = "ready";
    for (const result of results)
      if (result.status === "rejected") {
        if (result.reason instanceof AccessError) {
          b.history = "access denied";
          restPause = Infinity;
          break;
        }
        if (result.reason instanceof RateError) {
          b.history = "limited";
          restPause = Math.max(restPause, Date.now() + 60000);
        } else if (b.history === "ready") b.history = "offline";
      }
    b.loading = false;
    b.next = Date.now() + 60000;
    b.send({ history: b.history, ...b.dirty });
    b.dirty = {};
  }
  function disconnect() {
    clearInterval(interval);
    interval = undefined;
    const old = socket;
    socket = undefined;
    old?.terminate();
    if (status === "streaming") status = "connecting";
  }
  function tick() {
    const now = Date.now();
    if (![...books.values()].some((b) => b.listeners.size)) {
      if (now - idle > 3000) {
        disconnect();
      }
      return;
    }
    if (!socket && now >= retry && status !== "access denied") connect();
    for (const [t, b] of books) {
      if (!b.listeners.size) continue;
      if (!b.loading && now >= b.next && now >= restPause) void refresh(t, b);
      if (
        (!b.loading || b.history !== "connecting") &&
        Object.keys(b.dirty).length
      ) {
        b.send(b.dirty);
        b.dirty = {};
      }
    }
  }
  return {
    observe(send) {
      observers.add(send);
      return () => {
        observers.delete(send);
      };
    },
    reference(t) {
      const book = books.get(t)!;
      return {
        quote: streamQuotes.get(t) ?? null,
        connected:
          status === "streaming" && socket?.readyState === WebSocket.OPEN,
        previous:
          book.history === "ready" && Date.now() < book.next
            ? book.data.previous
            : null,
      };
    },
    close() {
      for (const b of books.values()) b.listeners.clear();
      shutdown.abort();
      disconnect();
    },
    watch(t, send) {
      if (shutdown.signal.aborted) return () => {};
      const b = books.get(t)!;
      b.listeners.add(send);
      send({
        ...b.data,
        status,
        history:
          restPause > Date.now()
            ? restPause === Infinity
              ? "access denied"
              : "limited"
            : b.history,
      });
      interval ??= setInterval(tick, 150).unref();
      return () => {
        b.listeners.delete(send);
        idle = Date.now();
      };
    },
  };
}
