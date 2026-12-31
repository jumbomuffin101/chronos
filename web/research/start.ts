import { assets, serve } from "./server";
if (process.argv[2] === "--build") {
  assets().then((files) =>
    console.log(
      "Research production assets",
      files.size,
      "JS bytes",
      Buffer.byteLength(files.get("/research.js")![1]),
    ),
  );
} else {
  serve().then((server) =>
    server.on("listening", () =>
      console.log("Chronos Research · http://127.0.0.1:8787/"),
    ),
  );
}
