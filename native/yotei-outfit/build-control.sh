#!/bin/bash
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SDK=${PS5_PAYLOAD_SDK:-$HERE/../../toolchain/ps5-payload-sdk/ps5-payload-sdk}
CLANG=${CLANG:-clang}
LLD=${LLD:-ld.lld}
OBJCOPY=${OBJCOPY:-llvm-objcopy}
"$CLANG" --target=x86_64-unknown-none-elf -Wall -Wextra -Werror -Os -fPIC \
  -ffreestanding -fno-builtin -fno-stack-protector -fno-omit-frame-pointer \
  -fno-jump-tables -mno-red-zone -mgeneral-regs-only \
  -fno-asynchronous-unwind-tables -fno-unwind-tables \
  -I"$HERE" -c "$HERE/control_hook.c" -o "$HERE/control_hook.o"
"$LLD" -T "$HERE/control_hook.ld" --entry=outfit_pad_read --no-pie \
  -o "$HERE/control_hook.elf" "$HERE/control_hook.o"
"$OBJCOPY" -O binary --only-section=.text "$HERE/control_hook.elf" "$HERE/control_hook.bin"
python3 "$HERE/validate_control_hook.py" "$HERE/control_hook.bin"
"$CLANG" --target=x86_64-unknown-none-elf -Wall -Wextra -Werror -Os -fPIC \
  -ffreestanding -fno-builtin -fno-stack-protector -fno-omit-frame-pointer \
  -fno-jump-tables -mno-red-zone -mgeneral-regs-only \
  -fno-asynchronous-unwind-tables -fno-unwind-tables \
  -I"$HERE" -c "$HERE/resource_trace_hook.c" -o "$HERE/resource_trace_hook.o"
"$LLD" -T "$HERE/control_hook.ld" --entry=resource_trace_sync --no-pie \
  -o "$HERE/resource_trace_hook.elf" "$HERE/resource_trace_hook.o"
"$OBJCOPY" -O binary --only-section=.text "$HERE/resource_trace_hook.elf" "$HERE/resource_trace_hook.bin"
python3 "$HERE/validate_control_hook.py" "$HERE/resource_trace_hook.bin" --max-bytes 512
"$CLANG" --target=x86_64-unknown-none-elf -Wall -Wextra -Werror -Os -fPIC \
  -ffreestanding -fno-builtin -fno-stack-protector -fno-omit-frame-pointer \
  -fno-jump-tables -mno-red-zone -mgeneral-regs-only \
  -fno-asynchronous-unwind-tables -fno-unwind-tables \
  -I"$HERE" -c "$HERE/resource_pool_hook.c" -o "$HERE/resource_pool_hook.o"
"$LLD" -T "$HERE/control_hook.ld" --entry=resource_pool_test --no-pie \
  -o "$HERE/resource_pool_hook.elf" "$HERE/resource_pool_hook.o"
"$OBJCOPY" -O binary --only-section=.text "$HERE/resource_pool_hook.elf" "$HERE/resource_pool_hook.bin"
python3 "$HERE/validate_control_hook.py" "$HERE/resource_pool_hook.bin" --max-bytes 0x9c0
"$CLANG" --target=x86_64-unknown-none-elf -Wall -Wextra -Werror -Os -fPIC \
  -ffreestanding -fno-builtin -fno-stack-protector -fno-omit-frame-pointer \
  -fno-jump-tables -mno-red-zone -mgeneral-regs-only \
  -fno-asynchronous-unwind-tables -fno-unwind-tables \
  -Oz -I"$HERE" -c "$HERE/actor_binding_hook.c" -o "$HERE/actor_binding_hook.o"
"$LLD" -T "$HERE/control_hook.ld" --entry=actor_binding_poll --no-pie \
  -o "$HERE/actor_binding_hook.elf" "$HERE/actor_binding_hook.o"
"$OBJCOPY" -O binary --only-section=.text "$HERE/actor_binding_hook.elf" "$HERE/actor_binding_hook.bin"
python3 "$HERE/validate_control_hook.py" "$HERE/actor_binding_hook.bin" --max-bytes 0x600
"$CLANG" --target=x86_64-unknown-none-elf -Wall -Wextra -Werror -Oz -fPIC \
  -ffreestanding -fno-builtin -fno-stack-protector -fno-omit-frame-pointer \
  -fno-jump-tables -mno-red-zone -mgeneral-regs-only \
  -fno-asynchronous-unwind-tables -fno-unwind-tables \
  -I"$HERE" -c "$HERE/mesh_cpu_hook.c" -o "$HERE/mesh_cpu_hook.o"
"$LLD" -T "$HERE/control_hook.ld" --entry=mesh_cpu_poll --no-pie \
  -o "$HERE/mesh_cpu_hook.elf" "$HERE/mesh_cpu_hook.o"
"$OBJCOPY" -O binary --only-section=.text "$HERE/mesh_cpu_hook.elf" "$HERE/mesh_cpu_hook.bin"
python3 "$HERE/validate_control_hook.py" "$HERE/mesh_cpu_hook.bin" --max-bytes 0xe0
"$CLANG" --target=x86_64-unknown-none-elf -Wall -Wextra -Werror -Oz -fPIC \
  -ffreestanding -fno-builtin -fno-stack-protector -fno-omit-frame-pointer \
  -fno-jump-tables -mno-red-zone -mgeneral-regs-only \
  -fno-asynchronous-unwind-tables -fno-unwind-tables \
  -I"$HERE" -c "$HERE/draw_trace_hook.c" -o "$HERE/draw_trace_hook.o"
"$LLD" -T "$HERE/control_hook.ld" --entry=draw_trace_key --no-pie \
  -o "$HERE/draw_trace_hook.elf" "$HERE/draw_trace_hook.o"
"$OBJCOPY" -O binary --only-section=.text "$HERE/draw_trace_hook.elf" "$HERE/draw_trace_hook.bin"
python3 "$HERE/validate_control_hook.py" "$HERE/draw_trace_hook.bin" --max-bytes 0xe0
"$CLANG" --target=x86_64-unknown-none-elf -Wall -Wextra -Werror -Oz -fPIC \
  -ffreestanding -fno-builtin -fno-stack-protector -fno-omit-frame-pointer \
  -fno-jump-tables -mno-red-zone -mgeneral-regs-only \
  -fno-asynchronous-unwind-tables -fno-unwind-tables -DDRAW_TRACE_CONTEXT=1 \
  -I"$HERE" -c "$HERE/draw_trace_hook.c" -o "$HERE/draw_context_hook.o"
"$LLD" -T "$HERE/control_hook.ld" --entry=draw_trace_key --no-pie \
  -o "$HERE/draw_context_hook.elf" "$HERE/draw_context_hook.o"
"$OBJCOPY" -O binary --only-section=.text "$HERE/draw_context_hook.elf" "$HERE/draw_context_hook.bin"
python3 "$HERE/validate_control_hook.py" "$HERE/draw_context_hook.bin" --max-bytes 0x600
"$CLANG" --target=x86_64-unknown-none-elf -I"$HERE" -c "$HERE/draw_filter_hook.S" -o "$HERE/draw_filter_hook.o"
"$LLD" -T "$HERE/control_hook.ld" --entry=draw_filter_emit --no-pie \
  -o "$HERE/draw_filter_hook.elf" "$HERE/draw_filter_hook.o"
"$OBJCOPY" -O binary --only-section=.text "$HERE/draw_filter_hook.elf" "$HERE/draw_filter_hook.bin"
python3 "$HERE/validate_control_hook.py" "$HERE/draw_filter_hook.bin" --max-bytes 0x80
"$CLANG" --target=x86_64-unknown-none-elf -c "$HERE/texture_set_trace_hook.S" -o "$HERE/texture_set_trace_hook.o"
"$LLD" -T "$HERE/control_hook.ld" --entry=texture_set_trace --no-pie \
  -o "$HERE/texture_set_trace_hook.elf" "$HERE/texture_set_trace_hook.o"
"$OBJCOPY" -O binary --only-section=.text "$HERE/texture_set_trace_hook.elf" "$HERE/texture_set_trace_hook.bin"
python3 "$HERE/validate_control_hook.py" "$HERE/texture_set_trace_hook.bin" --max-bytes 0xe0
"$CLANG" --target=x86_64-unknown-none-elf -c "$HERE/vertex_set_trace_hook.S" -o "$HERE/vertex_set_trace_hook.o"
"$LLD" -T "$HERE/control_hook.ld" --entry=vertex_set_trace --no-pie \
  -o "$HERE/vertex_set_trace_hook.elf" "$HERE/vertex_set_trace_hook.o"
"$OBJCOPY" -O binary --only-section=.text "$HERE/vertex_set_trace_hook.elf" "$HERE/vertex_set_trace_hook.bin"
python3 "$HERE/validate_control_hook.py" "$HERE/vertex_set_trace_hook.bin" --max-bytes 0xe0
"$CLANG" --target=x86_64-unknown-none-elf -c "$HERE/transform_trace_hook.S" -o "$HERE/transform_trace_hook.o"
"$LLD" -T "$HERE/control_hook.ld" --entry=transform_trace --no-pie \
  -o "$HERE/transform_trace_hook.elf" "$HERE/transform_trace_hook.o"
"$OBJCOPY" -O binary --only-section=.text "$HERE/transform_trace_hook.elf" "$HERE/transform_trace_hook.bin"
python3 "$HERE/validate_control_hook.py" "$HERE/transform_trace_hook.bin" --max-bytes 0xe0
for setting in '0 observer' '1 toggle' '-1 off' '2 filter' '3 upgrade' '4 body-info' '5 test-on' '6 detach' '7 mesh-check' '8 mesh-on' '9 mesh-off' '11 model-arm' '12 model-test' '13 model' '14 audit-save' '15 audit-check' '16 skeleton-info' '17 torso-check' '18 torso-apply' '19 torso-restore' '20 torso-pulse' '21 torso-toggle' '22 garment-memory-test' '23 garment-memory-release' '24 gpu-pool-info' '25 resource-context-trace' '26 resource-context-recover' '27 pool-memory-test' '28 pool-memory-recover' '29 garment-upload-test' '30 garment-upload-recover' '31 texture-registry-info' '32 texture-upload-test' '33 material-test' '34 material-recover' '35 actor-binding-info' '36 actor-binding-test' '37 actor-binding-recover' '38 mesh-equip-replay' '39 draw-key-trace' '40 retained-cpu-detach' '41 mesh-dump' '42 joint-probe' '43 bone-nudge' '44 pattern-scan' '45 equip-state' '46 geometry-recover' '47 actor-restore' '48 torso-records' '49 mesh-census' '50 donor-watch' '51 donor-dump' '52 donor-check' '53 donor-pages' '13 manager'; do
  read -r mode name <<< "$setting"
  resident=0; manager=0; extra_libs=()
  if [ "$name" = model ]; then resident=1; fi
  if [ "$name" = manager ]; then resident=1; manager=1; extra_libs=(-lSceSystemService -lSceUserService -lpthread); fi
  "$SDK/bin/prospero-clang" -Wall -Wextra -Werror -O2 -I"$HERE" \
    -DREQUEST_MODE="$mode" -DOUTFIT_RESIDENT="$resident" -DOUTFIT_MANAGER="$manager" -DOUTFIT_TORSO_LIVE="$manager" ${SLOT_PACKET_HASH:+-DSLOT_PACKET_HASH=$SLOT_PACKET_HASH} ${EXTRA_CFLAGS:-} -DOUTFIT_EQUIP_COUNTDOWN="${OUTFIT_EQUIP_COUNTDOWN:-0}" -DOUTFIT_ALLOW_BODY_TEST="${OUTFIT_ALLOW_BODY_TEST:-0}" \
    -DOUTFIT_ALLOW_MODEL_TEST="${OUTFIT_ALLOW_MODEL_TEST:-1}" \
    -DOUTFIT_ALLOW_ACTOR_TEST="${OUTFIT_ALLOW_ACTOR_TEST:-0}" \
    -DOUTFIT_MESH_CPU_TEST="${OUTFIT_MESH_CPU_TEST:-0}" \
    -DOUTFIT_MESH_EQUIP_TEST="${OUTFIT_MESH_EQUIP_TEST:-0}" \
    -DOUTFIT_MESH_REGISTER_TEST="${OUTFIT_MESH_REGISTER_TEST:-0}" \
    -DOUTFIT_MESH_DRAW_TRACE="${OUTFIT_MESH_DRAW_TRACE:-0}" \
    -DOUTFIT_TEXTURE_BIND_TRACE="${OUTFIT_TEXTURE_BIND_TRACE:-0}" \
    -DOUTFIT_VERTEX_BIND_TRACE="${OUTFIT_VERTEX_BIND_TRACE:-0}" \
    -DOUTFIT_TRANSFORM_TRACE="${OUTFIT_TRANSFORM_TRACE:-0}" \
    -DOUTFIT_ALPHA_BIND_TEST="${OUTFIT_ALPHA_BIND_TEST:-0}" \
    -DOUTFIT_SLOT_OVERRIDE_TEST="${OUTFIT_SLOT_OVERRIDE_TEST:-0}" \
    -DOUTFIT_SLOT_DUMP_ONLY="${OUTFIT_SLOT_DUMP_ONLY:-0}" \
    -DOUTFIT_TEXTURE_BIND_TRACE_SLOT="${OUTFIT_TEXTURE_BIND_TRACE_SLOT:-0}" \
    -DOUTFIT_MESH_PREVIEW_SECONDS="${OUTFIT_MESH_PREVIEW_SECONDS:-60}" \
    -DOUTFIT_MESH_DRAW_FILTER="${OUTFIT_MESH_DRAW_FILTER:-0}" \
    -DOUTFIT_BLOB_PATH="\"$HERE/control_hook.bin\"" \
    -DRESOURCE_TRACE_BLOB_PATH="\"$HERE/resource_trace_hook.bin\"" \
    -DRESOURCE_POOL_BLOB_PATH="\"$HERE/resource_pool_hook.bin\"" \
    -DACTOR_BINDING_BLOB_PATH="\"$HERE/actor_binding_hook.bin\"" \
    -DMESH_CPU_BLOB_PATH="\"$HERE/mesh_cpu_hook.bin\"" \
    -DDRAW_TRACE_BLOB_PATH="\"$HERE/draw_trace_hook.bin\"" \
    -DDRAW_CONTEXT_BLOB_PATH="\"$HERE/draw_context_hook.bin\"" \
    -DTEXTURE_SET_TRACE_BLOB_PATH="\"$HERE/texture_set_trace_hook.bin\"" \
    -DVERTEX_SET_TRACE_BLOB_PATH="\"$HERE/vertex_set_trace_hook.bin\"" \
    -DTRANSFORM_TRACE_BLOB_PATH="\"$HERE/transform_trace_hook.bin\"" \
    -DPRIVATE_ALPHA_BLOB_PATH="\"$HERE/../../assets/aion2/star-of-the-stage-female/atsu-fit-chest2/native-alpha-candidate.sw4ks-bc4\"" \
    -DSLOT_FIXED_BLOB_PATH="\"${SLOT_FIXED_BLOB:-$HERE/slot_streams_fixed.bin}\"" \
    -DOUTFIT_SLOT_EQUIP="${OUTFIT_SLOT_EQUIP:-0}" \
    -DOUTFIT_SLOT_COMBO="${OUTFIT_SLOT_COMBO:-0}" \
    -DOUTFIT_COMBO_EXTRA="${OUTFIT_COMBO_EXTRA:-0}" \
    -DOUTFIT_COMBO_POOL="${OUTFIT_COMBO_POOL:-0}" \
    -DOUTFIT_COMBO_SPLIT="${OUTFIT_COMBO_SPLIT:-0}" \
    -DOUTFIT_SLOT_PHYSICS="${OUTFIT_SLOT_PHYSICS:-0}" \
    -DOUTFIT_PHYS_SKIRT_K="${OUTFIT_PHYS_SKIRT_K:-90.0f}" -DOUTFIT_PHYS_SKIRT_DAMP="${OUTFIT_PHYS_SKIRT_DAMP:-6.0f}" \
    -DOUTFIT_PHYS_SKIRT_GAIN="${OUTFIT_PHYS_SKIRT_GAIN:-0.5f}" -DOUTFIT_PHYS_FLARE="${OUTFIT_PHYS_FLARE:-0.5f}" \
    -DOUTFIT_PHYS_CUP_K="${OUTFIT_PHYS_CUP_K:-160.0f}" -DOUTFIT_PHYS_CUP_DAMP="${OUTFIT_PHYS_CUP_DAMP:-15.0f}" -DOUTFIT_PHYS_CUP_LIMIT="${OUTFIT_PHYS_CUP_LIMIT:-2.5f}" \
    -DOUTFIT_PHYS_CUP_GAIN="${OUTFIT_PHYS_CUP_GAIN:-0.8f}" -DOUTFIT_PHYS_ZERO="${OUTFIT_PHYS_ZERO:-0}" -DOUTFIT_PHYS_FLIP="${OUTFIT_PHYS_FLIP:-1}" -DOUTFIT_PHYS_THIGH_R="${OUTFIT_PHYS_THIGH_R:-8.5f}" -DOUTFIT_PHYS_KNEE_R="${OUTFIT_PHYS_KNEE_R:-6.0f}" -DOUTFIT_PHYS_LEG_MARGIN="${OUTFIT_PHYS_LEG_MARGIN:-0.8f}" -DOUTFIT_PHYS_BODY="${OUTFIT_PHYS_BODY:-1}" -DOUTFIT_PHYS_HANG="${OUTFIT_PHYS_HANG:-0.8f}" -DSLOT_TORSO_SIZE2_PATH="\"${SLOT_TORSO_SIZE2:-$HERE/../../toolchain/yotei-outfit-captures/torso-size2-fixedbounds.bin}\"" \
    -DSLOT_COMBO_PHYS_PATH="\"${SLOT_COMBO_DIR:-$HERE/../../assets/aion2/outfit-red-top-chic-skirt}/combo-phys.bin\"" \
    -DSLOT_COMBO_STREAMS_PATH="\"${SLOT_COMBO_DIR:-$HERE/../../assets/aion2/outfit-red-top-chic-skirt}/combo-streams.bin\"" \
    -DSLOT_COMBO_TEXTURES_PATH="\"${SLOT_COMBO_DIR:-$HERE/../../assets/aion2/outfit-red-top-chic-skirt}/combo-textures.bin\"" \
    -DSLOT_COMBO_ALPHA_PATH="\"${SLOT_COMBO_DIR:-$HERE/../../assets/aion2/outfit-red-top-chic-skirt}/combo-alpha.bc4\"" \
    -DOUTFIT_SLOT_VARIANT_SECONDS="${OUTFIT_SLOT_VARIANT_SECONDS:-14}" \
    -DSLOT_STREAMS_BLOB_PATH="\"$HERE/slot_streams_original.bin\"" \
    -DDRAW_FILTER_BLOB_PATH="\"$HERE/draw_filter_hook.bin\"" \
    -o "$HERE/yotei-outfit-$name.elf" "$HERE/control_injector.c" "$HERE/control_blob.S" "$HERE/resource_trace_blob.S" ${extra_libs[@]+"${extra_libs[@]}"}
done
echo "built standalone observer/toggle/off ELFs; no FG integration"
