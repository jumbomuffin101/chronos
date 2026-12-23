import assert from "node:assert/strict";
import { once } from "node:events";
import { mkdtemp, mkdir } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { tsImport } from "tsx/esm/api";
import AxeBuilder from "@axe-core/playwright";

export async function paperFlow(browser, origin, gateway) {
  const { createAdapter } = await tsImport(
    "../adapter/server.ts",
    import.meta.url,
  );
  const { PaperAccount } = await tsImport(
    "../adapter/paper.ts",
    import.meta.url,
  );
  const file = path.join(
    await mkdtemp(path.join(tmpdir(), "chronos-paper-test-")),
    "paper.sqlite",
  );
  const now = Date.parse("2026-12-21T18:00:00Z");
  let bid = 99.98,
    age = 0,
    ask = 100,
    active = true;
  const quote = () => ({ at: new Date(now - age).toISOString(), bid, ask });
  const subscribers = new Set();
  const provider = {
    reference() {
      return { connected: active, quote: quote(), previous: 97 };
    },
    watch(symbol, send) {
      const prices = Array.from(
        { length: 211 },
        (_, i) =>
          Math.round(
            (91 +
              i * 0.046 +
              Math.sin(i / 15) * 1.65 +
              Math.sin(i / 3.5) * 0.6 +
              Math.cos(i * 3.7) * 0.27) *
              100,
          ) / 100,
      );
      const bars = prices.slice(1).map((close, i) => ({
        time: now / 1000 - 60 * (210 - i),
        open: prices[i],
        close,
        high: Math.max(prices[i], close) + 0.18,
        low: Math.min(prices[i], close) - 0.18,
        volume: Math.round(
          220 + Math.sin(i / 13) ** 6 * 910 + ((i * 71) % 561),
        ),
      }));
      const push = () =>
        send({
          bars,
          fixture: true,
          history: "ready",
          status: "offline",
          previous: 97,
          quote: quote(),
          trade: { at: quote().at, price: bid, size: 60 },
        });
      subscribers.add(push);
      push();
      return () => subscribers.delete(push);
    },
  };
  async function start(port) {
    const adapter = createAdapter(
      gateway,
      origin,
      undefined,
      provider,
      new PaperAccount(
        file,
        provider.reference,
        "Synthetic fixture",
        () => now,
      ),
    );
    adapter.server.listen(port, "127.0.0.1");
    await once(adapter.server, "listening");
    return adapter;
  }
  let current = await start(0);
  const port = current.server.address().port;
  const ctx = await browser.newContext({
    viewport: { width: 1440, height: 1000 },
  });
  const page = await ctx.newPage(),
    errors = [];
  page.on("pageerror", (e) => errors.push(e.message));
  const shots = process.env.CHRONOS_SCREENSHOTS;
  const wait = (selector, text) =>
    page
      .locator(selector)
      .filter({ hasText: text })
      .first()
      .waitFor({ timeout: 10000 });
  const button = (name) => page.getByRole("button", { name, exact: true });
  const quantity = page.getByLabel("Shares", { exact: true });
  async function capture(width, height) {
    await page.setViewportSize({ width, height });
    await page.waitForFunction(
      () => document.documentElement.scrollWidth <= innerWidth,
      null,
      { timeout: 4000 },
    );
    await page.waitForTimeout(250);
    if (shots) {
      await mkdir(shots, { recursive: true });
      await page.screenshot({
        path: path.join(shots, "paper-" + width + ".png"),
        fullPage: true,
      });
    }
  }
  try {
    await page.addInitScript((port) => {
      window.WebSocket = class extends WebSocket {
        constructor(url, protocols) {
          const u = new URL(url, location.href);
          if (["/market", "/paper"].includes(u.pathname)) u.port = port;
          super(u.toString(), protocols);
        }
      };
    }, port);
    await page.goto(origin);
    await wait(".equity", "$100,000.00");
    await button("AAPL").click();
    await wait(".ticket-title", "AAPL");
    await page.getByLabel("Search ticker").fill("ms");
    await button("MSFT").click();
    await wait(".ticket-title", "MSFT");
    await quantity.fill("1001");
    await wait(".feedback", "Insufficient buying power");
    assert.ok(await button("Buy MSFT").isDisabled());
    await quantity.fill("10");
    await button("Buy MSFT").click();
    await wait(".feedback", "Paper fill");
    await wait(".account", "$99,000.00");
    await wait(".lots", "MSFT");
    await wait(".quote-state", "1:00:00 PM EST");
    const buttonTop = async () => (await button("Buy MSFT").boundingBox()).y;
    age = -1200;
    await wait(".quote-state", "Waiting for quote time");
    assert.ok(await button("Buy MSFT").isDisabled());
    const y = await buttonTop();
    age = 10001;
    await wait(".quote-state", "Quote expired");
    await wait(".equity", "Valuation paused");
    await wait(".account", "$99,000.00");
    assert.equal(await buttonTop(), y);
    assert.ok(await button("Buy MSFT").isDisabled());
    assert.equal(
      await page
        .locator(".feedback")
        .innerText()
        .then((s) => s.includes("Stale quote")),
      false,
    );
    if (shots) {
      await mkdir(shots, { recursive: true });
      await page.screenshot({
        path: path.join(shots, "expired.png"),
        fullPage: true,
      });
    }
    age = 0;
    await wait(".quote-state", "Eligible");
    assert.ok(await button("Buy MSFT").isEnabled());
    active = false;
    await wait(".ticket", "Feed offline");
    assert.ok(await button("Buy MSFT").isDisabled());
    active = true;
    bid = 105;
    ask = 105.02;
    for (const send of subscribers) send();
    await wait(".lots", "$50.00");
    await button("Sell").click();
    await quantity.fill("11");
    await wait(".feedback", "Insufficient shares");
    await quantity.fill("4");
    await button("Sell MSFT").click();
    await wait(".feedback", "sell 4 MSFT");
    await wait(".account", "$20.00");
    await wait(".lots", "$30.00");
    await wait(".account", "$99,420.00");
    await page.reload();
    await wait(".account", "$99,420.00");
    const closed = once(current.server, "close");
    current.close();
    await closed;
    await wait(".feedback", "Connecting");
    current = await start(port);
    await wait(".equity", "$100,050.00");
    await wait(".lots", "$30.00");
    await button("Activity").click();
    await wait(".holdings", "2 of 2");
    await wait(".decision time", "1:00:00 PM EST");
    if (shots)
      await page.screenshot({
        path: path.join(shots, "history.png"),
        fullPage: true,
      });
    assert.equal(await page.locator(".holdings details").count(), 2);
    await button("Open orders").click();
    await wait(".holdings", "No open orders");
    await page.getByRole("button", { name: /^Positions/ }).click();
    await button("1m").click();
    await page.locator(".candles canvas").first().waitFor();
    await page.evaluate(() => window.scrollTo(0, 0));
    await capture(1440, 1000);
    await capture(768, 1024);
    await capture(390, 844);
    const audit = await new AxeBuilder({ page })
      .withTags(["wcag2a", "wcag2aa"])
      .analyze();
    assert.deepEqual(
      audit.violations.map((v) => [v.id, v.nodes.map((n) => n.target)]),
      [],
    );
    assert.deepEqual(errors, []);
    console.log(
      "Paper account verified across refresh and adapter restart, exactly two decisions",
    );
  } finally {
    await ctx.close();
    current.close();
  }
}
