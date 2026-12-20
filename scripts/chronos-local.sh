#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
[[ $(uname -s) == Linux ]] || { echo "Use Linux or WSL." >&2; exit 1; }
for tool in node npm cmake "${CXX:-c++}" make git; do
  command -v "$tool" >/dev/null || { echo "Install $tool (see README)." >&2; exit 1; }
done
node -e 'const [major,minor]=process.versions.node.split(".").map(Number);process.exit(process.platform==="linux" && major===22 && minor>=13 ? 0 : 1)' || { echo "Use Linux Node 22.13+ within 22.x." >&2; exit 1; }
if [[ $PWD == /mnt/[a-z]/* && -z ${CHRONOS_WEB_DIR:-} ]]; then
  # Next's dependency walk on DrvFS can exceed the readiness deadline.
  # Snapshot only web sources and manifests. Never copy .env, storage or node_modules.
  umask 077
  files=(web/app/*.{ts,tsx,css} web/app/api/health/route.ts web/adapter/*.ts
         web/package{,-lock}.json web/tsconfig.json web/{postcss,next}.config.mjs)
  fingerprint=$(sha256sum "${files[@]}" | sha256sum)
  cache="$HOME/.cache/chronos-local/${fingerprint%% *}"
  mkdir -p "$cache"
  if [[ ! -d "$cache/web" ]]; then
    cp --parents "${files[@]}" "$cache/"
  fi
  for file in "${files[@]}"; do
    cmp -s "$file" "$cache/$file" || { echo "Inconsistent Chronos cache at $cache. Set CHRONOS_WEB_DIR to a fresh Linux web copy." >&2; exit 1; }
  done
  export CHRONOS_WEB_DIR="$cache/web"
  echo "WSL dashboard snapshot at $CHRONOS_WEB_DIR. Restart after web source changes."
fi
(
  unset ALPACA_API_KEY_ID ALPACA_API_SECRET_KEY
  cmake --preset debug
  cmake --build --preset debug --target chronos_gateway -j 4
  cd "${CHRONOS_WEB_DIR:-web}"
  if [[ ! -d node_modules ]]; then
    npm ci --no-audit --no-fund
  elif [[ ! -x node_modules/.bin/next || ! -x node_modules/.bin/tsx ]]; then
    echo "Incomplete dependencies. Run npm ci in web using Linux Node." >&2
    exit 1
  fi
)
exec node scripts/chronos-dev.mjs
