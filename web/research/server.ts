import { build } from "esbuild";
import { createServer } from "node:http";
import { readFileSync } from "node:fs";
import { demo } from "./demo";
export { demo };
export async function assets() {
  const bundle = await build({
    entryPoints: ["research/client.tsx"],
    bundle: true,
    minify: true,
    write: false,
    platform: "browser",
    jsx: "automatic",
    define: { "process.env.NODE_ENV": '"production"' },
    metafile: true,
  });
  if (Object.keys(bundle.metafile.inputs).some((p) => p.includes("adapter/")))
    throw Error("Adapter in research bundle");
  const files = new Map<string, [string, string]>([
    [
      "/",
      [
        "text/html",
        '<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Chronos � Research</title><link rel="icon" href="data:,"><link rel="stylesheet" href="/research.css"></head><body><div id="root">Loading research�</div><script src="/research.js" defer></script></body></html>',
      ],
    ],
    ["/research.js", ["text/javascript", bundle.outputFiles[0].text]],
    ["/research.css", ["text/css", readFileSync("research/style.css", "utf8")]],
  ]);
  for (const id of ["trend", "gaps", "bars"]) {
    const [r, b] = demo(id);
    files.set("/" + id + ".json", ["application/json", r]);
    files.set("/" + id + "-hold.json", ["application/json", b]);
  }
  return files;
}
export async function serve(port = 8787) {
  const files = await assets();
  const server = createServer((req, res) => {
    const file = files.get(req.url ?? "");
    if (
      !file ||
      req.method !== "GET" ||
      req.headers.host !== "127.0.0.1:" + req.socket.localPort
    ) {
      res.writeHead(404).end();
      return;
    }
    res.writeHead(200, {
      "Content-Type": file[0] + "; charset=utf-8",
      "X-Content-Type-Options": "nosniff",
      "Cache-Control": "no-store",
      "Content-Security-Policy":
        "default-src 'none'; script-src 'self'; style-src 'self' 'unsafe-inline'; connect-src 'self'; img-src data:; frame-ancestors 'none'; base-uri 'none'; form-action 'none'",
      "Cross-Origin-Resource-Policy": "same-origin",
    });
    res.end(file[1]);
  });
  server.listen(port, "127.0.0.1");
  return server;
}
