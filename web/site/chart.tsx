"use client";
import { useId, useState } from "react";
export type Point = { label: string; value: number };
export function delta(a: number, b: number) {
  const d = 100 * (b / a - 1);
  return (d > 0 ? "+" : "") + d.toFixed(2) + "%";
}
function coordinates(data: Point[]) {
  const prices = data.map((p) => p.value),
    lo = Math.min(...prices),
    hi = Math.max(...prices);
  const pad = (hi - lo || 1) * 0.11;
  const xy = data.map(({ value }, i) => [
    (1000 * i) / (data.length - 1),
    (300 * (hi + pad - value)) / (hi - lo + 2 * pad),
  ]);
  return {
    xy,
    path: "M" + xy.map((p) => p.join(",")).join(" L"),
    low: lo - pad,
    high: hi + pad,
  };
}
export function Spark({ data }: { data: Point[] }) {
  return (
    <svg
      aria-hidden="true"
      viewBox="0 0 1000 300"
      className="spark"
      preserveAspectRatio="none"
    >
      <path
        d={coordinates(data).path}
        fill="none"
        stroke="currentColor"
        strokeWidth="1.6"
        vectorEffect="non-scaling-stroke"
      />
    </svg>
  );
}
export function Series({
  data,
  digits = 4,
  title,
}: {
  data: Point[];
  digits?: number;
  title: string;
}) {
  const [index, pick] = useState<number | null>(null),
    id = useId();
  const { path, xy, high, low } = coordinates(data);
  const end = data.length - 1,
    i = index === null ? end : Math.min(end, index),
    point = data[i],
    left = xy[i][0] / 10 + "%",
    top = xy[i][1] / 3 + "%";
  const color = data[end].value >= data[0].value ? "#52e6bb" : "#ff8096";
  return (
    <div className="curve" style={{ color }}>
      <div
        className="graph"
        role="slider"
        tabIndex={0}
        aria-label={title}
        aria-valuemin={0}
        aria-valuemax={end}
        aria-valuenow={i}
        aria-valuetext={point.label + " · " + point.value.toFixed(digits)}
        onKeyDown={(e) => {
          const next: Record<string, number> = {
            Home: 0,
            End: end,
            ArrowRight: i + 1,
            ArrowLeft: i - 1,
            ArrowDown: i - 1,
            ArrowUp: i + 1,
          };
          if (e.key === "Escape") pick(null);
          else if (Object.hasOwn(next, e.key)) {
            e.preventDefault();
            pick(Math.max(0, Math.min(end, next[e.key])));
          }
        }}
        onPointerMove={(e) => {
          const rect = e.currentTarget.getBoundingClientRect();
          pick(
            Math.max(
              0,
              Math.min(
                end,
                Math.round((end * (e.clientX - rect.left)) / rect.width),
              ),
            ),
          );
        }}
        onPointerDown={(e) => {
          const rect = e.currentTarget.getBoundingClientRect();
          pick(
            Math.max(
              0,
              Math.min(
                end,
                Math.round((end * (e.clientX - rect.left)) / rect.width),
              ),
            ),
          );
        }}
        onPointerLeave={(e) => {
          if (e.pointerType === "mouse") pick(null);
        }}
        onBlur={() => pick(null)}
      >
        {[0, 1, 2, 3, 4].map((n) => (
          <div key={n} className="gridline" style={{ top: 25 * n + "%" }}>
            <span>{(high - (n * (high - low)) / 4).toFixed(digits)}</span>
          </div>
        ))}
        <svg
          viewBox="0 0 1000 300"
          preserveAspectRatio="none"
          aria-hidden="true"
        >
          <defs>
            <linearGradient id={id} x1="0" y1="0" x2="0" y2="1">
              <stop stopColor={color} stopOpacity=".31" />
              <stop offset="1" stopColor={color} stopOpacity=".01" />
            </linearGradient>
          </defs>
          <path d={path + " L1000,300 L0,300 Z"} fill={"url(#" + id + ")"} />
          <path
            d={path}
            fill="none"
            stroke={color}
            strokeWidth="2.3"
            strokeLinejoin="round"
            vectorEffect="non-scaling-stroke"
          />
        </svg>
        <i className="level" style={{ top }} />
        <i className="marker" style={{ top, left }} />
        {index !== null && (
          <>
            <i className="vertical" style={{ left }} />
            <div
              className="readout"
              style={{ left: "clamp(60px," + left + ",100% - 60px)" }}
            >
              {point.label}
              <b>{point.value.toFixed(digits)}</b>
            </div>
          </>
        )}
      </div>
      <div className="dates">
        {[0, 1, 2, 3, 4].map((n) => (
          <span key={n}>{data[Math.round((n * end) / 4)].label}</span>
        ))}
      </div>
    </div>
  );
}
