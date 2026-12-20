#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
[[ $(uname -s) == Linux ]] || { echo "Use Linux or WSL." >&2; exit 1; }
for tool in node npm cmake "${CXX:-c++}" make git; do
  command -v "$tool" >/dev/null || { echo "Install $tool (see README)." >&2; exit 1; }
done
node -e 'const [major,minor]=process.versions.node.split(".").map(Number);process.exit(process.platform==="linux" && major===22 && minor>=13 ? 0 : 1)' || { echo "Use Linux Node 22.13+ within 22.x." >&2; exit 1; }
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
