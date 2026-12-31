import Terminal from "../site/terminal";
import { sample } from "../research/demo";
export default function Page() {
  const tape = sample("trend").rows.map(([, at, , , bid, ask]) => ({
    at,
    bid,
    ask,
  }));
  return <Terminal tape={tape} />;
}
