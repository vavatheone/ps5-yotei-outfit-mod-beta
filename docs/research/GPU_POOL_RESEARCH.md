# Native streaming-pool inventory and allocation/reclaim trace

## Result

**Later live test passed:**8MiB allocated from this pool,64 pages mapped, CPU
probe verified, then unmapped/released with exact1360→1360 page accounting.
Post-wait context was traced on thread101655 and the native callsite restored.
See [RESOURCE_POOL_TEST.md](RESOURCE_POOL_TEST.md) for the current checkpoint.

**The title has free pages inside its already reserved streaming pool.** A
separate system allocation failing does not imply this internal pool is full.
Mode24 (`yotei-outfit-gpu-pool-info.elf`) was run twice, read-only, on PID104:

| Sample | Free128KiB pages | FreeMiB | Total pool pages |
| --- | ---: | ---: | ---: |
| first |1360|170.000|37568|
| second |1367|170.875|37568|

The proposed8MiB test needs64 pages. Both samples have one free virtual span,
beginning `0xb499f20000`, size306654871552 bytes. This is a **candidate, not a
reservation**; its address/page IDs must not be used as if ownership was acquired.

This initial inventory did not allocate or bind resources. The subsequent
unused-buffer memory round trip is documented above; texture registration,
descriptor replacement and garment draw binding remain outstanding.

## Repeatable evidence

`native/tools/inspect_yotei_gpu_pool.py` checks the complete supported ELF SHA256
and25 exact native instructions(including the later synchronization trace). It writes:

`assets/aion2/star-of-the-stage-female/atsu-fit-chest2/native-gpu-pool-contracts.json`

The two console samples are archived beside it as `native-gpu-pool-live.json`
and `native-gpu-pool-live-2.json`. Both identify PID104/base0x400000, process
start1796572229.115398. Addresses here are historical observations for that
session, not portable patch addresses.

```sh
python3 native/tools/inspect_yotei_gpu_pool.py ../yotei-eboot.bin \
  --output assets/aion2/star-of-the-stage-female/atsu-fit-chest2/native-gpu-pool-contracts.json
nc -w 10 <PS-IP> 9021 < native/yotei-outfit/yotei-outfit-gpu-pool-info.elf
```

The diagnostic writes only its report, `/data/yotei-outfit/gpu-pool-info.json`.
It does not publish input-hook commands or modify/suspend the game. It is an
additional standalone mode; callback revision11/3538 bytes is unchanged and the
installed watcher did not need replacement.

## Static and live layout

All code/global VAs below are image-relative; add observed base0x400000.

- Resource singleton: **0x7150f20** (runtime0x7550f20).
- Virtual allocation context: singleton+**0xab0**, image**0x71519d0**.
  - +0x00 allocated-address search tree;
  - +0x08/+0x10 free-chain head/tail;
  - +0x18/+0x20 allocator metadata/pool helpers.
- Initial virtual region: **[0x9000000000,0xfc00000000)**.
- Physical pool base: singleton+**0xad8**, observed**0x21de00000**.
- Free u16 page-ID array pointer: singleton+**0xae0**, observed**0x1005380220**.
- Free count+**0xae8**, tag+0xaec, capacity+**0xaf0**.
- Capacity37568*128KiB =4696MiB =original immediate**0x125800000**.
- Separate auxiliary pool uses physical+0xaf8, IDs+0xb00, count+0xb08 and
  capacity+0xb10(5440); this audit does not allocate or inventory its IDs.

Virtual free-chain nodes are0x50 bytes. Base/length are+**0x28/+0x30**;
next/previous+**0x40/+0x48**; allocation flag byte+**0x3a** must be0 for a free
node. The first-fit audit uses128KiB alignment and checks the alignment loss.

The inventory bounds counts and CPU-pointer ranges, rejects cycles, checks both
links/tail, verifies free extents are in the native virtual region, and rejects
duplicate/out-of-range physical IDs. It rereads every free node, the selected ID
array and header, and rechecks process start/pool immediate. Changing data retries
up to5 times. Matching rereads are an observational consistency check, **not an
atomic allocator snapshot, synchronization lock or ownership guarantee**.

## Reserve, map and reclaim are distinct operations

### Virtual reserve

**0x942f90** takes the virtual allocation context, u32 byte count and u32
alignment; searches/splits a free span through0x940fe0, allocates bookkeeping,
and returns base+alignment delta, or0. Native texture preparation calls it at
**0x15ad6b7** using context0x71519d0 and alignment0x20000. It does not map pages.

**0x943090** contains the corresponding address lookup/return-to-free helper.
No direct calls to that standalone helper were found. The real resource-update
path uses the equivalent inlined lookup and calls **0x941230** at
**0x15bbb41**, supplying native allocator/tree/list bookkeeping. The report's
`virtual_release_va` initially named an inspected helper. The subsequent
post-wait test exercised it and confirmed the free virtual span was restored.

### Physical page commit

**0x15a86c0** takes a virtual destination and byte count. It selects IDs from the
end of the free-ID array; each physical address is
`physical_base + (u16_page_id << 17)`. It constructs32-byte native map entries
with128KiB length and protection byte**0xd3**, removes consumed free IDs, adjusts
pool counters and submits the batch with flags0x10. It also uses title TLS and
temporary allocator bookkeeping. Callers include initial/staging-region commit
at0x15afd90 and growth at0x15aade0.

The imported batch function is **sceKernelBatchMap2**: stub0x17e74d0,
GOT**0x1e7a088**, NID**kBJzF8x4SyE**. The NID name also matches public
[shadPS4 registration](https://github.com/shadps4-emu/shadPS4/blob/master/src/core/libraries/kernel/memory.cpp).
The native instruction/structure evidence, rather than emulator behavior, is
the basis for this title's observed values.

The native commit routine does not provide a checked transaction/rollback
interface to these tools. A raw call from the pad hook would also mutate the
shared streaming allocator outside a demonstrated synchronization interval.

### Deferred reclaim and references

Resource update **0x15bb750(singleton)** is called at **0x1113ee1** and
**0x1114f92**. It maintains a four-entry retirement-history ring and separate
queues for virtual spans, mappings and physical IDs. Its combined batch submit
is **0x15bf8da**. The static ring observation is not proof of a GPU completion
fence or a fixed number of safe frames for new resources.

Mapping-retirement records at singleton+**0xa50** are16 bytes:
size:u32, owner:u16, texture_slot:u16, virtual_address:u64. **When owner is0,
reclaim still decrements the referenced texture slot's byte+0x78** (instruction
**0x15bbdcf**); nonzero owner uses a different owner table/counter. There is no
observed generic ownerless sentinel. A fabricated record with owner0/slot0
would touch an existing texture's bookkeeping. Thus this queue cannot be used
as a private unmap API without a valid owned resource/lifecycle.

Physical IDs are returned separately, e.g. free-count update **0x15bc064**.
Returning a virtual span is insufficient; calling system release on physical
subpages would incorrectly operate on the game's existing direct-memory pool.
The exact native synchronization/retirement contract remains to be established.

## Checks and present console state

- SDK full control build passes `-Wall -Wextra -Werror`.
- Flat callback remains3538 bytes /834 instructions; no callback ABI change.
- `test_gpu_pool.c` passes under AddressSanitizer+UBSan: full valid ID set,
  exhaustion/zero count, duplicates, out-of-range/capacity refusal, alignment
  loss, virtual region endpoints and arithmetic overflow.
- Offline ELF inspector now verifies25 evidence instructions and full image hash.
- Both live inventory runs pass; downloaded free IDs independently checked on
  host for unique count/range and byte accounting.
- Latest existing observer: revision11, spa active, torso preset2/status2,
  native appearance wait1, no garment command, owned bytes0. The earlier stale
  torso refusal remains historical evidence of a streaming-lifetime limitation;
  the preset is active again in the later sample. No hotkey was injected by the
  pool inventory.

## Next live-test prerequisite

The post-wait interval/thread and unused-allocation round trip are now tested
on-console. Persistent garment upload storage, texture/material ownership and
draw attachment/retirement are next; see RESOURCE_POOL_TEST.md.
