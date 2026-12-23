import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { once } from "node:events";
import { mkdtemp, mkdir, writeFile, readFile, rm } from "node:fs/promises";
import net from "node:net";
import os from "node:os";
import path from "node:path";
import test from "node:test";

async function freePorts(count) {
  const sockets = [];
  try {
    for (let i = 0; i < count; ++i) {
      const socket = net.createServer();
      sockets.push(socket);
      await new Promise((resolve, reject) => {
        socket.once("error", reject);
        socket.listen(0, "127.0.0.1", resolve);
      });
    }
    return sockets.map((socket) => socket.address().port);
  } finally {
    await Promise.all(
      sockets.map((socket) => new Promise((resolve) => socket.close(resolve))),
    );
  }
}

test(
  "launcher waits for dashboard HTTP readiness and cleans up its processes",
  { timeout: 15000 },
  async () => {
    const dir = await mkdtemp(
      path.join(os.tmpdir(), "chronos-launcher-ready-"),
    );
    const root = path.resolve(process.env.CHRONOS_PROJECT_ROOT ?? "..");
    const [gatewayPort, adapterPort, webPort] = await freePorts(3);
    let child;
    try {
      await mkdir(path.join(dir, "node_modules/tsx/dist"), { recursive: true });
      await mkdir(path.join(dir, "node_modules/next/dist/bin"), {
        recursive: true,
      });
      const gateway = path.join(dir, "gateway");
      await writeFile(
        gateway,
        `#!/usr/bin/env node\nif(process.env.ALPACA_API_KEY_ID || process.env.ALPACA_API_SECRET_KEY) process.exit(2); require('net').createServer(s => s.destroy()).listen(${gatewayPort}, '127.0.0.1', () => console.log('Chronos gateway listening on'));\n`,
        { mode: 0o700 },
      );
      await writeFile(
        path.join(dir, "node_modules/tsx/dist/cli.mjs"),
        `import http from 'node:http'; if(process.env.ALPACA_API_KEY_ID!=='fixture-id' || process.env.ALPACA_API_SECRET_KEY!=='fixture-secret') process.exit(2); http.createServer((req,res) => res.end(JSON.stringify({service:'chronos-adapter',status:'ready'}))).listen(${adapterPort}, '127.0.0.1', () => console.log('Chronos adapter:'));\n`,
      );
      await writeFile(
        path.join(dir, "node_modules/next/dist/bin/next"),
        `const http = require('http'); if(process.env.ALPACA_API_KEY_ID || process.env.ALPACA_API_SECRET_KEY) process.exit(2); http.createServer((req,res) => setTimeout(() => { res.setHeader('Content-Type', 'application/json'); res.end(JSON.stringify({service:'chronos-dashboard',status:'ready'})); }, 900)).listen(${webPort}, '127.0.0.1', () => console.log('Ready in 1ms'));\n`,
      );
      child = spawn(
        process.execPath,
        [path.join(root, "scripts/chronos-dev.mjs")],
        {
          cwd: root,
          env: {
            ...process.env,
            CHRONOS_WEB_DIR: dir,
            CHRONOS_GATEWAY: gateway,
            CHRONOS_GATEWAY_PORT: String(gatewayPort),
            CHRONOS_ADAPTER_PORT: String(adapterPort),
            CHRONOS_WEB_PORT: String(webPort),
            CHRONOS_STARTUP_TIMEOUT_MS: "8000",
            ALPACA_API_KEY_ID: "fixture-id",
            ALPACA_API_SECRET_KEY: "fixture-secret",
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
      const deadline = Date.now() + 10000;
      while (
        !output.includes("Ready in 1ms") &&
        child.exitCode === null &&
        Date.now() < deadline
      )
        await new Promise((resolve) => setTimeout(resolve, 25));
      assert.match(output, /Ready in 1ms/);
      await new Promise((resolve) => setTimeout(resolve, 200));
      assert.doesNotMatch(output, /Chronos local simulation ready/);
      while (
        !output.includes("Chronos local simulation ready") &&
        child.exitCode === null &&
        Date.now() < deadline
      )
        await new Promise((resolve) => setTimeout(resolve, 50));
      assert.match(output, /Chronos local simulation ready/);
      assert.doesNotMatch(output, /fixture-id|fixture-secret/);
      const closed = once(child, "close");
      child.kill("SIGINT");
      const [code] = await closed;
      assert.equal(code, 0);
      for (const port of [gatewayPort, adapterPort, webPort]) {
        const server = net.createServer();
        await new Promise((resolve, reject) => {
          server.once("error", reject);
          server.listen(port, "127.0.0.1", resolve);
        });
        await new Promise((resolve) => server.close(resolve));
      }
    } finally {
      if (child && child.exitCode === null) child.kill("SIGTERM");
      await rm(dir, { recursive: true, force: true });
    }
  },
);

test(
  "startup timeout reports its component and cleans up the launched server",
  { timeout: 10000 },
  async () => {
    const dir = await mkdtemp(
      path.join(os.tmpdir(), "chronos-launcher-timeout-"),
    );
    const [gatewayPort, adapterPort, webPort] = await freePorts(3);
    try {
      await mkdir(path.join(dir, "node_modules/tsx/dist"), { recursive: true });
      await mkdir(path.join(dir, "node_modules/next/dist/bin"), {
        recursive: true,
      });
      await writeFile(path.join(dir, "node_modules/tsx/dist/cli.mjs"), "");
      await writeFile(path.join(dir, "node_modules/next/dist/bin/next"), "");
      const gateway = path.join(dir, "gateway");
      await writeFile(
        gateway,
        `#!/usr/bin/env node\nrequire('net').createServer().listen(${gatewayPort},'127.0.0.1');\n`,
        { mode: 0o700 },
      );
      const root = path.resolve(process.env.CHRONOS_PROJECT_ROOT ?? "..");
      const child = spawn(
        process.execPath,
        [path.join(root, "scripts/chronos-dev.mjs")],
        {
          cwd: root,
          env: {
            ...process.env,
            CHRONOS_WEB_DIR: dir,
            CHRONOS_GATEWAY: gateway,
            CHRONOS_GATEWAY_PORT: String(gatewayPort),
            CHRONOS_ADAPTER_PORT: String(adapterPort),
            CHRONOS_WEB_PORT: String(webPort),
            CHRONOS_STARTUP_TIMEOUT_MS: "500",
          },
          stdio: ["ignore", "pipe", "pipe"],
        },
      );
      let error = "";
      child.stderr.on("data", (chunk) => {
        error += chunk;
      });
      child.stdout.resume();
      const [code] = await once(child, "close");
      assert.equal(code, 1);
      assert.match(
        error,
        /gateway did not become ready within 500 ms: waiting for process startup announcement/,
      );
      const server = net.createServer();
      await new Promise((resolve, reject) => {
        server.once("error", reject);
        server.listen(gatewayPort, "127.0.0.1", resolve);
      });
      await new Promise((resolve) => server.close(resolve));
    } finally {
      await rm(dir, { recursive: true, force: true });
    }
  },
);

test(
  "launcher refuses an occupied port without stopping its owner",
  { timeout: 10000 },
  async () => {
    const listener = net.createServer();
    await new Promise((resolve, reject) => {
      listener.once("error", reject);
      listener.listen(0, "127.0.0.1", resolve);
    });
    try {
      const occupied = listener.address().port;
      const root = path.resolve(process.env.CHRONOS_PROJECT_ROOT ?? "..");
      const child = spawn(
        process.execPath,
        [path.join(root, "scripts/chronos-dev.mjs")],
        {
          cwd: root,
          env: {
            ...process.env,
            CHRONOS_WEB_DIR: process.cwd(),
            CHRONOS_GATEWAY_PORT: String(occupied),
            CHRONOS_ADAPTER_PORT: "8090",
            CHRONOS_WEB_PORT: "3000",
          },
          stdio: ["ignore", "pipe", "pipe"],
        },
      );
      let error = "";
      child.stderr.on("data", (chunk) => {
        error += chunk;
      });
      const [code] = await once(child, "close");
      assert.equal(code, 1);
      assert.match(error, /unavailable/);
      assert.equal(listener.listening, true);
    } finally {
      await new Promise((resolve) => listener.close(resolve));
    }
  },
);

test(
  "launcher stops a descendant after its owned gateway leader fails",
  { timeout: 12000 },
  async () => {
    const dir = await mkdtemp(path.join(os.tmpdir(), "chronos-launcher-test-"));
    const marker = path.join(dir, "pid");
    const fixture = path.join(dir, "gateway");
    let descendant;
    let descendantAlive = false;
    try {
      await writeFile(
        fixture,
        `#!/bin/sh\nsleep 30 &\necho $! > '${marker}'\nexit 1\n`,
        { mode: 0o700 },
      );
      const root = path.resolve(process.env.CHRONOS_PROJECT_ROOT ?? "..");
      const ports = new Set();
      while (ports.size < 3) {
        const socket = net.createServer();
        await new Promise((resolve) => socket.listen(0, "127.0.0.1", resolve));
        ports.add(socket.address().port);
        await new Promise((resolve) => socket.close(resolve));
      }
      const [gateway, adapter, web] = ports;
      const child = spawn(
        process.execPath,
        [path.join(root, "scripts/chronos-dev.mjs")],
        {
          cwd: root,
          env: {
            ...process.env,
            CHRONOS_WEB_DIR: process.cwd(),
            CHRONOS_GATEWAY: fixture,
            CHRONOS_GATEWAY_PORT: String(gateway),
            CHRONOS_ADAPTER_PORT: String(adapter),
            CHRONOS_WEB_PORT: String(web),
          },
          stdio: ["ignore", "pipe", "pipe"],
        },
      );
      child.stdout.resume();
      child.stderr.resume();
      const [code] = await once(child, "close");
      assert.equal(code, 1);
      descendant = Number(await readFile(marker, "utf8"));
      let stat;
      try {
        stat = await readFile(`/proc/${descendant}/stat`, "utf8");
      } catch {
        /* Reaped. */
      }
      descendantAlive = Boolean(stat && !/\) Z /.test(stat));
      assert.equal(
        descendantAlive,
        false,
        "owned descendant survived launcher shutdown",
      );
    } finally {
      if (descendant && descendantAlive) {
        try {
          process.kill(descendant, "SIGKILL");
        } catch {
          /* Already stopped. */
        }
      }
      await rm(dir, { recursive: true, force: true });
    }
  },
);
