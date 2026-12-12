# Independent native material: register/verify/unregister passed

**Subsequent actor-binding attempt crashed:** live actor binding is disabled.
The unused material round trip below passed, but does not validate actor binding
or rendering. See [ACTOR_BINDING_FAILURE.md](ACTOR_BINDING_FAILURE.md).

## Live result

**The PS5 assigned the private material its own native handle, then successfully
unregistered it and returned that handle.** Five private external-texture records
were prepared; the test material referenced the first three primary slots. The
donor shader stayed byte-identical and all probe mapping/page ownership was
released afterward. No actor, draw or GPU submission was bound to this material.

```
MATERIAL private fixture: shader=0xb49a520000 source=0x807c3aa2e0 FX=0x80268beb60 objects=5 external-slots=3
MATERIAL status=3 verified=1 registered=0 handle=0x6f2d source-handle=0x6692 bank-free=4316->4316
MATERIAL native register/verify/unregister passed; source shader and five private texture records unchanged
RESOURCE TRACE calls=166 tid=101655..101655 switches=0 overlaps=0 bad-context=0
RESOURCE POOL memory status=3 rc=0 processed=64 probe=1 pages=1542->1428 owned=0 mapped=0 VA=0 released=0xb499f20000
GARMENT pool accounting: claim=1542->1478 release=1364->1428
```

The private handle**0x6f2d** differs from the donor's current**0x6692**. Bank1's
free count returned exactly**4316→4316**; the newly used material-table entry
was cleared, and the private shader's handle reset to the native invalid value.
The bank allocator's native hint bookkeeping is allowed to update normally.

Recovery reports no remaining session journal. An independent pool audit
confirms the original sync-call target and restored free virtual span. Ordinary
streaming continued, so the isolated64-page claim/release deltas, rather than
the longer operation's total free-count difference, are the relevant checks.

## What was constructed

The existing16-section image was uploaded, relocated and byte-verified twice
first. The material fixture then used previously unused private mapping space
at allocation+**0x600000**, after all image sections:

| Offset from fixture | Contents |
| --- | --- |
|0x000|Private0xb0-byte SShader-compatible descriptor|
|0x100|Nine private32-byte texture records|
|0x300|Nine private4-byte texture-index/reference entries|
|0x400|Five private0x50-byte external-texture records|

The host resolves the current adult Atsu source and searches group321's live
mesh range for shader ID0x9a126470ff5945d7. It validates the SShader/SFx types,
the nine texture parameters, wildcard classifications and matching reference
count. It snapshots and later rechecks the original shader; historical actor
pointers are not reused for writes.

The private shader gets its own identity and native-invalid initial handle,
while retaining the loaded compatible SFx program. Its texture record/reference
arrays point only to its own fixture copies. Three primary texture records use
private external objects instead of file-cache keys; the remaining six retain
the donor's file-backed detail references for this unused registration test.

Each external record copies the native default texture record's prefix and
stores the corresponding relocated private SRD inline at+0x18. Packed
format/classification at+0x40 is derived from the validated live BC1/BC5/BC4
metadata. All five records are owned bytes in the probe mapping. The first
three are referenced by the material; the two additional scalar-map candidates
remain unreferenced in this fixture.

This verifies the **specific external-record layout consumed by native material
registration**. It is not a general native texture-constructor/destructor or a
GPU-sampling test. The complete rendering/lifetime contract still needs work.
The scalar map in the third slot is a registration fixture, not a resolved
mapping of AION2 ARM channels to the donor shader's mask semantics.

## Actual native calls and checks

The component executes in the already verified main-thread post-resource-wait
interval. Command4 performs this unused round trip:

1. Recheck the hero, mesh-set and source-mesh/shader/FX links and source handle.
2. Verify private mapping ownership, fixture pointers/counts, bank bounds and a
   free bank ID. Require that the destination material-table slot already exists
   and is empty, avoiding the native table-grow/refill paths in this test.
3. Call native **register0x15b0790(root,private_shader)**.
4. Verify the assigned handle is the expected independent bank ID, the new slot
   references the private index table, the bank count decremented by1, and all
   three external SRD pointers resolved to object+0x18.
5. Call native **unregister0x15b0d10(root,private_shader)**.
6. Verify slot clearance, native invalid handle and exact bank-count restoration.
7. Host rechecks the original shader and all five private texture records, then
   requests normal mapping cleanup.

The test never invokes actor shader replacement0x142c4d0 or actor mesh/draw
attachment. No GPU draw can reference this unused material, so the unbound
mapping is released after native unregister completes. CPU resource-job waiting
is not treated as a general GPU rendering fence.

Command5 is a matching material cleanup path. It checks that the current slot
still points to the exact private reference buffer before unregistering; cleanup
does not require the old hero to remain current. Generic pool release refuses
to unmap while the material remains registered. Failed verification retains
ownership/session instead of releasing live referenced storage or another slot.

## Implementation and verification

- `material_loader.inc`: fresh source/template validation, private fixture
  construction, CPU write/readback and post-test original/object verification.
- `material_control.inc`: bounded native registration/cleanup in the post-wait
  component, with independent-slot and source-generation checks.
- `resource_pool_memory.h`: appended96-byte material state; total336 bytes.
- Native pool/material component: **2391 bytes/526 instructions**, within the
  original2496-byte scratch slot. Trace272 bytes and input3538 bytes unchanged.
- Idle1340-byte predecessors migrate only with exact prepared-code hash,
  original callsite, no ownership/session, and zero unused extension bytes.

Full SDK build and flat-code validation pass. Five material tests execute the
**actual native register/unregister instruction sequences from the supported
ELF** under Unicorn, plus the compiled controller. Their synchronization/bank-pop
and outer kernel-memory dependencies are mocked; rendering/cache behavior is not
inferred from emulation. Cases cover the normal native round trip, changed hero,
occupied slot, empty bank, and failed unregister retaining mapping ownership
until matching cleanup. The existing15 pool tests also pass with the new ABI.

The real console run above validates those native calls on PS5. The downloaded
result also passes independent source-image/SRD reconstruction,64-page accounting,
independent-handle/bank restoration and callback-restoration checks.

## Payloads and artifacts

| Mode | ELF suffix | Action |
| --- | --- | --- |
|33|`material-test`|Upload private image, construct fixture, native register/verify/unregister, release|
|34|`material-recover`|Recover a matching retained material first, then its memory|

Mode30 cleanup can likewise unregister matching material ownership before
releasing its mapping. The session remains PID/start/blob-hash scoped. No
installed Payload Manager entries or controller chords were changed.

Archived under `assets/aion2/star-of-the-stage-female/atsu-fit-chest2/`:

- `native-material-test-live.json`
- `native-material-test-audit.json`
- `native-gpu-pool-after-material.json`

```sh
PATH="/opt/homebrew/opt/llvm/bin:/opt/homebrew/opt/lld/bin:$PATH" \
  bash native/yotei-outfit/build-control.sh
PYTHONPATH="/var/folders/yl/ysj1vx7s7px79h8j6bf56bcm0000gn/T/opencode/x86-emulator" \
  python3 native/yotei-outfit/test_material_registration.py
nc -w 30 <PS-IP> 9021 < native/yotei-outfit/yotei-outfit-material-test.elf
```

The descriptor upload image from the previous checkpoint must already be at
`/data/yotei-outfit/garment-upload.bin`. All diagnostic allocations are now
released. Next is lifecycle-aware actor/material binding and an isolated garment
draw/LOD attachment; **the imported outfit is still not visible in-game**.
