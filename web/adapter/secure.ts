import { readFileSync, mkdirSync, statSync } from "node:fs";
import { join } from "node:path";
import { homedir } from "node:os";
import { Identity, requireAccess } from "./identity";
import { secureServer, host } from "./secure-server";
import { model } from "./execution";
import { assets } from "./secure-assets";
import { alpaca } from "./alpaca";
async function main() {
  process.umask(0o077);
  const advanced = process.argv[2] === "execution";
  if (advanced) process.argv.splice(2, 1);
  const tls = join(homedir(), ".local", "share", "chronos-v13");
  const dir = advanced
    ? join(homedir(), ".local", "share", "chronos-v14")
    : tls;
  mkdirSync(dir, { recursive: true, mode: 0o700 });
  requireAccess((statSync(dir).mode & 0o077) === 0);
  const auth = new Identity(
    join(dir, "identity.sqlite"),
    Date.now,
    advanced ? 14 : 13,
  );
  if (process.argv[2] === "invite") {
    requireAccess(process.stdout.isTTY);
    process.stdout.write(auth.invite() + "\n");
    auth.db.close();
    return;
  }
  requireAccess(process.argv.length === 2);
  requireAccess((statSync(tls).mode & 0o077) === 0);
  const key = join(tls, "tls.key");
  requireAccess((statSync(key).mode & 0o077) === 0);
  const service = secureServer(
    auth,
    alpaca(process.env),
    { key: readFileSync(key), cert: readFileSync(join(tls, "tls.crt")) },
    await assets(),
    "Alpaca IEX",
    advanced
      ? model(
          Number(process.env.CHRONOS_SLIPPAGE_BPS ?? 1),
          process.env.CHRONOS_FEE_MICROS,
        )
      : undefined,
  );
  service.server.on("error", () => {
    console.error("Local HTTPS unavailable");
    process.exit(1);
  });
  service.server.listen(8443, "127.0.0.1", () =>
    console.log("https://" + host + ":8443"),
  );
}
main().catch(() => {
  console.error(
    "Secure startup refused. Check local storage, certificate and permissions.",
  );
  process.exitCode = 1;
});
