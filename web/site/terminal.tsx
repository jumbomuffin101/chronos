"use client";
import { useState } from "react";
import { Research } from "../research/dashboard";
import { Backtest } from "./backtest";
import { Markets } from "./markets";
import { Trade, type Tick } from "./trade";
const repo = "https://github.com/jumbomuffin101/chronos";
const tabs = {
  Markets: "M3 19V5M3 19H21M6 14L10 9L14 12L21 4",
  Simulator: "M4 7H20L16 3M20 17H4L8 21",
  Research: "M9 3H15M10 3V10L4 19Q3 21 6 21H18Q21 21 20 19L14 10V3M8 15H16",
  Architecture: "M4 4H20V10H4ZM4 14H20V20H4ZM8 7H9M8 17H9",
};
type Tab = keyof typeof tabs;
function Engine() {
  return (
    <main className="shell">
      <div className="pageIntro">
        <div>
          <small className="overline">Under the hood</small>
          <h1>Exchange architecture</h1>
        </div>
        <a
          className="secondary"
          href={repo + "/blob/main/docs/architecture.md"}
        >
          Technical guide ↗
        </a>
      </div>
      <section className="panel engine">
        <small className="overline">Local exchange · C++20</small>
        <h2>From order to execution report</h2>
        <div className="stages">
          {[
            [
              "TCP gateway",
              "The local Node adapter translates browser messages into framed binary requests on loopback.",
            ],
            [
              "Risk checks",
              "The engine checks order size, ownership and exposure before a request can change the book.",
            ],
            [
              "Matching engine",
              "The best price trades first. At a given price, earlier orders have priority. Integer ticks keep prices exact.",
            ],
            [
              "Publication",
              "Private reports and public best-book events travel separately. Sequence numbers support recovery.",
            ],
          ].map(([k, v], i) => (
            <article key={k}>
              <b>0{i + 1}</b>
              <h3>{k}</h3>
              <p>{v}</p>
            </article>
          ))}
        </div>
      </section>
      <div className="detailsGrid">
        {[
          [
            "Durable recovery",
            "The experimental gateway confirms storage before installing state and publishing events. Restart checks journal continuity against an external trust anchor.",
            "durable-gateway.md",
          ],
          [
            "Private paper trading",
            "Local HTTPS, invitations and account-scoped SQLite storage protect simulated balances. Alpaca IEX supplies reference observations only to the private terminal.",
            "v1.4-execution.md",
          ],
          [
            "Deterministic research",
            "The offline evaluator processes observations in sequence. Strategies see a frozen history and fill only on later eligible quotes. Report hashes support reproducibility.",
            "v1.5-replay.md",
          ],
        ].map(([k, v, doc]) => (
          <article className="panel" key={k}>
            <h2>{k}</h2>
            <p>{v}</p>
            <a href={repo + "/blob/main/docs/" + doc}>Read the contract ↗</a>
          </article>
        ))}
      </div>
      <p>
        The public simulator uses the offline accounting model in your browser.
        The native order book and private accounts run separately on a local
        machine.
      </p>
    </main>
  );
}
export default function Terminal({ tape }: { tape: Tick[] }) {
  const [tab, set] = useState<Tab>("Markets");
  const [opened, research] = useState(false);
  function go(next: Tab) {
    set(next);
    if (next === "Research") research(true);
    window.scrollTo(0, 0);
  }
  return (
    <>
      <div className="top">
        <div className="rail">
          <button className="wordmark" onClick={() => go("Markets")}>
            <svg viewBox="0 0 38 38" width="36" height="36" aria-hidden="true">
              <path
                fill="none"
                stroke="currentColor"
                strokeWidth="5"
                d="M33 10A16 16 0 1 0 33 28"
              />
              <path
                stroke="currentColor"
                strokeWidth="3.6"
                fill="none"
                d="M10 22L16 16L21 21L34 8"
              />
            </svg>
            Chronos
          </button>
          <nav aria-label="Workspace">
            {(Object.keys(tabs) as Tab[]).map((k) => (
              <button
                key={k}
                onClick={() => go(k)}
                aria-current={tab === k ? "page" : undefined}
              >
                <svg
                  width="18"
                  height="18"
                  viewBox="0 0 24 24"
                  stroke="currentColor"
                  fill="none"
                  strokeWidth="1.8"
                  strokeLinejoin="round"
                  strokeLinecap="round"
                  aria-hidden="true"
                >
                  <path d={tabs[k]} />
                </svg>
                {k}
              </button>
            ))}
          </nav>
          <a href={repo} className="github">
            GitHub ↗
          </a>
        </div>
      </div>
      <div hidden={tab !== "Markets"}>
        <Markets trade={() => go("Simulator")} />
      </div>
      <div hidden={tab !== "Simulator"}>
        <Trade tape={tape} />
      </div>
      <div hidden={tab !== "Research"} className="lab">
        {opened && (
          <Research
            hosted
            backtest={(put, busy) => <Backtest put={put} disabled={busy} />}
          />
        )}
      </div>
      {tab === "Architecture" && <Engine />}
      <div className="foot">
        <span>Chronos · v1.5</span>
        <span>Historical data &amp; simulation only</span>
      </div>
    </>
  );
}
