import { useState } from "react";
import { tickers, supported } from "../adapter/market";
import { type Pair, pair, validate } from "../research/validate";

export function Backtest({
  put,
  disabled,
}: {
  put: (slot: string, model: Pair) => void;
  disabled: boolean;
}) {
  const [busy, wait] = useState(false),
    [status, notify] = useState("");
  async function run(form: HTMLFormElement) {
    const data = new FormData(form);
    const file = data.get("csv"),
      symbol = data.get("symbol"),
      fast = Number(data.get("fast")),
      slow = Number(data.get("slow"));
    if (
      !(file instanceof File) ||
      !file.size ||
      file.size > 131072 ||
      !supported(symbol)
    )
      return notify("Select a tick CSV up to 128 KiB.");
    if (
      !Number.isInteger(fast) ||
      !Number.isInteger(slow) ||
      fast < 1 ||
      slow <= fast ||
      slow > 64
    )
      return notify("Use whole windows with 1 ≤ fast < slow ≤ 64.");
    wait(true);
    notify("Replaying observations…");
    try {
      const { canonical, fromCsv } =
        await import("../adapter/research/history");
      const { report } = await import("../adapter/research/report");
      const text = new TextDecoder("utf-8", { fatal: true }).decode(
        await file.arrayBuffer(),
      );
      if (text.trimEnd().split("\n").length > 1201) throw Error("row limit");
      const history = fromCsv(
        {
          dataset: "selected-ticks",
          source: "user-file",
          provenance: "local",
          resolution: "ticks",
        },
        text,
      );
      if (
        !history.events.some(
          (e) =>
            e.symbol === symbol &&
            e.kind === "quote" &&
            e.session === "regular",
        )
      )
        return notify(
          "No eligible regular-session bid/ask for this symbol. Check the symbol and 2026–2028 calendar.",
        );
      const result = await validate(
        canonical(report(history, symbol, { name: "cross", fast, slow })),
      );
      const hold = await validate(
        canonical(report(history, symbol, { name: "hold" })),
      );
      const slot = String(data.get("slot"));
      put(slot, pair(result, hold));
      notify(
        "Loaded " +
          symbol +
          " in " +
          slot +
          " · " +
          result.dataset.events +
          " observations · " +
          result.metrics.fills +
          " simulated fills",
      );
    } catch {
      notify(
        "Could not validate this CSV or report. Check the tick format, row limit, time order and quote values.",
      );
    } finally {
      wait(false);
    }
  }
  return (
    <section className="labIntro">
      <div>
        <small className="overline">Strategy research</small>
        <h1>Backtesting</h1>
        <p>
          Compare synthetic presets or run a moving average crossover on
          permitted local quotes.
        </p>
      </div>
      <details>
        <summary>Run a CSV backtest</summary>
        <p>
          Files stay in this tab. Use up to 1,200 tick rows (128 KiB) in the{" "}
          <a
            href="https://github.com/jumbomuffin101/chronos/blob/main/docs/v1.5-replay.md"
            target="_blank"
            rel="noreferrer"
          >
            Chronos CSV format ↗
          </a>
          . Regular sessions only, 2026–2028. Orders use the next eligible quote
          and assume full size.
        </p>
        <form
          onSubmit={(e) => {
            e.preventDefault();
            if (!busy && !disabled) void run(e.currentTarget);
          }}
        >
          <label>
            Tick CSV
            <input type="file" name="csv" accept=".csv,text/csv" required />
          </label>
          <label>
            Symbol
            <select name="symbol">
              {tickers.map((t) => (
                <option key={t}>{t}</option>
              ))}
            </select>
          </label>
          <label>
            Fast
            <input
              type="number"
              name="fast"
              min={1}
              max={63}
              defaultValue={3}
              required
            />
          </label>
          <label>
            Slow
            <input
              type="number"
              name="slow"
              min={2}
              max={64}
              defaultValue={8}
              required
            />
          </label>
          <label>
            Result
            <select name="slot">
              <option>A</option>
              <option>B</option>
            </select>
          </label>
          <button className="primary" disabled={disabled || busy}>
            Run backtest
          </button>
        </form>
        <p role="status">{status}</p>
      </details>
    </section>
  );
}
