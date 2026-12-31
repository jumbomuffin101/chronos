import { useState } from "react";
import rates from "./ecb-2025.json";
import { Series, Spark, delta } from "./chart";
const names = {
  USD: "US dollar",
  GBP: "British pound",
  JPY: "Japanese yen",
  CHF: "Swiss franc",
  CAD: "Canadian dollar",
  AUD: "Australian dollar",
};
type Currency = keyof typeof names;
const currencies = Object.keys(names) as Currency[];
const dates = Object.entries(rates);
const fmt = new Intl.DateTimeFormat("en-GB", {
  day: "numeric",
  month: "short",
  timeZone: "UTC",
});
const series = (code: Currency) =>
  dates.map(([date, row]) => ({
    label: fmt.format(new Date(date)),
    value: Number(row[code]),
  }));
const spans = { "1M": 11, "3M": 9, "6M": 6, "1Y": 0 };
export function Flag({ code }: { code: Currency | "EUR" }) {
  return (
    <span aria-hidden="true" className={"flag f" + code}>
      {code === "EUR"
        ? "€"
        : code === "CHF"
          ? "+"
          : code === "CAD"
            ? "✦"
            : code === "AUD"
              ? "✶"
              : ""}
    </span>
  );
}
function Convert({ code, rate }: { code: Currency; rate: number }) {
  const [raw, input] = useState("1000"),
    [reverse, flip] = useState(false);
  const amount = /^\d{1,9}(\.\d{0,2})?$/.test(raw) ? Number(raw) : null;
  const value =
    amount === null
      ? "Enter a valid amount"
      : (amount * (reverse ? 1 / rate : rate)).toLocaleString("en-US", {
          minimumFractionDigits: 2,
          maximumFractionDigits: 2,
        });
  return (
    <section className="panel convert">
      <h2>Currency converter</h2>
      <label>
        <span>{reverse ? code : "EUR"}</span>
        <input
          aria-label="Conversion amount"
          inputMode="decimal"
          value={raw}
          maxLength={12}
          onChange={(e) => input(e.target.value)}
        />
      </label>
      <button aria-label="Reverse conversion" onClick={() => flip(!reverse)}>
        ⇅
      </button>
      <output>
        <span>{reverse ? "EUR" : code}</span>
        {value}
      </output>
      <small>Indicative only · 31 Dec 2025</small>
    </section>
  );
}
export function Markets({ trade }: { trade: () => void }) {
  const [code, select] = useState<Currency>("USD"),
    [span, range] = useState<keyof typeof spans>("1Y");
  const data = series(code).filter(
    (_, i) => Number(dates[i][0].slice(5, 7)) > spans[span],
  );
  const first = data[0].value,
    last = data[data.length - 1].value,
    values = data.map((d) => d.value);
  const digits = code === "JPY" ? 2 : code === "GBP" ? 5 : 4;
  return (
    <main className="shell">
      <div className="pageIntro">
        <div>
          <small className="overline">Foreign exchange</small>
          <h1>Market overview</h1>
        </div>
        <div className="stamp">
          <span>Historical data</span> 31 Dec 2025
        </div>
      </div>
      <div className="columns">
        <div className="stack">
          <section className="panel chartPanel">
            <div className="split">
              <div className="instrument">
                <div className="flags">
                  <Flag code="EUR" />
                  <Flag code={code} />
                </div>
                <div>
                  <h2>EUR / {code}</h2>
                  <small>Euro · {names[code]}</small>
                </div>
              </div>
              <div className="segments" aria-label="Chart period">
                {(Object.keys(spans) as Array<keyof typeof spans>).map((k) => (
                  <button
                    key={k}
                    aria-pressed={span === k}
                    onClick={() => range(k)}
                  >
                    {k}
                  </button>
                ))}
              </div>
            </div>
            <div className="headline">
              <b>{last.toFixed(digits)}</b>
              <span className={last >= first ? "pos" : "neg"}>
                {last >= first ? "↗ " : "↘ "}
                {delta(first, last)}
              </span>
              <small>{span} change</small>
            </div>
            <Series
              key={code + span}
              data={data}
              digits={digits}
              title="Daily reference rate"
            />
            <div className="facts">
              {[
                ["Period start", first.toFixed(digits)],
                ["Period high", Math.max(...values).toFixed(digits)],
                ["Period low", Math.min(...values).toFixed(digits)],
                ["Observations", data.length],
              ].map(([k, v]) => (
                <div key={k}>
                  <small>{k}</small>
                  <b>{v}</b>
                </div>
              ))}
            </div>
          </section>
          <div className="panel source">
            <div>
              <h2>Daily reference rates</h2>
              <p>
                Source ·{" "}
                <a
                  href="https://data.ecb.europa.eu/data/datasets/EXR"
                  rel="noreferrer"
                  target="_blank"
                >
                  European Central Bank ↗
                </a>{" "}
                · 2025
              </p>
              <small>
                Historical observations per euro. Trading uses separate
                synthetic quotes.
              </small>
            </div>
            <button className="primary" onClick={trade}>
              Try simulator →
            </button>
          </div>
        </div>
        <aside className="stack">
          <section className="panel watch">
            <div className="split">
              <h2>Watchlist</h2>
              <small>{span} change</small>
            </div>
            {currencies.map((c) => {
              const d = series(c).slice(-data.length),
                end = d[d.length - 1].value;
              return (
                <button
                  key={c}
                  aria-pressed={code === c}
                  onClick={() => select(c)}
                >
                  <Flag code={c} />
                  <span>
                    EUR/{c}
                    <small>{names[c]}</small>
                  </span>
                  <Spark data={d} />
                  <span>
                    {end.toFixed(c === "JPY" ? 2 : c === "GBP" ? 5 : 4)}
                    <small className={end >= d[0].value ? "pos" : "neg"}>
                      {delta(d[0].value, end)}
                    </small>
                  </span>
                </button>
              );
            })}
          </section>
          <Convert code={code} rate={last} />
        </aside>
      </div>
    </main>
  );
}
