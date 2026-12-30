import { createHash } from "node:crypto";
import type { Ticker } from "../market";
import { opening } from "./accounting";
import { analyze, percent } from "./analytics";
import { canonical, type History } from "./history";
import { buyAndHold, crossover } from "./strategy";

type Selection =
  { name: "hold" } | { name: "cross"; fast?: number; slow?: number };
function fixture(choice: Selection) {
  if (choice.name === "hold")
    return {
      strategy: buyAndHold(),
      parameters: Object.freeze({ quantity: 1 }),
    };
  if (choice.name !== "cross") throw Error("strategy");
  const { fast = 3, slow = 8 } = choice;
  return {
    strategy: crossover(fast, slow),
    parameters: Object.freeze({ fast, slow, quantity: 1 }),
  };
}

export function report(history: History, symbol: Ticker, choice: Selection) {
  const { strategy, parameters } = fixture(choice);
  const { experiment, curve, metrics } = analyze(history, symbol, strategy);
  const reference = analyze(history, symbol, buyAndHold());
  const b = reference.metrics;
  const reason = !b.fills
    ? reference.experiment.journal.at(-1)?.reason || "no regular observation"
    : b.final === null
      ? "missing ending bid"
      : null;
  const benchmarkFinal = reason ? null : b.final;
  const difference =
    benchmarkFinal === null || metrics.final === null
      ? null
      : metrics.final - benchmarkFinal;
  const warnings: string[] = [];
  if (history.manifest.provenance === "synthetic")
    warnings.push("Synthetic fixture only");
  if (history.manifest.resolution === "minute")
    warnings.push("Minute bars cannot execute orders");
  if (history.events.some((e) => e.session === "unknown"))
    warnings.push("Unreviewed session dates excluded from execution");
  if (!metrics.fills) warnings.push("No strategy fills");
  if (experiment.portfolio.shares) warnings.push("Open position at end");
  if (metrics.missing)
    warnings.push("Missing strategy marks: drawdown uses observed equity only");
  if (metrics.final === null) warnings.push("Ending equity unavailable");
  if (!metrics.elapsedNs) warnings.push("Zero elapsed time");
  if (reason) warnings.push("Benchmark unavailable: " + reason);
  if (b.missing) warnings.push("Missing benchmark marks");
  const body = Object.freeze({
    schema: "chronos.report/1",
    experimentId: experiment.sha256,
    strategy: Object.freeze({ name: experiment.strategy, parameters }),
    symbol,
    dataset: history.manifest,
    replay: experiment.replay,
    model: Object.freeze({
      execution: experiment.schema,
      accounting: "chronos.single-long/1",
      unit: "USD micros",
      capital: opening.cash,
      costs: experiment.costs,
      liquidity: experiment.liquidity,
      valuation: "current regular bid",
    }),
    journal: experiment.journal,
    ending: experiment.portfolio,
    curve,
    metrics,
    benchmark: Object.freeze({
      strategy: reference.experiment.strategy,
      quantity: 1,
      experimentId: reference.experiment.sha256,
      available: reason === null,
      reason,
      final: benchmarkFinal,
      returnPct: reason ? null : b.returnPct,
      missing: b.missing,
      journal: reference.experiment.journal,
    }),
    comparison: Object.freeze({
      equityDifference: difference,
      percentagePoints: percent(difference, opening.cash),
    }),
    warnings: Object.freeze(warnings),
  });
  const sha256 = createHash("sha256").update(canonical(body)).digest("hex");
  return Object.freeze({ ...body, sha256 });
}
type Report = ReturnType<typeof report>;
function money(value: bigint | null) {
  if (value === null) return "n/a";
  const magnitude = value < 0n ? -value : value;
  return (
    (value < 0n ? "-$" : "$") +
    String(magnitude / 1000000n) +
    "." +
    String(magnitude % 1000000n).padStart(6, "0")
  );
}
const pct = (v: string | null) => (v === null ? "n/a" : v + "%");
export function summary(r: Report) {
  const { dataset: d, metrics: m, benchmark: b, comparison: c } = r;
  return [
    [d.provenance, d.dataset, r.symbol, r.strategy.name].join(" · "),
    d.first + " to " + d.last + " · " + d.events + " observations",
    "Equity " +
      money(m.initial) +
      " to " +
      money(m.final) +
      " · net " +
      money(m.net) +
      " (" +
      pct(m.returnPct) +
      ")",
    "Maximum observed drawdown " +
      money(m.drawdown.amount) +
      " · " +
      pct(m.drawdown.percent) +
      " · missing marks " +
      m.missing,
    "Fills " +
      m.fills +
      " · closed " +
      m.completed +
      " · wins/losses/flat " +
      [m.wins, m.losses, m.breakeven].join("/") +
      " · win rate " +
      pct(m.winRatePct),
    "Gross profit " +
      money(m.grossProfit) +
      " · gross loss " +
      money(m.grossLoss) +
      " · profit factor " +
      (m.profitFactor ?? "n/a"),
    "Fees " +
      money(m.fees) +
      " · slippage " +
      money(m.slippage) +
      " · time exposed " +
      pct(m.exposurePct),
    "Buy and hold (1 share) " +
      money(b.final) +
      " (" +
      pct(b.returnPct) +
      ") · difference " +
      (c.percentagePoints === null ? "n/a" : c.percentagePoints + " pp"),
    ...r.warnings,
    "Report SHA-256 " + r.sha256,
  ].join("\n");
}
