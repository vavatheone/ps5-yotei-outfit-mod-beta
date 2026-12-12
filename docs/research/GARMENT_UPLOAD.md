# Actual garment-data upload: verified on console

## Result

**Subsequent descriptor stage passed:** five private native texture SRDs were
relocated and included in a separate16-section image, verified twice and fully
released. The native material-registration path is now identified. See
[MATERIAL_TEXTURE_INTEGRATION.md](MATERIAL_TEXTURE_INTEGRATION.md), including the
deferred budget/page-count correction discovered during that stage.

**The actual fitted AION2 breastplate mesh and red texture candidates were
uploaded into an independently owned native-pool mapping and verified twice.**
The mapping stayed owned across normal resource updates. It was then fully
unmapped/released and the original game callback restored. No garment texture,
material or draw was registered/bound; this is a successful data-upload test,
not an in-game rendering result.

Live PID104/base0x400000:

- Image8MiB, **14 sections**, used extent4300002 bytes.
- Mapping base**0xb499f20000**,64*128KiB pages.
- Claim accounting: **1377→1313** pages(-64).
- Every16KiB write read back immediately and matched the source image.
- Completed image held for2 seconds, then **all8MiB read/compared again**.
- Upload/hold/reverification window: native update6→159, **153 updates**.
  The first counter is sampled before upload starts;153 is the entire window,
  not the age of the final byte after the upload finishes.
- Release accounting: **1368→1432** pages(+64).
- Final owned pages0, mapped pages0, address0; status3(released), map rc0,
  all64 map entries processed, initial CPU probe passed.
- Trace162 calls, thread101655 only, no overlaps, bad contexts, nonempty
  post-wait job groups or unexpected parent references.
- Recovery reports no remaining session journal. An independent pool audit
  confirms the original sync-call target and restored free virtual span.

The total pool count can change during the longer upload because ordinary
streaming continues. The claim and release's individual64-page deltas are the
relevant ownership checks;1377 and1432 are not an isolated round-trip pair.

## Image contents and identity

`native/tools/prepare_garment_upload.py` builds:

`assets/aion2/star-of-the-stage-female/atsu-fit-chest2/native-upload.bin`

SHA256:
`b787a7113ea4cb52144a6a6ae4538a32cf569f597e1789f2a217e127030bc84a`

FNV64, independently matched against the console's loaded source image:
`825a3d44ae17acc7`.

The sections are positions, packed normals/tangents, halfUV, global Atsu joint
IDs, direct u8 weights, u16 indices, tangent signs, tiled/mipmapped BC1 red
basecolor, BC5 normal, three separate BC4 AO/roughness/metalness candidates, and
the two conversion-metadata documents. The mesh remains1659 vertices and2931
triangles. Geometry/source-body duplication is not added.

The generator verifies the existing conversion reports' byte counts and SHA256
for each source stream/texture. Streams are256-byte aligned; texture chains
4096-byte aligned. Geometry attribute aliases share their original stream, with
address-free offsets recorded in `native-upload.json`. For example, position
and extra position channel use the same positions section at offsets+0/+6;
normal and tangent share the frames section at+0/+4.

The binary format is `YOGPU01\0`, version1, a48-byte header and up to16
64-byte section records. Each record contains a canonical32-byte name,
relative offset/size, FNV64, kind and alignment. The header records the exact
8MiB image/allocation size, table hash and payload hash. Padding is zero-filled.
There are no runtime addresses in the layout/fixups.

`garment_upload.h` validates the header, whole table/payload and every section,
rejecting duplicate/bad names, overlaps, metadata overlap, alignment mismatch,
range/size overflow and content corruption. Validation completes before any
title memory allocation or writes.

## Owned mapping across updates

The verified post-wait component adds command3: allocate/map/probe and retain
the private mapping. Idle calls preserve ownership. Command2 subsequently
unmaps the owned range, verifies its IDs are not already free, returns those
exact IDs/counter bytes and releases its virtual span. No GPU submission uses
the mapping, so this test does not require texture reference-count retirement.

`garment_upload_loader.inc` performs bounded16KiB transfers. Each operation
revalidates process start and the native ownership state: correct magic,
address, mapped/owned page counts, status and idle command. Full contiguous
CPU-writable/nonexecutable VM coverage is checked before upload. This mapping
does not auto-expire while the host may be writing it. A durable session journal
and matching recovery component retain the cleanup path on interruption.

The existing temporary post-wait callback remains272 bytes. The memory backend
is now **1304 bytes/289 instructions**, still inside its verified BSS-padding
slot. Its state ABI remains240 bytes; the former reserved word records the
release-before page count. The earlier1228-byte backend can be upgraded only
when its exact prepared FNV64 matches`948745045b9436dc`, its remaining scratch
padding is zero, the callsite is original, and no active session/ownership exists.
Unknown code or live ownership is not overwritten.

Modes:

| Mode | ELF suffix | Action |
| --- | --- | --- |
|29|`garment-upload-test`|Validate image, retain mapping, upload/verify twice, release|
|30|`garment-upload-recover`|Recover matching retained native-pool ownership|

The source image is `/data/yotei-outfit/garment-upload.bin`. The report is
`/data/yotei-outfit/garment-upload-result.json`. The PID/start/blob-hash session
journal is the same resource-trace session used by modes27/28. Cleanup does not
require the source image to still exist. Nothing was added to the controller's
hotkey bindings or installed Payload Manager menu for this diagnostic.

## Checks and archived results

- Full SDK control build passes `-Wall -Wextra -Werror`.
- Input callback unchanged3538 bytes/834 instructions; all three flat blobs
  pass size/relocation/branch checks.
- Twelve compiled pool-component tests pass, including retained ownership over
  idle updates, release accounting, duplicate-free-ID refusal, partial-map and
  unmap-failure recovery. Six compiled trace-callback tests pass.
- Native upload parser tests pass under AddressSanitizer+UBSan, including the
  actual generated image and malformed checksum/name/alignment/overlap/overflow
  cases.
- Actual upload/readback/hold/re-read/release succeeded on console.
- Downloaded result matches the host image FNV64,8MiB size and14 sections;
  both64-page accounting deltas and independent callsite restoration verified.

Archived beside the image:

- `native-upload.json`: source hashes, section layout and relative attributes.
- `native-upload-live.json`: successful native trace/upload/accounting report.
- `native-gpu-pool-after-upload.json`: independent post-cleanup inventory.

```sh
python3 native/tools/prepare_garment_upload.py \
  assets/aion2/star-of-the-stage-female/atsu-fit-chest2
PATH="/opt/homebrew/opt/llvm/bin:/opt/homebrew/opt/lld/bin:$PATH" \
  bash native/yotei-outfit/build-control.sh
curl --fail --disable-epsv --upload-file \
  assets/aion2/star-of-the-stage-female/atsu-fit-chest2/native-upload.bin \
  ftp://<PS-IP>:2121/data/yotei-outfit/garment-upload.bin
nc -w 30 <PS-IP> 9021 < native/yotei-outfit/yotei-outfit-garment-upload-test.elf
```

## Remaining rendering work

Mesh/texture data transfer and private mapping ownership across normal updates
are now demonstrated. The next requirements are independent registered texture/
material instances, validated shader channel/sign conventions, and native draw/
LOD attachment. GPU retirement/fencing becomes necessary when real GPU commands
start referencing this storage. The imported breastplate is still not visible
in-game; the successful test mapping has been released.
