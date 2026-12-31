import { test } from "node:test";
import assert from "node:assert/strict";
import { chromium } from "playwright";
import { spawn, execFileSync } from "node:child_process";
import { once } from "node:events";
import { createServer } from "node:net";
import { join } from "node:path";
import { readFileSync } from "node:fs";
import { createHash } from "node:crypto";
import { tsImport } from "tsx/esm/api";
import { setTimeout as delay } from "node:timers/promises";
test(
  "public production build isolates real historical references, synthetic orders and reports",
  { timeout: 90000 },
  async (t) => {
    const portProbe = createServer().listen(0, "127.0.0.1");
    await once(portProbe, "listening");
    const port = portProbe.address().port;
    await new Promise((resolve) => portProbe.close(resolve));
    const base = "http://127.0.0.1:" + port;
    const child = spawn(
      process.execPath,
      [
        "node_modules/next/dist/bin/next",
        "start",
        "-H",
        "127.0.0.1",
        "-p",
        String(port),
      ],
      { env: { ...process.env, CHRONOS_PUBLIC_SITE: "1" }, stdio: "inherit" },
    );
    t.after(() => child.kill("SIGTERM"));
    let home;
    for (let n = 0; n < 60 && !home; n++) {
      await delay(200);
      home = await fetch(base).catch(() => null);
    }
    assert.equal(home?.status, 200);
    assert.match(
      home.headers.get("content-security-policy"),
      /connect-src 'self'/,
    );
    assert.equal(home.headers.get("set-cookie"), null);
    // Full response bytes from the prerendered route bodies at 59ba2f0.
    const samples = {
      "bars-hold.json":
        "76f3f5b694ff45c7265ec37b27aaa29159d83e4500090a21e37aacc72b766708",
      "bars.json":
        "1cb069aaca58ac596a90ce37059366249e6e806c9d144d9737aba1013ad0cdc0",
      "gaps-hold.json":
        "6820fb701915c8d77a9f0957508443f2aa7f836c0678c3b5081cfb66a7c25b16",
      "gaps.json":
        "2c80b2629f9b1446a02ff6d44b17793a0a16e9791b4c2633290f7cb44421144b",
      "slow-hold.json":
        "41fa3fdc2aede575b3e8f75ed8e3a70b0b9bec9dd7b0ad7161c28e6ae4a7dc05",
      "slow.json":
        "6acacd2c9e33a27a530cb6d20c524849a8ce87c1a9c92ee3a9948ea3e7060f5d",
      "swing-hold.json":
        "41fa3fdc2aede575b3e8f75ed8e3a70b0b9bec9dd7b0ad7161c28e6ae4a7dc05",
      "swing.json":
        "fc85f475c3301a57491b1b0f5c9fb375749e893e90732ea7b402c20226dae881",
      "trend-hold.json":
        "41fa3fdc2aede575b3e8f75ed8e3a70b0b9bec9dd7b0ad7161c28e6ae4a7dc05",
      "trend.json":
        "9dead76456789e4844d1d5669765ccadb7530db5bbcc4cff269b78e1aa196747",
    };
    const routes = JSON.parse(
      readFileSync(".next/server/app-paths-manifest.json", "utf8"),
    );
    assert.ok(
      !Object.keys(routes).some((path) => path.startsWith("/samples/")),
    );
    const { validate, pair } = await tsImport(
      "../research/validate.ts",
      import.meta.url,
    );
    async function sample(name) {
      const response = await fetch(base + "/samples/" + name);
      assert.equal(response.status, 200, name);
      assert.match(
        response.headers.get("content-type"),
        /^application\/json\b/,
      );
      const bytes = Buffer.from(await response.arrayBuffer());
      assert.equal(
        createHash("sha256").update(bytes).digest("hex"),
        samples[name],
        name,
      );
      return validate(bytes.toString("utf8"));
    }
    for (const id of ["bars", "gaps", "slow", "swing", "trend"]) {
      pair(await sample(id + ".json"), await sample(id + "-hold.json"));
    }
    for (const path of [
      "/api/session",
      "/api/health",
      "/ws",
      "/paper",
      "/samples/unlisted.json",
    ])
      assert.equal((await fetch(base + path)).status, 404, path);
    const records = JSON.parse(readFileSync("site/ecb-2025.json", "utf8"));
    assert.equal(Object.keys(records).length, 255);
    assert.equal(records["2025-12-31"].USD, "1.175");
    const browser = await chromium.launch();
    const csv = readFileSync("adapter/research/synthetic-cross.csv");
    const expected = JSON.parse(
      execFileSync(
        process.execPath,
        [
          "--import",
          "tsx",
          "adapter/research/run.ts",
          "selected-ticks",
          "user-file",
          "local",
          "ticks",
          "cross",
          "AAPL",
          "--json",
        ],
        { input: csv, encoding: "utf8" },
      ),
    );
    t.after(() => browser.close());
    for (const width of [1440, 768, 390]) {
      const p = await browser.newPage({
        viewport: { width, height: width === 390 ? 844 : 1000 },
        hasTouch: true,
      });
      const bad = [];
      p.on("request", (r) => {
        if (!r.url().startsWith(base + "/") || r.method() !== "GET")
          bad.push(r.url());
      });
      p.on("websocket", () => bad.push("socket"));
      p.on("pageerror", (e) => bad.push(e.message));
      p.on("console", (m) => {
        if (m.type() === "error") bad.push(m.text().slice(0, 140));
      });
      p.setDefaultTimeout(5000);
      const click = (name) =>
        p.getByRole("button", { name, exact: true }).click();
      async function check(name) {
        await p.evaluate(() => window.scrollTo(0, 0));
        if (process.env.SITE_SHOTS)
          await p.screenshot({
            path: join(process.env.SITE_SHOTS, name + "-" + width + ".png"),
            fullPage: true,
          });
        assert.equal(
          await p.evaluate(() => document.documentElement.scrollWidth),
          width,
          name,
        );
      }
      await p.goto(base, { waitUntil: "networkidle" });
      await p.getByText("EUR / USD", { exact: true }).waitFor();
      await check("markets");
      await click("1M");
      await p.getByRole("button", { name: /EUR\/JPY/ }).tap();
      await p.getByText("EUR / JPY", { exact: true }).waitFor();
      await p.getByLabel("Daily reference rate").press("Home");
      await p.locator(".readout").waitFor();
      await p.getByLabel("Conversion amount").fill("10");
      assert.match(await p.locator("output").innerText(), /1,840.90/);
      await click("Reverse conversion");
      await click("Simulator");
      await check("simulator");
      await click("Simulate buy");
      await p.getByText(/Simulated fill/).waitFor();
      await click("Sell");
      await click("Simulate sell");
      assert.equal(await p.locator(".trades>div").count(), 2);
      await click("Buy");
      await click("Limit");
      await p.getByLabel("Quantity").fill("1000");
      await p.getByLabel(/Limit price/).fill("1");
      await click("Simulate buy");
      await click("Next quote →");
      await click("Cancel limit");
      await p.getByText(/order canceled/).waitFor();
      await click("Research");
      await p.getByText("Portfolio equity").waitFor();
      await check("research");
      await p.getByLabel("Compare with").selectOption("swing");
      await p.getByText(/Matching recorded inputs/).waitFor();
      await p.getByLabel("Compare with").selectOption("gaps");
      await p.getByText(/Not directly comparable/).waitFor();
      await p.getByLabel("Compare with").selectOption("");
      await p.getByLabel("Experiment", { exact: true }).selectOption("bars");
      await p.getByText(/No recorded executions/).waitFor();
      const report = await (
        await p.request.get(base + "/samples/slow.json")
      ).body();
      await p.getByLabel("Import A", { exact: true }).setInputFiles({
        name: "sample.json",
        buffer: report,
        mimeType: "application/json",
      });
      await p.getByText(/Imported data/).waitFor();
      await p.getByText("Run a CSV backtest", { exact: true }).click();
      const input = p.getByLabel("Tick CSV", { exact: true });
      await input.setInputFiles({
        name: "sample.csv",
        mimeType: "text/csv",
        buffer: csv,
      });
      await click("Run backtest");
      await p
        .getByText(/Loaded AAPL in A/)
        .waitFor({ timeout: 10000 })
        .catch(async (e) => {
          console.log(
            await p.locator(".labIntro [role=status]").textContent(),
            bad,
          );
          throw e;
        });
      await p.getByText(/Fingerprints/).click();
      await p.getByText(expected.sha256, { exact: true }).waitFor();
      await check("backtest");
      await input.setInputFiles({
        name: "bad.csv",
        mimeType: "text/csv",
        buffer: Buffer.from("<script>"),
      });
      await click("Run backtest");
      await p.getByText(/Could not validate/).waitFor();
      await p.getByText(expected.sha256, { exact: true }).waitFor();
      await click("Architecture");
      await check("architecture");
      await click("Simulator");
      assert.equal(await p.locator(".trades>div").count(), 2);
      assert.deepEqual(bad, []);
      assert.deepEqual(await p.context().cookies(), []);
      assert.deepEqual(
        await p.evaluate(() => [localStorage.length, sessionStorage.length]),
        [0, 0],
      );
      await p.close();
    }
  },
);
