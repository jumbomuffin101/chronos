import type { Report } from "./validate";

function check(ok: boolean): asserts ok {
  if (!ok) throw Error("Inconsistent report financial records.");
}
const ns = (t: string) =>
  BigInt(Date.parse(t.slice(0, 19) + "Z")) * 1000000n + BigInt(t.slice(20, 29));
function ratio(n: bigint | null, d: bigint, factor = 100n) {
  if (n === null || !d) return null;
  const v = ((n < 0n ? -n : n) * factor * 1000000000n + d / 2n) / d;
  return (
    (n < 0n && v ? "-" : "") +
    String(v / 1000000000n) +
    "." +
    String(v % 1000000000n).padStart(9, "0")
  );
}
const initial = 100000000000n;
const maxPrice = 10000000000000n;

// Both supported strategies are flat or long one share. Validate recorded
// changes only. No market observations or trading engine enter the browser.
function ledger(r: Report, reference: boolean) {
  const rows = reference ? r.benchmark.journal : r.journal;
  let cash = initial,
    basis = 0n,
    realized = 0n,
    fees = 0n,
    slip = 0n,
    profit = 0n,
    loss = 0n;
  let wins = 0,
    losses = 0,
    flat = 0,
    fills = 0,
    cursor = 0,
    lastId = 0;
  let open: Report["journal"][number]["order"] | undefined;
  const hold = reference || r.strategy.name === "buy-and-hold/1";
  for (const p of r.curve) {
    let last: Report["ending"] | undefined;
    while (rows[cursor]?.sequence === p.sequence) {
      const {
        order: o,
        portfolio: v,
        status,
        fill: f,
        reason,
      } = rows[cursor++];
      const buy = o.side === "buy";
      check(o.quantity === 1 && buy === (basis === 0n));
      if (o.id === p.sequence + 1 && o.id !== lastId) {
        check(!open && (!hold || !lastId));
        lastId = o.id;
        if (r.dataset.resolution === "minute")
          check(status === "rejected" && reason === "bars have no quotes");
        else {
          check(status === "pending" && !reason);
          open = o;
        }
      } else {
        check(open?.id === o.id && open.side === o.side);
        open = undefined;
        if (f) {
          const base = BigInt(f.base),
            s = (base + 9999n) / 10000n,
            price = buy ? base + s : base - s;
          check(
            !reason &&
              base > 0n &&
              base <= maxPrice &&
              BigInt(f.price) === price &&
              BigInt(f.slippage) === s &&
              f.fee === r.model.costs.fee,
          );
          fees += BigInt(f.fee);
          slip += s;
          fills++;
          if (buy) {
            basis = price + BigInt(f.fee);
            cash -= basis;
            check(v.equity !== null && BigInt(v.equity) - cash < base);
          } else {
            const proceeds = price - BigInt(f.fee),
              delta = proceeds - basis;
            check(proceeds > 0n);
            cash += proceeds;
            realized += delta;
            basis = 0n;
            if (delta > 0n) {
              wins++;
              profit += delta;
            } else if (delta < 0n) {
              losses++;
              loss -= delta;
            } else flat++;
          }
        } else
          check(
            (status === "expired" &&
              ((reason === "end of data" &&
                p.sequence === r.dataset.events - 1) ||
                (reason === "session ended" && p.sequence >= o.id))) ||
              (status === "rejected" &&
                p.sequence >= o.id &&
                reason ===
                  (buy ? "insufficient cash" : "nonpositive proceeds")),
          );
      }
      const reserve = open?.side === "buy" ? cash : 0n,
        held = Number(open?.side === "sell");
      check(
        BigInt(v.cash) === cash &&
          BigInt(v.basis) === basis &&
          BigInt(v.realized) === realized &&
          v.shares === Number(!!basis) &&
          BigInt(v.reservedCash) === reserve &&
          BigInt(v.buyingPower) === cash - reserve &&
          v.reservedShares === held &&
          v.freeShares === v.shares - held,
      );
      check(
        v.equity === null
          ? v.unrealized === null && !!basis
          : v.unrealized !== null &&
              BigInt(v.equity) === cash + basis + BigInt(v.unrealized) &&
              (!basis
                ? v.unrealized === "0"
                : BigInt(v.equity) > cash &&
                  BigInt(v.equity) - cash <= maxPrice),
      );
      if (last) check(last.equity === v.equity);
      last = v;
    }
    if (!reference) {
      check(
        BigInt(p.cash) === cash &&
          p.shares === Number(!!basis) &&
          BigInt(p.realized) === realized &&
          BigInt(p.fees) === fees &&
          BigInt(p.slippage) === slip,
      );
      if (p.value !== null)
        check(
          BigInt(p.value) - basis === BigInt(p.unrealized!) &&
            (!basis || (BigInt(p.value) > 0n && BigInt(p.value) <= maxPrice)),
        );
      if (last) check(last.equity === p.equity);
    }
  }
  check(!open && cursor === rows.length && fills <= r.dataset.counts.quote);
  return { cash, basis, realized, profit, loss, wins, losses, flat, fills };
}

// The source tape is absent. Count only frames that necessarily contained
// a tradable quote, once per sequence even if both strategies filled.
function checkCoverage(r: Report) {
  const quotes = new Set<number>();
  for (const rows of [r.journal, r.benchmark.journal]) {
    for (const e of rows) {
      if (e.fill || (e.status === "rejected" && e.sequence >= e.order.id))
        quotes.add(e.sequence);
    }
  }
  for (const p of r.curve)
    if (p.shares && p.value !== null) quotes.add(p.sequence);
  const entry = r.benchmark.journal.find((e) => e.fill);
  if (!entry) {
    check(quotes.size <= r.dataset.counts.quote);
    return;
  }
  const last = r.dataset.events - 1;
  if (r.benchmark.available) quotes.add(last);
  let gaps = 0,
    earlier = 0,
    covered = 0;
  for (const p of r.curve) {
    if (p.sequence < 0) continue;
    const known = quotes.has(p.sequence);
    if (p.value === null) check(!known);
    if (p.sequence < entry.sequence) {
      if (known) earlier++;
      continue;
    }
    if (known) covered++;
    if (p.value === null || (p.sequence === last && !r.benchmark.available)) {
      check(!known);
      gaps++;
    }
    if (p.sequence === entry.sequence && p.shares)
      check(
        BigInt(p.value!) ===
          BigInt(entry.portfolio.equity!) - BigInt(entry.portfolio.cash),
      );
  }
  const marked = r.dataset.events - entry.sequence - r.benchmark.missing;
  check(
    gaps <= r.benchmark.missing &&
      covered <= marked &&
      earlier + marked <= r.dataset.counts.quote,
  );
}

export function audit(r: Report) {
  const { strategy, model, metrics: m, benchmark: b, ending: e } = r;
  const args: Readonly<{ quantity: 1; fast?: number; slow?: number }> =
    strategy.parameters;
  check(
    model.capital === String(initial) &&
      model.costs.bps === 1 &&
      model.costs.fee === "10000" &&
      model.liquidity === "next quote, assumed full size, no depth",
  );
  check(
    args.fast !== undefined && args.slow !== undefined
      ? args.fast >= 1 &&
          args.fast < args.slow &&
          args.slow <= 64 &&
          strategy.name === "crossover/1/" + args.fast + "/" + args.slow
      : strategy.name === "buy-and-hold/1",
  );
  const a = ledger(r, false),
    ref = ledger(r, true);
  checkCoverage(r);
  check(
    e.basis === String(a.basis) &&
      e.reservedCash === "0" &&
      !e.reservedShares &&
      e.buyingPower === e.cash &&
      e.freeShares === e.shares,
  );
  check(
    m.wins === a.wins &&
      m.losses === a.losses &&
      m.breakeven === a.flat &&
      m.grossProfit === String(a.profit) &&
      m.grossLoss === String(a.loss) &&
      m.profitFactor === ratio(a.profit, a.loss, 1n) &&
      m.winRatePct === ratio(BigInt(a.wins), BigInt(m.completed)) &&
      m.returnPct === ratio(m.net === null ? null : BigInt(m.net), initial),
  );
  let held = 0n,
    peak = initial,
    drop = 0n,
    rel = 0n,
    den = initial,
    high = -1,
    dp = -1,
    dt = -1,
    pp = -1,
    pt = -1;
  for (const [i, p] of r.curve.entries()) {
    if (i && r.curve[i - 1].shares) held += ns(p.at) - ns(r.curve[i - 1].at);
    if (p.equity === null) continue;
    const v = BigInt(p.equity);
    if (v > peak) {
      peak = v;
      high = p.sequence;
    }
    if (peak - v > drop) {
      drop = peak - v;
      dp = high;
      dt = p.sequence;
    }
    if ((peak - v) * den > rel * peak) {
      rel = peak - v;
      den = peak;
      pp = high;
      pt = p.sequence;
    }
  }
  const elapsed = ns(r.dataset.last) - ns(r.dataset.first),
    d = m.drawdown;
  check(
    m.heldNs === String(held) &&
      m.elapsedNs === String(elapsed) &&
      m.exposurePct === ratio(held, elapsed) &&
      d.amount === String(drop) &&
      d.percent === ratio(rel, den) &&
      d.dollarPeak === dp &&
      d.dollarTrough === dt &&
      d.percentPeak === pp &&
      d.percentTrough === pt,
  );
  const last = b.journal.at(-1);
  const total = ref.fills ? b.final : initial.toString();
  const mark = total === null ? null : BigInt(total) - ref.cash;
  check(
    b.reason ===
      (!ref.fills
        ? last?.reason || "no regular observation"
        : total === null
          ? "missing ending bid"
          : null),
  );
  check(
    ref.fills
      ? b.missing <= r.dataset.events - 1 - last!.sequence &&
          (mark === null ? b.missing > 0 : mark > 0n && mark <= maxPrice)
      : !b.available && !b.missing,
  );
  if (last?.sequence === r.dataset.events - 1)
    check(total === last.portfolio.equity);
  if (e.shares && ref.fills)
    check(mark === (e.equity === null ? null : BigInt(e.equity) - a.cash));
  check(
    b.returnPct ===
      ratio(b.final === null ? null : BigInt(b.final) - initial, initial) &&
      r.comparison.percentagePoints ===
        ratio(
          r.comparison.equityDifference === null
            ? null
            : BigInt(r.comparison.equityDifference),
          initial,
        ),
  );
  if (strategy.name === b.strategy)
    check(b.experimentId === r.experimentId && b.missing === m.missing);
  // Reconstruct the recorded one-share endpoint to verify its experiment ID.
  return {
    cash: String(ref.cash),
    shares: ref.fills,
    basis: String(ref.basis),
    realized: "0",
    reservedCash: "0",
    reservedShares: 0,
    buyingPower: String(ref.cash),
    freeShares: ref.fills,
    unrealized: mark === null ? null : String(mark - ref.basis),
    equity: total,
  };
}
