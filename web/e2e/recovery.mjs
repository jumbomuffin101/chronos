import assert from "node:assert/strict";
import { spawn, execFileSync } from "node:child_process";
import { once } from "node:events";
import { randomBytes } from "node:crypto";
import { mkdtemp, mkdir, writeFile, readFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import net from "node:net";
import path from "node:path";
import test from "node:test";
import { setTimeout as delay } from "node:timers/promises";
import { chromium } from "playwright";

const root = path.resolve("..");
const gateway = path.join(root, "build/debug/chronos_gateway");
const loopback = "127.0.0.1";
async function freePort() {
  const socket = net.createServer();
  socket.listen(0, loopback);
  await once(socket, "listening");
  const port = socket.address().port;
  await new Promise((resolve) => socket.close(resolve));
  return port;
}
async function launch(t, exe, args, env, ready) {
  const child = spawn(exe, args, {
    env: {
      ...process.env,
      ...env,
      ALPACA_API_KEY_ID: "",
      ALPACA_API_SECRET_KEY: "",
    },
    stdio: ["ignore", "pipe", "pipe"],
  });
  const exit = once(child, "close");
  let output = "";
  for (const stream of [child.stdout, child.stderr])
    stream.on("data", (chunk) => {
      output = (output + chunk).slice(-4000);
    });
  const stop = async (signal = "SIGTERM") => {
    if (child.exitCode === null && child.signalCode === null)
      child.kill(signal);
    const timer = setTimeout(() => child.kill("SIGKILL"), 6000);
    try {
      return await exit;
    } finally {
      clearTimeout(timer);
    }
  };
  t.after(async () => {
    await stop();
  });
  for (let i = 0; i < 600; i++) {
    if (ready.test(output)) return { stop, output };
    if (child.exitCode !== null || child.signalCode !== null) break;
    await delay(50);
  }
  throw Error("Service failed to start " + output);
}

const counterparty = `
from check_durable_gateway import send, receive, require
import socket, struct, sys
from pathlib import Path
secret=bytes.fromhex(Path(sys.argv[3]).read_text().splitlines()[2].split()[1])
with socket.create_connection(("127.0.0.1",int(sys.argv[1])),5) as peer:
    send(peer,1,0,struct.pack(">Q",3)+bytes.fromhex(sys.argv[2])+secret)
    require(receive(peer,2,0)==struct.pack(">Q",3))
    send(peer,16,1,struct.pack(">QIBBqQ",1,1,1,0,100,2))
    require(receive(peer,18,1)==struct.pack(">QBQ",1,0,0))
    for seq,kind,qty,price,remaining in [(3,0,0,0,2),(5,2,2,100,0)]:
        body=receive(peer,19,1)
        require(body==struct.pack(">QQQQQIBqQQ",seq,2,1,2,int(kind==2),1,kind,price,qty,remaining))
        send(peer,24,seq,body[:8])
        require(receive(peer,24,seq)==body[:8])
`;

// Build the expected trading history independently of the adapter codecs.
// Inspector verifies exchange replay. The Python reader checks exact intents,
// decisions and prior checkpoint links, including absence of a sixth command.
const audit = `
from check_durable_gateway import inspect
from pathlib import Path
import struct, sys
paths=list(map(Path, sys.argv[2:5]))
tokens=[bytes.fromhex(line.split()[1]) for line in paths[2].read_text().splitlines()]
def order(principal, request, client, side, quantity, result=0):
    return struct.pack(">BQBQQIBBqQ",3,principal,16,request,client,1,side,0,100,quantity),result
commands=[
    order(1,1,1,0,5),
    order(3,1,1,1,2),
    order(1,2,2,0,2**63,11),
    (struct.pack(">BQBQQ",3,1,17,3,1),0),
    order(1,4,3,0,1),
]
inspect(sys.argv[1],paths,tokens,commands[:int(sys.argv[5])],int(sys.argv[6]))
`;

// Drop a committed reply before it reaches the adapter. Only used in tests.
async function lostReply(t, port) {
  let dropped = false;
  const sockets = new Set();
  const relay = net.createServer((client) => {
    const upstream = net.connect(port, loopback);
    const close = () => {
      client.destroy();
      upstream.destroy();
      sockets.delete(client);
    };
    sockets.add(client);
    for (const socket of [upstream, client]) {
      socket.on("error", close);
      socket.on("close", close);
    }
    client.pipe(upstream);
    let pending = Buffer.alloc(0);
    upstream.on("data", (chunk) => {
      pending = Buffer.concat([pending, chunk]);
      while (pending.length >= 16) {
        const length = pending.readUInt32BE();
        assert.ok(length >= 16 && length <= 4096);
        if (pending.length < length) return;
        if (
          !dropped &&
          pending[5] === 18 &&
          pending.readBigUInt64BE(16) === 3n
        ) {
          assert.equal(pending[24], 0);
          dropped = true;
          close();
          return;
        }
        client.write(pending.subarray(0, length));
        pending = pending.subarray(length);
      }
    });
  });
  relay.listen(0, loopback);
  await once(relay, "listening");
  t.after(() => {
    for (const socket of sockets) socket.destroy();
    relay.close();
  });
  return { port: relay.address().port, dropped: () => dropped };
}
async function demo(t, browser, web, adapter, run) {
  const dir = await mkdtemp(path.join(tmpdir(), "chronos-recovery-"));
  const paths = ["journal", "trust", "keys"].map((s) => path.join(dir, s));
  const access = path.join(dir, "operator");
  const secret = () => randomBytes(32).toString("hex");
  const code = secret();
  const keys = [1, 2, 3].map((id) => id + " " + secret() + "\n").join("");
  for (const p of paths.slice(0, 2)) await mkdir(p, { mode: 0o700 });
  await writeFile(paths[2], keys, { mode: 0o600 });
  await writeFile(access, code, { mode: 0o600 });
  const port = await freePort();
  const start = (action) =>
    launch(t, gateway, [action, ...paths, String(port)], {}, /listening on/);
  let service = await start("--create");
  const epoch = service.output.match(/epoch=([0-9a-f]{32})/)[1];
  const relay = await lostReply(t, port);
  const proxy = await launch(
    t,
    process.execPath,
    ["--import", "tsx", "adapter/server.ts"],
    {
      CHRONOS_ADAPTER_PORT: String(adapter),
      CHRONOS_GATEWAY_PORT: String(relay.port),
      CHRONOS_WEB_ORIGIN: web,
      CHRONOS_EPOCH: epoch,
      CHRONOS_KEYS: paths[2],
      CHRONOS_ACCESS_FILE: access,
    },
    /Chronos adapter/,
  );
  const film = run === 1 && process.env.CHRONOS_RECORDING;
  const pause = async () => {
    if (film) await delay(1600);
  };
  const size = { width: 1440, height: 1360 };
  const context = await browser.newContext({
    viewport: size,
    ...(film ? { recordVideo: { dir: dir, size } } : {}),
  });
  t.after(() => context.close());
  const page = await context.newPage();
  page.setDefaultTimeout(12000);
  const errors = [];
  page.on("pageerror", (e) => errors.push(e.message));
  const wait = (selector, text) =>
    page.locator(selector).filter({ hasText: text }).first().waitFor();
  const button = (name) => page.getByRole("button", { name, exact: true });
  const snap = async (name) => {
    if (!process.env.CHRONOS_SCREENSHOTS) return;
    const out = process.env.CHRONOS_SCREENSHOTS;
    await mkdir(out, { recursive: true });
    await page.screenshot({
      path: path.join(out, "run-" + run + "-" + name + ".png"),
      fullPage: true,
    });
  };
  const unlock = async () => {
    await page.getByLabel("Operator code").fill(code);
    await button("Unlock simulation").click();
    await wait(".recovery", "Session live");
  };
  await page.goto(web, { timeout: 120000 });
  await unlock();
  await wait(".top-meta", "DURABLE V4");
  const duplicate = await context.newPage();
  await duplicate.goto(web);
  await duplicate.getByLabel("Operator code").fill(code);
  await duplicate.getByRole("button", { name: "Unlock simulation" }).click();
  await duplicate.getByText("Adapter unavailable · session locked").waitFor();
  assert.equal(await duplicate.locator(".reports").count(), 0);
  await duplicate.close();
  const submit = async (qty) => {
    await page.getByLabel("LIMIT PRICE ticks").fill("100");
    await page.getByLabel("QUANTITY units").fill(qty);
    await button("Submit buy order").click();
  };
  await submit("5");
  await wait("tbody tr", "resting");
  await wait(".overview", "5 units");
  await pause();
  await wait(".recovery", "Session live");
  execFileSync(
    "python3",
    ["-B", "-c", counterparty, String(port), epoch, paths[2]],
    { cwd: path.join(root, "scripts"), timeout: 12000 },
  );
  await wait("tbody tr", "partial fill");
  await wait(".overview", "3 units");
  await wait(".availability", "2 units");
  await wait(".reports", "ID 1 · seq 4");
  await pause();
  await submit("9223372036854775808");
  await wait("tbody tr", "Quantity limit");
  await wait(".recovery", "Session live");
  await snap("partial");
  await pause();
  async function inspect(expected) {
    const before = await readFile(path.join(paths[1], "live.anchor"));
    const text = execFileSync(gateway, ["--inspect", ...paths], {
      encoding: "utf8",
      timeout: 10000,
    }).trim();
    assert.ok(text.includes("epoch=" + epoch));
    assert.ok(text.includes("high_water=" + expected + " trades=1 "));
    assert.deepEqual(
      await readFile(path.join(paths[1], "live.anchor")),
      before,
    );
    const audited = execFileSync(
      "python3",
      [
        "-B",
        "-c",
        audit,
        gateway,
        ...paths,
        String(Math.min(5, 3 + states.length)),
        String(expected),
      ],
      { cwd: path.join(root, "scripts"), encoding: "utf8", timeout: 10000 },
    );
    assert.equal(audited.trim(), text);
    console.log("run", run, text);
    return text.split("state=")[1];
  }
  const states = [];
  for (let i = 0; i < 2; i++) {
    assert.equal((await service.stop())[0], 0);
    await wait(".recovery", "Gateway unavailable");
    assert.ok(await button("Submit buy order").isDisabled());
    assert.doesNotMatch(await page.locator(".overview").innerText(), /3 units/);
    if (i === 0) await snap("offline");
    states.push(await inspect(2));
    await pause();
    service = await start("--resume");
    assert.ok(service.output.includes(epoch));
    await button("Reconnect and reconcile").click();
    await wait(".recovery", "Session live");
    await wait(".availability", "2 units");
    await wait("tbody tr", "Quantity limit");
    if (i === 0) {
      await wait(".overview", "3 units");
      await wait("tbody tr", "partial fill");
      assert.equal(
        await page
          .locator(".reports span")
          .filter({ hasText: "seq 4" })
          .count(),
        1,
      );
      await snap("recovered");
      await pause();
      await button("Cancel").click();
      await wait("tbody tr", "cancelled");
      await pause();
      await wait(".overview", "No bid");
      await wait(".recovery", "Session live");
    } else {
      await wait("tbody tr", "cancelled");
      await wait(".overview", "No bid");
      await submit("1");
      await wait(".recovery", "Gateway unavailable");
      assert.ok(relay.dropped());
      await wait("tbody tr", "uncertain");
      await pause();
      assert.equal((await service.stop())[0], 0);
      states.push(await inspect(3));
      service = await start("--resume");
      await button("Reconnect and reconcile").click();
      await wait(".reports", "ID 3 · seq 8");
      assert.equal(
        await page
          .locator(".reports span")
          .filter({ hasText: "ID 3 · seq 7" })
          .count(),
        1,
      );
      await wait(".overview", "1 units");
      await wait(".recovery", "Session live");
    }
  }
  await pause();
  await page.setViewportSize({ width: 375, height: 812 });
  await page.waitForFunction(
    () => document.documentElement.scrollWidth <= innerWidth,
  );
  await snap("mobile");
  assert.deepEqual(errors, []);
  assert.equal((await service.stop())[0], 0);
  states.push(await inspect(3));
  await context.close();
  if (film) await page.video().saveAs(film);
  await proxy.stop();
  return states;
}

test(
  "two independent durable terminal recoveries",
  { timeout: 240000 },
  async (t) => {
    const webPort = await freePort();
    let adapter = await freePort();
    while (adapter === webPort) adapter = await freePort();
    await launch(
      t,
      process.execPath,
      [
        "node_modules/next/dist/bin/next",
        "dev",
        "--hostname",
        loopback,
        "--port",
        String(webPort),
      ],
      {
        NEXT_PUBLIC_ADAPTER_URL: "ws://" + loopback + ":" + adapter + "/ws",
        NEXT_TELEMETRY_DISABLED: "1",
      },
      /Ready in/i,
    );
    const browser = await chromium.launch({ headless: true });
    t.after(() => browser.close());
    const run = (i) =>
      demo(t, browser, "http://" + loopback + ":" + webPort, adapter, i);
    const first = await run(1);
    const second = await run(2);
    assert.deepEqual(first, second);
  },
);
