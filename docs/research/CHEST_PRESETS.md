# Chest presets 0 / 1 / 2

Revision 9 cycles **R3 + L1: 0 → 1 → 2 → 0**, releasing between presses.
Activate the adult spa preset first using R3 + D-pad Right.

| ID / planned `chest` value | Shape |
| --- | --- |
| 0 | Original/default geometry |
| 1 | The previous enlargement, preserved byte-for-byte |
| 2 | Larger, rounder profile with upper/lower fullness and a gentle inward squeeze |

The requested `/data/yotei-outfit/config.ini` is a **later configuration step**;
this update establishes the exact IDs and hotkey cycle without creating it.
Selection currently lives in the resident state/journal, not an INI preference.

## Preserved packages

Both files are installed under `/data/yotei-outfit/` and download-verified:

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| `torso-size1.bin` | 164024 | `a050aea67e229f9683b2bb7a327598bdda64cbaf2342f5ec98308cfc44957856` |
| `torso-size2.bin` | 164024 | `e9be7dff6e8911f8f994ceebf5febe98f1341e582d40d3d4f4c4efe399897d4d` |

`torso-patch.bin` remains the identical legacy size-1 package. The preset builder
asserts the frozen SHA-256 when regenerating size 1, preventing accidental shape
or lighting-frame drift during size-2 work.

## Size-2 construction

`torso_shapes.py` retains the original size-1 function and adds a separate size-2
deformation. It rounds toward a spherical cap with radius 9 around the reference
chest centres, expands the outer lateral contour and both vertical directions,
and smoothly blends into the original surface. It retains a nonzero depth
derivative so inverse-transpose normal updates remain well-defined. Central seam,
back and out-of-region cut edges remain unchanged. This is a rounder artistic
preset, not a mathematical claim that the entire animated surface is a sphere.
The later centre-squeeze refinement adds up to 0.85 reference units of inward
movement per side at full blend (about 1.7 less separation). This is applied
after rounding, so the preset's depth/height are unchanged by the refinement.
It fades to zero at the central seam and outer attachment; no vertices cross
the midline. Size 1 remains frozen and unaffected.

All six LODs passed SNORM16 range, face-inversion/collapse and positive-Jacobian
checks. Refined size-2 minimum sampled Jacobian determinant is ~0.386; maximum LOD0
displacement is ~4.282 reference units versus ~3.350 for size 1. Size-2 support
counts are 434/231/92/33/25/13 vertices. Normals/tangents and bounds are updated
with the existing patch builder.

```sh
python3 native/yotei-outfit/torso_presets.py \
  toolchain/yotei-outfit-captures/capture-0035/memory.snap \
  toolchain/yotei-outfit-captures/capture-0037/memory.snap \
  --output toolchain/yotei-outfit-captures
```

Offline comparison: `toolchain/yotei-outfit-captures/atsu-chest-presets.png`.
Full metrics: `toolchain/yotei-outfit-captures/torso-presets-report.json`.
Initial size-2 screenshot: `toolchain/yotei-outfit-captures/torso-size2-live.png`
(HDR original retained). It predates the inward refinement; the regenerated
offline comparison reflects the refined geometry.

## Native cycling / restoration

`torso_active` now holds the preset ID (0/1/2), rather than a boolean. Existing
shared-state layout is retained; callback revision is 9. The input hook still
only queues an edge-triggered request. The watcher classifies the active preset
from the journal's package hash and known immutable packages; unrecognised or
corrupt session metadata is refused. Full package/process/mesh/content checks
are still repeated by the actual transaction before writes.

Transition 1→2 first restores exact originals, then applies size 2 from original
bytes. It never enlarges a size-1-modified mesh again. A failed restore blocks
the following application. An application failure may leave verified originals
or an owned recovery journal, with error status, rather than reporting success.
Size 2→0 uses the complete saved original package, just like size 1→0.

The separate apply ELF still applies size 1; restore handles either package.
Normal three-preset operation is through R3 + L1 and the resident watcher.

## Console verification

Game PID 104, watcher PID 191. Actual input requests 28/29 selected size 1 then
size 2. Captured screenshot while revision9 reported active preset2/status2.
Diagnostic queue requests 30/31/32 then verified 2→0→1→2; the original-byte
preflight passed at 0. **Preset 2 was left selected.** Screenshot helper closed.

Six shape tests, three packed-frame tests, five original-preview tests, native
preset transition tests and all 21 compiled-hook tests pass. SDK build passes;
hook remains 2,770 bytes / 684 instructions. Long-form animation/cutscene/LOD
distance/lifecycle coverage remains as described in `TORSO_CONTROL.md`.

The centre-squeeze package was uploaded after stopping the watcher and verifying
restoration of the previous package. The watcher was restarted to clear cached
package hashes. Queue requests42–46 verified 0→1→2→0→1→2, with original-byte
preflight passing at 0. Refined preset2 was left active (PID104, request=ack=46,
status2). No new screenshot helper was started for this refinement. Executable
payloads and preset1 package are unchanged; only preset2 data was replaced.

Installed/download-verified revision-9 ELFs:

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| `yotei-outfit-model.elf` | 129816 | `9372b83546a1bb703ea38d8780634936f09322de9582ac4ed56f390877b9d5f0` |
| `yotei-outfit-torso-apply.elf` | 112448 | `aeffbdd859f4a095539deda9a42451f4de1ac0a3dafffca81cb3f3d271c140c8` |
| `yotei-outfit-torso-restore.elf` | 112272 | `b28b05e6d304632d26c1f895e976df032e80bfb4e9a15532a38e142f5a701653` |
