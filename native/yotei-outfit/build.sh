#!/bin/bash
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SDK=${PS5_PAYLOAD_SDK:-$HERE/../../toolchain/ps5-payload-sdk/ps5-payload-sdk}
"$SDK/bin/prospero-clang" -Wall -Wextra -Werror -O2 -I"$HERE" \
  -o "$HERE/yotei-outfit-probe.elf" "$HERE/outfit_probe.c"
"$SDK/bin/prospero-clang" -Wall -Wextra -Werror -O2 -I"$HERE" -DOUTFIT_MAP_ONLY=1 \
  -o "$HERE/yotei-outfit-map.elf" "$HERE/outfit_probe.c"
echo "built native/yotei-outfit/yotei-outfit-probe.elf (read-only; no FG integration)"
echo "built native/yotei-outfit/yotei-outfit-map.elf (VM metadata only)"
"$SDK/bin/prospero-clang" -Wall -Wextra -Werror -O2 -I"$HERE" -DOUTFIT_ARENA_ONLY=1 \
  -o "$HERE/yotei-outfit-arena.elf" "$HERE/outfit_probe.c"
echo "built native/yotei-outfit/yotei-outfit-arena.elf (read-only expanded arena)"
"$SDK/bin/prospero-clang" -Wall -Wextra -Werror -O2 -I"$HERE" -DOUTFIT_TARGETS_ONLY=1 \
  -o "$HERE/yotei-outfit-targets.elf" "$HERE/outfit_probe.c"
echo "built native/yotei-outfit/yotei-outfit-targets.elf (bounded targeted read-only pages)"
"$SDK/bin/prospero-clang" -Wall -Wextra -Werror -O2 -I"$HERE" -DOUTFIT_RECORDER=1 \
  -o "$HERE/yotei-outfit-record.elf" "$HERE/outfit_probe.c"
echo "built native/yotei-outfit/yotei-outfit-record.elf (passive transition recorder)"
