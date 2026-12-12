# Yotei outfit investigation

## Latest: imported Aion2 top renders on Atsu (first visual success)

**Milestone (Dec 2026, PID104/start1796653962.765212):** the imported
"Star of the Stage" top is now visible on adult Atsu, following her body, in a
captured body-only preview with full restoration and no crash. Evidence:
`assets/aion2/star-of-the-stage-female/actor-binding-validation/captured-preview-imported-alpha-01/`
(`during-1.png`, `during-2.png`, `torso-zoom.png`) with its fresh baseline
`alpha-body-baseline-01.png`. The decisive fix was texture slot8: its parameter
hash is exactly `g_texalpha`, and it still pointed to the donor's64x64 alpha. A
private BC4 alpha chain built from the imported basecolor coverage, bound
reversibly to slot8, made the garment appear. The chain of verified native
contracts leading here (draw-key emission, donor-draw filter, mesh residency
bit, texture-setter, vertex-descriptor and transform forwarding) is recorded in
[MESH_REGISTRATION_CHECKPOINT.md](MESH_REGISTRATION_CHECKPOINT.md).

**Remaining defects (not yet fixed):**
1. The garment renders nearly black (`[14,12,10]` mean RGB on the torso) with
   small teal edge fragments, instead of the red leather of the reference. The
   uploaded basecolor data is red, so the cause lies in material/colour
   handling (slot semantics `g_texmaterial`/`g_texgloss`/`g_texmask`, overlay
   slots3..7 still donor, or a colour-space/tint path), not texture data.
2. The halter straps up

Six private imported breastplate mesh records were published into the actor's
LOD slots with a registered private material. A60-second native group-activation
preview completed without a crash, then original pointers/group/controller and
all11 shader bindings were restored. The visible result still needs confirmation.
See [MESH_EQUIP_PREVIEW.md](MESH_EQUIP_PREVIEW.md) for evidence and the current
checkpoint.8MiB of backing and the private material remain tracked and allocated
pending GPU retirement; generic recovery refuses release of that session.

The earlier code-read guard faults and successful material-only round trip are
preserved in [ACTOR_BINDING_FAILURE.md](ACTOR_BINDING_FAILURE.md) and
[ACTOR_BINDING_LIVE_TEST.md](ACTOR_BINDING_LIVE_TEST.md). Default builds keep live
experiments disabled; the standard revision11 appearance watcher is unchanged.

## Earlier AION2 resource preparation checkpoints

**Independent native material registration now passes:** private handle0x6f2d,
donor0x6692 preserved, native unregister verified and all probe memory returned.
Five external-texture records prepared, three referenced by the unused test
material. See [MATERIAL_REGISTRATION_TEST.md](MATERIAL_REGISTRATION_TEST.md).
Actor binding and garment draw/LOD attachment remain pending; no visible import yet.

**Private native texture descriptors now pass:** five SRDs relocated to the
imported maps, a16-section image verified twice on-console, all64 pages returned.
The native material register/unregister and external-texture branches are
identified statically. See [MATERIAL_TEXTURE_INTEGRATION.md](MATERIAL_TEXTURE_INTEGRATION.md).
Independent material-instance creation and draw attachment remain pending.

**Actual garment upload now passes:**14 mesh/texture/metadata sections uploaded
to an owned8MiB native-pool mapping, every byte verified twice while normal
updates continued, then all64 pages returned and the original callback restored.
See [GARMENT_UPLOAD.md](GARMENT_UPLOAD.md). Rendering/material/draw registration
is still pending; the imported garment is not visible yet.

**Native pool memory test now passes:**8MiB allocated/mapped, CPU write/readback
verified, then unmapped/released with exact1360→1360 page accounting. The
post-wait resource context is verified on thread101655. See
[RESOURCE_POOL_TEST.md](RESOURCE_POOL_TEST.md). Garment texture/material and
draw/LOD binding remain pending; the imported outfit is not yet applied.

The read-only [native GPU-pool audit](GPU_POOL_RESEARCH.md) confirms170–170.875MiB
free inside the title's streaming pool, despite the separate system-allocation
failure. Mode24 `yotei-outfit-gpu-pool-info.elf` inventories free physical IDs and
virtual spans with consistency checks. Native reserve/commit/deferred-reclaim
paths are traced. The later test validates an unused allocation in that native
context; persistent GPU resource lifetime and garment draw/material binding
remain pending.

## Working spa-appearance toggle

**Use `native/yotei-outfit/yotei-outfit-model.elf`.** It applies the adult Atsu
spa appearance through native model-group callbacks, with body, hair, and
weapons visible. **R3 + D-pad Right** toggles on/off; release between presses.
It saves the live current outfit's group state for restoration.

**R3 + L1 cycles chest sizes 0 → 1 → 2 → 0 while the spa preset is on.**
0 is original, 1 preserves the previous enlargement, 2 is larger/rounder with
more upper/lower fullness and a gentle inward squeeze. See [preset details](CHEST_PRESETS.md).
Release between presses. Revision 11 queues the size change to the resident
watcher; it applies/restores the verified six-LOD mesh patch outside the input
callback. An earlier pool-audit checkpoint reported preset2/status2. An earlier
old-session restore was refused after saved torso buffers streamed out; the
streaming-lifetime limitation remains under investigation. See the
[draw/memory checkpoint](../../assets/aion2/star-of-the-stage-female/DRAW_AND_MEMORY.md).

**The model ELF is now a resident watcher.** Run it once per PS5 boot, before
or after launching the game. It polls for PPSA26344 and waits for a loaded,
supported adult Atsu model before installing/arming the hotkey. It keeps
watching when you close the title and handles later launches. A file lock
prevents duplicate watchers; process identity includes PID and start time.
The revision-11 watcher has been uploaded and started on-console; its log
confirmed detection and automatic arming for Yotei PID 104. The user confirmed
revision-6 death/respawn recovery works. Revision-7 cutscene recovery still
needs an actual gameplay test.

```sh
PATH="/opt/homebrew/opt/llvm/bin:/opt/homebrew/opt/lld/bin:$PATH" \
  bash native/yotei-outfit/build-control.sh
# Run once this boot; the game may be launched before or afterwards:
nc <PS-IP> 9021 < native/yotei-outfit/yotei-outfit-model.elf
```

Target: PPSA26344 v02.002.000. The payload checks game-code fingerprints and
the adult hero model's group-key schema. It embeds an address-free spa preset
and resolves current-process pointers; the main payload needs no capture files
or manifest on the console. The watcher re-arms after subsequent game launches
while it is running. A PS5 reboot clears the resident process: run the ELF
again, or arrange its launch through Payload Manager's boot/startup mechanism.
No Payload Manager startup configuration was changed as part of this update.
Fresh-process/relaunch handling still needs further console validation; the
original PID 114 appearance implementation and the PID 104 watcher arming passed.

After death/checkpoint reload, the callback invalidates stale hero/model/alias
or buffer state even while the appearance is off. The watcher waits for a
loaded compatible model and reconfigures automatically. After respawning,
allow a few seconds and press **R3 + D-pad Right**; re-running the ELF should
not be required. The old R3 + Down combination is no longer consumed.

Revision 7 preserves the saved outfit delta through native appearance events.
After a cutscene or partial native reset, it restores the full saved outfit
instead of abandoning some spa sections and saving a mask-only baseline.
Press the hotkey again to reapply the spa appearance afterward. Off requests
made during a native appearance event remain pending until it can restore.

For a mixed appearance already produced by an older revision, switch to another
body armour and back once while the toggle is off. The old revision may have
already overwritten the full original baseline; the new build cannot infer it
from a mask-only saved delta.

Watcher diagnostics: `/data/yotei-outfit/watcher.log` (rotated above 4 MiB).
The loader socket is released after startup and diagnostics continue in that
file. To stop only the watcher, create `/data/yotei-outfit/watcher.stop`;
the already-installed game hotkey remains until off/detach or game exit.

Verified screenshots show both the spa body and restored armour/mask. The
equipped gear selection/activation fields of 111 observed gear objects and
384 bytes of gear-stat accumulators remained unchanged on/off. Individual
bonus effects in combat are not exhaustively tested.

To restore and disarm:

```sh
nc <PS-IP> 9021 < native/yotei-outfit/yotei-outfit-off.elf
```

Off and detach first stop a running watcher and wait for its lock to release,
so it cannot immediately re-arm the title. `yotei-outfit-detach.elf` can then restore the original input function and
padding-page protection. The old `toggle`, `test-on`, and `mesh-on` ELFs belong
to failed research candidates and refuse activation; use `model.elf` above.

The Payload Manager replacement destination is:
`/data/pldmgr/payloads/local/yotei-outift/yotei-outfit-model.elf`.
The remote copy has been replaced with revision 11 and verified by downloading
it back. Its SHA-256 is
`ab828f6852b5c981a76b95298696e057a946a9b2e8eb0280c383bada44d4718e`.

## Standalone torso enlargement

**[Apply / restore usage and verification](TORSO_CONTROL.md).** The localized
enlargement passed a ten-second in-game pulse with automatic exact-byte
restoration. Separate `yotei-outfit-torso-apply.elf` and
`yotei-outfit-torso-restore.elf` are installed beside the spa payload in Payload
Manager's `yotei-outift` directory. Normal use is now **R3 + L1** with the spa
preset active. The separate payloads also apply/restore the mesh change.
The earlier pool-audit checkpoint reported size2 active. The watcher attempts restoration when the spa
preset turns off or the watcher is stopped.
Respawn/cutscene/distance-transition testing is pending.

## Research tools

The exact **AION2 Star of the Stage (Breastplate)** source, offline Atsu fit,
textured preview and remaining runtime material-binding blocker are documented
in [`assets/aion2/star-of-the-stage-female/README.md`](../../assets/aion2/star-of-the-stage-female/README.md).
The fitted GLB is an offline interchange asset; the AION2 garment is not applied
in-game yet.

Read-only proportion research and its current limitations are documented in
[`JOINT_SCALE_RESEARCH.md`](JOINT_SCALE_RESEARCH.md). The recovered reference
skeleton has 677 joints; the implementation uses localized mesh deformation. The
`yotei-outfit-skeleton-info.elf` diagnostic reports the current skeleton and
animation-callback metadata without changing game memory.

The subsequent [mesh investigation](MESH_PROPORTION_RESEARCH.md) recovered the
torso's six LODs and produced a localized offline enlargement preview:
`toolchain/yotei-outfit-captures/atsu-torso-comparison.png`. This is an exported
reference-mesh proposal. Actual live-test screenshots are listed in
[`TORSO_CONTROL.md`](TORSO_CONTROL.md).

Independent, read-only research for `PPSA26344`. Output ELF:
`yotei-outfit-probe.elf`. This code does not link or launch FG, install hooks,
change appearance, or write into the game.

## Build

```sh
PS5_PAYLOAD_SDK="$PWD/toolchain/ps5-payload-sdk/ps5-payload-sdk" bash native/yotei-outfit/build.sh
```

Launch Yotei normally without an earlier FG injector. The probe rejects the known
modified resource-pool instruction. This is a focused check, not a complete
fingerprint of every other patch.

## Controlled captures

Each send records one snapshot and returns. Use the same game process throughout:

1. Equip an outfit/headgear item and let loading finish. Capture **A**.
2. Keep the same outfit/menu state. Capture **A-repeat**, to measure background changes.
3. Change **one** item, keep the same camera/menu, and let loading finish. Capture **B**.

The sequential directories are `/data/yotei-outfit/capture-0001`, etc. Each has
`report.txt` and `memory.snap`. Copy these via FTP and compare:

```sh
python3 native/yotei-outfit/compare.py capture-0001/memory.snap capture-0003/memory.snap --repeat capture-0002/memory.snap
```

Snapshots cover the mapped engine data/BSS and a bounded subset of CPU heaps:
at most 8 MiB per CPU heap, 64 MiB of heap data total. Reads can observe changing
state because the probe does not suspend the game. Missing memory is explicitly
recorded. A changed value is not evidence of an outfit ID by itself.

## Initial static leads

The decrypted eboot contains naming routines referencing `ArmorChest`, `ArmorHead`,
`ArmorMaskAll`, `ArmorMaskHalf`, `ArmorMaskFull`, `Costume`, and loadout states
without headgear/masks. These are enum/name conversion routines, not yet identified
appearance setters. `native/tools/yotei_outfit_refs.py` indexes these references.

Body-mesh completeness remains unverified. A separate control prototype is
described below; the snapshot payloads remain read-only.

## Expanded arena workflow

The build also produces `yotei-outfit-map.elf` (VM metadata only) and
`yotei-outfit-arena.elf`. The arena variant checks the writable, non-executable
mapping starting at `0x1000000000` and captures it in full, up to 640 MiB.
This mapping was excluded by the original CPU-heap address filter. It uses
the same numbered output directories, process checks, and snapshot format.
Metadata-only captures contain no memory records and cannot be used as state
baselines. Consult `report.txt` to distinguish capture modes.

For large arena captures, use the bounded-memory NumPy-based comparison:

```sh
python3 native/yotei-outfit/arena_compare.py \
  toolchain/yotei-outfit-captures/capture-0009/memory.snap \
  toolchain/yotei-outfit-captures/capture-0010/memory.snap \
  toolchain/yotei-outfit-captures/capture-0011/memory.snap \
  toolchain/yotei-outfit-captures/capture-0012/memory.snap \
  --json-output toolchain/yotei-outfit-captures/arena-leads.json
```

The positional inputs are original, repeat original, alternate, repeat
alternate. An optional `--returned` capture requires each candidate to return
to its original value. All inputs must have identical record layouts and the
same PID/base. Small-scalar ranking does not include every possible pointer,
hash, bitmask, or appearance identifier.

`loadout_refs.py` takes the same four inputs and checks stable changed aligned
u64 references to observed named armour-loadout records.

Verification:

```sh
python3 native/yotei-outfit/test_compare.py
python3 native/yotei-outfit/test_arena_compare.py
```

## Visual-only control prototype

**Historical failed candidate:** the hide-only and cached-profile tests left
the body missing. Enum decoding proved the presumed body gadget was actually
`GADGETK::Interact`. That candidate remains disabled. The working native-group
implementation is described at the top of this document.

```sh
PATH="/opt/homebrew/opt/llvm/bin:/opt/homebrew/opt/lld/bin:$PATH" \
  bash native/yotei-outfit/build-control.sh
```

- `yotei-outfit-observer.elf`: installs a forwarding input hook with appearance
  changes disabled, or reports an existing hook's state.
- `yotei-outfit-toggle.elf`: historical experimental arming path; refuses the
  known-wrong Interact candidate. It is not a working appearance feature.
- `yotei-outfit-off.elf`: restores the modifier's disabled state on the observed
  main-loop callback and disarms input toggling. The forwarding hook remains
  resident until game exit.
- `yotei-outfit-upgrade.elf`: replaces a fingerprinted, disarmed old observer
  with the body-aware observer after detaching and quiescing its callback.
- `yotei-outfit-body-info.elf`: reports the current kind-0x12 body attachment
  candidate and factory without changing appearance. That kind is Interact.
- `yotei-outfit-detach.elf`: restores the original input function, waits for
  callback quiescence, and restores the former hook page's RW protection.

The cached-gadget/profile implementation is retained for research and emulated
call-protocol tests only. It does not identify the actual spa body mesh. The
requested visual appearance and retained bonuses have not been verified.

Build-time flat-blob validation checks the single state-pointer relocation and
rejects external relative references. Additional checks:

```sh
python3 native/yotei-outfit/test_control_blob.py
```

## HDR screenshots

Use the ps5-mcp system screenshot route with a non-exclusive virtual controller
(`exclusive=false, dismiss_prompt=true`). When it reports an undecodable JPEG
XR capture, retain the exact path and download/decode on the host:

```sh
python3 native/yotei-outfit/fetch_screen.py /user/av_contents/photo/.../capture.jxr \
  toolchain/yotei-outfit-captures/screen.png --decoder-path /path/to/imagecodecs
```

This keeps HDR enabled and preserves the original capture alongside the PNG
preview. Close the temporary controller/helper after capture.

`screenshot.py --mode system --download-hdr --decoder-path /path/to/imagecodecs`
automates the host download/decode when the helper returns a JPEG XR capture path.

## Model-adjacent bitfield research

`prepare_mesh_mask.py` can construct a guarded same-session bitfield delta from
two captures. The 56-bit candidate from this session persisted in memory but
did not visibly change the clothed model. Its exact semantics are unverified.
`yotei-outfit-mesh-on.elf` now refuses application. `mesh-check` is read-only;
`mesh-off` restores only bits saved by a prior experiment. These are research
tools, not the requested model toggle.

## Passive transition recording

`yotei-outfit-record.elf` polls selected live object pages without game writes,
hooks, remote calls, or suspension. It requires a same-PID/base manifest at
`/data/yotei-outfit/record-targets.txt`: PID and hex base, followed by up to
256 CPU object addresses (at most 96 distinct fixed pages including globals).
It also follows a bounded set of current hero/manager/proxy references.

```sh
python3 native/yotei-outfit/record.py start --elf native/yotei-outfit/yotei-outfit-record.elf
# Wait for actual READY before changing state. Use the returned session path:
python3 native/yotei-outfit/record.py mark --session /data/yotei-outfit/recording-0001 --label inside
python3 native/yotei-outfit/record.py stop --session /data/yotei-outfit/recording-0001
python3 native/yotei-outfit/timeline.py toolchain/yotei-outfit-captures/recordings/recording-0001/trace.bin
```

The launcher keeps the loader socket open in a background worker; stop writes
a session-specific stop file, waits for completion, and downloads the report
and trace. Recording is bounded to five minutes / 256 MiB. `trace_snapshot.py`
reconstructs selected frames into the original snapshot format, preserving gaps.

Additional verification:

```sh
python3 native/yotei-outfit/test_timeline.py
# Requires Unicorn on PYTHONPATH; executes the actual compiled hook under emulation:
python3 native/yotei-outfit/test_body_hook.py
```

The legacy body-hook tests are skipped for the current build because that
failed candidate is excluded from the blob. Current runtime-policy tests:

```sh
python3 native/yotei-outfit/test_model_hook.py
```

These execute the actual compiled x86-64 blob under Unicorn with mocked engine
calls. Console screenshots and equipment audits are documented separately in
`INVESTIGATION.md`.
