# Reversible torso enlargement: standalone apply / restore

**Latest:** [Revision-9 chest presets](CHEST_PRESETS.md) preserve the old shape as
size 1 and add the larger, rounder size 2. R3 + L1 now cycles 0→1→2→0. Preset 2
is currently selected; the earlier restoration checkpoint below is historical.

## Current result

A ten-second console test in PPSA26344 v02.002.000, PID 104, rendered the
enlargement and automatically restored the original mesh bytes. A subsequent
fresh preflight matched original positions, normal/tangent streams and bounds
across all six LODs. **Current geometry is restored.**

Evidence under `toolchain/yotei-outfit-captures/` (HDR originals also retained):

- `torso-live-before.png`
- `torso-live-pulse.png`: visible enlargement during the ten-second test
- `torso-live-restored.png`: after restoration, character moving

Camera/character moved between captures, so these are not pixel-aligned
comparisons. Readback verifies exact-byte restoration. A full animation/combat,
distance/LOD, cutscene and respawn/relaunch test has not been completed.

## Use on console

**Revision 9: press R3 + L1 to cycle size 0 / 1 / 2.** Release the
buttons between presses, and activate the spa preset first with R3 + D-pad Right.
The main resident model watcher handles the size request within its ~100 ms
service loop, using the same verified apply/restore transaction. No separate ELF
launch is needed per size change. Latest verification left size 2 selected.

The input callback consumes the complete R3/L1 chord, leaving individual R3 and
L1 presses forwarded normally. Holding the chord queues one change, and requests
cannot stack while a transaction is pending. If both appearance/size chords are
held together, size takes priority. The watcher attempts restoration when the spa
preset turns off, and before it shuts down; native source changes can defer or
refuse a restore through the existing ownership checks.

Separate ELFs are installed and downloaded back for byte-for-byte verification:

```
/data/pldmgr/payloads/local/yotei-outift/yotei-outfit-torso-apply.elf
/data/pldmgr/payloads/local/yotei-outift/yotei-outfit-torso-restore.elf
```

1. Activate the adult spa appearance with **R3 + D-pad Right**.
2. Run **yotei-outfit-torso-apply.elf** for the localized enlargement.
3. Run **yotei-outfit-torso-restore.elf** to return to the original mesh.

These separate files remain one-shot controls alongside the R3 + L1 hotkey.
Apply refuses stacking a second active session.
Reloaded/replaced assets are checked rather than assuming old buffers are valid.

```sh
nc -w 15 <PS-IP> 9021 < native/yotei-outfit/yotei-outfit-torso-check.elf
nc -w 15 <PS-IP> 9021 < native/yotei-outfit/yotei-outfit-torso-apply.elf
nc -w 15 <PS-IP> 9021 < native/yotei-outfit/yotei-outfit-torso-restore.elf
# Ten seconds then automatic restore; keep the payload process alive:
nc -w 25 <PS-IP> 9021 < native/yotei-outfit/yotei-outfit-torso-pulse.elf
```

Required package: `/data/yotei-outfit/torso-patch.bin` (installed).
`torso-session.bin` is written/fsynced before modification and removed after a
verified restore. It holds original/replacement bytes, process start-time identity
and resolved addresses; do not replace it during an active session. A valid
journal for a provably exited process may be expired on the next apply. An active
process or unexplained ownership/content change is refused.

## Construction and native transaction

`torso_patch.py` creates an address-free 164,024-byte package with 18 records:
bounds, interleaved positions and interleaved normal/tangent frames for six LODs.
Records identify LOD/mesh/attribute, carry exact original/replacement bytes, and
use FNV64 integrity checks. The console resolves current pointers afresh through
the verified adult source/schema. This is not a saved-address patch.

Captured vectors use signed 10:10:10 components: LOD0 normal median dot product
with geometric normals ~0.99988, mean length ~0.999995. Unsigned remapping was
wrong. The second vector is near-unit and nearly orthogonal, consistent with
tangents. For deformation Jacobian J, normals use normalized `inverse(J).T*n`;
tangents use `J*t`, projection off the normal and normalization. Original high
two bits and position stride's final two bytes are preserved. J uses centred
differences and must have positive local determinant. Bounds expand to contain
the proposal. UVs, skin weights/indices, gear and transforms are not patched.

Lighting-frame support counts are 328/181/72/24/18/9 vertices. These exceed some
quantized-position change counts because tiny displacements can round away while
the continuous deformation still changes the frame. Amount 0.4 is a deformation
parameter, not a measured volume percentage.

```sh
python3 native/yotei-outfit/torso_patch.py \
  toolchain/yotei-outfit-captures/capture-0035/memory.snap \
  toolchain/yotei-outfit-captures/capture-0037/memory.snap \
  --amount 0.4 --output toolchain/yotei-outfit-captures/torso-patch.bin
```

Modes 17/18/19/20 implement check/apply/restore/pulse. `torso_control.inc`
validates complete adult group-key schema, mesh identifiers/counts, attribute
formats/strides, nonoverlapping ranges, exact bytes and readable/writable/nonexec
VM mappings. Apply requires the spa preset active outside native appearance
events. A file lock serializes torso operations.

Before transfer the title receives SIGSTOP. Stopped state is verified, queued
work is allowed 250 ms, then pointers and bytes are rechecked. Writes are read
back before SIGCONT. A three-second alarm requests cleanup; cleanup retains
resume ownership until transfer/rollback finishes. This is an experimentally
tested quiescence strategy, not a native GPU-fence integration.

`torso_transfer.h` preflights all spans before any write. Partial writes/bad
readback trigger original-byte rollback and verification. Failed rollback retains
the journal. Restore accepts only original/replacement-owned bytes for the same
process/source/addresses, including partially applied owned data.

Mode 21 (`yotei-outfit-torso-toggle.elf`) queues the same watcher request for
diagnostics and waits for its acknowledgement. It does not simulate a pad press.
The native VM check accepts complete contiguous RW/nonexec coverage across
multiple adjacent mappings, rather than incorrectly requiring a single mapping
for an entire vertex stream.

## Verification / installed hashes

- SDK build and flat 2,770-byte hook validation pass; 21 model-hook tests pass,
  including held-chord suppression, pending-request suppression, individual
  button forwarding and simultaneous-chord consumption.
- Three packed-frame/Jacobian tests pass.
- Native transaction tests cover apply/restore, refusal, partial writes in either
  span, incomplete rollback, mixed owned data and bad readback.
- Console preflight passes before and after the successful ten-second pulse.
- Final build adds dead-process journal expiry; its console read-only check
  passed. The expiry branch itself awaits a new-title lifecycle test.
- Screenshot helper and virtual pad were shut down afterward.
- Revision-8 console callback detected size requests. After fixing the adjacent
  VM-mapping check, watcher queue requests 8/9 successfully applied/restored, and
  the original-byte preflight passed afterward. Watcher PID 182, game PID 104.
  Size requests from those final two diagnostic launches test queue handling;
  the input-edge/consumption behaviour is verified by actual-hook emulation.

| ELF | Bytes | SHA-256 |
| --- | ---: | --- |
| main model/watcher, rev9 | 129816 | `9372b83546a1bb703ea38d8780634936f09322de9582ac4ed56f390877b9d5f0` |
| torso-apply | 112448 | `aeffbdd859f4a095539deda9a42451f4de1ac0a3dafffca81cb3f3d271c140c8` |
| torso-restore | 112272 | `b28b05e6d304632d26c1f895e976df032e80bfb4e9a15532a38e142f5a701653` |
