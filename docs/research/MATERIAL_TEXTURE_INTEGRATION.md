# Native texture descriptors and material-registration path

## Current result

**Later native material round trip passed:** independent handle0x6f2d versus
donor0x6692, bank free-count4316→4316, source shader unchanged and all memory
released. See [MATERIAL_REGISTRATION_TEST.md](MATERIAL_REGISTRATION_TEST.md).

**Five private native texture descriptors were constructed, relocated to the
imported maps, uploaded and verified on console.** The complete16-section8MiB
image passed byte-for-byte verification twice during normal updates. The final
run returned all64 pages and restored the original resource-sync callback.

The descriptors were not published to a global texture table or connected to a
material/draw. These tests establish private descriptor/data preparation, not
GPU sampling or a visible garment.

## Native material integration lead

Static tracing of the supported ELF identifies:

| Function/imageVA | Observed role |
| --- | --- |
|`0x15b0790`|Register a material/shader, allocate its own banked handle, resolve texture references|
|`0x15b0d10`|Unregister, clear material-table entry, return bank index, invalidate handle|
|`0x15b0c10`|Complete/reset prior CPU resource jobs before those operations|
|`0xdd5080`|Actor shader-manager replacement/compatibility/dirty-state update|

At this static-inspection checkpoint the functions had not yet been invoked;
the subsequent native test linked above now exercises both successfully.
`inspect_yotei_material_registration.py` checks the full ELF SHA256 and20 exact
instructions; `native-material-contracts.json` records that evidence.

The important distinction is in the32-byte `SShader+0x30` texture records:

- +0x00: file texture resource key;
- +0x08: resolved native descriptor pointer;
- +0x10: optional external runtime texture-object pointer;
- +0x18: additional classification/flags.

When +0x10 is0, material registration resolves the file key through the global
texture cache and overwrites +0x08. Writing a private descriptor pointer to
+0x08 alone would not survive this registration path.

**When +0x10 is nonzero, registration takes the native descriptor from external
object+0x18**, bypassing the file-key lookup. Typed parameters also inspect the
external object's packed format/classification word at+0x40. This is the native
lead for independent imported textures; the complete external-object header,
ownership and lifetime still need verification before publication.

Registration assigns `SShader+0x88` a packed16-bit material handle. Its bank comes
from SFx metadata; the native code packs a14-bit index and bank bits. It also
maintains a separate4-byte-per-texture reference table at `SShader+0x70`.
An independent shader must receive its own handle/reference table; copying the
donor's existing handle would alias its material slot.

The previously captured SFx+b8 / SShader+30 arrays are paired **texture-parameter
hashes and texture records**, not shader-technique arrays. The first three
clothing records resolve to the captured BC1/BC5/BC4 descriptors. The remaining
native material/draw/LOD and GPU retirement contracts are not established by
simply constructing SRDs.

## Fixed gameplay shader controls are not a texture-loader interface

The reflected script enum0x1251 was resolved through its signed32-bit-relative
name table at0x1b9154c. Its24 values include HsvShift, AnimStart, RustHitPos,
PupilDilate, SweatLevel, SkinTone, wrinkle controls, EmissiveColorMult, UvOffset
and MaskedWipe. The typed dispatch in TRY_SET_RUNTIME_SHADER_PARAM operates on
these fixed gameplay controls; it is not arbitrary texture registration.
All24 exact names are preserved in `native-material-contracts.json`.

## Read-only texture-cache check

Mode31 `yotei-outfit-texture-registry-info.elf` walks the existing hash buckets,
resolving keys rather than assuming old descriptor addresses or slot indices.
It rereads rows/table headers and rechecks process start. It never creates or
modifies cache entries. PID104 had46158 entries:

| Resource key | Resolved slot | Descriptor address |
| --- | ---: | --- |
|`0x819602aa335ec59a`|25680|`0x1004ad3ec0`|
|`0x819602aa335ec5a4`|25688|`0x1004ad3fc0`|
|`0x819602aa335ec59d`|25682|`0x1004ad3f00`|

All metadata keys matched. The actual native SRDs match the earlier captured
1024x1024 BC1/BC5/BC4 templates. Metadata resident-mip state was4; the SRDs still
described the full mip chain. That distinction matters for native streaming.

Texture metadata flagbit0 is set immediately before asynchronous load work
(`0x15be64f/0x15be66e`) and cleared in its completion path(`0x15ac254`). It is
not an established persistent-residency pin. No such flag was changed here.

## Private descriptor image and relocation

`prepare_garment_upload.py --native-descriptors` preserves the old14-section
upload and writes a separate `native-descriptor-upload.{bin,json}`. Two new
sections contain five32-byte descriptor templates and five64-byte fixup records.
The templates retain captured native dimensions, format, component selectors,
swizzle, mip range and ancillary words, with only address bits zeroed.

Source image SHA256:
`044bfa621bc8753a1fe61283a6b8128db34a5329d4287a6916102fa18aaa2585`

Source FNV64:`654ad8aea3a9118f`; used extent4300608 bytes in8MiB.

The native host loader validates the complete original image, then fixes the
private SRDs against the actual owned mapping. `texture_descriptors.h` checks
every fixup before changing any descriptor: exact descriptor table/range,
existing texture section, matching offset/size/format,1024x1024 2D,SW4KB_S,
full11-level non-DCC mip chain, canonical alignment and48-bit address range.
Only word0 and word1's low8 address bits change. It updates section/table/payload
checksums and validates the resulting image again. Reusing an already-relocated
template is refused.

Mode32 `yotei-outfit-texture-upload-test.elf` then uploads and verifies every byte
twice, using the existing owned-mapping/cleanup protocol. It does not construct
external texture objects or invoke material registration yet.

Successful console run:

```
GARMENT 16 sections verified twice; upload/hold window=153 native updates; base=0xb499f20000
RESOURCE TRACE calls=165 tid=101655..101655 switches=0 overlaps=0 bad-context=0
RESOURCE POOL memory status=3 rc=0 processed=64 probe=1 pages=1362->1433 owned=0 mapped=0 VA=0 released=0xb499f20000
GARMENT pool accounting: claim=1362->1298 release=1369->1433
```

Relocated runtime-image FNV64:`132a6aa57ddcd09f`. An independent Python audit
reconstructed all address fixups and checksums from the source image, decoded
all five SRDs through the separate texture decoder, and matched this full
runtime-image checksum and the console's reported descriptor words.

The mapped texture addresses in that run were:

| Texture | Format | Historical address |
| --- | --- | --- |
|basecolor|BC1_UNORM|`0xb499f33000`|
|normal|BC5_UNORM|`0xb499fde000`|
|AO candidate|BC4_UNORM|`0xb49a134000`|
|roughness candidate|BC4_UNORM|`0xb49a1df000`|
|metalness candidate|BC4_UNORM|`0xb49a28a000`|

These diagnostic allocations are **released**; the addresses are evidence, not
current patch targets. All three BC4 candidates remain separate because the
donor mask channel's shader meaning is not yet resolved.

## Deferred-accounting correction and recovery

The first descriptor run verified the upload but a cleanup guard retained64
owned IDs after unmapping. The matching recovery payload subsequently released
them; both original failure and recovery reports are archived.

Tracing exposed an invalid earlier assumption: the free-byte budget at
singleton+0x6f0 and physical free-ID count+0xae8 need not be equal equivalents.
Native retirement credits the budget at0x15ad9bb, while IDs rejoin later at
0x15bc064. The revised component preserves those independent native counters,
subtracting/adding exactly8MiB and64 IDs with valid capacity/budget bounds. It
keeps duplicate-ID refusal and retains ownership on failed/unknown unmap.

Three regression tests cover a preexisting budget/ID delta, new deferred budget
credits during a retained allocation, and invalid budget overflow. The native
component is now1340 bytes/292 instructions; state remains240 bytes. Known idle
1228-byte and1304-byte predecessors can be upgraded with exact hashes and no
active session/ownership. No live owned backend was overwritten.

The corrected rerun passed cleanup in one transaction. Recovery now reports no
journal. Independent pool inventory confirms the original callback target and
the restored free virtual span.

## Validation and artifacts

- Full SDK build and all three flat-code checks pass.
- Fifteen compiled pool-component tests pass, including the deferred-accounting
  regressions and retained/failed ownership paths.
- Descriptor relocation/refusal tests pass under AddressSanitizer+UBSan.
- Static material inspector verifies20 instructions/full ELF hash and24 enums.
- Actual16-section relocated image verified twice; independently reconstructed
  runtime-image checksum and all five SRDs match.
- All64 pages returned and original resource callback independently confirmed.

New artifacts under the AION2 fit directory:

- `native-material-contracts.json`
- `native-texture-registry-live.json`
- `native-descriptor-upload.{bin,json}`
- `native-texture-upload-initial.json`, `native-texture-upload-recovery.json`
- `native-texture-upload-live.json`, `native-private-texture-audit.json`
- `native-gpu-pool-after-descriptors.json`

Next: verify an independently owned external-texture object/material instance,
then an unused register/unregister test with its own native handle before any
actor draw binding. The imported breastplate is still not visible in-game.
