#!/bin/bash
# Build the outfit manager and every outfit's setup/equip/detach payloads into
# dist/console/ (a mirror of /data/yotei-outfit on the PS5).
#
# All payloads must come from the same source tree as the manager: the equip
# payloads verify the in-game hook bytes the manager installed.
set -euo pipefail
R="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
B="$R/native/yotei-outfit"
OUT="$R/dist/console"
for p in /opt/homebrew/opt/llvm/bin /opt/homebrew/opt/lld/bin; do [ -d "$p" ] && PATH="$p:$PATH"; done
export PATH

# Shared build switches for the garment equip path (mode 38) with physics.
COMMON=(OUTFIT_ALLOW_ACTOR_TEST=1 OUTFIT_MESH_EQUIP_TEST=1 OUTFIT_MESH_REGISTER_TEST=1 OUTFIT_MESH_DRAW_FILTER=1
        OUTFIT_ALPHA_BIND_TEST=1 OUTFIT_SLOT_OVERRIDE_TEST=1 OUTFIT_SLOT_EQUIP=1 OUTFIT_SLOT_COMBO=1 OUTFIT_SLOT_PHYSICS=1
        SLOT_FIXED_BLOB="$B/slot_streams_equip.bin" OUTFIT_MESH_PREVIEW_SECONDS=0)

# id | generated data dir | packet fnv64 (printed by the generator) | extra build switches
OUTFITS=(
  "red-aion2|$R/assets/aion2/outfit-red-top-chic-skirt||"
  "ada-lunar-qipao|$R/assets/ada/lunar-qipao/out|0x1ff95ef789bd558a|OUTFIT_COMBO_POOL=1 OUTFIT_PHYS_THIGH_R=0.0f OUTFIT_PHYS_HANG=0.15f OUTFIT_PHYS_FLARE=0.25f"
  "ada-re4-hd|$R/assets/ada/re4/out|0x0f861b8c05dc313a|OUTFIT_COMBO_EXTRA=1 OUTFIT_COMBO_SPLIT=1 OUTFIT_PHYS_THIGH_R=0.0f OUTFIT_PHYS_HANG=0.3f OUTFIT_PHYS_FLARE=0.1f OUTFIT_PHYS_BODY=0"
)

mkdir -p "$OUT/outfits" "$OUT/ui"
for entry in "${OUTFITS[@]}"; do
  IFS='|' read -r id dir hash extra <<<"$entry"
  echo "== $id"
  rm -f "$B"/*.elf
  env "${COMMON[@]}" SLOT_COMBO_DIR="$dir" ${hash:+SLOT_PACKET_HASH=$hash} $extra \
    bash "$B/build-control.sh" > "$R/dist/build-$id.log" 2>&1 || { grep -E " error" -A3 "$R/dist/build-$id.log"; echo "build failed: $id"; exit 1; }
  o="$OUT/outfits/$id"; mkdir -p "$o"
  cp "$B/yotei-outfit-actor-binding-test.elf" "$o/setup.elf"
  cp "$B/yotei-outfit-mesh-equip-replay.elf" "$o/equip.elf"
  cp "$B/yotei-outfit-retained-cpu-detach.elf" "$o/detach.elf"
  cp "$dir/native-private-mesh-combo.bin" "$o/native-private-mesh.bin"
  cp "$R/outfits/$id/outfit.txt" "$o/"; [ -f "$R/outfits/$id/preview.jpg" ] && cp "$R/outfits/$id/preview.jpg" "$o/"
  # the manager is the same in every build; keep the one from the default (no OUTFIT_COMBO_EXTRA) build
  [ "$id" = red-aion2 ] && cp "$B/yotei-outfit-manager.elf" "$OUT/yotei-outfit.elf"
done
mkdir -p "$OUT/outfits/naked"; cp "$R/outfits/naked/"* "$OUT/outfits/naked/"
cp -R "$B/manager-ui/"* "$OUT/ui/"
cp "$R/console-data/"*.bin "$OUT/"
rm -f "$B"/*.elf "$B"/*.o
echo "done: $OUT"
