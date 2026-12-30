import { useEffect, useRef, useState } from "react";
import type { Pair } from "./validate";

export function usd(raw: string | bigint | null, exact = false) {
  if (raw === null) return "Unavailable";
  const n = BigInt(raw),
    a = n < 0n ? -n : n;
  const cents = exact ? a : (a + 5000n) / 10000n;
  const factor = exact ? 1000000n : 100n;
  return (
    (n < 0n ? "−" : "") +
    "$" +
    (cents / factor).toLocaleString("en-US") +
    "." +
    String(cents % factor).padStart(exact ? 6 : 2, "0")
  );
}
export const pct = (s: string | null) =>
  s === null
    ? "Unavailable"
    : Number(s).toLocaleString("en-US", {
        maximumFractionDigits:
          Math.abs(Number(s)) < 0.0001 ? 9 : Math.abs(Number(s)) < 1 ? 5 : 2,
      }) + "%";
const ns = (t: string) =>
  BigInt(Date.parse(t.slice(0, 19) + "Z")) * 1000000n + BigInt(t.slice(20, 29));
export function points({ r, b }: Pair) {
  let peak = BigInt(r.metrics.initial);
  const start = ns(r.dataset.first),
    length = ns(r.dataset.last) - start;
  return r.curve.map((p, i) => {
    const equity = p.equity === null ? null : BigInt(p.equity);
    if (equity !== null && equity > peak) peak = equity;
    const bench = b?.curve[i].equity ?? null;
    return {
      at: p.at,
      sequence: p.sequence,
      x: length
        ? Number(ns(p.at) - start) / Number(length)
        : i / (r.curve.length - 1),
      equity,
      benchmark: r.benchmark.available && bench !== null ? BigInt(bench) : null,
      drawdown: equity === null ? null : equity - peak,
    };
  });
}
type Data = ReturnType<typeof points>;
export function segments(data: Data, key: "equity" | "benchmark" | "drawdown") {
  const groups: Data[] = [];
  let group: Data = [];
  for (const p of data) {
    if (p[key] === null) {
      group = [];
      continue;
    }
    if (!group.length) groups.push(group);
    group.push(p);
  }
  return groups;
}
export function Plot({
  data,
  loss = false,
  show = true,
}: {
  data: Data;
  loss?: boolean;
  show?: boolean;
}) {
  const ref = useRef<HTMLDivElement>(null);
  const [width, size] = useState(650),
    [index, select] = useState<number | null>(null);
  useEffect(() => {
    const ro = new ResizeObserver(([entry]) =>
      size(Math.max(200, Math.round(entry.contentRect.width))),
    );
    ro.observe(ref.current!);
    function dismiss(e: Event) {
      if (!ref.current?.contains(e.target as Node)) select(null);
    }
    document.addEventListener("pointerdown", dismiss);
    document.addEventListener("focusin", dismiss);
    return () => {
      ro.disconnect();
      document.removeEventListener("pointerdown", dismiss);
      document.removeEventListener("focusin", dismiss);
    };
  }, []);
  const keys = loss
    ? (["drawdown"] as const)
    : show
      ? (["benchmark", "equity"] as const)
      : (["equity"] as const);
  const numbers = data.flatMap((p) =>
    keys.flatMap((k) => (p[k] === null ? [] : [Number(p[k]) / 1e6])),
  );
  const low = Math.min(...numbers),
    high = Math.max(...numbers);
  const span = high - low || 1,
    min = low - span * 0.09,
    max = loss ? 0 : high + span * 0.09;
  const right = width - 10,
    left = loss ? 56 : 82,
    w = right - left,
    h = loss ? 100 : 224;
  const X = (x: number) => left + x * w,
    Y = (v: bigint) => 10 + ((max - Number(v) / 1e6) / (max - min)) * h;
  const p = index === null ? null : data[index];
  const ticks = width < 500 ? 2 : 5;
  const color = loss ? "#fa8698" : "#51e5b5",
    id = loss ? "loss" : "gain";
  function move(client: number) {
    const f = (client - ref.current!.getBoundingClientRect().left - left) / w;
    let best = 0;
    data.forEach((d, i) => {
      if (Math.abs(d.x - f) <= Math.abs(data[best].x - f)) best = i;
    });
    select(best);
  }
  const title = loss ? "Drawdown" : "Equity";
  return (
    <div
      className="plot"
      ref={ref}
      onPointerMove={(e) => move(e.clientX)}
      onPointerDown={(e) => move(e.clientX)}
      onPointerLeave={(e) => {
        if (e.pointerType === "mouse") select(null);
      }}
    >
      <svg width="100%" height={h + 46} aria-hidden="true">
        <defs>
          <linearGradient
            id={id}
            x1="0"
            x2="0"
            y1={loss ? "0" : "1"}
            y2={loss ? "1" : "0"}
          >
            <stop offset="0%" stopColor={color} stopOpacity=".01" />
            <stop offset="100%" stopColor={color} stopOpacity=".24" />
          </linearGradient>
        </defs>
        {Array.from({ length: loss ? 3 : 5 }, (_, i) => {
          const f = i / (loss ? 2 : 4),
            y = 10 + f * h,
            value = max - f * (max - min);
          return (
            <g key={i}>
              <path
                d={"M" + left + " " + y + "H" + right}
                stroke="#243438"
                strokeDasharray="3 4"
              />
              <text y={y + 4} x={left - 10} textAnchor="end">
                {value.toLocaleString("en-US", {
                  style: "currency",
                  currency: "USD",
                  maximumFractionDigits: span > 8 ? 0 : 2,
                  minimumFractionDigits: 0,
                })}
              </text>
            </g>
          );
        })}
        {Array.from({ length: ticks + 1 }, (_, i) => {
          const t = data[Math.round(((data.length - 1) * i) / ticks)];
          return (
            <text
              key={i}
              x={X(t.x)}
              y={h + 35}
              textAnchor={i === 0 ? "start" : i === ticks ? "end" : "middle"}
            >
              {t.at.slice(11, 16)}
            </text>
          );
        })}
        {keys.map((k) =>
          segments(data, k).map((group, i) => {
            const stroke = k === "benchmark" ? "#a4a4fb" : color;
            const path = group
              .map((g, j) => (j ? "L" : "M") + X(g.x) + " " + Y(g[k]!))
              .join("");
            const a = group[0],
              z = group[group.length - 1];
            return (
              <g key={k + i}>
                {k !== "benchmark" && (
                  <path
                    d={
                      path + "V" + (loss ? Y(0n) : h + 10) + "H" + X(a.x) + "Z"
                    }
                    fill={"url(#" + id + ")"}
                  />
                )}
                <path
                  d={path}
                  fill="none"
                  stroke={stroke}
                  strokeLinejoin="round"
                  strokeWidth={k === "benchmark" ? 1.7 : 2.3}
                  strokeDasharray={k === "benchmark" ? "6 5" : undefined}
                />
                <circle cx={X(z.x)} cy={Y(z[k]!)} r={3} fill={stroke} />
              </g>
            );
          }),
        )}
        {p && (
          <path
            stroke="#adc6c2"
            strokeDasharray="3 3"
            d={"M" + X(p.x) + " 5V" + (h + 10)}
          />
        )}
      </svg>
      <input
        type="range"
        min={0}
        max={data.length - 1}
        value={index ?? 0}
        aria-label={title + " observation"}
        aria-valuetext={
          p
            ? p.at + " " + usd(loss ? p.drawdown : p.equity, true)
            : "Use arrows to inspect"
        }
        onFocus={() => select(index ?? 0)}
        onBlur={() => select(null)}
        onKeyDown={(e) => {
          if (e.key === "Escape") select(null);
        }}
        onChange={(e) => select(Number(e.target.value))}
      />
      {p && (
        <div
          role="status"
          className="tip"
          style={{ left: Math.max(0, Math.min(width - 228, X(p.x) - 110)) }}
        >
          <small>
            {p.at
              .replace(/\.000000000Z$/, "Z")
              .slice(0, -1)
              .replace("T", " ")}{" "}
            UTC · {p.sequence < 0 ? "Open" : "#" + p.sequence}
          </small>
          <div>
            {title} <b>{usd(loss ? p.drawdown : p.equity, true)}</b>
          </div>
          {show && !loss && (
            <div>
              Buy &amp; hold <b>{usd(p.benchmark, true)}</b>
            </div>
          )}
        </div>
      )}
    </div>
  );
}
