# Adult torso mesh: read-only capture and offline enlargement preview

## Result

**Update:** A separate [apply/restore implementation](TORSO_CONTROL.md) now passed
a ten-second in-game pulse with exact-byte restoration. The following records
the earlier read-only capture and preview phase.

Located and exported a recognisable adult torso mesh from the model's group 64,
including all six LODs. Its chest is skinned to ordinary spine/shoulder bones,
not breast-specific joints. A localized **offline** enlargement preview now
works on the captured geometry across all six LODs. No live geometry was changed
and no enlargement payload has been deployed.

Preview: `toolchain/yotei-outfit-captures/atsu-torso-comparison.png`.
Left is the captured original, right the offline proposal. Both use the same
reference camera and projection scale. Larger side views are below. These are
untextured reference-mesh renders, not in-game screenshots or animated results.

The working spa appearance watcher/hotkey remains a separate deployed feature.

## Evidence chain

PPSA26344 v02.002.000, PID 104, image base `0x400000`. All addresses are observed
runtime addresses; they are not a deployable pointer manifest.

- Adult resolved source `0x807b592570`, groups at source+`0x90`:
  `0x807b592980`, 1,224 records, stride `0x68`.
- Group 64's u16 range at group+`0x08` is `[192,198)`.
- Source+`0xc0` is a mesh-pointer array `0x807b5deea0`, count at +`0xc8`:
  16,552 entries. This is distinct from the runtime mesh-set's 1,795 node count.
- Entries 192–197 resolve the six torso LODs below, with the same u64 identifier
  `0x11389628e86da227` at mesh+0.
- An offline OBJ/PNG export visually identifies the torso, including its chest,
  waist and hip surface. This establishes mesh anatomy, not current draw activity
  or a verified live patch contract.
- The verified spa preset has local bit 64 clear. The mesh is a strong candidate
  for the spa torso; this research did not replace the working group toggle or
  experimentally hide individual meshes to validate a draw-call association.

| LOD | Mesh metadata | Vertices | Triangles |
| --- | --- | ---: | ---: |
| 0 | `0x8032b04630` | 2,677 | 5,048 |
| 1 | `0x8032b04840` | 1,363 | 2,523 |
| 2 | `0x8032b04a50` | 570 | 1,009 |
| 3 | `0x8032b04c60` | 245 | 403 |
| 4 | `0x8032b04e70` | 152 | 240 |
| 5 | `0x8032b05080` | 82 | 120 |

Captures under `toolchain/yotei-outfit-captures/`:

- 0033: source/group and runtime mesh-set metadata leads, six pages / 96 KiB.
- 0034: complete mesh pointer array and selected metadata, twelve pages / 192 KiB.
- 0035: first mesh records from the original 18 visibility-delta groups,
  sixteen pages / 256 KiB. Contains all six torso LOD metadata records.
- 0036: initial torso LOD0 vertex/skin-stream read, seven pages / 112 KiB.
- 0037: all six torso LOD index/vertex streams, fifteen pages / 240 KiB,
  `[0x902cc20000,0x902cc5c000)`.

The targeted probe now permits explicitly requested pages in
`[0x9000000000,0xa000000000)` for observed vertex streams. It still requires
matching PID/base and the original pool, at most 128 aligned distinct pages,
and **CPU-readable, non-executable VM coverage for every page before reading**.
It performs no GPU operations, protection changes, or writes to the game.

## Observed mesh layout

These fields are based on the actual captured records and successful exports,
not assumed compatibility with a Tsushima PC tool:

| Offset | Observed field |
| --- | --- |
| `0x00` | u64 mesh identifier |
| `0x20` | six floats: normalized position bounds |
| `0x38` | float3 position offset, float scalar quantization scale |
| `0x58` | u16 triangle-index stream pointer |
| `0x60` | attribute descriptor array pointer |
| `0x70` | u16 attribute count |
| `0x74` | u32 triangle-index count |

Attribute descriptor stride is 24 bytes: `<Q4I>` = stream pointer, format code,
GPU-format field, stride, vertex count. The observed torso has eight attributes:

- Format 66, stride 8: position xyz signed 16-bit with 2 bytes of interleaved
  trailing data. Decode `max(-1, s16/32767)*scale + offset`.
- Format 13, stride 8: starts six bytes after the position pointer (not modified).
- Two format-51, stride-8 streams: packed normal/tangent candidates.
- Format 23, stride 8: UV candidate.
- Format 56, stride 8: separate data candidate sharing UV stride (not skin weights).
- Format 70, stride 8: four signed i16 joint indices, `-1` sentinel.
- Format 56, stride 4: **four direct u8 weights** in the same order as indices.

All weights sum to 255 for every vertex in all six captured LODs. No weighted
`-1` sentinel or out-of-range joint was found. This differs from the external
Tsushima importer's shifted/reconstructed-weight interpretation; that convention
must not be copied onto this observed data. Triangle indices are in range.

LOD0 reference position offset/scale is approximately
`(1.630000,-0.420000,116.834999,33.885002)`. Decoded bounds:
`x[-10.149658,14.539951]`, `y[-19.139636,19.140375]`,
`z[82.949997,150.589702]`. X is front/back, Y left/right, Z height in the export;
the magnitudes are centimetre-like, not a separately verified unit declaration.

Its positive-weight influences comprise 19 regular body joints. Chest-region
vertices use spine1/spine2/spine3, neck and shoulder/arm-roll influences. Unknown
reference helper leaves 5/6/8/50 do not occur among the LOD0 weighted influences.
Thus changing one of those unknown helper bones would not enlarge this torso.
No independent mesh morph control was established from these headers.

## Offline proposal and validation

`torso_preview.py` applies a symmetric compact chest-region deformation to a
decoded copy, leaving the back, waist, hip, centre seam and upper/lower cut edges
outside its support. The fitted region has centres Y=±7.5, Z=132.5, radii 7/10;
front activation smoothly increases over X=6..12. A cubic compact radial falloff
blends the modified surface back into the original. Amount 0.4 is a deformation
parameter, **not a claim of 40% breast volume or size**.

The proposal is re-quantized into the existing SNORM16 offset/scale for validation.
It never clamps overflow silently. It checks that every originally nondegenerate
triangle remains noncollapsed and has a positive normal dot product with its
original. This checks local face inversion, not global self-intersection,
animation clipping or visual correctness under every pose.

| LOD | Changed vertices | Maximum displacement |
| --- | ---: | ---: |
| 0 | 290 | 3.3502 |
| 1 | 154 | 3.1382 |
| 2 | 61 | 3.1681 |
| 3 | 23 | 3.3062 |
| 4 | 17 | 3.3645 |
| 5 | 8 | 1.2560 |

All six pass position-quantization bounds and local triangle checks. The very
coarse last LOD has less enlargement; distance-transition behaviour is untested.
The PNG render computes geometric face shading; it is not using game normals,
tangents, material textures or normal maps.

Outputs include original/proposed OBJ/PNG pairs for every LOD,
`atsu-torso-lod0.json` (skin report), and `atsu-torso-preview-report.json`
(per-LOD changes, affected skin joints and proposed-position hashes).

## Remaining live implementation work

There is no live enlargement toggle yet. A complete reversible implementation
still needs:

1. Fresh schema/current-source/mesh/stream identity checks, not reuse of the
   captured addresses. Check actual draw activity of the targeted torso variant.
2. Decode/update packed normal and tangent data consistently with deformation;
   offline geometric shading is not proof the game's original vectors will work.
3. Update mesh bounds where the proposed geometry exceeds the original bound.
4. Establish a coherent native/GPU-visible update point, cache behaviour and
   streaming lifetime. Successful CPU reads do not establish coherent GPU writes.
5. Save exact original bytes before modification and restore only still-owned,
   still-matching buffers, including all LODs and affected metadata. Verify
   reloading/respawn and different appearances rather than assuming permanence.

No runtime setter, GPU stream, gear record or live transform was written during
this research, and no Payload Manager replacement was installed.

## Reproduction

```sh
python3 native/yotei-outfit/mesh_skin.py \
  toolchain/yotei-outfit-captures/capture-0035/memory.snap \
  toolchain/yotei-outfit-captures/capture-0037/memory.snap \
  --mesh 0x8032b04630 \
  --skeleton toolchain/yotei-outfit-captures/atsu-skeleton-report.json \
  --output-prefix toolchain/yotei-outfit-captures/atsu-torso-lod0
python3 native/yotei-outfit/torso_preview.py \
  toolchain/yotei-outfit-captures/capture-0035/memory.snap \
  toolchain/yotei-outfit-captures/capture-0037/memory.snap \
  toolchain/yotei-outfit-captures/atsu-skeleton-report.json \
  --output toolchain/yotei-outfit-captures --amount 0.4
python3 native/yotei-outfit/test_mesh_skin.py
python3 native/yotei-outfit/test_torso_preview.py
```

The SDK snapshot build passes. Three decoder tests cover the direct-weight
convention and corrupt index/weight rejection. Five deformation tests cover
unaffected boundaries, bilateral symmetry, input validation, quantization
overflow rejection and flipped/collapsed-face detection. Actual captured streams
add all-six-LOD decode, index, weight and deformation validation.
