import assert from "node:assert/strict";
import { paperFlow } from "./paper.mjs";
import { spawn } from "node:child_process";
import { once } from "node:events";
import { mkdir } from "node:fs/promises";
import net from "node:net";
import path from "node:path";
import test from "node:test";
import { chromium } from "playwright";
import { tsImport } from "tsx/esm/api";
import AxeBuilder from "@axe-core/playwright";

const root = path.resolve(process.env.CHRONOS_PROJECT_ROOT ?? "..");
async function freePort() {
  const s = net.createServer();
  await new Promise((resolve, reject) => {
    s.once("error", reject);
    s.listen(0, "127.0.0.1", resolve);
  });
  const port = s.address().port;
  await new Promise((resolve) => s.close(resolve));
  return port;
}
async function assertPortAvailable(port) {
  const server = net.createServer();
  await new Promise((resolve, reject) => {
    server.once("error", reject);
    server.listen(port, "127.0.0.1", resolve);
  });
  await new Promise((resolve) => server.close(resolve));
}
async function waitText(locator, text) {
  await locator.filter({ hasText: text }).first().waitFor({ timeout: 10000 });
}

test(
  "two browser sessions trade through the real exchange",
  { timeout: 240000 },
  async (t) => {
    const ports = new Set();
    while (ports.size < 3) ports.add(await freePort());
    const [gateway, adapter, web] = ports;
    const child = spawn(
      process.execPath,
      [path.join(root, "scripts/chronos-dev.mjs")],
      {
        cwd: root,
        env: {
          ...process.env,
          ALPACA_API_KEY_ID: "",
          CHRONOS_PAPER_PATH: ":memory:",
          ALPACA_API_SECRET_KEY: "",
          CHRONOS_WEB_DIR: process.cwd(),
          CHRONOS_GATEWAY_PORT: String(gateway),
          CHRONOS_ADAPTER_PORT: String(adapter),
          CHRONOS_WEB_PORT: String(web),
        },
        stdio: ["ignore", "pipe", "pipe"],
      },
    );
    let output = "";
    child.stdout.on("data", (chunk) => {
      output += chunk;
    });
    child.stderr.on("data", (chunk) => {
      output += chunk;
    });
    t.after(async () => {
      if (child.exitCode === null && child.signalCode === null) {
        child.kill("SIGTERM");
        await Promise.race([
          once(child, "close"),
          new Promise((resolve) => {
            const timer = setTimeout(resolve, 6000);
            timer.unref();
          }),
        ]);
        if (child.exitCode === null && child.signalCode === null)
          child.kill("SIGKILL");
      }
      for (const port of [gateway, adapter, web])
        await assertPortAvailable(port);
    });
    await new Promise((resolve, reject) => {
      const timer = setTimeout(
        () => reject(new Error(`startup timeout: ${output}`)),
        150000,
      );
      const poll = setInterval(() => {
        if (output.includes("Chronos local simulation ready:")) {
          clearInterval(poll);
          clearTimeout(timer);
          resolve();
        } else if (child.exitCode !== null) {
          clearInterval(poll);
          clearTimeout(timer);
          reject(new Error(`startup failed: ${output}`));
        }
      }, 100);
    });
    const browser = await chromium.launch({ headless: true });
    t.after(() => browser.close());
    await paperFlow(browser, `http://127.0.0.1:${web}`, gateway);
    const a = await browser.newContext({
      viewport: { width: 1440, height: 900 },
    });
    const b = await browser.newContext({
      viewport: { width: 1440, height: 900 },
    });
    const seller = await a.newPage(),
      buyer = await b.newPage();
    const errors = [];
    seller.on("pageerror", (err) => errors.push(err.message));
    seller.on("console", (m) => {
      if (m.type() === "error" && !m.text().includes("WebSocket connection"))
        errors.push(m.text().slice(0, 500));
    });
    // Only research data uses a deterministic fixture. /ws still serves the C++ sessions.
    let stream;
    const at = "2025-01-02T20:59:32Z";
    const { createAdapter } = await tsImport(
      "../adapter/server.ts",
      import.meta.url,
    );
    const fixture = createAdapter(
      gateway,
      `http://127.0.0.1:${web}`,
      undefined,
      {
        watch(ticker, send) {
          stream = send;
          const base = ticker === "NVDA" ? 120 : 210;
          const prices = Array.from(
            { length: 391 },
            (_, i) =>
              Math.round(
                100 *
                  (base +
                    i / 62 +
                    Math.sin(i / 17) +
                    0.67 * Math.sin(i / 6) +
                    0.21 * Math.sin(i * 41)),
              ) / 100,
          );
          const bars = prices.slice(1).map((close, i) => ({
            time: Date.parse("2025-01-02T14:30:00Z") / 1000 + 60 * i,
            open: prices[i],
            close,
            high: Math.max(close, prices[i]) + 0.15,
            low: Math.min(close, prices[i]) - 0.15,
            volume:
              100 + ((i * 127) % 683) + Math.round(660 * Math.cos(i / 21) ** 8),
          }));
          send({
            fixture: true,
            status: "offline",
            history: "ready",
            bars,
            previous: base,
            trade: { at, price: base + 5, size: 25 },
            quote: { at, bid: base + 5.49, ask: base + 5.51 },
          });
          return () => {};
        },
      },
    );
    fixture.server.listen(0, "127.0.0.1");
    await once(fixture.server, "listening");
    t.after(() => fixture.close());
    await seller.addInitScript((port) => {
      window.WebSocket = class extends WebSocket {
        constructor(url, protocols) {
          if (String(url).endsWith("/market"))
            url = "ws://127.0.0.1:" + port + "/market";
          super(url, protocols);
        }
      };
    }, fixture.server.address().port);
    const health = await fetch(`http://127.0.0.1:${adapter}/health`);
    assert.equal(health.status, 200);
    assert.equal((await health.json()).gatewayTcp, true);
    // Force one refused upgrade, then let the real browser retry the real adapter.
    await buyer.addInitScript(() => {
      window.WebSocket = class extends WebSocket {
        constructor(url, protocols) {
          if (String(url).endsWith("/ws") && !sessionStorage.allowAdapter) {
            url += "/unavailable";
          }
          super(url, protocols);
        }
      };
    });
    await Promise.all([
      seller.goto(`http://127.0.0.1:${web}`, { timeout: 120000 }),
      buyer.goto(`http://127.0.0.1:${web}`, { timeout: 120000 }),
    ]);
    for (const page of [seller, buyer])
      await page.getByRole("button", { name: "Exchange Simulation" }).click();
    await waitText(buyer.locator(".session-warning"), "Retrying connection");
    await buyer.evaluate(() => {
      sessionStorage.allowAdapter = "1";
    });
    await Promise.all([
      waitText(seller.locator(".top-meta"), "FEED LIVE"),
      waitText(buyer.locator(".top-meta"), "FEED LIVE"),
    ]);
    await seller.getByRole("button", { name: "SELL", exact: true }).click();
    await seller.getByLabel("LIMIT PRICE ticks").fill("100");
    await seller.getByLabel("QUANTITY units").fill("5");
    await seller.getByRole("button", { name: "Submit sell order" }).click();
    await waitText(seller.locator("tbody tr"), "resting");
    await waitText(buyer.locator(".overview"), "5 units");
    assert.equal(
      await buyer.locator("tbody tr").count(),
      0,
      "seller private order leaked to buyer",
    );
    await buyer.getByLabel("ORDER TYPE").selectOption("market");
    await buyer.getByLabel("QUANTITY units").fill("3");
    await buyer.getByRole("button", { name: "Submit buy order" }).click();
    await waitText(buyer.locator("tbody tr"), "filled");
    await waitText(seller.locator("tbody tr"), "partial fill");
    await waitText(buyer.locator(".trade-table"), "100");
    await waitText(seller.locator(".overview"), "2 units");
    assert.match(await buyer.locator("tbody").innerText(), /BUY/);
    assert.doesNotMatch(await buyer.locator("tbody").innerText(), /SELL/);
    const screenshots = process.env.CHRONOS_SCREENSHOTS;
    if (screenshots) await mkdir(screenshots, { recursive: true });
    await waitText(buyer.locator(".stocks"), "Market data not connected");
    if (screenshots)
      await buyer.screenshot({
        path: path.join(screenshots, "simulation.png"),
        fullPage: true,
      });
    await seller.getByLabel("Search ticker").fill("nvd");
    await seller.getByRole("button", { name: "NVDA" }).click();
    await waitText(seller.locator(".tape-row"), "$125.00");
    stream({ trade: { at, price: 125.5, size: 40 } });
    await waitText(seller.locator(".tape-row"), "+$5.50 (+4.58%)");
    await waitText(seller.locator(".stock-info"), "Quote stale");
    await waitText(seller.locator(".tape-row"), "SYNTHETIC FIXTURE");
    await seller.getByRole("button", { name: "15m", exact: true }).click();
    await waitText(seller.locator(".ohlc"), "3:45:00 PM EST");
    await seller.getByRole("button", { name: "5m", exact: true }).click();
    await waitText(seller.locator(".ohlc"), "3:55:00 PM EST");
    await seller.locator(".candles canvas").first().waitFor();
    assert.equal(await seller.locator(".symbol-chip").innerText(), "SYMBOL 1");
    assert.equal(
      await seller.getByLabel("LIMIT PRICE ticks").inputValue(),
      "100",
    );
    await waitText(seller.locator("tbody tr"), "partial fill");
    for (const [name, width, height] of [
      ["desktop-1440", 1440, 900],
      ["desktop-1920", 1920, 1080],
      ["tablet-768", 768, 1024],
      ["mobile-375", 375, 812],
    ]) {
      await seller.setViewportSize({ width, height });
      await seller.waitForFunction(
        () => document.documentElement.scrollWidth <= innerWidth,
        null,
        { timeout: 5000 },
      );
      assert.equal(
        await seller.evaluate(
          () => document.documentElement.scrollWidth <= innerWidth,
        ),
        true,
        `${name} overflows`,
      );
      if (screenshots)
        await seller.screenshot({
          path: path.join(screenshots, `${name}.png`),
          fullPage: true,
        });
    }
    const accessibility = await new AxeBuilder({ page: seller })
      .withTags(["wcag2a", "wcag2aa"])
      .analyze();
    assert.deepEqual(errors, []);
    assert.deepEqual(
      accessibility.violations.map((v) => ({
        id: v.id,
        nodes: v.nodes.map((n) => ({
          target: n.target,
          summary: n.failureSummary,
        })),
      })),
      [],
    );
    await seller.setViewportSize({ width: 375, height: 812 });
    const orders = seller.getByRole("region", { name: /Session orders/ });
    await orders.focus();
    assert.equal(
      await orders.evaluate((element) => element === document.activeElement),
      true,
    );
    await seller.keyboard.press("ArrowRight");
    await seller.waitForFunction(
      () => document.querySelector(".scroll-table").scrollLeft > 0,
    );
    await seller.getByRole("button", { name: "Cancel", exact: true }).click();
    await waitText(seller.locator("tbody tr"), "cancelled");
    await seller.getByLabel("LIMIT PRICE ticks").fill("1000001");
    await seller.getByLabel("QUANTITY units").fill("1");
    await seller.getByRole("button", { name: "Submit sell order" }).click();
    await waitText(seller.locator("tbody tr"), "resting");
    await buyer.getByLabel("QUANTITY units").fill("1");
    await buyer.getByRole("button", { name: "Submit buy order" }).click();
    await waitText(buyer.locator("tbody tr"), "Market price bound");
    if (screenshots)
      await buyer.screenshot({
        path: path.join(screenshots, "risk.png"),
        fullPage: true,
      });
    await seller.getByRole("button", { name: "Cancel", exact: true }).click();
    await waitText(seller.locator("tbody tr").first(), "cancelled");
    await seller.getByLabel("LIMIT PRICE ticks").fill("101");
    await seller.getByRole("button", { name: "Submit sell order" }).click();
    await waitText(seller.locator("tbody tr").first(), "resting");
    child.kill("SIGTERM");
    await waitText(seller.locator(".top-meta"), "BROWSER DISCONNECTED");
    await waitText(seller.locator("tbody tr").first(), "uncertain");
    await waitText(seller.locator(".session-warning"), "cannot recover");
  },
);
