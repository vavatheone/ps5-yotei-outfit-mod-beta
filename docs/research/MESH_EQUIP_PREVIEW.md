# First bounded imported-mesh preview: completed without a crash

**Newer checkpoint:** body-only isolation and native independent mesh-ID
registration completed without a crash, but native armour still renders.
Six mesh IDs now remain retained in addition to the8MiB/material.
See [MESH_REGISTRATION_CHECKPOINT.md](MESH_REGISTRATION_CHECKPOINT.md).

**Visual correction:** the screenshot-verified replay shows white/silver native
samurai armour over the dark current outfit, not the red Aion2 top. The imported
mesh/rendering path is not visually established. See the captured replay section
at the end; earlier publication logs describe CPU state, not successful import.

## Current checkpoint

**A 60-second geometry publication/activation preview completed in the game.**
This was the imported breastplate mesh, not just a material swap: six per-actor
SMesh binding pointers were changed to private records that reference the
imported1659-vertex/2931-triangle geometry. Eleven material bindings switched to
the registered private shader. Group321 was toggled through the native API.

The original mesh pointers, selected group flag and appearance-controller word
were then restored, followed by all11 shader records and10770 bytes of node
auxiliary baseline data. The game stayed alive. **Visual appearance has not yet
been confirmed by the user or a screenshot.** Pointer publication and successful
native calls do not prove that the expected garment was drawn correctly.

Live identity: **PID104/start1796653962.765212**, a relaunch distinct from the
earlier crashed PID104/start1796572229.115398. Do not identify sessions by PID
alone. Preview hero0x101bc8b360, manager0x101fc6b240, thread101425.

## Implemented path

1. `prepare_yotei_private_mesh.py` validates the existing8MiB upload image and
   donor template descriptors, then creates six512-byte private mesh records.
   All slots use the same imported geometry; simplified LODs are not generated.
2. Each record owns its7-entry attribute table and7 GPU buffer descriptors,
   uses imported quantization/bounds and8793 indices, and has an independent
   streaming key. Unknown donor auxiliary references are refused.
3. `mesh_private_packet.h` validates the exact3072-byte fixture before any
   relocation. Mesh records live at owned mapping+0x700000; shader+0x600000.
4. `mesh_geometry_loader.inc` publishes the six primary-chain binding pointers
   at indices4282..4287 while title CPU threads are stopped. The transaction
   verifies original ownership, readback and rollback through `torso_transfer`.
   It temporarily clears `model_active` to prevent the existing appearance
   preset from undoing the group change, preserving its saved baseline.
5. A156-byte guarded RPC at0x757ef20 calls the native group-toggle function
   (image0x14211b0) on the verified resource/main thread. It occupies only the
   padding after the272-byte resource trace, within the original code page.
6. Group321's local flag went1 ->0 for the60-second hold, then0 ->1. Six original
   mesh pointers and the original `model_active=1` were restored transactionally.
   The existing actor controller then completed native shader restoration.

The renderer chain0x128b710 ->0xc42b10 ->0xc53d80 reads the mesh through the
per-actor binding entry. Native0xc53d80 consumes its offset/scale. This supports
the selected attachment point; no GPU draw-command capture was taken.

## Verification before the preview

- 13 mesh/descriptor tests execute actual native relocation and descriptor
  construction, including all42 descriptors of the generated private records.
- 3 compiled RPC guard/ABI tests;17 actor/permission tests;26 material/pool/trace
  tests. **59 Python tests passed.**
- C private-packet relocation/refusal and transaction rollback checks passed
  under AddressSanitizer/UBSan.
- Native AVX/FMA transform execution is unsupported by local Unicorn/Rosetta.
  An **unbound console CPU test** instead executed0xc53d80 for all six private
  records with synthetic identity poses and compared all16 output floats.
  It passed without a crash and released all64 pages afterward. This is a
  transform ABI check, not animated skinning or rendering proof.
- SDK build/flat-code validation passed. Input3538 bytes, trace272, pool2446,
  actor1523, mesh RPC156; all remain in their established scratch boundaries.

## Preview results

```
ACTOR applied status=2 switched=11/11 cached-private=0 bound=1
GEOMETRY imported breastplate preview active: six LOD slots, 1659 vertices, 2931 triangles; 60-second hold
GEOMETRY original mesh pointers/group/controller state restored; backing retained pending GPU retirement
ACTOR restored status=3 restored=1 bound=0
```

3891 resource calls, same thread, no overlaps/bad context/nonempty jobs or
unexpected references. Independent read-only checks afterward found all11 donor
bindings restored, the game alive and original resource-sync target0x19b0c10.

The bitmap at mesh-set+0x18 was sampled before/after, not during the hold. Earlier
zero-bit observations for group321 are not sufficient to establish the exact GPU
draw-selection semantics. Do not treat that bitmap alone as visual evidence.

## Live allocation still retained

**64 mapped/owned pages (8MiB) and material handle0x6213 remain allocated.**
Base0xb499f20000; private shader0xb49a520000. They are not currently bound to the
actor. Rendering may have queued references, so restoration alone is not treated
as a GPU retirement fence. Do not unregister/unmap this allocation through generic
recovery. The parent journal's `actor_padding=1` marker makes generic recovery
refuse release. Process exit destroys this process's mappings; afterward its
journals may be archived only after validating that the recorded process ended.

Active console journals:

- `/data/yotei-outfit/resource-trace-session.bin` (80 bytes), SHA256
  `8c2030696e2edfd0d55c0a52b09da4fa6e28651d918dec30f1e3c346d0092fcc`.
- `/data/yotei-outfit/mesh-geometry-session.bin` (176 bytes), SHA256
  `44775f76db9030d4f3dbf742d7e26e5289e404eab47063e52308edd9c44294b5`.

These are active ownership records, not stale crashed-session files to delete.
The resource callsite is restored and the extra RPC is detached.

## Evidence and next step

`assets/aion2/star-of-the-stage-female/actor-binding-validation/` contains
`mesh-preview.pid104-start1796653962.{json,stdout.log,progress.log}`, lossless hex
copies of both journals, and `mesh-cpu.*start1796653962.json` for the unbound test.
The exact preview result JSON matches the console SHA256:
`b828830823a6b6abae5bf4d285d4a06b32b2eee860de891ca94785c5c8a1b3ee`.

`mesh-equip-preview.pid104.tgz` preserves the enabled payload and relevant source;
SHA256`d9a0a7617aa38143f0cafc314185fd153e7a9034b4b21a62f562bc7498254183`.
The uploader's legacy `upload.render_bound=false` field was not updated by this
preview path; use the geometry publication log and retained-backing marker for
this attempt, rather than interpreting that field as a complete geometry trace.

Next: get the user's visual report of the60-second window. If no imported
breastplate appeared, inspect actual render packet/LOD selection before another
attempt. If it appeared, inspect fit, normals, textures and skinning, then add
persistent ownership/activation and a verified GPU retirement path. The current
preview restores after60 seconds and does not leave a persistent outfit equipped.

Rebuild flags for the archived experiment were `OUTFIT_ALLOW_ACTOR_TEST=1`
and `OUTFIT_MESH_EQUIP_TEST=1`. Defaults keep both live experiments disabled.

## Same-session replay

The user requested a repeat with current armour and no manual appearance toggle.
Mode38 (`mesh-equip-replay`) reuses the registered material and owned64 pages;
it never allocates/registers/unregisters/releases resources. It revalidates the
process start, all component hashes, private material-table ownership and the
current supported Atsu model. The actor instance can change within the same
process: only CPU bookkeeping/baselines are retargeted to that fresh actor.

The first replay stopped before geometry publication because the donor header's
bytes+0x48/+0x49 had changed since the previous scene. Shader bindings restored
and no crash occurred (`mesh-replay.header-refusal.pid104.json`). The meaning of
the borrowed8-byte+0x48 field is not inferred. A fresh source snapshot is copied
into a NEW header generation in verified-empty space, not patched over records
that earlier GPU submissions may reference. Vertex/index/texture bytes and the
material are unchanged. Each generation has private attribute/descriptor table
pointers. Previous geometry journals are archived on-console before recording
the new baseline; the parent retained-ownership journal remains active.

The corrected replay completed a10-second countdown and60-second preview,
without a crash, for hero0x10229410e0. Its six mesh headers are at0xb49a624000
(owned mapping+0x704000); the earlier0xb49a620000 generation remains intact.
All original mesh/group/controller state and11 shader records restored.
`mesh-replay.hero10229410e0.{json,stdout.log}` preserve the result. The8MiB and
material0x6213 remain retained under the same PID104/start1796653962.765212.
Visual confirmation is still required. No D-pad/naked toggle is required;
the preview manages its own group activation and restores the current baseline.

After the user explicitly said "ready npw", another countdown/60-second replay
completed without a crash for hero0x101e0e1800. New private headers are at
0xb49a625000 (mapping+0x705000); previous generations and the same64 pages/material
remain retained. Original mesh/group/controller state and all11 shader bindings
restored. Output: `mesh-replay.hero101e0e1800.stdout.log`. Await the user's visual
report before interpreting this as a rendered-garment success.

## Screenshot-verified replay: native armour appears, imported red top absent

The user requested direct screenshots. Started the existing ps5-mcp helper.
Native capture failed (`sceScreenshotCaptureForCoreDump not found`); system
Create-button capture succeeded with a nonexclusive temporary virtual controller.
HDR JPEG XR originals were downloaded and decoded using the existing host
`jxr-decoder` dependency. The virtual controller was closed after capture.

Before image: `actor-binding-validation/mesh-preview-before-capture.png` shows
dark armour. Both `captured-preview-02/during-1.png` and `during-2.png` show
white/silver native-style shoulder/chest/skirt armour layered over the current
dark outfit. Neither shows the red fitted Aion2 top or its expected shape from
`atsu-fit-chest2/textured-fit-preview.png`. The after image is in the armour menu
and shows the original dark Nine Tail Armour (Eyes in Smoke) appearance.
The different menu/camera framing means it is not a pixel-aligned A/B comparison.

The first capture attempt (`captured-preview-01/replay.stdout.log`) refused before
geometry publication because fresh donor+0x18/+0x1d metadata differed from the
old prepared template. Fresh native counts at+0x18 matched each donor LOD's
triangle count (index count/3); native consumers mask that field to24 bits.
The new shadow-record generation now preserves current source control bytes at
+0x18..+0x1f while substituting the imported2931-triangle count into the low24
bits. It continues to refresh+0x48 in NEW verified-empty backing, not over old
GPU-visible records. ASan/UBSan C relocation/shadow tests passed; the SDK build
and all flat-code checks passed. The second captured attempt completed normally.

Replay header generation:0xb49a626000 (mapping+0x706000), hero0x101e0e1800,
same PID104/start1796653962.765212, material0x6213 and64 retained pages.
Six geometry pointers and11 material bindings restored after60 seconds; no
crash. `captured-preview-02/replay.stdout.log` records the successful attempt.
Local PNGs and original `.jxr` files are preserved alongside it. No gallery file
was manually deleted. `capture_mesh_preview.py` triggers screenshots only after
the live hold-begin output and drains the payload through restoration.

**Revised next step:** trace the real renderer-selected per-LOD mesh/material
source. Group321 activation clearly exposes native armour; changing the six
manager-entry pointers and private shader is insufficient to establish the
visible imported draw. Separate group-activation effects from geometry and
material publication. Do not frame this as merely a red-texture colour issue.
Keep the retained material/mapping/journals until GPU lifetime is resolved or
the recorded process ends; previous header generations remain intact.

## Repeat after user's Armour A/B clarification

The user clarified that an appearance override (Armour A appearance on Armour B)
could explain the previous change, then requested another run after selecting
default Armour B. Saved fresh baseline `actor-binding-validation/armour-b-before.png`.
That gameplay image shows the dark armour. The first attempt refused before
geometry publication because the donor's low24 triangle field at+0x18 was zero
again (its original inactive template state), while index counts remained valid.
The shadow preparer now allows zero or index_count/3 in that borrowed donor
field, always publishing the PRIVATE count2931; ASan/UBSan tests cover both.

The retry (`captured-preview-armour-b-02/replay.stdout.log`) completed the full
60-second hold and restoration without a crash. New private header generation
0xb49a627000, same mapping/material/hero0x101e0e1800. Both during screenshots
again show white/silver native-style armour pieces rather than the red Aion2
top. `after.png` shows the gear menu reporting Armour of the Undying equipped,
with Appearance: Nine Tail Armour. Record the observed menu text without
assuming whether the user changed a setting during/between captures. Original
mesh/group/controller state and11 material bindings restored; no claim that
inventory/appearance-override selection was reset by the payload is established.
The temporary nonexclusive virtual controller was closed afterward. All PNG
and original JPEG XR captures are retained. The imported red mesh remains
visually unconfirmed; actual renderer source selection still needs tracing.
