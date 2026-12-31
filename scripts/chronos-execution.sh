#!/usr/bin/env bash
# Run from WSL. Keep platform-specific native dependencies off the Windows mount.
set -euo pipefail
umask 077
ulimit -c 0
cd "$(dirname "$(realpath "$0")")/.."
root=$PWD
runtime="$HOME/.local/share/chronos-v14"
export PATH="$HOME/.nvm/versions/node/v22.22.3/bin:$PATH"
node -e 'if(process.platform!=="linux" || !/^22\./.test(process.versions.node) || +process.versions.node.split(".")[1]<13) process.exit(1)' ||
  { echo "Use Linux Node 22.13+ within 22.x." >&2; exit 1; }
case "${1:-start}" in
  install|invite|invite-active|start) ;;
  *) echo "Usage: bash scripts/chronos-execution.sh [install|invite|invite-active|start]" >&2; exit 2 ;;
esac
if [[ ! -e "$runtime" ]]; then mkdir -m 700 -p "$runtime"; fi
[[ ! -L "$runtime" && $(stat -c '%u:%a' "$runtime") == "$UID:700" ]] ||
  { echo "Expected a private, owned chronos-v14 directory (0700)." >&2; exit 1; }
# Include only tracked web inputs. Never copy node_modules, .env or local data.
# Offline Research sources and fixtures do not belong to the personal terminal.
# Keep them out of both the installation archive and its content digest.
inputs() {
  git ls-files -z -- web/adapter web/app web/package.json web/package-lock.json web/tsconfig.json \
    ':(exclude)web/adapter/research/**' ':(exclude)web/adapter/research.test.ts' \
    ':(exclude)web/adapter/research-*.test.ts' \
    ':(exclude)web/app/**/*.site.tsx' ':(exclude)web/app/**/*.site.ts' \
    ':(exclude)web/app/*.site.tsx' ':(exclude)web/app/*.site.ts'
}
digest() { inputs | xargs -0 sha256sum | sha256sum | cut -d' ' -f1; }
id=$(digest)
app="$runtime/app-$id"
if [[ ${1:-start} == install ]]; then
  if [[ -e "$app" ]]; then echo "Matching installation already exists."; exit 0; fi
  stage=$(mktemp -d "$runtime/install.XXXXXXXX")
  inputs | tar --null -T - -cf - | tar xf - -C "$stage"
  [[ $(inputs | (cd "$stage"; xargs -0 sha256sum) | sha256sum | cut -d' ' -f1) == "$id" ]]
  (cd "$stage/web"; npm ci --no-audit --no-fund)
  mv -T -n "$stage" "$app"
  echo "Installed private Linux execution terminal."
  exit 0
fi
[[ -d "$app/web/node_modules" ]] ||
  { echo "Run bash scripts/chronos-execution.sh install first." >&2; exit 1; }
cd "$app/web"
if [[ ${1:-start} == invite || ${1:-start} == invite-active ]]; then
  [[ -t 1 ]] || { echo "Use a private interactive WSL terminal." >&2; exit 1; }
  if [[ $1 == invite-active ]]; then
    # Refuse a stale checkout, another Linux home or a v1.3 listener.
    pid=$(ss -H -ltnp 'sport = :8443' | sed -n 's/.*127\.0\.0\.1:8443 .*pid=\([0-9]*\),.*/\1/p')
    db="$runtime/identity.sqlite"
    match=false
    if [[ $pid =~ ^[0-9]+$ && /proc/$pid/cwd -ef "$app/web" && -f "$db" && ! -L "$db" ]]; then
      for fd in /proc/"$pid"/fd/*; do
        if [[ "$fd" -ef "$db" ]]; then match=true; break; fi
      done
    fi
    [[ $match == true ]] ||
      { echo "No matching v1.4 server and identity database on 127.0.0.1:8443. Check the WSL user and running installation." >&2; exit 1; }
    echo "Use an invitation in Chronos v1.4. Copy only the code below. It expires in 15 minutes." >&2
  fi
  exec npm run --silent invite:execution
fi
if ss -H -ltn 'sport = :8443' | grep -q .; then
  echo "Port 8443 is occupied. Identify the existing listener before switching versions." >&2
  exit 1
fi
# Parse data without evaluating the repository .env as shell code.
exec node --import tsx --input-type=module -e '
  import {readFileSync,existsSync} from "node:fs";
  import {parseEnv} from "node:util";
  const file=process.argv[1];
  if(existsSync(file)) {
    const values=parseEnv(readFileSync(file,"utf8"));
    for(const key of ["ALPACA_API_KEY_ID","ALPACA_API_SECRET_KEY"])
      if(values[key]) process.env[key]=values[key];
  }
  process.argv=[process.execPath,"adapter/secure.ts","execution"];
  await import("./adapter/secure.ts");
' "$root/.env"
