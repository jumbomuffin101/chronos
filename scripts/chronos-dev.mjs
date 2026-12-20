#!/usr/bin/env node
import { spawn } from "node:child_process";
import { access, readFile } from "node:fs/promises";
import { parseEnv } from "node:util";
import http from "node:http";
import net from "node:net";
import path from "node:path";
import { fileURLToPath } from "node:url";

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const web = path.resolve(process.env.CHRONOS_WEB_DIR ?? path.join(root, "web"));
const gateway = path.resolve(
  process.env.CHRONOS_GATEWAY ?? path.join(root, "build/debug/chronos_gateway"),
);
const ports = [
  process.env.CHRONOS_GATEWAY_PORT ?? "8088",
  process.env.CHRONOS_ADAPTER_PORT ?? "8090",
  process.env.CHRONOS_WEB_PORT ?? "3000",
].map(Number);
const startupTimeout = Number(
  process.env.CHRONOS_STARTUP_TIMEOUT_MS ?? "120000",
);
const children = [];
const { ALPACA_API_KEY_ID, ALPACA_API_SECRET_KEY, ...localEnv } = process.env;
async function dataKeys() {
  let file = {};
  try {
    file = parseEnv(await readFile(path.join(root, ".env"), "utf8"));
  } catch (error) {
    if (error.code !== "ENOENT") throw Error("Cannot load root .env");
  }
  const id = ALPACA_API_KEY_ID ?? file.ALPACA_API_KEY_ID;
  const secret = ALPACA_API_SECRET_KEY ?? file.ALPACA_API_SECRET_KEY;
  if (!id || !secret) {
    console.log(
      "Market data not connected. Set both Alpaca variables in the root .env for IEX. Simulation works independently.",
    );
    return {};
  }
  return { ALPACA_API_KEY_ID: id, ALPACA_API_SECRET_KEY: secret };
}
let stopping = false;
let failed = false;
function stop() {
  if (stopping) return;
  stopping = true;
  for (const child of children)
    if (child.pid !== undefined) {
      try {
        process.kill(-child.pid, "SIGTERM");
      } catch {
        /* Already exited. */
      }
    }
  const timer = setTimeout(() => {
    for (const child of children)
      if (
        child.pid !== undefined &&
        child.exitCode === null &&
        child.signalCode === null
      ) {
        try {
          process.kill(-child.pid, "SIGKILL");
        } catch {
          /* Already exited. */
        }
      }
  }, 3000);
  timer.unref();
}
process.on("SIGINT", stop);
process.on("SIGTERM", stop);
function launch(name, command, args, env = {}, readyMarker) {
  if (stopping) throw new Error("Startup interrupted");
  const child = spawn(command, args, {
    cwd: web,
    env: { ...localEnv, ...env },
    detached: true,
    stdio: ["ignore", "pipe", "pipe"],
  });
  children.push(child);
  child.closed = new Promise((resolve) => child.once("close", resolve));
  child.announced = false;
  let startupOutput = "";
  child.stdout.on("data", (data) => {
    if (!child.announced && readyMarker) {
      startupOutput = (startupOutput + data.toString()).slice(-8192);
      child.announced = startupOutput.includes(readyMarker);
    }
  });
  for (const stream of [child.stdout, child.stderr])
    stream.on("data", (data) => process.stdout.write(`[${name}] ${data}`));
  child.on("error", (error) => {
    console.error(`[${name}] ${error.message}`);
    failed = true;
    stop();
  });
  child.on("exit", (code, signal) => {
    if (!stopping) {
      console.error(`[${name}] exited unexpectedly (${signal ?? code})`);
      failed = true;
      stop();
    }
  });
  return child;
}
function probePort(port) {
  return new Promise((resolve, reject) => {
    const s = net.createServer();
    s.once("error", reject);
    s.listen(port, "127.0.0.1", () => s.close(resolve));
  });
}
function probeHttp(url, timeout, expectedService) {
  return new Promise((resolve) => {
    let timer;
    const finish = (result) => {
      clearTimeout(timer);
      resolve(result);
    };
    const req = http.get(url, (res) => {
      let body = "";
      res.setEncoding("utf8");
      res.on("data", (chunk) => {
        body += chunk;
        if (body.length > 4096) req.destroy(new Error("response too large"));
      });
      res.on("end", () => {
        let valid = res.statusCode === 200;
        if (valid && expectedService) {
          try {
            const result = JSON.parse(body);
            valid =
              result.service === expectedService && result.status === "ready";
          } catch {
            valid = false;
          }
        }
        finish({
          ok: valid,
          detail: valid ? "" : `unexpected HTTP response (${res.statusCode})`,
        });
      });
      res.on("aborted", () =>
        finish({ ok: false, detail: "HTTP response aborted" }),
      );
      res.on("error", (error) => finish({ ok: false, detail: error.message }));
    });
    timer = setTimeout(
      () => req.destroy(new Error(`HTTP probe timed out after ${timeout} ms`)),
      timeout,
    );
    req.on("error", (error) => finish({ ok: false, detail: error.message }));
  });
}
function probeTcp(port) {
  return new Promise((resolve) => {
    const s = net.connect({ port, host: "127.0.0.1" });
    s.setTimeout(500);
    s.on("connect", () => {
      s.destroy();
      resolve(true);
    });
    s.on("error", () => resolve(false));
    s.on("timeout", () => {
      s.destroy();
      resolve(false);
    });
  });
}
async function ready(name, child, probe) {
  const deadline = performance.now() + startupTimeout;
  let reason = "waiting for process startup announcement";
  while (!stopping && performance.now() < deadline) {
    if (child.announced) {
      const result = await probe(
        Math.max(1, Math.min(5000, deadline - performance.now())),
      );
      if (result.ok && !stopping) return;
      reason = result.detail;
    }
    if (!stopping && performance.now() < deadline)
      await new Promise((resolve) =>
        setTimeout(resolve, Math.min(500, deadline - performance.now())),
      );
  }
  if (stopping) throw new Error(`${name} startup interrupted`);
  throw new Error(
    `${name} did not become ready within ${startupTimeout} ms: ${reason}`,
  );
}
try {
  if (process.platform !== "linux")
    throw new Error("Use Linux or WSL to run the loopback gateway.");
  const [major, minor] = process.versions.node.split(".").map(Number);
  if (major !== 22 || minor < 13)
    throw new Error("Node.js 22.13+ within 22.x is required (see web/.nvmrc).");
  if (
    !Number.isSafeInteger(startupTimeout) ||
    startupTimeout < 1 ||
    startupTimeout > 3600000
  )
    throw new Error(
      "CHRONOS_STARTUP_TIMEOUT_MS must be an integer from 1 to 3600000.",
    );
  if (
    ports.some((p) => !Number.isInteger(p) || p < 1 || p > 65535) ||
    new Set(ports).size !== ports.length
  )
    throw new Error(
      "Gateway, adapter and web ports must be distinct integers from 1 to 65535.",
    );
  for (const file of [
    gateway,
    path.join(web, "node_modules/tsx/dist/cli.mjs"),
    path.join(web, "node_modules/next/dist/bin/next"),
  ]) {
    try {
      await access(file);
    } catch {
      throw new Error(
        `Missing ${file}. Build the Debug gateway and run npm ci in the web directory.`,
      );
    }
  }
  for (const port of ports)
    try {
      await probePort(port);
    } catch {
      throw new Error(
        `Port ${port} is unavailable on 127.0.0.1; no existing process was stopped.`,
      );
    }
  const [gp, ap, wp] = ports;
  const gatewayChild = launch(
    "gateway",
    gateway,
    [String(gp)],
    {},
    "Chronos gateway listening on",
  );
  await ready("gateway", gatewayChild, async () => ({
    ok: await probeTcp(gp),
    detail: `TCP port ${gp} is not accepting connections`,
  }));
  const origin = new URL(`http://127.0.0.1:${wp}`).origin;
  const adapterChild = launch(
    "adapter",
    process.execPath,
    [path.join(web, "node_modules/tsx/dist/cli.mjs"), "adapter/server.ts"],
    {
      CHRONOS_GATEWAY_PORT: String(gp),
      CHRONOS_ADAPTER_PORT: String(ap),
      CHRONOS_WEB_ORIGIN: origin,
      ...(await dataKeys()),
    },
    "Chronos adapter:",
  );
  await ready("adapter", adapterChild, (timeout) =>
    probeHttp(`http://127.0.0.1:${ap}/health`, timeout, "chronos-adapter"),
  );
  const dashboardChild = launch(
    "dashboard",
    process.execPath,
    [
      path.join(web, "node_modules/next/dist/bin/next"),
      "dev",
      "--hostname",
      "127.0.0.1",
      "--port",
      String(wp),
    ],
    {
      NEXT_PUBLIC_ADAPTER_URL: `ws://127.0.0.1:${ap}/ws`,
      NEXT_TELEMETRY_DISABLED: "1",
    },
    "Ready in",
  );
  await ready("dashboard", dashboardChild, (timeout) =>
    probeHttp(`${origin}/api/health`, timeout, "chronos-dashboard"),
  );
  if (stopping || !(await probeTcp(gp)))
    throw new Error("gateway stopped accepting connections during startup");
  const adapterCheck = await probeHttp(
    `http://127.0.0.1:${ap}/health`,
    5000,
    "chronos-adapter",
  );
  if (stopping || !adapterCheck.ok)
    throw new Error(
      `adapter became unavailable during startup: ${adapterCheck.detail}`,
    );
  console.log(
    `\nChronos local simulation ready: ${origin}\nAdapter: http://127.0.0.1:${ap}/health  Gateway: 127.0.0.1:${gp}\nPress Ctrl+C to stop only these services.`,
  );
  await Promise.all(children.map((child) => child.closed));
} catch (error) {
  if (!stopping || failed) {
    console.error(`Chronos startup: ${error.message}`);
    failed = true;
  }
  stop();
  await Promise.all(children.map((child) => child.closed));
}
process.exitCode = failed ? 1 : 0;
