# Verified post-wait context and native-pool memory round trip

## Live result

**Later actual-data upload also passed:** all14 mesh/texture/metadata sections,
8MiB image verified twice with a2-second completed-image hold during normal
updates, followed by full release. See [GARMENT_UPLOAD.md](GARMENT_UPLOAD.md).
The round-trip-only measurements below are the earlier checkpoint.

**The8MiB native-pool allocation/map/readback/release test passed on console.**
It uses64 physical pages already reserved by the game, rather than requesting
another system direct-memory allocation. The exact free-page count was
**1360 before and1360 after the transaction**, with no mapping or allocation
left owned by the probe. No garment draw or texture resource was bound.

```
RESOURCE TRACE calls=600 tid=101655..101655 switches=0 overlaps=0 bad-context=0
RESOURCE TRACE after-wait jobs=0,0,0,0 refs=1,1,1 nonempty=0 unexpected-refs=0 free-pages=1360
RESOURCE POOL memory status=3 rc=0 processed=64 probe=1 pages=1360->1360 owned=0 mapped=0 VA=0 released=0xb499f20000
```

The earlier context-only trace recorded602 calls on the same thread, likewise
with zero overlap, wrong contexts, nonempty job lists or unexpected parent refs.

Both runs restored the original resource-sync call. A subsequent independent
read-only pool inventory decoded its target as **0x19b0c10**, the original
runtime function address, and confirmed the free virtual span starts again at
**0xb499f20000**. That later inventory had1347 free pages because gameplay and
streaming continued; the transaction's own before/after counts are the directly
comparable1360/1360 pair. Recovery reports no remaining session journal.

## The synchronization point

Resource update imageVA**0x15bb750** calls **0x15b0c10** at
**0x15bb8c2**, before its pool maintenance. The latter drains/completes pending
job groups at singleton offsets0x1090,0xff8,0xf18,0xe20 through0xea73f0, then
resets their parent groups through0xea7f30. The job-drain code can execute
pending work on the caller until completion states are reached.

The temporary callback forwards that exact native sync first, then observes the
context/thread. After the wait, observed child job counts are all0 and parent
reference counters at0xed4,0xfb4,0x104c are all**1**, their reset sentinel, not0.
The successful run identifies the execution thread as**101655**, matching the
previously observed main/input thread in this PID104 session.

The independent memory component also checks the correct thread/root and these
post-wait counters before mutating pool state. This validates the tested native
post-wait interval, not arbitrary asynchronous calls from a payload thread.

## Temporary callback and ownership guards

Additional standalone modes:

| Mode | ELF suffix | Action |
| --- | --- | --- |
|25|`resource-context-trace`|10-second post-wait observation, then restore|
|26|`resource-context-recover`|Restore a matching trace-only session|
|27|`pool-memory-test`|One8MiB round trip in the observed post-wait context|
|28|`pool-memory-recover`|Retry cleanup of a matching retained memory session|

These are diagnostic payloads, not additional hotkeys. The revision11 input
callback remains3538 bytes/834 instructions; installed spa/chest controls were
not replaced for this test.

The272-byte/75-instruction trace callback uses**0x757ee00**, beyond the live
input blob and before its state. Its112-byte state uses**0x757fc00**. The
1228-byte/269-instruction memory component uses**0x757d640**, after this build's
actual BSS end**0x757d605**; its240-byte state uses**0x757fd00**. All slots are
bounded/nonoverlapping and checked as zero or matching owned bytes/state before
use, within the already executable input-hook padding page.

The native callsite is temporarily redirected while the title CPU threads are
stopped. The code page was observed **execute-only(protection4)**, not ordinary
RX5; that exact original protection is saved/restored. Both4 and5 are accepted
and restored exactly. The stop/patch section shares `torso.lock` with torso
transactions so the resident watcher cannot race its stop/resume sequence.

`/data/yotei-outfit/resource-trace-session.bin` records PID+process start, code
hashes/sizes and original protection, fsynced before installation. Failed or
partial owned callsite writes can be rolled back to the known original image.
The session is retained if cleanup cannot establish release; recovery requires
the matching process and blob hashes. Unrecognized callsite bytes are refused.
Scratch code is retained after detachment so an already-entered callback can
finish without its instructions disappearing. Pending commands are cancelled
before deciding whether ownership remains.

## Memory transaction

`resource_pool_hook.c` runs through the trace callback's TID-call slot, after the
original wait. It always forwards/returns the native thread ID. Request0 is
idle,1 is the one-shot test,2 is cleanup.

1. Validate root0x7550f20, thread, completed job counters, pool capacity,
   free count and free-byte accounting. Select64 unique/ranged u16 free IDs.
2. Reserve8MiB/128KiB-aligned VA using native**0x942f90** on root+0xab0.
   Recheck free IDs/count before removing the selected IDs and decrementing
   the pool's count/free-byte counter.
3. Use **sceKernelBatchMap2** with64 native32-byte entries,128KiB each,
   physical address`pool_physical_base + (id << 17)`, protection**0xd3**,
   operation0, flags0x10. The API reports all64 entries processed, rc0.
4. Write/read back distinct byte patterns in the first and last4KiB through
   the mapped CPU address. This is the verified CPU probe; no GPU dispatch uses
   these pages.
5. Batch-unmap the owned range with operation1. Return the exact saved IDs and
   restore free-byte accounting only after unmap succeeds. Release the virtual
   allocation using native**0x943090** and record the before/after counts.

No reference-counted texture retirement record is fabricated. This immediate
release applies because **no GPU command ever references the test allocation**.
Persistent garment resources will need their own render lifetime/fence handling.

Partial map failure uses the API's processed-prefix count for rollback. Failed
unmap retains IDs/VA as owned, rather than making still-mapped pages available
to the title. Unknown processed counts retain ownership for inspection instead
of guessing. Duplicate allocation cannot overwrite owned state. Generic virtual
release is now exercised on-console for this unused allocation; texture/draw
retirement remains a separate contract.

## Verification and artifacts

- Full SDK control build passes `-Wall -Wextra -Werror`.
- All three blobs pass flat-code bounds/relocation/branch checks.
- Six compiled trace-callback emulation tests pass: native wait ordering,
  context/thread observation, abnormal counters/overlap and callee-saved ABI.
- Ten compiled memory-component tests pass: full round trip, wrong-thread/job
  refusal, duplicate IDs, reserve failure/concurrent-change refusal, partial and
  zero-prefix map rollback, failed unmap/recovery, unknown mapping count and
  duplicate allocation refusal.
- ELF inspector now verifies25 exact evidence instructions plus full image hash.
- Actual console trace and memory test pass; independent pool inventory verifies
  original call target and restored free virtual span.

Archived under `assets/aion2/star-of-the-stage-female/atsu-fit-chest2/`:

- `native-resource-context-live.json`: context-only run(602 calls).
- `native-pool-memory-live.json`: successful round trip(600 traced calls).
- `native-gpu-pool-after-memory.json`: independent post-test inventory.
- `native-gpu-pool-contracts.json`: reproducible static trace evidence.

```sh
PATH="/opt/homebrew/opt/llvm/bin:/opt/homebrew/opt/lld/bin:$PATH" \
  bash native/yotei-outfit/build-control.sh
PYTHONPATH="/var/folders/yl/ysj1vx7s7px79h8j6bf56bcm0000gn/T/opencode/x86-emulator" \
  python3 native/yotei-outfit/test_resource_pool_hook.py
nc -w 20 <PS-IP> 9021 < native/yotei-outfit/yotei-outfit-pool-memory-test.elf
```

## Remaining garment work

The memory allocation blocker is resolved for a native post-wait transaction.
Next are persistent owned upload storage, registered material/texture instances,
native draw/LOD attachment and GPU retirement on removal. The fitted garment
still has not been applied in-game. No render result is inferred from a CPU
readback test.
