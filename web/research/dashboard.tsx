import { useState, useEffect, Fragment } from "react";
import { Compare } from "./compare";
import {
  readReport,
  validate,
  pair,
  limit,
  type Pair,
  type Report,
} from "./validate";
import { Plot, points, usd, pct } from "./plots";

const icons = {
  chart: "M3 3v18h18M6 15l5-6 4 3 6-8",
  lock: "M5 10h14v11H5zM8 10V7a4 4 0 0 1 8 0v3M12 14v3",
  down: "M6 9l6 6 6-6",
  clock: "M12 2a10 10 0 1 1-.01 0M12 6v6l4 2",
  wallet: "M20 8H5a2 2 0 0 1 0-4h12v4M3 6v12a2 2 0 0 0 2 2h15V8M20 12h-5v4h5",
  fall: "M3 6l7 7 4-4 7 8m-6 0h6v-6",
  swap: "M3 7h17l-4-4M21 17H4l4 4",
  info: "M12 2a10 10 0 1 1-.01 0M12 11v6M12 7v.5",
  file: "M5 3h10l4 4v14H5zM9 12h6M9 16h4M14 3v5h5",
  check: "M3 12l6 6L21 5",
  compare: "M4 19V9h4v10zM11 19V4h4v15zM18 19v-6h3v6z",
  flask: "M9 3h6m-5 0v7L4 19q-1 2 2 2h12q3 0 2-2l-6-9V3M8 14h8",
};
function Icon({ name }: { name: keyof typeof icons }) {
  return (
    <svg
      aria-hidden="true"
      viewBox="0 0 24 24"
      width="18"
      height="18"
      fill="none"
      stroke="currentColor"
      strokeWidth="1.75"
      strokeLinecap="round"
      strokeLinejoin="round"
    >
      <path d={icons[name]} />
    </svg>
  );
}
function sign(s: string | null) {
  return s === null
    ? ""
    : s.startsWith("-")
      ? "red"
      : Number(s) > 0
        ? "green"
        : "";
}
function short(s: string) {
  return s.slice(0, 7) + "…" + s.slice(-6);
}
function Fills({ r }: { r: Report }) {
  const [selected, pick] = useState<number | null>(null);
  const rows = r.journal.filter((e) => e.fill);
  return (
    <section className="card ledger">
      <h2>
        <Icon name="swap" />
        Trade inspector <small>{rows.length} fills</small>
      </h2>
      {!rows.length ? (
        <p>No recorded executions in this experiment.</p>
      ) : (
        <table>
          <thead>
            <tr>
              {[
                "Time · UTC",
                "Symbol",
                "Side",
                "Qty",
                "Price",
                "Fee",
                "Slippage",
                "Position",
                "Realized Δ",
                "",
              ].map((v) => (
                <th key={v}>{v}</th>
              ))}
            </tr>
          </thead>
          <tbody>
            {rows.map((e, i) => {
              const f = e.fill!,
                open = i === selected,
                delta =
                  BigInt(e.portfolio.realized) -
                  BigInt(r.curve[e.sequence].realized);
              return (
                <Fragment key={e.order.id}>
                  <tr
                    className={open ? "active" : ""}
                    onClick={() => pick(open ? null : i)}
                  >
                    <td>
                      <button
                        aria-expanded={open}
                        aria-label={"Inspect fill " + (i + 1)}
                      >
                        {e.at.slice(11, 19)}
                      </button>
                    </td>
                    <td>{r.symbol}</td>
                    <td>
                      <span className={e.order.side}>{e.order.side}</span>
                    </td>
                    <td>{e.order.quantity}</td>
                    <td>{usd(f.price, true)}</td>
                    <td>{usd(f.fee, true)}</td>
                    <td>{usd(f.slippage, true)}</td>
                    <td>{e.portfolio.shares}</td>
                    <td className={sign(String(delta))}>{usd(delta, true)}</td>
                    <td>
                      <Icon name="down" />
                    </td>
                  </tr>
                  {open && (
                    <tr>
                      <td colSpan={10}>
                        <dl className="detail">
                          {Object.entries({
                            Timestamp: e.at,
                            Order: e.order.id,
                            Sequence: e.sequence,
                            Symbol: r.symbol,
                            Quantity: e.order.quantity,
                            "Execution price": usd(f.price, true),
                            Reference: usd(f.base, true),
                            Fees: usd(f.fee, true),
                            Slippage: usd(f.slippage, true),
                            "Shares after fill": e.portfolio.shares,
                            "Realized change": usd(delta, true),
                            "Unrealized P&L": usd(e.portfolio.unrealized, true),
                            Cash: usd(e.portfolio.cash, true),
                          }).map(([k, v]) => (
                            <div key={k}>
                              <dt>{k}</dt>
                              <dd>{v}</dd>
                            </div>
                          ))}
                        </dl>
                      </td>
                    </tr>
                  )}
                </Fragment>
              );
            })}
          </tbody>
        </table>
      )}
    </section>
  );
}
function Metadata({ r }: { r: Report }) {
  const d = r.dataset;
  return (
    <section className="card meta">
      <h2>
        <Icon name="file" />
        Experiment details
      </h2>
      <dl>
        {Object.entries({
          "Strategy ID": r.strategy.name,
          ...r.strategy.parameters,
          "Data source": d.source + " · " + d.dataset,
          Resolution: d.resolution,
          Observations: r.replay.processed,
          Execution: r.model.execution,
          Accounting: r.model.accounting,
          Slippage: r.model.costs.bps + " bps",
          "Fee per fill": usd(r.model.costs.fee, true),
        }).map(([k, v]) => (
          <div key={k}>
            <dt>{k}</dt>
            <dd>{v}</dd>
          </div>
        ))}
      </dl>
      <details>
        <summary>
          Fingerprints <span>{short(r.sha256)}</span>
        </summary>
        {Object.entries({
          Report: r.sha256,
          Experiment: r.experimentId,
          Dataset: d.sha256,
          Replay: r.replay.sha256,
        }).map(([k, v]) => (
          <p key={k}>
            {k}
            <code>{v}</code>
          </p>
        ))}
      </details>
      {r.warnings.map((w, i) => (
        <p className="note" key={i}>
          <Icon name="info" />
          {w}
        </p>
      ))}
    </section>
  );
}
function Workspace({ model }: { model: Pair }) {
  const [visible, toggle] = useState(true);
  const { r, b } = model,
    { metrics: m, benchmark: bench, dataset: d } = r;
  const data = points(model);
  const name = r.strategy.name.startsWith("crossover/")
    ? "Moving average crossover"
    : r.strategy.name;
  const date = (s: string) => s.slice(0, 10) + " " + s.slice(11, 16);
  return (
    <main>
      <div className="hero">
        <div>
          <div className="eyebrow">
            <strong>{r.symbol}</strong>
            <span className="badge">
              <Icon name="flask" />
              {d.provenance === "synthetic"
                ? "Synthetic fixture"
                : "Local dataset"}
            </span>
          </div>
          <h1>{name}</h1>
          <div className="time">
            <Icon name="clock" />
            {date(d.first)} –{" "}
            {d.first.slice(0, 10) === d.last.slice(0, 10)
              ? d.last.slice(11, 16)
              : date(d.last)}{" "}
            UTC <span>·</span> {d.events} observations
          </div>
        </div>
        <div className="verified">
          <Icon name="check" />
          Hash verified <code>{short(r.sha256)}</code>
        </div>
      </div>
      <div className="stats">
        {(
          [
            [
              "Ending equity",
              usd(m.final),
              "Start " + usd(m.initial),
              "wallet",
              "",
            ],
            [
              "Net P&L",
              usd(m.net),
              pct(m.returnPct) + " return",
              "chart",
              sign(m.net),
            ],
            [
              "Max drawdown",
              usd(m.drawdown.amount),
              pct(m.drawdown.percent) + " observed",
              "fall",
              "red",
            ],
            [
              "Closed trades",
              m.completed,
              "Win rate · " + pct(m.winRatePct),
              "swap",
              "",
            ],
          ] as const
        ).map(([title, val, sub, icon, cl]) => (
          <section key={title} className="card stat">
            <div>
              {title}
              <Icon name={icon} />
            </div>
            <b className={cl}>{val}</b>
            <small>{sub}</small>
          </section>
        ))}
      </div>
      <div className="workspace">
        <div className="charts">
          <section className="card visual">
            <div className="chartHead">
              <h2>Portfolio equity</h2>
              <div className="legend">
                <span>Strategy</span>
                {bench.available && b && (
                  <button
                    aria-pressed={visible}
                    onClick={() => toggle(!visible)}
                  >
                    Buy &amp; hold
                  </button>
                )}
              </div>
            </div>
            <Plot data={data} show={!!b && bench.available && visible} />
            <div className="chartHead divider">
              <h2>Drawdown</h2>
              <small>Peak to trough · USD</small>
            </div>
            <Plot data={data} loss />
            <p className="note">
              <Icon name="info" />
              Missing valuations can hide deeper drawdowns.
            </p>
          </section>
          <section className="card costs">
            {[
              ["Fees", usd(m.fees, true)],
              ["Slippage", usd(m.slippage, true)],
              ["Time exposed", pct(m.exposurePct)],
              [
                "Profit factor",
                m.profitFactor === null
                  ? "—"
                  : Number(m.profitFactor).toFixed(3),
              ],
            ].map(([k, v]) => (
              <div key={k}>
                <small>{k}</small>
                <strong>{v}</strong>
              </div>
            ))}
          </section>
        </div>
        <aside>
          <section className="card compare">
            <h2>
              <Icon name="compare" />
              Benchmark
            </h2>
            <div className="comparison">
              <small>USD</small>
              <span>Strategy</span>
              <span>Buy &amp; hold</span>
              <small>Equity</small>
              <b>{usd(m.final)}</b>
              <b>{usd(bench.final)}</b>
              <small>Return</small>
              <b className={sign(m.returnPct)}>{pct(m.returnPct)}</b>
              <b className={sign(bench.returnPct)}>{pct(bench.returnPct)}</b>
              <small>Costs</small>
              <b>{usd(m.costs, true)}</b>
              <b>
                {bench.available
                  ? usd(
                      bench.journal.reduce(
                        (sum, e) =>
                          e.fill
                            ? sum + BigInt(e.fill.fee) + BigInt(e.fill.slippage)
                            : sum,
                        0n,
                      ),
                      true,
                    )
                  : "—"}
              </b>
            </div>
            <div className="spread">
              Return difference{" "}
              <b className={sign(r.comparison.percentagePoints)}>
                {r.comparison.percentagePoints === null
                  ? "Unavailable"
                  : r.comparison.percentagePoints + " pp"}
              </b>
            </div>
            <p>
              {bench.available
                ? "One share held at the current bid. Same costs and timing." +
                  (b ? "" : " No companion curve in this file.")
                : "Unavailable · " + bench.reason}
            </p>
          </section>
          <Metadata r={r} />
        </aside>
      </div>
      <Fills r={r} />
      <footer>
        Read-only research · {r.model.liquidity} · Simulated results only
      </footer>
    </main>
  );
}
async function load(url: string, signal: AbortSignal) {
  const res = await fetch(url, {
    signal,
    credentials: "omit",
    redirect: "error",
  });
  if (!res.ok || !res.body) throw Error("Unable to load report.");
  const reader = res.body.getReader(),
    decoder = new TextDecoder("utf-8", { fatal: true });
  let bytes = 0,
    raw = "";
  for (;;) {
    const { done, value } = await reader.read();
    if (done) break;
    bytes += value.length;
    if (bytes > limit) {
      await reader.cancel();
      throw Error("Report exceeds 2 MiB.");
    }
    raw += decoder.decode(value, { stream: true });
  }
  return validate(raw + decoder.decode());
}
const demos = ["trend", "gaps", "bars", "swing", "slow"];
function useDemo(id: string, hosted: boolean) {
  const [loaded, set] = useState<{ id: string; model: Pair | string }>();
  useEffect(() => {
    if (!demos.includes(id)) return;
    const ac = new AbortController();
    const base = hosted ? "/samples/" : "/";
    Promise.all([
      load(base + id + ".json", ac.signal),
      load(base + id + "-hold.json", ac.signal),
    ])
      .then(([a, b]) => pair(a, b))
      .then((model) => {
        if (!ac.signal.aborted) set({ id, model });
      })
      .catch((e) => {
        if (!ac.signal.aborted) set({ id, model: e.message });
      });
    return () => ac.abort();
  }, [id, hosted]);
  return loaded?.id === id ? loaded.model : null;
}
export function Research({
  hosted = false,
  backtest,
}: {
  hosted?: boolean;
  backtest?: (
    put: (slot: string, model: Pair) => void,
    busy: boolean,
  ) => React.ReactNode;
}) {
  const [id, choose] = useState("trend"),
    [other, compare] = useState("");
  const [files, save] = useState<Record<string, Pair>>({});
  const [error, fail] = useState(""),
    [busy, wait] = useState(false);
  const primary = useDemo(id, hosted),
    secondary = useDemo(other, hosted);
  const result = files[id] ?? primary;
  const right =
    other === "hold" && result && typeof result !== "string"
      ? result.b
      : (files[other]?.r ??
        (typeof secondary === "string" ? null : secondary?.r));
  // A second file may be the independently generated benchmark. Never
  // overlay a different experiment just because its strategy is buy-and-hold.
  let companion: Pair | undefined;
  if (
    result &&
    typeof result !== "string" &&
    !result.b &&
    right?.experimentId === result.r.benchmark.experimentId
  ) {
    try {
      companion = pair(result.r, right);
    } catch {
      // Keep the two reports separate. The comparison flags conflicts.
    }
  }
  function install(slot: string, model: Pair) {
    fail("");
    save((prev) => ({ ...prev, [slot]: model }));
    if (slot === "A") {
      choose(slot);
      if (other === "hold") compare("");
    } else compare(slot);
  }
  async function selectFile(slot: string, file: File) {
    wait(true);
    fail("");
    try {
      install(slot, await readReport(file));
    } catch (e) {
      fail(e instanceof Error ? e.message : "Invalid report.");
    } finally {
      wait(false);
    }
  }
  const options = (
    <>
      <option value="trend">NVDA · Trend cycle</option>
      {hosted && (
        <>
          <option value="swing">NVDA · Cross 5/15</option>
          <option value="slow">NVDA · Cross 10/30</option>
        </>
      )}
      <option value="gaps">SPY · Quote gaps</option>
      <option value="bars">MSFT · Bars only</option>
      {Object.entries(files).map(([slot, { r }]) => (
        <option key={slot} value={slot}>
          File {slot} · {r.symbol} · {r.sha256.slice(0, 7)}
        </option>
      ))}
    </>
  );
  return (
    <>
      <header>
        {backtest?.(install, busy)}
        <div>
          <strong className="brand">
            <svg viewBox="0 0 36 36" width="34" height="34" aria-hidden="true">
              <path
                d="M30 10a14 14 0 1 0 0 16"
                stroke="currentColor"
                strokeWidth="5"
                fill="none"
              />
              <path
                d="M12 21l5-6 4 4 10-12"
                stroke="currentColor"
                strokeWidth="3.5"
                fill="none"
              />
            </svg>
            Chronos
          </strong>
          <span className="section">
            <Icon name="chart" />
            Research
          </span>
          <span className="lock">
            <Icon name="lock" />
            Read only
          </span>
          <label>
            <select
              aria-label="Experiment"
              value={id}
              disabled={busy}
              onChange={(e) => {
                if (other === "hold" && !demos.includes(e.target.value))
                  compare("");
                fail("");
                choose(e.target.value);
              }}
            >
              {options}
            </select>
            <Icon name="down" />
          </label>
        </div>
      </header>
      <div className="tools">
        <div>
          <strong>Local reports</strong>
          <small>JSON · 2 MiB each · Private to this tab</small>
        </div>
        {["A", "B"].map((slot) => (
          <label className="picker" key={slot}>
            <Icon name="file" />
            Import {slot}
            <input
              type="file"
              aria-label={"Import " + slot}
              accept=".json,application/json"
              disabled={busy}
              onChange={(e) => {
                const file = e.currentTarget.files?.[0];
                e.currentTarget.value = "";
                if (file) void selectFile(slot, file);
              }}
            />
          </label>
        ))}
        <label>
          <select
            disabled={busy}
            aria-label="Compare with"
            value={other}
            onChange={(e) => {
              compare(e.target.value);
              fail("");
            }}
          >
            <option value="">Compare with…</option>
            {demos.includes(id) && (
              <option value="hold">Matching buy &amp; hold</option>
            )}
            {options}
          </select>
          <Icon name="down" />
        </label>
      </div>
      <div className="feedback">
        {busy && <p role="status">Verifying file…</p>}
        {error && (
          <p className="caution" role="alert">
            Import refused · {error} Previous selection unchanged.
          </p>
        )}
        {(files[id] || files[other]) && (
          <p>
            Imported data · Hashes check consistency only. Source and market
            coverage are unverified. Reload to clear files.
          </p>
        )}
      </div>
      {result === null ? (
        <main role="status">Verifying research reports…</main>
      ) : typeof result === "string" ? (
        <main role="alert">
          <h1>Report unavailable</h1>
          {result}
        </main>
      ) : (
        <>
          {other &&
            (right ? (
              <Compare a={result.r} b={right} />
            ) : typeof secondary === "string" ? (
              <p role="alert">{secondary}</p>
            ) : (
              <p role="status">Checking comparison…</p>
            ))}
          <Workspace key={id + result.r.sha256} model={companion ?? result} />
        </>
      )}
    </>
  );
}
