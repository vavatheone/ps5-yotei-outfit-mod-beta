# Body-only isolation and independent mesh-handle registration

## Verified outcome

The requested body-only baseline was applied through the existing verified
revision11 native model-group preset. `actor-binding-validation/body-baseline.png`
and its JPEG XR original show Atsu without armour. The baseline was restored
after inspection and re-applied for a separate imported-mesh diagnostic.

The native mesh handle-registration routine at **image0x15b2bf0** has now been
executed offline and in the title for six owned private mesh records. It assigned
independent handles; no existing donor handle was recycled or returned by this
test. The live preview and restoration did not crash the game.

**This did not produce the red Aion2 top.** The during screenshots again show
native white/silver armour on the body-only baseline. The handle-alias omission
in the old private records is real, but correcting it is not sufficient to make
the imported buffers render. Do not equate bank allocation with GPU draw-table
publication, and do not call the visual import fixed.

## Native contract executed

Native0x15b2bf0(root,package) waits for resource jobs, enters the title's allocator
scope and processes package mesh-pointer table+0x48/count+0x50. A shader-key
table at+0x58/count+0x60 can be empty, as it is in this bounded fixture. Each
mesh's shader->SFx+0x1c selects a **mesh-ID bank at root+0x750+bank*32**. This is
distinct from material-ID banks at root+0x7d0. Its pop result is stored directly
at mesh+0x48, without material handles'14-bit mask/packing.

The fixture uses the branch with mesh+0x50=0 (no file-resource key). Consequently
it does not resolve imported streams via the donor's file-resource offset table
or overwrite its owned index/attribute/descriptor pointers. Mesh+0x48/+0x4a
start0xffff; private buffers and imported index/triangle counts are retained.
The native procedure preserves all six private attribute tables and descriptors
in offline execution. Its allocator-scope helpers, sync and bank pop are mocked
offline; this limitation is explicit in the test. The complete native routine
also completed in the title using its real helpers/bank.

The first live registration preflight refused before publishing a native call:
it incorrectly bounded mesh handles to14 bits, as material handles are bounded.
Captured donor handles and the native direct16-bit store show that assumption
does not apply. The corrected test includes IDs above0x4000; live preflight
validates six distinct nonsentinel16-bit free IDs and enough bank entries.

Actual successful live result, PID104/start1796653962.765212:

```
bank=1 free=321->315
handles=0xb6e8,0xb6e9,0xb6ea,0x9565,0x954f,0xb6b8
private mesh generation=0xb49a629000 (mapping+0x709000)
```

The earlier failed-preflight generation at mapping+0x708000 was not published
as geometry. Its preserved journal does not imply any native handle was popped.

## Ownership and cleanup

The six successfully registered mesh IDs are **retained**, together with all
prior private mesh generations, material0x6213 and the existing64-page/8MiB
mapping at0xb499f20000. The source geometry/group/controller state and11 actor
shader records were restored at the end of the preview. Neither the six mesh
IDs nor the renderer backing were freed; no GPU retirement fence is inferred
from CPU restoration or an elapsed60-second hold.

Console `/data/yotei-outfit/mesh-registration-709000.bin` records the native
call plan before the request and appends the six assigned handles after exact
verification.84 bytes, SHA256:
`5993235cbf3ec6260e506062f76d74191aa4b4e4054b73ea12c3e7748be56ead`.
Lossless copy: `actor-binding-validation/mesh-registration-709000.pid104.hex`.
The parent resource journal retains actor_padding1 and generic recovery still
refuses release. No old handle/pointer should be restored into a later process.

The body-only preset was restored using off after this test. That stopped the
normal watcher; the standard model ELF was subsequently sent to restart it.
The screenshot virtual controller was closed. No inventory/equipment selection
request was issued by these payloads.

## Checks and artifacts

- 60 relevant Python tests passed before the live diagnostic (14 native mesh,
 3 RPC,17 actor/permission,26 material/pool/trace).
- SDK/flat-code checks passed: original input/trace/pool/actor blobs unchanged
 in size;156-byte RPC remains within its padding boundary.
- `captured-preview-registered-mesh/replay.stdout.log`: preflight refusal.
- `captured-preview-registered-mesh-02/replay.stdout.log`: six real native mesh
 handles,60-second preview, exact restoration, no crash.
- Both `during-1.png`/`during-2.png` and their JPEG XR originals are preserved
 in the latter directory. They show native armour on the isolated body; the
 user rode the horse during capture, so the camera/pose differs from baseline.

Enabled build/source archive: `mesh-registration-709000-build.tgz`, SHA256
`bc6782552d229083be339a4d64db8535bc1f62cec9b7ccd47b86edc0ad0de208`.
Final observer confirmed mode3, appearance/model active0, torso preset0 and
the normal revision11 controls armed. A default-disabled rebuild follows the
archived live test.

Rebuild opt-in: `OUTFIT_ALLOW_ACTOR_TEST=1 OUTFIT_MESH_EQUIP_TEST=1
OUTFIT_MESH_REGISTER_TEST=1`. All default to disabled. The private mesh generator
still creates the original address-free fixture; the opt-in live loader creates
new header generations and initializes independent mesh handles before native
registration. The old fixture must not be interpreted as already registered.

## Remaining rendering boundary

Group321 exposes an entire native armour group (59 source mesh records), while
the preview replaces only six per-actor mesh pointers. Native resource-level
registration and per-source cached render references are separate paths. Static
inspection found mesh-ID resolution through lookup nodes and cached64-byte
rows near0x15b1cd0, and mesh/stream registration near0x15b3037. Those routines
can still resolve original source definitions regardless of actor pointer edits.
The no-file-key branch's handle allocation does not establish that private
buffers entered the GPU-side draw/mesh table.

Next: inspect actual selected cached mesh references/draw packets and isolate
the other53 native donor records, then implement private draw-table publication.
Avoid another identical preview: with the body-only baseline already verified,
more repetitions of CPU pointer/handle updates do not resolve this boundary.

## Draw-key trace and donor-draw exclusion (this session)

Hard evidence obtained with new read-only tooling (all default-disabled; opt-in
`OUTFIT_MESH_EQUIP_TEST=1` plus `OUTFIT_MESH_DRAW_TRACE=1`/`OUTFIT_MESH_DRAW_FILTER=1`):

- Draw-key callsite is `0xc42c9b` (inside native packer `0xc42b10`). A five-byte
  redirect there observes every packed draw key without changing arguments,
  return value, actor pointers or GPU bytes. Reported "effect" values (6/22/85)
  are the first packer argument, not effect semantics.
- Native donor draws resolved to actor-entry indices `4282`, `4324` and `4287`
  (32-byte entry table at `hero+0x2d8 -> manager+0x70`), material index from the
  packed key equals our private handle `0x6213` low14 bits (`0x2213`), otherwise
  the donor shader/textures.
- Imported preview: the private mesh definition (`0xb49a62b000` etc.) and private
  material index are submitted for entries `4282..4287`; the render path IS
  reached. The unfiltered donor entry `4324` also submitted a native mesh
  (`0x9f75`), confirming mixed native/import draws.
- Reversible draw filter at `0xc42b10` prologue drops a tail call for entries
  `4288..4340` (the 53 unreplaced donor records) while forwarding `4282..4287`,
  preserving all integer/XMM args and stack. It removed the large white/silver
  armour (excluded ~110k-232k native draws) with no crash and full restoration.
- `get_tid` client for the resource pool is `ACTOR_BINDING_CODE` (not the mesh
  RPC), so the idle mesh-RPC slot can host the tracer safely after detach.

Residency fix: native `0x15b3070` clears bit46 (`0x400000000000`) and the low24
triangle field before publishing the resident triangle count. Private records
inherited bit46 from the inactive donor, so they were marked nonresident. The
packet/relocator and live preflight now assert bit46 clear and count 2931; the
emulator test runs the actual native routine for both branches.

Basecolor texture decoded offline from `native-descriptor-upload.bin` (offset
77824, BC1 1024^2): mean RGB `[123,66,66]`, interior pixels `(115,0,0)` — it is
the intended red top, not garbage. Therefore the remaining defect is NOT the
texture data.

Current visual result with baseline body + filter + resident records: native
armour overlay gone, but the imported mesh renders as a small cyan/black sliver
on the left chest instead of the red top (`captured-preview-resident-body-baseline`).
Screenshots that landed in the cup mini-game are not valid visual evidence.

Open hypotheses for the sliver (both offline-checkable before any further live
test; do not guess-live):
1. Texture-slot role/format mismatch — the material fixture sets object`+0x40`
   format/class from the *donor's* metadata while the SRD is our BC1/BC5/BC4;
   and record slots are assumed ordered basecolor/normal/occlusion. A bound-slot
   swap would make the red data unusable (cyan/black). Needs donor texture
   object capture to confirm role order + format bytes.
2. Vertex decode / skin contracts — position is int16x3 normalized by
   header`+0x38` scale/offset with an untouched 4th channel; skin is global
   joint ids (fit transfers real body-mesh weights: chest ids 1..16,51..54;
   donor armour fallback instead uses ids 91..116). Unverified that the donor
   shader decodes positions with the per-mesh header quantization rather than a
   global transform.

Files added: `draw_trace_hook.c`/`draw_trace_shared.h`/`draw_trace_loader.inc`
(context variant captures R14 draw instance), `draw_filter_hook.S` (56 bytes)/
`draw_filter_shared.h`/`draw_filter_loader.inc`, tests `test_draw_trace.py`
(6) and `test_draw_filter.py` (4). 71 relevant Python tests pass.

## Texture path ruled out; defect localized to vertex contract

Read-only confirmations this session (no live mutation):
- Donor texture slots (captured `yotei-donor-bc*.json` + registry): slot0 = BC1
  albedo (decoded mean RGB `[179,83,83]`, low variance), slot1 = BC5 normal
  (flat blue `[127,127,255]`), slot2 = BC4 grayscale data. Donor slot0's registry
  descriptor hex is byte-identical to our BC1 template words, so our slot
  order/format/data placement matches the donor exactly. Our uploaded basecolor
  decodes to red (`[123,66,66]`; interior `(115,0,0)`); the source `basecolor.png`
  has **0 teal pixels** (only red/grey).
- Nude body-only baseline chest is completely clean (no teal). Therefore the
  thin teal/black strip seen in `captured-preview-resident-body-baseline` IS the
  imported mesh.
- Donor attribute table for mesh 4282 (captured): attr0 fmt66 swz940 stride8
  count6060 (position), attr1 fmt13 swz516 at position_addr+6 (extra channel in
  bytes6-7 of the same stream), attr2/3 fmt51 (normal/tangent), attr4 fmt23 (uv),
  attr5 fmt70 (joints), attr6 fmt56 (weights) — identical layout to our packet.
  Header dequant `+0x38`=(20.26,0.025,93.92,64.2) with normalized bounds`+0x20`;
  our `+0x38`=(4.719,0.018,128.743,21.59), same `world=int16/32767*scale+offset`
  convention. Donor *position bytes* at `0x9039765904` were never captured, so
  the extra-channel content and exact shader decode cannot be validated offline.

Because albedo slot/format/data are all correct yet the visible color is teal
(matching a flat normal map), and the shape is a thin strip, the remaining
defect is in the vertex fetch the shader actually performs: the packed
normal/tangent (format 51) encoding and/or position/extra-channel decode, or
animation-time sink of a tight shell. Offline deduction is exhausted; resolver
needs either compiled-shader input analysis or an empirical attribute probe.

Artifacts: `baseline-chest-zoom.png`, `filtered-chest-zoom.png`,
`captured-preview-resident-body-baseline/chest-zoom.png`.

## Read-only CPU matrix-input capture and interpretation correction

The preceding section overstates what descriptor/colour comparisons establish.
Matching formats/parameters and a clean baseline do **not** prove correct live
GPU sampling, identify the fragment's exact generating draw, or localize the
fault exclusively to vertex fetching. The basecolor decode above also treated
the first524288 bytes of a tiled mip chain as linear mip0; use the existing
`unpack_mip_chain` before drawing conclusions from such a decode. These earlier
claims are investigation history, not a verified exclusion of material defects.

Native `0xc42b36` preserves argument RDX as R14 (the actor binding manager).
`0xc42bef` calls `0xc53d80(output,manager,binding_entry)`. This consumer selects:

- `[manager+0x48]+0x10` -> source transform table; u16(entry+0x1c), stride48.
- `[manager+0x68]+0x268` -> actor matrix table; u16(entry+0x1e), stride64.

These are CPU draw-transform inputs, not a verified per-vertex GPU skin palette.
Added bounded read-only observation in `actor_draw_matrices.inc`, included by
mode35 (`actor-binding-info.elf`); no title hook or native call is installed.
Survey indices are capped below4096, failed reads are reported, and pointer
chains are reread. Matrix values may change across frames; stable pointer
identity is not an atomic pose snapshot or a known table-length guarantee.

Live observation: PID104/start1796653962.765212, fresh hero`0x101e72d6e0`,
manager`0x101866a200`. Entries0,4282,4287,4324,4340 all selected source row0
at`0x807b5dee70` (identity3x4), and actor row1 at`0x1019bdc8c0` (finite4x4).
All sampled raw matrices matched; no donor-specific collapse was observed in
this CPU matrix-selection stage. GPU skin-matrix binding is still unresolved.

The existing donor/private texture capture also reread consistently: retained
private slots0..2 have GPU formats169/177/175 and addresses`0xb499f33000`,
`0xb499fde000`,`0xb49a134000`; parameter bytes match the corresponding donor
slots. Their reference indices are0 (external objects), versus donor file-backed
indices25680/25688/25682. Whether subsequent GPU binding consumes those external
SRDs correctly remains unproven; zero indices alone do not establish a bug.

Evidence: `actor-binding-validation/draw-matrix-inputs.pid104.summary.json`
(selected results/raw matrix bytes, explicitly not the full observer report).
The full current report is `/data/yotei-outfit/actor-binding-info.json` on console.
Host diagnostic tests (`test_actor_draw_matrices.c`) passed ASan/UBSan for exact
stride/offset selection, invalid indices, failed reads and actor identity change.
Default-disabled build passed. This capture made no appearance changes and
allocated/registered/freed no title resources. Next boundary: actual GPU skin
and external-SRD binding consumers, rather than assuming either is correct.

## Native draw texture binder located and exercised

Located the descriptor consumer by following actual mesh emission, rather than
the streaming-reference table. In image-relative addresses:

- `0xc51d40` prepares an indexed mesh draw; `0xc51eb4/+b8` consume SMesh index
  count/pointer. Its shader/material setup leads to the effect routines near
  `0x13da240`/`0x13da590`.
- `0x13da9d0` selects the effect's binding plan: find effect object in
  `SFx+0x90`, use its ordinal to index the plan-pointer array at `SFx+0xa0`.
- `0x13da860` reads texture count at plan byte0; each texture row has destination
  u16 at2+4*i (low8 register/high8 stage mask), source-record ordinal u16 at4+4*i.
  It loads `[SShader+0x30]+ordinal*32+8`, copies the pointed-to32-byte SRD, applies
  optional record+0x19 format conversion, and calls `0x1727010` per selected stage.
  This routine does NOT read `SShader+0x70` or material texture-index references.
- `0x1727010` selects a hardware register through the currently bound program's
  register map and copies the32-byte descriptor to shader user-data storage.
  Unused register-map entries (`0x7fff`) and out-of-range registers skip copies.
  Reaching the binder is therefore still distinct from proving sampling.

`test_material_draw_binding.py` adds seven tests. The binder's selection/control
flow executes actual title bytes; the first five tests intercept the GPU setter
leaf. The other two execute the actual setter with synthetic hardware maps and
preallocated storage, verifying exact descriptor copies and unused-slot skips.
Unicorn does not implement four AVX256 load/store instructions on this path;
their exact-byte-guarded32-byte copy semantics are supplied by the instruction
hook. These tests do not execute GPU work or prove rendered pixels.

Read-only mode35 now captures bounded, reread effect plans. Plans are packed and
may be unaligned; diagnostic validation checks their containing address range
without incorrectly imposing qword alignment. ASan/UBSan tests cover packed
alignment, oversized counts and failed reads. Captured all ten plans consistently
from PID104/start1796653962.765212, fresh hero`0x101ee5b360`:

- Draw types22 (two effects): ordinals0..7 -> stage-mask2 registers0..7.
- Type12: ordinals0,3,4,8 -> registers0,1,2,3.
- Types85 and6: ordinal8 only -> register0; type7: ordinal8 -> register1.
- Types63,71,67: ordinal4 -> register0; type64 has no texture rows.

Replayed all ten captured plans offline using the retained material's actual
record flags and SRD bytes; every forwarded descriptor matched the selected
record exactly. All retained record+0x19 flags were0, so no format conversion
was taken. Zero reference indices are NOT, by themselves, a reason to rewrite
or globally register these external textures.

Important unresolved material detail: slots3..8 still use donor SRDs. In
particular, slot8 is a64x64 BC4 texture at`0x90052c2000`, unchanged from donor,
and is the only texture selected for types6/85 seen in prior draw traces. Its
semantic and influence on visibility remain unverified; do not relabel it as
an opacity mask or replace it on speculation.

Static evidence is now checked by
`native/tools/inspect_yotei_material_registration.py` (28 exact instructions).
Evidence summary:
`actor-binding-validation/texture-binding-plans.pid104.summary.json`.
79 relevant Python tests and the C ASan/UBSan plan tests passed. Default-disabled
build passed; live work was observer-only, no appearance/resource mutations.
Next discriminating observation: during a preview, establish whether the
private shader reaches13da860 and whether its descriptors survive the active
hardware register map; draw-key publication alone does not establish that.

## Live native texture-setter trace; stale actor CPU recovery

Added `texture_set_trace_hook.S` (220 bytes/61 instructions), opted in with
`OUTFIT_TEXTURE_BIND_TRACE=1` plus `OUTFIT_MESH_DRAW_TRACE=1`. It temporarily
reuses the idle mesh-RPC slot through the established detach/restore protocol.
The guarded five-byte redirect is at image`0x13da98d`, immediately before the
native descriptor setter`0x1727010`; native arguments/return are forwarded.
No descriptor/vertex/texture output is changed by the tracer. The 64-row bounded
buffer matches the private basecolor SRD's first64 bits, then records hardware
program, register-map selection, actual output address and first64 output bits.
It does not claim to capture the remaining24 SRD bytes or GPU sampling.

Live PID104/start1796653962.765212, preview hero`0x101a717040`:

- 1,511,181 setter calls in the five-second window;302 private-basecolor hits.
- All64 retained samples selected hardware program`0x802708df28`, register0,
  mapped dword offset2. Every output key equalled input
  `0xca900000b499f330` (basecolor address`0xb499f33000`). Therefore this private
  texture address/format did reach shader user-data storage through the active
  native hardware register map. Pixel sampling/visible red top is still unproven.
- Independent meshes for fresh generation`0xb49a62f000` received handles
  `b65f,b662,b693,955b,9556,9557` (bank free285->279). All previous generations
  and handles remain retained. Do not generic-release these resources.
- Trace callsite/RPC restored and its session archived as
  `/data/yotei-outfit/mesh-preview-texture-trace-session.bin.1099953`.

The longer geometry preview subsequently reported incomplete restoration as
the actor/appearance changed. No game crash was observed; input callback counts
continued advancing. The previous actor controller retained bound1/status4,
and its attempted native restore failed its actor guard. Fresh read-only
observation showed **the current actor already had all six original mesh
pointers, all eleven source-shader bindings, and inactive donor group321**.
Resource, texture-setter and emitter code sites were native again.

Added explicit mode40 `yotei-outfit-retained-cpu-detach.elf`, opt-in actor/equip
only. This is a CPU-only stale-controller recovery, not native actor restoration:
it verifies process/journal/blob ownership, paused idle CPU components, a
different current hero, all matched native current bindings, exact original
callsite/prologue/RPC bytes, and archives the stale controller plus saved rows
before changing only pool get_tid and the stale bound marker. Partial writes
roll back; uncertain rollback leaves CPU stopped. Parent `actor_padding=1`,
material/mesh handles, rendered backing and old restored/status facts remain.
One preflight attempt refused without mutation; subsequent verified detach
succeeded. The historical actor state is archived at
`/data/yotei-outfit/orphaned-actor-cpu.1796653962.101a717040.bin`.

Post-detach hero`0x101e9b0aa0`: bound0/request0/status4/restored0; pool get_tid
and input get_tid both`0x800014dd0`; current six meshes and11 materials native;
all instrumented code sites native. The old actor's restoration remains
unverified, accurately preserved as restored0, rather than falsely reported
as a successful round trip. A future replay may freshly validate/retarget CPU
bookkeeping while retaining the old GPU-visible generations.

Evidence:
`actor-binding-validation/texture-set-trace.pid104.summary.json` (selected data),
full report `/data/yotei-outfit/mesh-preview-texture-set-trace.json` on console.
Six assembly-tracer tests pass against the native binder/setter fixture,
including unused/out-of-range slots, spilled user-data output and buffer bounds.
85 relevant Python tests passed. Stale-marker policy tests pass ASan/UBSan and
preserve every field except bound; enabled recovery and final default-disabled
rebuilds passed, as did git diff whitespace checks. Remaining boundary: vertex/skinning descriptor and
constant publication, with the live basecolor address forwarding now established.

## Live vertex descriptor forwarding established

Read-only effect input survey now follows the actual `0x13db4d0` inputs:
`[effect+0x10]+0x78/+0x80` gives the signed semantic list/count, while `SFx+0xa8`
maps semantic IDs to SMesh GPU-descriptor ordinals. Semantic-1 selects a native
default descriptor. Bounded captures are reread, and packed table addresses do
not incorrectly require qword alignment. For both main type22 effects the
semantic list `[0,32,1,18,4]` maps to descriptor ordinals `[0,1,2,3,4]`. The
joint/weight ordinals5/6 are not directly selected by this graphics descriptor
copy. That does not identify or validate the separate skinning stage.

`test_vertex_draw_binding.py` executes native remapping/count branches, with
byte-guarded software semantics for four unsupported AVX128 moves and an explicit
memcpy leaf. Tests cover remap order, native defaults, active count clamping and
zero-count suppression. Added `vertex_set_trace_hook.S` (156 bytes/49 instructions)
for actual live copies at image`0x13db5e8` -> native memcpy`0x17e7a60`. It preserves
arguments/return and observes the complete first16-byte descriptor before/after
the native copy, plus copy byte count and stage descriptor capacity. Assembly
tests cover copies, skipped nonprivate inputs, ABI return/callee-save preservation
and bounded sample storage.

The first announced attempt refused before attachment. The replay resolved its
actor BEFORE the ten-second countdown; subsequent observation found a different
hero. Fixed the lifecycle to revalidate resources and resolve/stage the current
actor AFTER the countdown. This retains the process/actor guards rather than
weakening them. Added `OUTFIT_MESH_PREVIEW_SECONDS` (default60, bounded0..60);
zero extra hold is permitted only with an enabled bounded trace, allowing a
five-second diagnostic followed immediately by normal restoration. The default
capture workflow still uses its original60-second hold.

Second announced attempt succeeded, PID104/start1796653962.765212,
hero`0x10212b50c0`:

- 425,087 native copy calls;1,204 private-position descriptor hits.
- All64 retained samples matched the complete16-byte source/destination SRD:
  words`[0x99f21000,0x800b4,0x67b,0x423ac]`, buffer`0xb499f21000`, stride8,
  vertices1659, original format/swizzle. Native copy sizes were64/80 bytes
  (four/five selected descriptors). The stage table capacity was32, not zero.
- Original mesh pointers/group/controller state and all11 shader bindings plus
  10,770 auxiliary bytes restored; replay result0, restored1, bound0. No crash
  observed. No screenshot/visible-top claim is made for this brief diagnostic.
- Fresh read-only observer on hero`0x1018eebda0` confirmed bound0/request0,
  status3/restored1, six native primary meshes, and exact native resource,
  texture-setter, vertex-copy and draw-emitter code. Pool/input get_tid both
  `0x800014dd0`.

Retained generation`0xb49a630000` (mapping+`0x710000`), handles
`b695,b6d8,b6cb,b6a9,b66c,955d`. These and previous generations/material/64 pages
remain retained; CPU restoration is not GPU retirement. Summary evidence:
`actor-binding-validation/vertex-set-trace.pid104.summary.json`; full current
report `/data/yotei-outfit/mesh-preview-vertex-set-trace.json` on console.

96 relevant Python tests passed, along with C ASan/UBSan vertex/texture-plan
bounds tests. Remaining boundary is actual shader interpretation and per-draw
constants/skinning/material visibility, not loss of the position SRD in this
native copy stage. Code following the per-draw constant builder includes
`0x13d9f80 -> 0xabd770`; its argument layout still needs verification before
calling any field there a mesh dequantization or bone palette input.

## Material slot / vertex-stream variant tests (Dec 8, PID104)

New opt-in `OUTFIT_SLOT_OVERRIDE_TEST=1` (`slot_override_loader.inc`, requires the
alpha/equip/actor flags). During the preview hold it cycles texture-record SRD
pointers (donor SRD or private 1x1 constant BC texels at mapping+0x4fb000,
SRDs at fixture+0x900) and can rewrite the owned position w channel and UV
stream in place; everything is restored before the hold ends. Evidence:
`assets/.../actor-binding-validation/slot-variant-tests/run{1,3,4,5}`.

Slot parameter names (group321 shader, verified hashes): 0 g_texmaterial (BC1),
1 g_texnormal (BC5), 2 g_texgloss (BC4; we currently bind occlusion there),
3 g_texmask (donor: 1x1 BC4 constant), 4-7 material/normal/gloss/AO overlays
(donor 64x64 tiles), 8 g_texalpha.

Results:
- run1 (half UVs, w=0): slot0 = donor texture, white, grey, (179,83,83),
  (179,0,0), (0,83,83) and a flat normal map are ALL black. Slot0 colour is not
  what is being rendered black.
- Native body streams (capture 0035/0037): format13 at position+6 is
  16_FLOAT, always 0x3C00 (1.0); format23 UV is **16_16_UNORM** (282..65253;
  NaNs if read as half). Our converter writes UVs as half floats and w=0.
  GFX10 BUF_FMT numbering agrees (13=16_FLOAT, 23=16_16_UNORM).
- run4/run5: rewriting our UVs to UNORM16 and/or w=1.0 changes the rendered
  SILHOUETTE (solid vest to the neck; with w=1.0 stretched spikes and torn
  cups), not only shading. So the vertex shader consumes w and UV for more than
  texturing (likely cloth/wind or a displacement path). w=1.0 is not a safe fix
  on its own. Colour stayed black/teal in every combination.
- Offline alpha simulation (`uvsim.png`): the front geometry is the V-neck top
  in every UV interpretation, so alpha cutout does not explain the shape changes.

Not fixed: black colour and the neck straps. The donor (armour) effect's
vertex/pixel shader needs disassembly to learn the semantics of position.w and
the UV path, or a different donor shader (plain cloth/body) should be used.

## Real neck fit (2026-12-12)

Mode 41 (`mesh-dump`, `mesh_dump.inc`, read-only) dumps every source mesh whose
header bounds span the neck (z 152..156). Most head LODs in groups 685-693 read
as zeros (reserved, not resident); the resident face/neck skin is mesh 15386
(group 1121, id `625bda840feaf55a`, 25,003 verts, z 147.5..178). Saved as
`assets/.../atsu-fit-chest2/atsu-head-neck.npz`. Neck radius about the origin is
~6.4 front / ~7.2 sides; back of neck is torso top (x~-8 at z 150) up to head
back (r~5.5 at z 155.5). The previous skin-lift straps sat at r~10.4 (the
floating "bracket"). `prepare_breastplate_fixed_streams.py --neck-mesh ...
--neck-gap G` radially places strap vertices above z 147-149 on that surface +G
(thickness kept). Console: gap 0.3/0.6/1.0 all wrap the neck from front, side
and back; 0.6 equipped (packet fnv64 c47fccfa24c44e32).

## Red top + Chic Black and White skirt, physics (2026-12-12)

- One garment: `native/tools/prepare_outfit_combo.py` -> `assets/aion2/outfit-red-top-chic-skirt/`
  (4206 v / 7465 tris, 1024 atlas: top left, skirt right; streams at upload 0x500000;
  packet hash b23e826588f5e992). Skirt dye: resize the Cstm mask per channel (RGBA
  resize premultiplied by the empty A channel and left the skirt undyed white).
  Pattern overlay off: the in-game reference is plain black satin.
- Build: `OUTFIT_SLOT_EQUIP=1 OUTFIT_SLOT_COMBO=1 OUTFIT_SLOT_PHYSICS=1` (mode 38 replay).
  Equip refuses unless the spa toggle (`control.active`) is on, steps the watcher to
  chest preset 2, and unequips itself if `active` drops (cutscene restored clothes).
  `model_active` is cleared by our own geometry swap, so it is not a preset signal.
- Physics: payload-side springs (skirt from hips row, cups from spine3 row; hero+0x268
  64-byte row-vector world matrices, row = joint+1) rewrite bind-space positions.
  Writing the live stream mid-frame turned moved vertices flat black (depth pre-pass /
  colour pass mismatch); triple buffers at 0x52c000 + flipping the six LOD records'
  position SRD/attribute pointers removed it. Cups never move inward; skirt never
  swings radially inward; hem thigh weight 0.3.
- Chest preset back artefact: the size packages enlarged the torso AABB (x max
  0.38 -> 0.49) which shifts a projected back texture; packages now keep original bounds
  (`toolchain/yotei-outfit-captures/torso-size{1,2}-fixedbounds.bin`, deployed as
  torso-size{1,2}.bin; old ones kept on console as *.grown-bounds.bin).
- Recovery modes: 40 clears a stale actor marker after a hero change (or same hero when
  no live binding references private memory), 46 restores journal mesh pointers when only
  the toggle counter changed, 47 retries the native actor restore. 41/42/43/44/45 are
  read-only diagnostics (mesh dump, joint rows, bone nudge test, heap scan, equip state).

### Update: matte skirt, leg collision, gravity, body jiggle (2026-12-12 late)
- `g_texgloss` is fed by the upload's "occlusion" section (mostly white AO = wet look). The skirt half now gets gloss=(1-roughness)*0.25.
- Skirt skinned to hips only; per tick thigh capsules (joints 91/104 -> knees 92/105, r 8.5->6 + 0.8) push skirt vertices out, and gravity (world down in hips bind space) hangs the hem when the hips tilt.
- Body jiggle: the six torso LOD descriptor tables (mesh+0x68; attr 0/1 positions, 2/3 frames) are pointed at private buffers (0x548000 positions x3, 0x56a000 frames) built from the size-2 package's replacement bytes + cup springs. First switch pauses the title under torso.lock; later flips change only SRD word0. Equip keeps the game's own torso at preset 0.
- Back artefact: NOT caused by the chest data. It persisted at preset 0 with nothing applied once it had appeared in the session. Untested theory: the title pause during chest/descriptor switching corrupts a skin texture/mask state. Needs a fresh game start: check the back, apply one chest change, check again.
