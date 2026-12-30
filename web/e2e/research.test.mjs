import { test } from "node:test";
import assert from "node:assert/strict";
import { register } from "tsx/cjs/api";
import { createRequire } from "node:module";
import { once } from "node:events";
import { join } from "node:path";
import { chromium } from "playwright";
import { createHash } from "node:crypto";

test(
  "standalone research: verified synthetic reports, inspection and isolation",
  { timeout: 90000 },
  async (t) => {
    const unregister = register();
    t.after(() => unregister());
    const load = createRequire(import.meta.url);
    const { serve } = load("../research/server.ts");
    const server = await serve(0);
    t.after(() => server.close());
    await once(server, "listening");
    const url = "http://127.0.0.1:" + server.address().port;
    assert.equal(server.address().address, "127.0.0.1");
    for (const path of ["/api/session", "/paper", "/api/orders"]) {
      assert.equal((await fetch(url + path)).status, 404);
    }
    assert.equal(
      (await fetch(url + "/trend.json", { method: "POST" })).status,
      404,
    );
    const browser = await chromium.launch();
    t.after(() => browser.close());
    const page = await browser.newPage({ hasTouch: true });
    const errors = [],
      unexpected = [];
    page.setDefaultTimeout(5000);
    page.on("pageerror", (e) => errors.push(e.message));
    page.on("websocket", () => unexpected.push("socket"));
    page.on("request", (req) => {
      if (
        req.method() !== "GET" ||
        !req.url().startsWith(url + "/") ||
        !/^\/(research\.(js|css)|(bars|trend|gaps)(-hold)?\.json)?$/.test(
          new URL(req.url()).pathname,
        )
      )
        unexpected.push(req.url());
    });
    const home = await page.goto(url);
    assert.match(
      home.headers()["content-security-policy"],
      /connect-src 'self'/,
    );
    assert.equal(home.headers()["set-cookie"], undefined);
    await page.getByText("Portfolio equity").waitFor();
    const selector = page.getByLabel("Experiment", { exact: true });
    for (const [width, height] of [
      [1440, 1000],
      [768, 1024],
      [390, 844],
    ]) {
      await page.setViewportSize({ width, height });
      await selector.blur();
      await page.getByText("Synthetic fixture", { exact: true }).waitFor();
      assert.equal(
        await page.evaluate(() => document.documentElement.scrollWidth),
        width,
      );
      if (process.env.RESEARCH_SHOTS)
        await page.screenshot({
          path: join(process.env.RESEARCH_SHOTS, "research-" + width + ".png"),
          fullPage: true,
        });
      const first = page.getByRole("button", {
        name: "Inspect fill 1",
        exact: true,
      });
      await first.press("Enter");
      await page.getByText("Reference", { exact: true }).waitFor();
      assert.match(await page.locator(".detail").innerText(), /\$140\.234022/);
      assert.equal(
        await page.evaluate(() => document.documentElement.scrollWidth),
        width,
      );
      await first.press("Enter");
      const chart = page.getByLabel("Equity observation");
      await chart.press("ArrowRight");
      const tip = page.locator(".plot").first().locator(".tip");
      await tip.waitFor();
      assert.match(await tip.innerText(), /\$100,000\.000000/);
      await chart.press("Escape");
      await tip.waitFor({ state: "hidden" });
      await chart.blur();
      await page.locator(".plot").last().tap();
      await page.locator(".plot").last().locator(".tip").waitFor();
      assert.match(
        await page.locator(".plot").last().locator(".tip").innerText(),
        /Drawdown[\s\S]+\$[0-9]+\.\d{6}/,
      );
      await selector.focus();
      await page.locator(".tip").waitFor({ state: "hidden" });
    }
    await page.locator(".plot").first().hover();
    await page.locator(".plot").first().locator(".tip").waitFor();
    await page.mouse.move(0, 0);
    await page.getByRole("button", { name: "Buy & hold" }).click();
    assert.equal(
      await page
        .getByRole("button", { name: "Buy & hold" })
        .getAttribute("aria-pressed"),
      "false",
    );
    await selector.selectOption("gaps");
    await page.getByText("SPY", { exact: true }).first().waitFor();
    await page.getByText(/Missing strategy marks/).waitFor();
    const equity = page.locator(".plot").first();
    assert.ok((await equity.locator('path[fill="url(#gain)"]').count()) > 1);
    const gapSlider = page.getByLabel("Equity observation");
    await gapSlider.press("Home");
    for (let i = 0; i < 40; i++) await gapSlider.press("ArrowRight");
    assert.match(await equity.locator(".tip").innerText(), /Unavailable/);
    await gapSlider.blur();
    assert.equal(
      await page.evaluate(() => document.documentElement.scrollWidth),
      390,
    );
    await selector.selectOption("bars");
    await page
      .getByText("No recorded executions in this experiment.")
      .waitFor();
    await page.getByText(/Unavailable · bars/).waitFor();
    assert.equal(
      await page.getByRole("button", { name: "Buy & hold" }).count(),
      0,
    );
    assert.equal(
      await page.evaluate(() => document.documentElement.scrollWidth),
      390,
    );
    await page.route("**/trend.json", async (route) => {
      const res = await route.fetch();
      const { sha256, ...body } = await res.json();
      assert.equal(sha256.length, 64);
      body.warnings.push("<img src=x onerror=alert(1)>");
      const digest = createHash("sha256")
        .update(JSON.stringify(body) + "\n")
        .digest("hex");
      await route.fulfill({
        response: res,
        body: JSON.stringify({ ...body, sha256: digest }),
      });
    });
    await selector.selectOption("trend");
    await page.getByText("<img src=x onerror=alert(1)>").waitFor();
    assert.equal(await page.locator("img").count(), 0);
    const compare = page.getByLabel("Compare with", { exact: true });
    await compare.selectOption("hold");
    await page.getByText(/Matching recorded inputs/).waitFor();
    await compare.selectOption("gaps");
    await page
      .getByText(/Not directly comparable .*symbol.*valuation coverage/)
      .waitFor();
    await compare.selectOption("");
    const read = async (path) => (await page.request.get(url + path)).body();
    const a = await read("/trend.json"),
      b = await read("/trend-hold.json");
    let requests = 0;
    page.on("request", () => requests++);
    const file = (buffer) => ({
      name: "experiment.json",
      mimeType: "application/json",
      buffer,
    });
    const importA = page.getByLabel("Import A", { exact: true });
    const chooser = page.waitForEvent("filechooser");
    await importA.press("Enter");
    await (await chooser).setFiles(file(a));
    await page.getByText(/Imported data/).waitFor();
    assert.equal(await selector.inputValue(), "A");
    assert.equal(
      await page.getByRole("button", { name: "Buy & hold" }).count(),
      0,
    );
    const touch = page.waitForEvent("filechooser");
    await page.getByLabel("Import B", { exact: true }).tap();
    await (await touch).setFiles(file(b));
    await page.getByText(/Matching recorded inputs/).waitFor();
    assert.equal(await compare.inputValue(), "B");
    await page.getByRole("button", { name: "Buy & hold" }).waitFor();
    const panel = page.getByRole("region", { name: "Experiment comparison" });
    assert.match(await panel.innerText(), /100,000\.000000/);
    assert.match(await panel.innerText(), /buy-and-hold\/1/);
    for (const [width, height] of [
      [1440, 1000],
      [768, 1024],
      [390, 844],
    ]) {
      await page.setViewportSize({ width, height });
      await page.evaluate(() => window.scrollTo(0, 0));
      assert.equal(
        await page.evaluate(() => document.documentElement.scrollWidth),
        width,
      );
      if (process.env.RESEARCH_SHOTS)
        await page.screenshot({
          path: join(
            process.env.RESEARCH_SHOTS,
            "comparison-" + width + ".png",
          ),
          fullPage: true,
        });
    }
    const altered = JSON.parse(a.toString());
    altered.metrics.exposurePct = "999.000000000";
    const badHash = Buffer.from(JSON.stringify(altered));
    delete altered.sha256;
    altered.sha256 = createHash("sha256")
      .update(JSON.stringify(altered) + "\n")
      .digest("hex");
    for (const [data, problem] of [
      [Buffer.from("{"), /incomplete/],
      [Buffer.from("{}"), /version/],
      [Buffer.alloc(2097153), /2 MiB/],
      [badHash, /fingerprint/],
      [Buffer.from(JSON.stringify(altered)), /Inconsistent/],
    ]) {
      await importA.setInputFiles(file(data));
      await page.getByRole("alert").filter({ hasText: problem }).waitFor();
      assert.equal(await selector.inputValue(), "A");
      assert.equal(await panel.count(), 1);
    }
    assert.equal(requests, 0);
    assert.deepEqual(
      await page.evaluate(() => [localStorage.length, sessionStorage.length]),
      [0, 0],
    );
    await compare.selectOption("");
    await page.route("**/bars.json", (route) => route.fulfill({ body: "{" }));
    await selector.selectOption("bars");
    await page.getByRole("alert").waitFor();
    assert.equal(await page.locator("table").count(), 0);
    assert.deepEqual(await page.context().cookies(), []);
    assert.deepEqual(unexpected, []);
    assert.deepEqual(errors, []);
  },
);
