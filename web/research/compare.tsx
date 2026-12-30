import { usd } from "./plots";
import type { Report } from "./validate";

export function differences(a: Report, b: Report) {
  const x = a.dataset,
    y = b.dataset;
  const issues: string[] = [];
  if (a.symbol !== b.symbol) issues.push("symbol");
  if (x.first !== y.first || x.last !== y.last) issues.push("period");
  if (
    x.source !== y.source ||
    x.provenance !== y.provenance ||
    x.resolution !== y.resolution ||
    JSON.stringify(x.counts) !== JSON.stringify(y.counts)
  )
    issues.push("feed or data quality");
  if (x.sha256 !== y.sha256 || a.replay.sha256 !== b.replay.sha256)
    issues.push("dataset or replay fingerprint");
  if (JSON.stringify(a.model) !== JSON.stringify(b.model))
    issues.push("execution or accounting assumptions");
  if (
    a.curve.length !== b.curve.length ||
    a.curve.some(
      (p, i) =>
        p.at !== b.curve[i].at ||
        (p.equity === null) !== (b.curve[i].equity === null),
    ) ||
    a.benchmark.missing !== b.benchmark.missing
  )
    issues.push("valuation coverage");
  if (JSON.stringify(a.benchmark) !== JSON.stringify(b.benchmark))
    issues.push("benchmark evidence");
  if (
    !a.benchmark.available ||
    !b.benchmark.available ||
    a.metrics.final === null ||
    b.metrics.final === null
  )
    issues.push("unavailable ending comparison");
  return issues;
}
const percent = (s: string | null) => (s === null ? "Unavailable" : s + "%");
function metrics(r: Report) {
  const { metrics: m, benchmark: b, dataset: d, model } = r;
  return {
    "Strategy return": percent(m.returnPct),
    "Buy & hold return": b.available
      ? percent(b.returnPct)
      : "Unavailable · " + b.reason,
    "Starting equity": usd(m.initial, true),
    "Ending equity": usd(m.final, true),
    "Net P&L": usd(m.net, true),
    "Max observed drawdown":
      usd(m.drawdown.amount, true) + " · " + percent(m.drawdown.percent),
    "Closed trades / fills": m.completed + " / " + m.fills,
    "Win rate": percent(m.winRatePct),
    Fees: usd(m.fees, true),
    Slippage: usd(m.slippage, true),
    Exposure: percent(m.exposurePct),
    "Time invested":
      BigInt(m.heldNs) / 1000000000n +
      "." +
      String(BigInt(m.heldNs) % 1000000000n).padStart(9, "0") +
      " s",
    "Missing marks": m.missing + " strategy · " + b.missing + " benchmark",
    Provenance: d.provenance + " · " + d.source + " · " + d.resolution,
    "Period (UTC)":
      d.first.replace("T", " ") + " – " + d.last.replace("T", " "),
    "Dataset SHA-256": d.sha256,
    Execution:
      model.execution +
      " · " +
      model.costs.bps +
      " bps · " +
      usd(model.costs.fee, true) +
      " per fill",
    Accounting: model.accounting + " · " + model.valuation,
    Warnings: r.warnings.join(" · ") || "None reported",
  };
}
export function Compare({ a, b }: { a: Report; b: Report }) {
  const issues = differences(a, b),
    left = metrics(a),
    right = metrics(b);
  return (
    <section className="card versus" aria-label="Experiment comparison">
      <h2>Experiment comparison</h2>
      <p role="status" className={issues.length ? "caution" : "green"}>
        {issues.length
          ? "Not directly comparable · " + issues.join(", ")
          : a.sha256 === b.sha256
            ? "Same report selected twice"
            : "Matching recorded inputs · verify source quality independently"}
      </p>
      <div role="table" aria-label="Recorded results">
        <div className="pairRow pairHead" role="row">
          <span role="columnheader">Metric</span>
          <strong role="columnheader">
            A · {a.symbol} · {a.strategy.name}
          </strong>
          <strong role="columnheader">
            B · {b.symbol} · {b.strategy.name}
          </strong>
        </div>
        {(Object.keys(left) as Array<keyof typeof left>).map((k) => (
          <div key={k} className="pairRow" role="row">
            <span role="rowheader">{k}</span>
            <div role="cell">{left[k]}</div>
            <div role="cell">{right[k]}</div>
          </div>
        ))}
      </div>
    </section>
  );
}
