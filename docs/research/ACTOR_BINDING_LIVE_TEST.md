# First successful private-material actor round trip (PID330)

**Later geometry preview:** see [MESH_EQUIP_PREVIEW.md](MESH_EQUIP_PREVIEW.md).
Six imported mesh records were published for60 seconds in a relaunched PID104,
then original pointers/group/material bindings were restored without a crash.
Visual confirmation is pending. The current8MiB backing/material remain owned
pending GPU retirement, unlike the fully released earlier PID330 test below.

## Checkpoint for tomorrow

The user authorized one live attempt, with an immediate stop if the game crashed.
The corrected controller completed apply and restore without a crash. No second
binding attempt was made. Imported outfit geometry and visual appearance remain
unverified; the successful test is native private-material binding and cleanup.

Confirmed results:

- PID330, start1796592240.187566; actor0x1019c31bc0,
  manager0x101c44bb80,16552 binding entries,1795 nodes.
- 8MiB garment/texture package,16 sections verified twice.
- Private material handle0x621c, donor0x6ad9;5 objects and3 external slots.
- Apply status2, **11/11 bindings switched**, bound1.
- Restore status3, restored1, bound0. All saved32-byte binding records and
 10770 bytes of auxiliary metadata matched their baseline afterward.
- Deferred cache path: cached-private0 is expected; it does not represent a
  direct material-ID cache verification or visual rendering proof.
- Material unregistered; bank count4339 before/after.
- All64 pages released; pool pages1926 ->1862 ->1926, owned0/mapped0.
- Resource callback restored. A subsequent independent read-only pool diagnostic
  still found PID330 alive and original sync target0x19b0c10.
- 299 callback calls, one thread102075, zero overlaps/bad-context/unexpected refs.

## Changes used in this attempt

Execute-only guard fix: execute component type getters rather than data-reading
their opcodes; compare FX methods with known no-op0x17d9a20, with privileged host
opcode verification. See `ACTOR_BINDING_FAILURE.md` for archived fault reproductions.

The actor state now has a trailing `stage` word. Values1..8 mean entered,
components checked, callbacks checked, bindings checked, apply entry, apply
return, restore entry, restore return. Host polls every5ms and fsyncs observed
stage changes. Brief stages can be missed; the log is not a complete instruction
trace. Apply stage6 and restore stage8 were observed in this successful run.

The actor-only compiler size optimization is `-Oz`:1523-byte controller,
375 validated instructions, within the1536-byte scratch region. Before launch,
17 actor/permission tests and26 material/pool/resource-trace tests passed.

Live modes require an explicit `OUTFIT_ALLOW_ACTOR_TEST=1` build. Default builds
keep the live fixture disabled. The game is back on the donor material; the
imported private material was not left bound.

## Evidence

`assets/aion2/star-of-the-stage-female/actor-binding-validation/`:

- `result.pid330.json`: exact console result JSON.
- `stdout.pid330.log`: successful live output.
- `progress.after-pid330.log`: console progress log, including prior PID306 lines.
- `successful-build.pid330.tgz`: enabled payload, blobs and relevant sources.

Build archive SHA256:
`239213abc4209095bc81728adf4e6d2252bb828fe9918cf8def3a4523d1efdaa`.

The stale PID306 journal was decoded and archived before starting this session,
without restoring any PID306 pointer into PID330. The80-byte console archive is
`/data/yotei-outfit/resource-trace-session.pid306-crashed.bin`;
SHA256`7e4f2292a8b2b60fa6b45688b08cae739f961f9109a6490a2c7d12f0e9c01895`.
A lossless hex copy is in `actor-binding-crash/resource-trace-session.pid306.hex`.

## Next session

### Follow-up: user requested actual outfit equip

A fresh read-only inspection in PID330 found group321's local/effective flag1
and **zero active nodes out of its10-node range**. The11 donor shader records
still exist, but swapping them does not establish that any target is drawn.
The diagnostic now reports the group flags/node activity as well as shader
records. Evidence: `donor-visibility.pid330.log` in the validation directory.

A proposed timed material-only preview was built and checked offline, then
backed out after this visibility finding; it was never launched. No new live
binding request or mesh write was made, and no crash was observed. The screenshot
helper at port7165 was unavailable, so no screenshot was captured.

The actual equip implementation is still missing: native geometry/draw/LOD
attachment, active-node selection and GPU-reference retirement. The imported
1659-vertex/2931-triangle mesh cannot be copied over the donor's smaller
472-vertex/221-triangle fallback. See `DRAW_AND_MEMORY.md` in the asset directory.
The prepared streams are candidates, not a loadable garment resource.

Next work must establish an active draw target and the native mesh attachment
contract, then implement an owned imported geometry instance with reversible
activation and GPU retirement. A further material-only round trip or a longer
hold of the currently inactive donor does not equip the Aion2 outfit. Re-read
fresh process/actor pointers; the addresses above are historical evidence.

## Native mesh buffer contract, verified offline

The game was relaunched by the user after the previous session; it is now PID104
again, start1796653962.765212, with the original resource-sync callsite intact.
A read-only inspection captured all11 donor mesh templates
(`mesh-templates.pid104-relaunch.json`). Every record has7 CPU attribute entries
at mesh+0x60 and7 matching16-byte GPU buffer descriptors at mesh+0x68, count
at mesh+0x7c. The attribute layout is pointer/format/swizzle/stride/count:
positions SNORM16 (66), extra channel (13), normal/tangent (51x2), half UV (23),
joints (70) and weights (56). This matches the prepared imported streams.

Two native routines were traced and executed in Unicorn (`test_mesh_binding.py`,
7 tests):

- `0x1728140`: GPU buffer descriptor builder. Given pointer, count, format,
  swizzle, stride and alignment, it writes the four descriptor words. It
  reproduces all seven captured descriptors exactly, accepts an imported
  mapping address and1659 vertices, and refuses a misaligned pointer.
- `0x15a85a0`: mesh stream relocation. For a resource row keyed by mesh+0x50 it
  rewrites the index pointer (+0x58), every CPU attribute pointer and every GPU
  descriptor from the resource base plus per-attribute offsets. Negative offsets
  preserve existing pointers; a non-resident resource clears GPU addresses. It
  does not change vertex/index counts, formats or strides.

This establishes how the title publishes stream addresses for a mesh record.
It does not establish draw submission or node activation. A1659-vertex owned
mapping can be described with the native builder, but the donor group's10 nodes
are still inactive and the geometry instance (`0x1268d00` region, geometry
+0x88/+0x8c and node binding) is not modeled yet.

Next: model the geometry-instance creation path with the captured templates,
then design a reversible node activation for the already-equipped source group
that renders. No live write was made in this session; no crash occurred.
