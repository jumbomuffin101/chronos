"use client";
import { useConnection } from "./connection-context";
import { useEffect, useMemo, useRef, useState } from "react";
import type { UTCTimestamp, Time } from "lightweight-charts";
import { eastern } from "../adapter/paper-model";
import {
  groupBars,
  mergeBars,
  stale,
  supported,
  tickers,
  type Candle,
  type Ticker,
  type Update,
} from "../adapter/market";

const money = (n?: number | null) =>
  n == null
    ? "—"
    : "$" +
      n.toLocaleString("en-US", {
        minimumFractionDigits: 2,
        maximumFractionDigits: 6,
      });
const when = (at?: string) => (at ? eastern(at) : "—");
function Candles({ bars }: { bars: Candle[] }) {
  const host = useRef<HTMLDivElement>(null);
  const paint = useRef<(bars: Candle[]) => void>(() => {});
  useEffect(() => {
    const el = host.current!;
    let disposed = false,
      cleanup: (() => void) | undefined;
    let pending: Candle[] = [];
    paint.current = (data) => {
      pending = data;
    };
    void import("lightweight-charts").then(
      ({ createChart, CandlestickSeries, HistogramSeries, ColorType }) => {
        if (disposed) return;
        const chart = createChart(el, {
          autoSize: true,
          layout: {
            background: { type: ColorType.Solid, color: "transparent" },
            textColor: "#a4b6c3",
          },
          grid: {
            vertLines: { color: "#87b2ab09" },
            horzLines: { color: "#87b2ab15" },
          },
          localization: {
            timeFormatter: (time: Time) => eastern(Number(time) * 1000),
          },
          crosshair: {
            vertLine: { color: "#55c8b8", labelBackgroundColor: "#195950" },
            horzLine: { color: "#55c8b8", labelBackgroundColor: "#195950" },
          },
          timeScale: {
            lockVisibleTimeRangeOnResize: true,
            timeVisible: true,
            borderColor: "#233a3c",
            tickMarkFormatter: (time: Time) =>
              eastern(Number(time) * 1000, true),
          },
          rightPriceScale: { borderColor: "#30414d" },
        });
        const upColor = "#49d7bb",
          downColor = "#fa587d";
        const series = chart.addSeries(CandlestickSeries, {
          upColor,
          downColor,
          wickUpColor: upColor,
          wickDownColor: downColor,
          borderVisible: false,
        });
        series
          .priceScale()
          .applyOptions({ scaleMargins: { top: 0.08, bottom: 0.27 } });
        const volume = chart.addSeries(HistogramSeries, {
          priceScaleId: "",
          priceLineVisible: false,
          lastValueVisible: false,
          priceFormat: { type: "volume" },
        });
        volume
          .priceScale()
          .applyOptions({ scaleMargins: { top: 0.8, bottom: 0 } });
        let initial = true;
        paint.current = (data) => {
          series.setData(
            data.map((b) => ({ ...b, time: b.time as UTCTimestamp })),
          );
          volume.setData(
            data.map((b) => ({
              time: b.time as UTCTimestamp,
              value: b.volume,
              color: (b.close >= b.open ? upColor : downColor) + "88",
            })),
          );
          if (initial) {
            chart.timeScale().setVisibleLogicalRange({
              from: Math.max(
                0,
                data.length - Math.min(85, Math.floor(el.clientWidth / 9)),
              ),
              to: data.length + 2,
            });
            initial = false;
          }
        };
        paint.current(pending);
        cleanup = () => chart.remove();
      },
    );
    return () => {
      disposed = true;
      cleanup?.();
    };
  }, []);
  useEffect(() => {
    paint.current(bars);
  }, [bars]);
  return (
    <div
      className="candles"
      ref={host}
      role="region"
      aria-label="IEX OHLC candles and share volume in Eastern time"
    />
  );
}
function Tape({ ticker, paper }: { ticker: Ticker; paper: boolean }) {
  const { connectSocket } = useConnection();
  const [feed, setFeed] = useState<Update>({ status: "connecting" });
  const [now, setNow] = useState(0);
  const [interval, setIntervalMinutes] = useState<1 | 5 | 15>(paper ? 1 : 5);
  useEffect(() => {
    let disposed = false,
      timer: ReturnType<typeof setTimeout>,
      ws: WebSocket,
      attempt = 0;
    const clock = setInterval(() => setNow(Date.now()), 2000);
    async function connect() {
      try {
        ws = await connectSocket("/market");
      } catch {
        if (!disposed) timer = setTimeout(connect, 3000);
        return;
      }
      if (disposed) {
        ws.close();
        return;
      }
      ws.onopen = () => {
        if (!disposed) ws.send(ticker);
      };
      ws.onmessage = (e) => {
        if (disposed) return;
        const update = JSON.parse(e.data) as Update;
        attempt = 0;
        setNow(Date.now());
        setFeed((old) => ({
          ...old,
          ...update,
          bars: update.bars ? mergeBars(old.bars ?? [], update.bars) : old.bars,
        }));
      };
      ws.onclose = () => {
        if (disposed) return;
        setFeed((old) => ({ ...old, status: "offline" }));
        timer = setTimeout(connect, Math.min(30000, 1000 * 2 ** attempt++));
      };
    }
    connect();
    return () => {
      disposed = true;
      clearInterval(clock);
      clearTimeout(timer);
      ws?.close();
    };
  }, [ticker, connectSocket]);
  const bars = useMemo(
    () => groupBars(feed.bars ?? [], interval),
    [interval, feed.bars],
  );
  const last = bars.at(-1),
    trade = feed.trade,
    quote = feed.quote;
  const change = trade && feed.previous ? trade.price - feed.previous : null;
  const fresh = feed.status === "streaming";
  const unavailable = feed.status === "unconfigured";
  return (
    <>
      <div className="tape-row">
        <strong>{ticker}</strong>
        <b>{money(trade?.price)}</b>
        <span className={change === null ? "" : change >= 0 ? "buy" : "sell"}>
          {change === null
            ? "Change unavailable"
            : (change >= 0 ? "+" : "−") +
              money(Math.abs(change)) +
              " (" +
              (change >= 0 ? "+" : "") +
              ((change / feed.previous!) * 100).toFixed(2) +
              "%)"}{" "}
          vs prior close
        </span>
        <span
          className={fresh && !feed.fixture ? "live" : "warn"}
          role="status"
        >
          {feed.fixture
            ? paper
              ? "SYNTHETIC FIXTURE · REPLAY"
              : "SYNTHETIC FIXTURE · OFFLINE"
            : unavailable
              ? "Market data not connected"
              : "IEX · " + feed.status?.toUpperCase()}
        </span>
      </div>
      {unavailable ? (
        <p className="stock-note">
          Set both Alpaca keys in the root .env and restart the launcher.
          {paper
            ? "Paper orders require a current IEX quote. Exchange Simulation works independently."
            : "Simulated orders work independently."}
        </p>
      ) : (
        <>
          <div className="stock-info">
            <div>
              Bid <b>{money(quote?.bid)}</b> Ask <b>{money(quote?.ask)}</b>
              <small>
                {when(quote?.at)}{" "}
                {!(paper && feed.fixture) &&
                  (!fresh || stale(quote?.at, now)) &&
                  " · Quote stale or unavailable"}
              </small>
            </div>
            <div>
              Last trade <b>{money(trade?.price)}</b> ×{" "}
              {trade?.size.toLocaleString("en-US") ?? "—"}
              <small>
                {when(trade?.at)}{" "}
                {!(paper && feed.fixture) &&
                  (!fresh || stale(trade?.at, now)) &&
                  " · Trade stale or unavailable"}
              </small>
            </div>
            <div className="intervals">
              {([1, 5, 15] as const).map((i) => (
                <button
                  key={i}
                  aria-pressed={interval === i}
                  onClick={() => setIntervalMinutes(i)}
                >
                  {i}m
                </button>
              ))}
            </div>
          </div>
          {feed.history && feed.history !== "ready" && (
            <p className="stock-note">History · {feed.history}</p>
          )}
          {last ? (
            <>
              <div className="ohlc">
                {when(new Date(last.time * 1000).toISOString())} · O{" "}
                {money(last.open)} H {money(last.high)} L {money(last.low)} C{" "}
                {money(last.close)} · Vol {last.volume.toLocaleString("en-US")}
              </div>
              <Candles key={interval} bars={bars} />
              <p className="stock-note">
                ET · IEX only · USD · volume in shares · intervals may be
                partial ·{" "}
                <a
                  href="https://www.tradingview.com/"
                  target="_blank"
                  rel="noreferrer"
                >
                  TradingView
                </a>
              </p>
            </>
          ) : (
            <p className="stock-note">
              No candles available. The market may be closed.
            </p>
          )}
        </>
      )}
    </>
  );
}
export default function MarketPanel({
  selected,
  choose,
}: { selected?: Ticker; choose?: (t: Ticker) => void } = {}) {
  const [local, setLocal] = useState<Ticker>("AAPL"),
    [search, setSearch] = useState("");
  const ticker = selected ?? local,
    setTicker = choose ?? setLocal;
  const options = tickers.filter((t) => t.includes(search.toUpperCase()));
  return (
    <section className="panel stocks" aria-label="External market research">
      <div className="panel-head">
        <div>
          <h2>
            {selected ? "Market overview" : "Market research"}{" "}
            <small>Alpaca IEX</small>
          </h2>
          <p>
            {selected
              ? "US equities · IEX only, not consolidated · ET"
              : "Research only. The numeric simulation symbol stays independent."}
          </p>
        </div>
        <form
          onSubmit={(e) => {
            e.preventDefault();
            const code = search.toUpperCase();
            if (supported(code)) {
              setTicker(code);
              setSearch("");
            } else if (options.length === 1) {
              setTicker(options[0]);
              setSearch("");
            }
          }}
        >
          <input
            aria-label="Search ticker"
            placeholder="Search"
            type="search"
            maxLength={5}
            value={search}
            onChange={(e) => setSearch(e.target.value)}
          />
          {options.map((t) => (
            <button
              key={t}
              type="button"
              aria-pressed={ticker === t}
              onClick={() => {
                setTicker(t);
                setSearch("");
              }}
            >
              {t}
            </button>
          ))}
          {!options.length && <span>No match</span>}
        </form>
      </div>
      <Tape key={ticker} ticker={ticker} paper={!!selected} />
    </section>
  );
}
