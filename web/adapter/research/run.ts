import { canonical, fromCsv, maxBytes } from "./history";
import { report, summary } from "./report";
import { replay } from "./replay";
import { supported } from "../market";
import { evaluate } from "./experiment";
import { buyAndHold, crossover } from "./strategy";

async function main() {
  const [dataset, source, provenance, resolution, ...extra] =
    process.argv.slice(2);
  if (
    (extra.length !== 0 &&
      extra.length !== 2 &&
      !(extra.length === 3 && ["--summary", "--json"].includes(extra[2]))) ||
    (provenance !== "synthetic" && provenance !== "local") ||
    (resolution !== "ticks" && resolution !== "minute")
  )
    throw Error(
      "usage: dataset source synthetic|local ticks|minute [hold|cross SYMBOL [--summary|--json]] < input.csv",
    );
  const bytes = Buffer.alloc(maxBytes);
  let length = 0;
  for await (const chunk of process.stdin) {
    if (length + chunk.length > maxBytes) throw Error("byte capacity");
    length += chunk.copy(bytes, length);
  }
  const history = fromCsv(
    { dataset, source, provenance, resolution },
    bytes.toString("utf8", 0, length),
  );
  if (extra.length) {
    const [choice, symbol] = extra;
    if (!supported(symbol) || (choice !== "hold" && choice !== "cross"))
      throw Error("strategy or symbol");
    if (extra.length === 3) {
      const result = report(history, symbol, { name: choice });
      if (extra[2] === "--summary") console.log(summary(result));
      else process.stdout.write(canonical(result));
      return;
    }
    const result = evaluate(
      history,
      symbol,
      choice === "hold" ? buyAndHold() : crossover(),
    );
    console.log(
      JSON.stringify(
        { manifest: history.manifest, result },
        (_, v) => (typeof v === "bigint" ? v.toString() : v),
        2,
      ),
    );
    return;
  }
  const driver = replay(history);
  while (driver.step() !== null) {
    /* Fold frames without retaining a second tape. */
  }
  console.log(
    JSON.stringify(
      { manifest: history.manifest, replay: driver.result() },
      null,
      2,
    ),
  );
}
main().catch((err) => {
  console.error("History rejected:", err.message);
  process.exitCode = 1;
});
