#!/bin/bash
# Upload dist/console/ to the PS5 (/data/yotei-outfit) over FTP and restart the
# resident outfit manager through the ELF loader.
#   PS5=<PS-IP> scripts/deploy.sh
# Needs the console jailbroken with an FTP server on 2121 and an ELF loader on 9021.
set -euo pipefail
R="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PS5="${PS5:?set PS5 to your console address, e.g. PS5=<PS-IP> scripts/deploy.sh}"
F="ftp://$PS5:2121/data"
OUT="$R/dist/console"
[ -f "$OUT/yotei-outfit.elf" ] || { echo "run scripts/build.sh first"; exit 1; }

# stop a running manager (and its equip program) before replacing its payloads
EMPTY="$(mktemp)"
curl -s -T "$EMPTY" "$F/yotei-outfit/watcher.stop" || true
for _ in $(seq 1 30); do curl -s "$F/yotei-outfit/watcher.log" | grep -qF "WATCHER stopped" && break; sleep 1; done
curl -s -T "$EMPTY" "$F/yotei-outfit/equip.stop" || true

cd "$OUT"
find . -type f | while read -r f; do
  curl -s --ftp-create-dirs -T "$f" "$F/yotei-outfit/${f#./}" || echo "upload failed: $f"
done
# also install the manager where the PS5 payload manager looks for it
curl -s --ftp-create-dirs -T yotei-outfit.elf "$F/pldmgr/payloads/local/yotei-outfit/yotei-outfit.elf" || true

# start the manager (retry while the old instance is still exiting)
for _ in 1 2 3 4 5; do
  sleep 3
  LOG="$(mktemp)"
  nc "$PS5" 9021 < yotei-outfit.elf > "$LOG" 2>&1 & NP=$!; sleep 4; kill "$NP" 2>/dev/null || true
  grep -qF "already running" "$LOG" || break
done
rm -f "$EMPTY"
echo "deployed; manager UI: http://$PS5:8174"
