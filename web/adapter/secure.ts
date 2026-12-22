import { readFileSync, mkdirSync, statSync } from "node:fs";
import { join } from "node:path";
import { homedir } from "node:os";
import { Identity, requireAccess } from "./identity";
import { secureServer, host } from "./secure-server";
import { assets } from "./secure-assets";
import { alpaca } from "./alpaca";
async function main() {
  process.umask(0o077);
  const dir = join(homedir(), ".local", "share", "chronos-v13");
  mkdirSync(dir, { recursive: true, mode: 0o700 });
  requireAccess((statSync(dir).mode & 0o077) === 0);
  const auth = new Identity(join(dir, "identity.sqlite"));
  if (process.argv[2] === "invite") {
    requireAccess(process.stdout.isTTY);
    process.stdout.write(auth.invite() + "\n");
    auth.db.close();
    return;
  }
  requireAccess(process.argv.length === 2);
  const key = join(dir, "tls.key");
  requireAccess((statSync(key).mode & 0o077) === 0);
  const service = secureServer(
    auth,
    alpaca(process.env),
    { key: readFileSync(key), cert: readFileSync(join(dir, "tls.crt")) },
    await assets(),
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
