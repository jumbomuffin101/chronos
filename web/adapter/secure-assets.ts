import { build } from "esbuild";
import { readFileSync } from "node:fs";
export async function assets() {
  const result = await build({
    entryPoints: ["app/secure-client.tsx"],
    bundle: true,
    write: false,
    minify: true,
    platform: "browser",
    jsx: "automatic",
    define: {
      "process.env.NODE_ENV": JSON.stringify("production"),
      "process.env.NEXT_PUBLIC_ADAPTER_URL": "undefined",
    },
  });
  const css =
    readFileSync("app/globals.css", "utf8").replace(
      '@import "tailwindcss";',
      "",
    ) +
    readFileSync("app/terminal.css", "utf8") +
    `
 *{box-sizing:border-box}body{margin:0}button{font:inherit;color:inherit;cursor:pointer;background:none;border:0}
 .entry{display:grid;gap:18px;max-width:420px;margin:12vh auto;padding:28px;border:1px solid #264044;background:#0b191c;border-radius:20px}
 .entry h1{margin:0;font-size:27px}.entry small{color:#85dccc}.entry input{display:block;width:100%;margin-top:8px;padding:12px;border-radius:8px;border:1px solid #345355;background:#081619;color:white}
 .entry .execute,.mast button{background:#67dec1;color:#06201c;padding:12px;border-radius:9px}
 `;
  return new Map([
    [
      "/",
      {
        type: "text/html; charset=utf-8",
        data: '<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Chronos · Private paper trading</title><link rel="stylesheet" href="/terminal.css"><div id="root"></div><script defer src="/client.js"></script></html>',
      },
    ],
    ["/terminal.css", { type: "text/css", data: css }],
    [
      "/client.js",
      { type: "application/javascript", data: result.outputFiles[0].text },
    ],
  ]);
}
