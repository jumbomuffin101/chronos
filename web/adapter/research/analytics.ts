import type { Ticker } from "../market";
import { mark, opening, view, type Portfolio } from "./accounting";
import { evaluate } from "./experiment";
import type { History } from "./history";
import type { Strategy } from "./strategy";

// All report ratios are fixed-point strings. Round magnitude once, half up.
function ratio(n: bigint, d: bigint) {
  if (!d) return null;
  const scaled = ((n < 0n ? -n : n) * 1000000000n + d / 2n) / d;
  return (
    (n < 0n && scaled ? "-" : "") +
    String(scaled / 1000000000n) +
    "." +
    String(scaled % 1000000000n).padStart(9, "0")
  );
}
export function percent(n: bigint | null, d: bigint) {
  return n === null ? null : ratio(n * 100n, d);
}
function nanos(at: string) {
  return (
    BigInt(Date.parse(at.slice(0, 19) + "Z")) * 1000000n +
    BigInt(at.slice(20, 29))
  );
}

function point(
  at: string,
  sequence: number,
  p: Portfolio,
  fees: bigint,
  slippage: bigint,
) {
  const { cash, shares, realized, unrealized, equity } = p;
  return Object.freeze({
    at,
    sequence,
    cash,
    shares,
    value: equity === null ? null : equity - cash,
    equity,
    realized,
    unrealized,
    fees,
    slippage,
    costs: fees + slippage,
  });
}
type Point = ReturnType<typeof point>;

function drawdown(curve: readonly Point[]) {
  let peak = opening.cash,
    peakAt = -1;
  let amount = 0n,
    relativeDrop = 0n,
    relativePeak = peak;
  let dollarPeak = -1,
    dollarTrough = -1,
    percentPeak = -1,
    percentTrough = -1;
  for (const { equity, sequence } of curve) {
    if (equity === null) continue;
    if (equity > peak) {
      peak = equity;
      peakAt = sequence;
    }
    const drop = peak - equity;
    if (drop > amount) {
      amount = drop;
      dollarPeak = peakAt;
      dollarTrough = sequence;
    }
    if (drop * relativePeak > relativeDrop * peak) {
      relativeDrop = drop;
      relativePeak = peak;
      percentPeak = peakAt;
      percentTrough = sequence;
    }
  }
  return Object.freeze({
    amount,
    dollarPeak,
    dollarTrough,
    percent: percent(relativeDrop, relativePeak),
    percentPeak,
    percentTrough,
  });
}

// Walk only forward. Settlement remains entirely in the experiment engine.
export function analyze(history: History, symbol: Ticker, strategy: Strategy) {
  const experiment = evaluate(history, symbol, strategy);
  const { journal, portfolio } = experiment;
  let cursor = 0,
    fees = 0n,
    slippage = 0n,
    fills = 0;
  let wins = 0,
    losses = 0,
    breakeven = 0,
    grossProfit = 0n,
    grossLoss = 0n,
    closedRealized = 0n;
  let missing = 0,
    heldNs = 0n;
  const start = nanos(history.manifest.first);
  let previous = start;
  let state = view(opening, null, null);
  const curve = [point(history.manifest.first, -1, state, fees, slippage)];
  for (const event of history.events) {
    const time = nanos(event.at);
    if (state.shares) heldNs += time - previous;
    previous = time;
    while (journal[cursor]?.sequence === event.sequence) {
      const { fill, portfolio: next } = journal[cursor++];
      if (fill) {
        fees += fill.fee;
        slippage += fill.slippage;
        fills++;
        if (state.shares > 0 && next.shares === 0) {
          const pnl = next.realized - closedRealized;
          closedRealized = next.realized;
          if (pnl > 0n) {
            wins++;
            grossProfit += pnl;
          } else if (pnl < 0n) {
            losses++;
            grossLoss -= pnl;
          } else breakeven++;
        }
      }
      state = next;
    }
    // Holds don't affect total equity. Use the engine's own valuation for
    // frames with no transition as well as frames with several transitions.
    const { cash, shares, basis, realized } = state;
    const marked = view(
      { cash, shares, basis, realized },
      null,
      mark(event, symbol),
    );
    if (marked.equity === null) missing++;
    curve.push(point(event.at, event.sequence, marked, fees, slippage));
  }
  const final = curve[curve.length - 1];
  if (
    cursor !== journal.length ||
    final.equity !== portfolio.equity ||
    final.cash !== portfolio.cash ||
    final.shares !== portfolio.shares ||
    final.realized !== portfolio.realized ||
    final.unrealized !== portfolio.unrealized
  )
    throw Error("report reconciliation");
  const net = final.equity === null ? null : final.equity - opening.cash;
  const completed = wins + losses + breakeven;
  const elapsedNs = previous - start;
  const metrics = Object.freeze({
    initial: opening.cash,
    final: final.equity,
    net,
    returnPct: percent(net, opening.cash),
    drawdown: drawdown(curve),
    missing,
    fills,
    completed,
    wins,
    losses,
    breakeven,
    winRatePct: percent(BigInt(wins), BigInt(completed)),
    grossProfit,
    grossLoss,
    profitFactor: ratio(grossProfit, grossLoss),
    fees,
    slippage,
    costs: fees + slippage,
    heldNs,
    elapsedNs,
    exposurePct: percent(heldNs, elapsedNs),
  });
  return Object.freeze({ experiment, curve: Object.freeze(curve), metrics });
}
