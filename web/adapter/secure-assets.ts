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
 .auth-card{display:grid;gap:18px;width:min(420px,100% - 32px);margin:clamp(18px,9vh,110px) auto;padding:clamp(20px,5vw,30px);border:1px solid #264044;background:linear-gradient(145deg,#102527,#091619);border-radius:20px}
 .auth-card h1{margin:0;font-size:27px}.auth-card small{color:#85dccc;line-height:1.5}
 .auth-card label{display:block;min-width:0;color:#c1d6d4;font-size:14px}
 .auth-card input{display:block;width:100%;margin-top:8px;padding:12px;border-radius:8px;border:1px solid #345355;background:#081619;color:white;font-size:16px}
 .auth-card .execute,.mast button{background:#67dec1;color:#06201c;padding:12px;border-radius:9px}
 .auth-card .execute:enabled:hover,.mast button:enabled:hover{background:#67dec1;color:#06201c}
 .ticket .execute.sell:enabled:hover{background:#ff88a1;color:#340915}
 .auth-card [role=status]:empty{display:none}.auth-card [role=status]{color:#ffb5bd}
 .auth-card button[type=button]{min-height:40px;color:#95e8d5}
 .mast span{overflow-wrap:anywhere}.mast button{margin-left:auto;white-space:nowrap}
 .amount{gap:12px}.amount input{background:transparent;border:0;padding:3px 0;font-family:inherit}
 .amount:focus-within{outline:2px solid #72d4ae;outline-offset:2px}.amount input:focus-visible{outline:none}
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
