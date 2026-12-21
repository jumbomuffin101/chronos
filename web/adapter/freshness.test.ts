import test from "node:test";
import assert from "node:assert/strict";
import {
  eastern,
  reason,
  referenceStatus,
  type Reference,
} from "./paper-model";
import { PaperAccount } from "./paper";
import { stale } from "./market";

test("ET axes, history and tooltips wrap midnight, noon and both DST edges", () => {
  for (const [iso, full, axis] of [
    ["2026-12-21T18:00:00Z", "Dec 21, 1:00:00 PM EST", "1:00 PM"],
    ["2026-12-22T02:12:29Z", "Dec 21, 9:12:29 PM EST", "9:12 PM"],
    ["2026-12-21T05:00:00Z", "Dec 21, 12:00:00 AM EST", "12:00 AM"],
    ["2026-12-21T17:00:00Z", "Dec 21, 12:00:00 PM EST", "12:00 PM"],
    ["2026-03-08T06:59:59Z", "Mar 8, 1:59:59 AM EST", "1:59 AM"],
    ["2026-03-08T07:00:00Z", "Mar 8, 3:00:00 AM EDT", "3:00 AM"],
    ["2026-11-01T05:30:00Z", "Nov 1, 1:30:00 AM EDT", "1:30 AM"],
    ["2026-11-01T06:30:00Z", "Nov 1, 1:30:00 AM EST", "1:30 AM"],
  ]) {
    assert.equal(eastern(iso), full);
    assert.equal(eastern(Date.parse(iso), true), axis);
    assert.match(
      eastern(iso, true, true),
      /^(?:[1-9]|1[012]):\d\d:\d\d [AP]M$/,
    );
  }
  assert.equal(eastern("invalid"), "—");
});
test("stream timing, clock skew and delayed delivery do not extend paper eligibility", () => {
  const t = Date.parse("2026-12-21T18:00:00Z");
  let now = t;
  const quote = (ms: number) => ({
    at: new Date(ms).toISOString(),
    bid: 99,
    ask: 100,
  });
  let ref: Reference = { connected: true, quote: quote(t) };
  const a = new PaperAccount(
    ":memory:",
    () => ref,
    "Synthetic fixture",
    () => now,
  );
  const view = () => a.view("MSFT");
  let seq = 0;
  const send = () =>
    a.submit({
      ticker: "MSFT",
      side: "buy",
      id: "timing-test-" + seq++,
      quantity: 1,
    });
  try {
    assert.equal(send().status, "filled");
    assert.equal(view().lastValidAt, quote(t).at);
    assert.equal(
      referenceStatus(
        { connected: true, quote: { ...quote(t), at: "bad" } },
        now,
      ),
      "Invalid timestamp",
    );
    for (const ahead of [1, 1211, 1246]) {
      ref.quote = quote(t + ahead);
      assert.equal(view().reason, "Waiting for quote time");
      assert.equal(view().lastValidAt, quote(t).at);
      assert.equal(view().equity, null);
      assert.equal(reason(ref, now), "Stale quote");
      assert.equal(send().status, "rejected");
    }
    now = t + 1246;
    assert.equal(view().reason, "");
    now += 10000;
    assert.equal(view().reason, "");
    now++;
    assert.equal(stale(ref.quote!.at, now), false);
    assert.equal(view().reason, "Quote expired");
    assert.equal(view().lastValidAt, quote(t + 1246).at);
    assert.equal(send().status, "rejected");
    ref.quote = quote(now - 45000);
    assert.equal(send().status, "rejected");
    ref.quote = quote(now);
    assert.equal(view().reason, "");
    ref.connected = false;
    assert.equal(view().reason, "Feed offline");
    assert.equal(send().status, "rejected");
    ref = { connected: true, quote: null };
    assert.equal(view().reason, "Waiting for quote");
    assert.equal(send().status, "rejected");
    ref.quote = { ...quote(now), bid: 101 };
    assert.equal(send().status, "rejected");
    ref.quote = quote(now);
    assert.equal(view().reason, "");
    now = Date.parse("2026-12-21T21:00:00Z");
    ref.quote = quote(now);
    assert.equal(view().reason, "Market closed");
    assert.equal(send().status, "rejected");
    assert.equal(view().cash, "99900000000");
    assert.equal(view().positions[0].quantity, 1);
  } finally {
    a.close();
  }
});
