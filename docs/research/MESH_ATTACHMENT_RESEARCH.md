# Native mesh attachment research (offline execution, read-only console reads)

**Later checkpoint:** six private mesh records and a60-second native geometry
publication/group-activation preview completed without a crash. Visual outcome
is awaiting user confirmation;8MiB of renderer backing remains tracked and
allocated. See [MESH_EQUIP_PREVIEW.md](MESH_EQUIP_PREVIEW.md). The sections below
preserve the earlier investigation checkpoint.

## Status

The Aion2 outfit is still not equipped. This stage establishes the native mesh
stream/descriptor contract needed before any imported-geometry attachment can be
implemented. No live geometry write, group toggle or draw attachment was made.

Note: the console title was relaunched during this stage. Read-only reports
below come from a new **PID104**, start1796653962.765212, not the earlier
PID330. All addresses are historical observations; re-read them before use.

## Executed native code

`test_mesh_binding.py` executes two title routines under Unicorn:

- **`0x15a85a0`** mesh relocation: for a mesh record, it finds the resource
  row whose key matches `mesh+0x50`, sets the index pointer `mesh+0x58` from the
  row's index offset, and rewrites each attribute's CPU pointer (`attrs[i]+0`)
  and GPU buffer-descriptor address words (`descriptors[i]`,16 bytes each) from
  per-attribute32-bit offsets. Negative offsets preserve existing values. A
  nonresident resource clears GPU address words but leaves format/stride/count.
  It also publishes two extra streams at `mesh+0xa0/+0xa8` from row+0x64/+0x68.
- **`0x1728140`** GPU buffer descriptor builder: validates format, alignment and
  stride, then writes the four descriptor words. It reproduces all seven live
  descriptor words captured from the donor's6060-vertex mesh and accepts the
  imported mapping address/1659-vertex count. A misaligned address is refused.

Seven tests pass. They do not model renderer submission, draw-list building,
geometry instance ownership or GPU retirement.

## Mesh record layout confirmed by live reads

The read-only actor-binding-info diagnostic now dumps each matching donor mesh
record (0xd0 bytes), its attribute table (24-byte entries) and its16-byte GPU
descriptors. All11 donor records have7 attributes and7 descriptors:

| Attribute | Format | Stride | Descriptor word1 flags |
| --- | ---: | ---: | --- |
| position SNORM16 |66|8|0x80090 |
| extra position channel |13|8|0x80090 |
| normal |51|8|0x80090 |
| tangent |51|8|0x80090 |
| UV half2 |23|4|0x40090 |
| joints |70|8|0x80090 |
| weights |56|4|0x40090 |

Descriptor word1 encodes the upper address bits plus `stride<<16`; word2 is the
vertex count; word3 is the format/swizzle word reproduced by the builder. The
prepared Aion2 streams already use these formats and strides.

## Draw activity

The donor clothing group321 keeps local/effective flag1 but **zero active
nodes** in both PID330 and the relaunched PID104. The relaunched title shows
13 active render nodes in12 groups:8,10,20,22,32,34,36,38,44,50,64 (one node
each) and1121 (two nodes). Groups8–64 are the same groups that the verified spa
preset toggles; group321 is not spa-enabled in that preset. Evidence:
`actor-binding-validation/actor-binding-info.pid330-templates.json` (file name
kept; its contents are the PID104 relaunch read).

The group update routine `0x1426180` is the native path that sets active-node
bits (`mesh_set+0x18`) for a group's node range, clears per-node suppression
flags and notifies bound components. Setting bits directly is not supported;
the existing verified toggle `0x14211b0` remains the only used activation path.

## What is still missing before an equip can be attempted

1. An activation target: the imported garment must own nodes that the native
   group/update path activates, or reuse a group whose nodes are active.
2. An owned geometry instance: mesh record, attribute table and descriptors in
   owned memory, populated through the native relocation/builder contract above,
   referencing the uploaded Aion2 streams.
3. Renderer binding: geometry instances (`0x1268d00` region) copy index pointer
   and counts from the mesh record; their construction/ownership and the draw
   list's use of `mesh+0x58/+0x74` are not yet modeled.
4. GPU retirement when removing the garment.

Replacing the donor's smaller fallback geometry in place is still not viable
(1659 vertices vs472). A material-only preview of inactive group321 would show
nothing; that approach was abandoned.

## Verification

- `test_mesh_binding.py`:7 tests pass (actual native instructions).
- build-control.sh passes; read-only diagnostic reports rebuilt and executed.
- No live request other than read-only inspections; no crash.
