import { readFileSync, mkdirSync, lstatSync } from "node:fs";
import { join } from "node:path";
import { homedir } from "node:os";
import { Identity, requireAccess } from "./identity";
import { secureServer, host } from "./secure-server";
import { model } from "./execution";
import { assets } from "./secure-assets";
import { alpaca } from "./alpaca";
let diagnostic =
  "Use Linux or WSL with Linux Node 22.13+ (22.x) and Linux dependencies.";
function privatePath(path: string, directory: boolean) {
  const info = lstatSync(path);
  requireAccess(
    (directory ? info.isDirectory() : info.isFile()) &&
      info.uid === process.getuid?.() &&
      (info.mode & 0o077) === 0,
  );
}
async function main() {
  requireAccess(process.platform !== "win32");
  process.umask(0o077);
  const advanced = process.argv[2] === "execution";
  if (advanced) process.argv.splice(2, 1);
  const invite = process.argv[2] === "invite";
  diagnostic = "Expected only the server command or its invite subcommand.";
  requireAccess(process.argv.length === (invite ? 3 : 2));
  if (invite) {
    diagnostic =
      "Invitations require a private interactive terminal. Do not redirect output.";
    requireAccess(process.stdout.isTTY);
  }
  const tls = join(homedir(), ".local", "share", "chronos-v13");
  const dir = advanced
    ? join(homedir(), ".local", "share", "chronos-v14")
    : tls;
  diagnostic =
    "Check ownership and mode 0700 of the Linux chronos-v" +
    (advanced ? "14" : "13") +
    " runtime directory.";
  mkdirSync(dir, { recursive: true, mode: 0o700 });
  privatePath(dir, true);
  diagnostic =
    "Cannot open the identity database. Check access, schema and integrity. Preserve the database and sidecars.";
  const auth = new Identity(
    join(dir, "identity.sqlite"),
    Date.now,
    advanced ? 14 : 13,
  );
  if (invite) {
    diagnostic =
      "Invitation creation failed. Inspect storage access and invitation limits.";
    process.stdout.write(auth.invite() + "\n");
    auth.db.close();
    return;
  }
  diagnostic =
    "Check Linux chronos-v13 (0700), tls.crt and tls.key (0600), and file ownership.";
  privatePath(tls, true);
  const key = join(tls, "tls.key");
  privatePath(key, false);
  const credentials = {
    key: readFileSync(key),
    cert: readFileSync(join(tls, "tls.crt")),
  };
  diagnostic =
    "Cannot bundle the terminal. Run npm ci in a separate Linux checkout using Linux Node.";
  const files = await assets();
  diagnostic =
    "Check CHRONOS_SLIPPAGE_BPS and CHRONOS_FEE_MICROS against the execution guide.";
  const config = advanced
    ? model(
        Number(process.env.CHRONOS_SLIPPAGE_BPS ?? 1),
        process.env.CHRONOS_FEE_MICROS,
      )
    : undefined;
  diagnostic =
    "Check the chronos.localhost certificate, dates and key match. If valid, inspect ledger replay offline. Do not reset storage.";
  const service = secureServer(
    auth,
    alpaca(process.env),
    credentials,
    files,
    "Alpaca IEX",
    config,
  );
  service.server.on("error", (error: NodeJS.ErrnoException) => {
    console.error(
      error.code === "EADDRINUSE"
        ? "127.0.0.1:8443 is occupied. Only one Chronos version can own this endpoint."
        : "Cannot start HTTPS on 127.0.0.1:8443.",
    );
    process.exit(1);
  });
  service.server.listen(8443, "127.0.0.1", () =>
    console.log("https://" + host + ":8443"),
  );
}
main().catch(() => {
  console.error("Secure startup refused.", diagnostic);
  process.exitCode = 1;
});
