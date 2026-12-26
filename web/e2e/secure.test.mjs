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

for (const version of [13, 14])
  test(
    "v" +
      version +
      " loopback HTTPS signup, two browser profiles, private paper fills and logout",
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
      let now = Date.parse("2026-12-21T18:00:00Z");
      const open = () =>
        new Identity(
          version === 14 ? join(dir, "test.sqlite") : ":memory:",
          () => now,
          version,
        );
      let auth = open(),
        observe;
      const afterBuy = version === 14 ? "$99,899.98" : "$99,900.00";
      const quote = { at: new Date(now).toISOString(), bid: 99, ask: 100 };
      const files = await assets();
      assert.doesNotMatch(
        files.get("/client.js").data,
        /ALPACA_API_|placeholder_test_/,
      );
      const create = () =>
        secureServer(
          auth,
          {
            observe(send) {
              observe = send;
              return () => {
                observe = undefined;
              };
            },
            watch(_, send) {
              send({
                fixture: true,
                status: "streaming",
                quote,
                bars: Array.from({ length: 100 }, (_, i) => {
                  const open = 98 + i / 50 + Math.sin(i * 0.35) * 0.34,
                    close = open + Math.cos(i * 0.38) * 0.18;
                  return {
                    time: now / 1000 - (100 - i) * 60,
                    open,
                    close,
                    high: Math.max(open, close) + 0.05,
                    low: Math.min(open, close) - 0.05,
                    volume: 500 + Math.round(150 * Math.sin(i)),
                  };
                }),
              });
              return () => {};
            },
            reference: () => ({ connected: true, quote }),
          },
          { cert, key },
          files,
          "Synthetic fixture",
          version === 14 ? { bps: 1, fee: "10000" } : { bps: 0, fee: "0" },
        );
      let app = create();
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
        const invitation = auth.invite();
        await page.getByLabel("Invitation code").fill(" " + invitation + " ");
        await page.context().clearCookies({ name: "__Host-entry" });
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
      await a.locator(".account").filter({ hasText: afterBuy }).waitFor();
      assert.match(await b.locator(".account").innerText(), /100,000\.00/);
      assert.deepEqual(
        new Set(sockets),
        new Set([
          "wss://" + host + ":" + app.server.address().port + "/paper",
          "wss://" + host + ":" + app.server.address().port + "/market",
        ]),
      );
      if (version === 14) {
        await a.getByRole("button", { name: /^limit$/i }).click();
        await a.getByLabel("limit price").fill("95");
        await a.getByRole("button", { name: "Buy MSFT" }).click();
        await a.getByRole("button", { name: /Open orders/ }).click();
        const cancel = a.getByRole("button", { name: /Cancel MSFT/ });
        await cancel.waitFor();
        assert.match(await a.locator(".order-list").innerText(), /95\.01/);
        await b.getByRole("button", { name: /Open orders/ }).click();
        await b.getByText(/No active day orders/).waitFor();
        for (const [width, height] of [
          [1440, 1000],
          [768, 1024],
          [390, 844],
        ]) {
          await a.setViewportSize({ width, height });
          assert.equal(
            await a.evaluate(
              () => document.documentElement.scrollWidth - innerWidth,
            ),
            0,
          );
          if (process.env.CHRONOS_SCREENSHOTS)
            await a.screenshot({
              path: join(
                process.env.CHRONOS_SCREENSHOTS,
                "orders-" + width + ".png",
              ),
              mask: [a.locator(".identity-name")],
              maskColor: "#295556",
              fullPage: true,
            });
        }
        await cancel.focus();
        await cancel.press("Enter");
        await a
          .locator(".feedback")
          .filter({ hasText: "Canceled by owner" })
          .waitFor();
        await a.getByText(/Signing out leaves DAY orders active/).waitFor();
        await a.getByText(/No active day orders/).waitFor();
        await a.getByRole("button", { name: /^stop$/i }).click();
        await a.getByLabel("stop price").fill("105");
        await a.getByRole("button", { name: "Buy MSFT" }).click();
        await a.getByRole("button", { name: /Cancel MSFT stop/ }).waitFor();
        const closed = once(app.server, "close");
        app.close();
        await closed;
        auth.db.close();
        auth = open();
        app = create();
        app.server.listen(Number(new URL(origin).port), "127.0.0.1");
        await once(app.server, "listening");
        await Promise.all([a.reload(), b.reload()]);
        await b
          .locator(".account")
          .filter({ hasText: "$100,000.00" })
          .waitFor();
        await b.getByRole("button", { name: /Open orders/ }).click();
        await b.getByText(/No active day orders/).waitFor();
        await a.getByRole("button", { name: /Open orders/ }).click();
        await a.getByRole("button", { name: /Cancel MSFT stop/ }).waitFor();
        await a
          .locator(".order-list")
          .filter({ hasText: "105.0205" })
          .waitFor();
        for (const ask of [105, 107]) {
          now += 100;
          Object.assign(quote, {
            ask,
            bid: ask - 1,
            at: new Date(now).toISOString(),
          });
          observe("MSFT");
          observe("MSFT");
        }
        await a.getByText(/No active day orders/).waitFor();
        await a.getByRole("button", { name: /Activity/ }).click();
        const rows = a.locator(".decision");
        await rows.filter({ hasText: "Rejected" }).locator("summary").click();
        await a
          .getByText(/Stop gap exceeds reserved cash/)
          .first()
          .waitFor();
        await rows.filter({ hasText: "Paper fill" }).locator("summary").click();
        await a.getByText(/Fee \$0\.01 · Total slippage \$0\.01/).waitFor();
        assert.equal(await rows.count(), 6);
      }
      await a.getByText("Sign out").click();
      await a.getByRole("button", { name: "Sign in" }).waitFor();
      await a.getByLabel("Username").fill("alice");
      await a.getByLabel("Password", { exact: true }).fill(password);
      await a.context().clearCookies({ name: "__Host-entry" });
      await a.getByRole("button", { name: "Sign in" }).click();
      await a.locator(".account").filter({ hasText: afterBuy }).waitFor();
    },
  );
