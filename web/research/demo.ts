import { canonical, normalize } from "../adapter/research/history";
import { report } from "../adapter/research/report";

// Shared synthetic inputs for the static public site and standalone dashboard.
export function sample(id: string) {
  const bar = id === "bars",
    gap = id === "gaps";
  const symbol = bar ? "MSFT" : gap ? "SPY" : "NVDA";
  const rows = Array.from({ length: 181 }, (_, i) => {
    const at = new Date(Date.UTC(2026, 4, 14, 13, 30 + i)).toISOString();
    const base = bar ? 420 : gap ? 580 : 140;
    const price =
      base +
      Math.round(
        (4 * Math.sin(i / 6) +
          2 * Math.sin(i / 2.9) +
          Math.sin(i * 2) * 0.7 +
          Math.sin(i * 0.57) * 0.8 +
          i * 0.062) *
          100,
      ) /
        100;
    const head = ["s" + i, at, symbol];
    const p = price.toFixed(2);
    if (bar) return [...head, "bar", p, p, p, p, "120"];
    if (gap && ((i >= 38 && i <= 43) || (i >= 78 && i <= 82)))
      return [...head, "trade", p, "5"];
    return [...head, "quote", p, (price + 0.04).toFixed(2)];
  });
  return { rows, symbol, bar } as const;
}
export function demo(id: string) {
  const { rows, symbol, bar } = sample(id);
  const base = id === "slow" || id === "swing" ? "trend" : id;
  const h = normalize(
    {
      dataset: base + "-01",
      source: "Chronos",
      resolution: bar ? "minute" : "ticks",
      provenance: "synthetic",
    },
    rows,
  );
  return [
    canonical(
      report(h, symbol, {
        name: "cross",
        ...(id === "slow"
          ? { fast: 10, slow: 30 }
          : id === "swing"
            ? { fast: 5, slow: 15 }
            : {}),
      }),
    ),
    canonical(report(h, symbol, { name: "hold" })),
  ];
}
