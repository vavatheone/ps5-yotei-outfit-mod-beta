# Adult Atsu joint-scale investigation

## Result

**Follow-up:** [`MESH_PROPORTION_RESEARCH.md`](MESH_PROPORTION_RESEARCH.md) now
documents the actual torso skin streams, all six LODs and an offline enlargement
preview. Those vertices use regular body joints. A later separate
[mesh apply/restore implementation](TORSO_CONTROL.md) passed a bounded live test.

Read-only research has recovered the 677-joint reference skeleton, a validated
parent hierarchy, and 132 candidate joint names. There is **no implemented breast
enlargement control**. No joint transforms, bind poses or meshes were written.
The deployed revision-7 spa-appearance payload was not replaced by this work.

No tested breast/bust/chest/pectoral name matched the joint identifiers. This is
not proof that an influence or morph is absent. The verified torso hierarchy has
no identified bilateral breast branches; generic spine scaling would also affect
neck/shoulder/arm descendants. Unknown helper bones must not be assumed to deform
the desired part of the mesh.

## Captured reference skeleton

Target: PPSA26344 v02.002.000, PID 104, runtime base `0x400000`.
These are observed addresses, not reusable addresses for a deployed feature.

| Data | Runtime address / value |
| --- | --- |
| Resolved adult hero source | `0x807b592570` |
| Source + `0x1b0`: skeleton reference | `0x807b600a90` |
| Skeleton + `0x18`: skeleton data | `0x807ba82ac0` |
| Data + `0x18`: joint count | 677 |
| Data + `0x20`: u64 joint identifiers | `0x807ba8aa00` |
| Data + `0x10`: bind/reference transforms | `0x807ba82b10` |
| Skeleton + `0x20`: parent stream | `0x807b60a5d0` |
| Skeleton + `0x28`: parent-stream end | `0x807b60b870` |
| Skeleton + `0x10`: serialized skeleton | `0x807b600ba0`, `70SE` signature |

The parent stream has 1,192 `(u16 index, u16 flags)` records, including repeated
indices. Parent is `flags & 0x7fff`; `0x7fff` means no parent. All 677 joints have
exactly one consistent parent after duplicate folding, one root (joint 0), and no
ancestry cycles. This was checked on the actual captures. Adjacent arrays at
data+`0x30`/`0x38`/`0x40` are **not** this parent stream.

Reference transforms use 48-byte quaternion/translation/scale records. These
are reference asset values, not persistent active animation buffers. The tool
handles records crossing captured 16-KiB page boundaries and rejects coverage gaps.

Torso chain: `0 c_root -> 1 c_hips -> 2 c_spine -> 3 c_spine1 -> 4 c_spine2 ->
7 c_spine3`. Neck is 9; shoulders 14/51. Unnamed leaves 5 and 6 attach to joint
4; unnamed leaves 8 and 50 attach to joint 7. Their deformation roles are unknown.
Joint 5 has reference scale approximately `(20,30,49.8895)`, so unit-scale
assumptions would already be wrong for it.

Captures:

- `capture-0030`: three targeted pages (48 KiB), including skeleton reference,
  metadata and joint IDs.
- `capture-0031`: four targeted pages (64 KiB), including the complete bind pose
  and joint-ID table.
- `capture-0032`: four targeted pages (64 KiB), including complete parent stream
  and an animation-driver sample. The dynamic driver from this sample is stale:
  a later diagnostic resolved a different hero/driver within the same PID.

Joint IDs match a zero-seed base-101 polynomial hash, modulo 2^64. `c_root`,
`c_spine1/2`, `l_arm/r_arm`, and `l_leg/r_leg` independently match expected anatomy
and hierarchy. Short-name inversion and constrained anatomical-prefix inversion
recover longer candidate names. Hash agreement alone does not establish a skin
influence, especially for unknown or helper joints.

Reports under `toolchain/yotei-outfit-captures/`:

- `atsu-joint-name-leads.json`
- `atsu-skeleton-report.json`

## Native setter contract and lifecycle

All code addresses below are **image-relative**.

The reflected script descriptor stores its lowercase-name u64 hash at `+0`,
handler at `+0x10`, and display-name pointer at `+0x58`. Treating the name pointer
as the start of the descriptor assigns the next method's handler incorrectly.
`joint_scale_metadata.py` verifies all eight method hashes against their names.

| Script method | Handler |
| --- | --- |
| GET_JOINT_POSITION | `0x614140` |
| GET_JOINT_ROTATION | `0x5f1cb0` |
| GET_JOINT_SCALE | `0x614170` |
| GET_JOINT_MATRIX | `0x5f1d50` |
| SET_JOINT_POSITION | `0x614200` |
| SET_JOINT_ROTATION | `0x5f1df0` |
| SET_JOINT_SCALE | `0x614230` |
| SET_JOINT_MAT_POS_ROT | `0x5f1e20` |

These handlers take a **CJointThunk**, not the hero or animation driver. Its
reflected type is `0x269`, vtable `0x1cfe258` (runtime `0x20fe258`). The scale
setter requires:

- `thunk+0x170` non-null evaluation owner;
- requested index in the tracked i32 array at `+0x128`, count `+0x130`;
- tracked slot below writable count at `+0x140`;
- readable evaluation-owner `+0x5b8` pose descriptor and its transform buffer.

Setter arguments: joint i32 at argument-block+`0`, vec4 scale at `+0x10`. It marks
the joint enabled (`0xff`) if descriptor flag bit 0 is set, forces scale.w to 0,
writes transform `joint*48 + 0x20`, then tail-calls `0xae5f90` with change mask 4.
That helper inserts/updates an 80-byte per-joint entry in the thunk's change
array at `+0x1d0`, count `+0x1d8`, with accumulated change flags at entry+`0x40`.
It can allocate; replacing it with a raw scale write omits native bookkeeping.

**Critical lifecycle:** evaluation callback `0xae7290` resets change count at
`0xae72de`, installs the temporary owner/descriptor/transform pointers at
`0xae7305..0xae7313`, and later clears all three at `0xae7a50..0xae7a58`. An
optional callback at thunk+`0x160` is called just before this clear. This is an
animation-evaluation-scoped script interface, not a persistent setter usable
from the existing input hook. Calling with a cached evaluation pointer is not a
working integration.

The animation driver's callback list is at driver+`0x1050`, count `+0x1058`,
24-byte records (key, function, object). A live diagnostic observed count **0**;
it did not find an existing CJointThunk to use. It also observed no readable
persistent hero pose descriptor between evaluations. Neither is evidence that
the native setter is broken; the evaluation context is temporary.

Restoration has not been implemented or verified. A future integration needs
evaluation-thread ownership, an identified eligible influence, and native
bookkeeping-aware restoration/override removal. Saving a bind scale or only
writing three floats back is insufficient evidence of complete restoration.

## Reproduce the offline analysis

From the repository root:

```sh
python3 native/yotei-outfit/joint_scale_metadata.py ../yotei-eboot.bin
python3 native/yotei-outfit/joint_names.py \
  toolchain/yotei-outfit-captures/capture-0030/memory.snap \
  --address 0x807ba8aa00 --count 677 \
  --output toolchain/yotei-outfit-captures/atsu-joint-name-leads.json
python3 native/yotei-outfit/skeleton_report.py \
  toolchain/yotei-outfit-captures/atsu-joint-name-leads.json \
  toolchain/yotei-outfit-captures/capture-0031/memory.snap \
  toolchain/yotei-outfit-captures/capture-0032/memory.snap \
  --transforms 0x807ba82b10 \
  --hierarchy 0x807b60a5d0 --hierarchy-end 0x807b60b870 \
  --output toolchain/yotei-outfit-captures/atsu-skeleton-report.json
python3 native/yotei-outfit/test_joint_names.py
python3 native/yotei-outfit/test_skeleton_report.py
```

`build-control.sh` also builds `yotei-outfit-skeleton-info.elf` (request mode 16),
a read-only current-pointer diagnostic. It resolves the source on each send,
bounds metadata counts, reports callback entries and validates matching thunk
vtables before following their tracked-index arrays. It installs no hook and
makes no game calls. Its final hero-pointer check rejects a mid-inspection hero
replacement; reads still are not an atomic animation snapshot.

The next decisive evidence is the spa mesh's actual skin-index/weight mapping
and any mesh-local morph/deformation data. The reference skeleton alone does
not establish an isolated breast-size control.

## Verification

- SDK build passes with the read-only request-16 diagnostic included.
- Flat input callback remains 2,646 bytes / 655 instructions and passes validation.
- All 17 existing compiled model-hook emulation tests pass.
- Four joint-name tests and four coverage/topology tests pass.
- All eight method descriptors pass name-hash and executable-handler checks on
  the target ELF.
- Actual captures reconstruct 677 unambiguous parents and one acyclic root;
  the saved report includes every bind transform, including cross-page records.
- Live diagnostic confirmed current-pointer resolution and zero joint callbacks.
  No proportion modification or restoration was exercised.
