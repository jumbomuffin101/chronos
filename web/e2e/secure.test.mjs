import { test } from "node:test";
import { register } from "tsx/cjs/api";
import { createRequire } from "node:module";
import { chromium } from "playwright";
import assert from "node:assert/strict";
import { once } from "node:events";
import { execFileSync } from "node:child_process";
import { mkdtempSync, readFileSync, unlinkSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { createHash, X509Certificate } from "node:crypto";

test(
  "loopback HTTPS signup, two browser profiles, private paper fills and logout",
  { timeout: 60000 },
  async (t) => {
    const unregister = register();
    t.after(() => unregister());
    const load = createRequire(import.meta.url);
    const { Identity, token } = load("../adapter/identity.ts");
    const { host, secureServer } = load("../adapter/secure-server.ts");
    const { assets } = load("../adapter/secure-assets.ts");
    const dir = mkdtempSync(join(tmpdir(), "chronos-browser-tls-"));
    execFileSync(
      "openssl",
      [
        "req",
        "-x509",
        "-newkey",
        "rsa:2048",
        "-nodes",
        "-days",
        "1",
        "-subj",
        "/CN=" + host,
        "-addext",
        "subjectAltName=DNS:" + host,
        "-out",
        "cert",
        "-keyout",
        "key",
      ],
      { cwd: dir, stdio: "ignore" },
    );
    const cert = readFileSync(join(dir, "cert")),
      key = readFileSync(join(dir, "key"));
    unlinkSync(join(dir, "key"));
    const pin = createHash("sha256")
      .update(
        new X509Certificate(cert).publicKey.export({
          format: "der",
          type: "spki",
        }),
      )
      .digest("base64");
    const now = Date.parse("2026-12-21T18:00:00Z"),
      auth = new Identity(":memory:", () => now);
    const quote = { at: new Date(now).toISOString(), bid: 99, ask: 100 };
    const files = await assets();
    assert.doesNotMatch(
      files.get("/client.js").data,
      /ALPACA_API_|placeholder_test_/,
    );
    const app = secureServer(
      auth,
      {
        watch(_, send) {
          send({ fixture: true, status: "streaming", quote });
          return () => {};
        },
        reference: () => ({ connected: true, quote }),
      },
      { cert, key },
      files,
      "Synthetic fixture",
    );
    t.after(() => {
      app.close();
      auth.db.close();
    });
    app.server.listen(0, "127.0.0.1");
    await once(app.server, "listening");
    const origin = "https://" + host + ":" + app.server.address().port;
    const browser = await chromium.launch({
      args: ["--ignore-certificate-errors-spki-list=" + pin],
    });
    t.after(() => browser.close());
    const password = token();
    const sockets = [];
    async function enroll(name) {
      const page = await browser.newPage();
      page.setDefaultTimeout(7000);
      page.on("websocket", (ws) => sockets.push(ws.url()));
      await page.goto(origin);
      await page.getByText("Use an invitation").click();
      assert.equal(
        await page.getByLabel("Invitation code").getAttribute("type"),
        "password",
      );
      await page.getByLabel("Username").fill(name);
      await page.getByLabel("Password", { exact: true }).fill(password);
      await page.getByLabel("Invitation code").fill(auth.invite());
      await page.getByRole("button", { name: "Create account" }).click();
      await page.getByText("Eligible", { exact: true }).waitFor();
      assert.equal(
        await page
          .getByLabel("Shares", { exact: true })
          .evaluate((input) => getComputedStyle(input).backgroundColor),
        "rgba(0, 0, 0, 0)",
      );
      return page;
    }
    const a = await enroll("alice"),
      b = await enroll("bob");
    await a.getByRole("button", { name: "Buy MSFT" }).click();
    await a.locator(".feedback").filter({ hasText: "MSFT" }).waitFor();
    await a.getByRole("button", { name: "Sell", exact: true }).click();
    const sell = a.getByRole("button", { name: "Sell MSFT" });
    await sell.hover();
    assert.equal(
      await sell.evaluate(async (element) => {
        await Promise.all(
          element.getAnimations().map((animation) => animation.finished),
        );
        return getComputedStyle(element).backgroundColor;
      }),
      "rgb(255, 136, 161)",
    );
    await a.reload();
    await a.locator(".account").filter({ hasText: "$99,900.00" }).waitFor();
    assert.match(await b.locator(".account").innerText(), /100,000\.00/);
    assert.deepEqual(
      new Set(sockets),
      new Set([
        "wss://" + host + ":" + app.server.address().port + "/paper",
        "wss://" + host + ":" + app.server.address().port + "/market",
      ]),
    );
    await a.getByText("Sign out").click();
    await a.getByRole("button", { name: "Sign in" }).waitFor();
    await a.getByLabel("Username").fill("alice");
    await a.getByLabel("Password", { exact: true }).fill(password);
    await a.getByRole("button", { name: "Sign in" }).click();
    await a.locator(".account").filter({ hasText: "$99,900.00" }).waitFor();
  },
);
