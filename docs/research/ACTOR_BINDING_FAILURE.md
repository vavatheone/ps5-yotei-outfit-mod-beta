# Actor-binding crash: apply path localized, live path disabled

**Later result:** the execute-only guard fix completed a live11-binding
apply/restore round trip in PID330 without a crash. See
[`ACTOR_BINDING_LIVE_TEST.md`](ACTOR_BINDING_LIVE_TEST.md) for the current
checkpoint. This file preserves the earlier failures and offline investigation.

## Second crash (PID306, re-enabled with logging)

Per user authorization, live binding was re-enabled with apply/restore split and
per-step host logging. It crashed again, this time deterministically in APPLY:

```
pid=306 phase=apply value=1 note=published
pid=306 phase=apply value=1 note=process-died-awaiting-ack
```

The request was written, then the game died before the in-game actor poll
acknowledged. Material registration and host preparation had completed. Restore
was never requested. The log does not prove that in-game guards completed or
that native replacement was entered. The unresolved apply request includes
those guards, `0x142c4d0(private_shader)` and its synchronous callees (renderer
publication `0x15b45a0`/`0x15b3950`, node binding `0x126d4f0`, or component
traversal). A concurrent failure cannot be excluded by host logging alone.
Exact faulting instruction still unknown; no
core dump found. Full evidence: `apply-crash-boundary.md` and
`actor-binding-progress.pid306.log`.

The live path is disabled again; this is now a reproducible, localized offline
investigation target rather than a blind live experiment.

## Offline renderer investigation and fresh PID330 observation

### Execute-only guard fault reproduced and fixed offline

The existing permission diagnostics revealed a more direct failure mechanism
than renderer publication: the supported ELF's text segment has `PF_X` without
`PF_R`, while the old actor controller data-read component getter opcodes and
the FX callback's first opcode. In an execute-only Unicorn mapping, the
archived controller faults inside its guards, before native replacement:

- Component getter read: controller RIP`0x757fa61`, target`0x1800000` in the
  synthetic fixture, zero replacement calls, `bound=0`.
- FX callback read: controller RIP`0x757f853`, target`0x17d9a20`, zero
  replacement calls, `bound=0`.

These are emulator fault addresses, not console crash PCs. ELF flags alone do
not establish the exact effective live VM permissions, but this is a concrete
pre-replacement fault mechanism consistent with the missing acknowledgement.

The current controller executes component type getters using the same virtual
getter ABI as the native helper. FX guards compare the callback pointer against
the supported title's known single-ret callback (`0x17d9a20`), rather than
reading its code. Host preflight also requires that identity and verifies the
`ret` using privileged `rd`; it does not depend on an in-game data load from
text. Other callback addresses are refused even when their first byte is `ret`.

Permission tests preserve the old fault reproductions using `failed-build.tgz`
and add successful current-controller apply/restore with both getter and
callback pages execute-only. The current actor blob is1533 bytes; migration
also recognizes the known1527-byte split controller with prepared hash
`0x5520bf93d2f6ceff`. Live entry points remain disabled; this fix has not been
applied to PID330 and no rendered imported outfit is established.

Verification: build-control.sh succeeded;17 actor/permission tests and20
material/resource-pool tests passed.

### Native renderer behavior and live read-only inputs

The actor emulator now executes the actual direct/deferred publication
instructions at `0x15b45a0` and `0x15b3950`, instead of replacing publication
with a `ret` and a Python material-ID write. Direct cache updates and deferred
renderer-row updates both complete in the synthetic fixture. The direct
copy-on-write allocation branch is still not exercised.

The deferred path has a separate renderer slot, unrelated to mesh indices:

- `manager+0xc8 -> metadata+0xc`: bit17 selects deferred publication.
- `manager+0x3c`: signed slot; negative returns immediately.
- `manager+0x68`: owner; its virtual type getter at `vtable+0x28` is called.
- `(image+0x7150f20)+0x148`: renderer table pointer.
- Destination: `table + slot*80`; publication writes the first16 bytes.
- Further inputs include `manager+0x30`, `manager+0x38`, `manager+0x3a`,
  `manager+0x48 -> definition+0x48`, owner flags/scalar and metadata flags.

Two negative emulator cases now demonstrate faults after the first binding
write: null owner at image`0x15b39f8`, and null renderer table at
image`0x15b3a78`. These demonstrate missing lifetime dependencies; neither is
established as the console crash cause. A negative slot correctly skips both.

The read-only `actor-binding-info` diagnostic now records these publication
inputs, owner getter bytes/scalar, row bytes and a second-read context check.
The game was available as **PID330**, start1796592240.187566. Two observations
found all11 matching bindings still using the donor shader, a readable owner
of type0x0d, slot264, a readable table/row and scalar0.25. The context comparison
was false on the first observation and true on the second; host reads are not
an atomic frame snapshot, and this alone does not establish a race in apply.
Selected evidence is preserved in `renderer-publication.pid330.json` in the
crash evidence directory. No replacement was requested during these reads.

A fixture using the captured flags, owner type, slot and scalar also exercises
native publication successfully. Its pointers are synthetic, and a positive
definition+0x48 was chosen to reproduce the captured row flag; this is not a
replay of PID306's crash. The remaining missing evidence is an in-game stage
marker/fault context at the failing request, including the full active-node
graph and renderer frame lifetime. Readable pointers in PID330 cannot establish
validity at PID306's resource-update call phase.

## First crash (PID104)


## Confirmed outcome

**The first live private-material actor-binding attempt crashed Yotei PID104.**
The user confirmed the crash. The request did not complete and no successful
apply/restore result was recorded. The imported outfit is not applied.

The attempt had completed the previously working descriptor upload and private
material registration. Its last progress message was:

```
ACTOR private material round trip: 11 matching bindings; auxiliary=10770 bytes; no-op FX callbacks=10 deferred-cache=1
ACTOR fixture incomplete stage=native apply/restore
RESOURCE TRACE incomplete stage=owned garment upload
```

This establishes publication of the actor command followed by process loss.
It does **not** locate the exact faulting instruction or prove the replacement
call itself was reached: the guard and replacement code share that request.
The old process's volatile actor state is unavailable. No core dump was found
at the four checked common coredump/log locations. The cause remains unresolved.

## Containment and relaunched-game verification

- `control_run()` rejects modes36 and37 **before process lookup or game-memory
  operations**. The actor stage/command/cleanup/fixture host helpers are also
  hard-disabled with `ACTOR_BINDING_LIVE_DISABLED=1`.
- Rebuilt `actor-binding-test` was executed to verify the disabled path. It
  prints that no game memory was changed; no new binding attempt was made.
- The relaunched title is **PID306**, process start1796590790.338087, not104.
  The existing watcher detected it and reinstalled/armed the standard revision11
  input control. A later observer showed mode3/status1 and no pending command.
  No appearance chord was injected to test this.
- A read-only native-pool audit in PID306 decoded the original resource-sync
  target **0x19b0c10**, with `resource_sync_callsite_original=true`.
- The old80-byte PID104 session was downloaded, decoded, byte-verified and
  archived locally and on the console. Only after matching copies were verified
  was its stale active-journal filename removed. No PID104 pointer restoration
  was attempted against PID306.

The old process's mappings/experimental hooks belonged to the terminated title.
There is no active actor-binding session in the relaunched process. The normal
watcher/hotkey bindings were not replaced with the experimental actor client.

## Evidence preserved

Directory:
`assets/aion2/star-of-the-stage-female/actor-binding-crash/`

- `failed-build.tgz`: failed actor/pool/trace blobs and ELFs, relevant source and
  build/test files, captured before replacing live entry points with disabled
  ones. **Archived unsafe executable; not a payload to launch.**
- `resource-trace-session.pid104.bin`: original80-byte failed-session journal.
- `watcher.log`: includes PID104 disappearance and PID306 detection/rearming.
- `relaunched-pool-info.json`: independent PID306 read-only confirmation.

Archive SHA256:
`c83d82d5877142c90ee3a8a887239b07767b1329a8a3ae6ed85009a735b59e8c`

The journal identifies PID104/start1796572229.115398, pool blob2446 bytes,
actor blob1535 bytes. Its console archive is:
`/data/yotei-outfit/resource-trace-session.pid104-crashed.bin`.

Earlier `native-actor-binding-initial.json` and
`native-actor-binding-cache-preflight.json` record **completed preflight
refusals**, not the crash attempt. The crash occurred before a new final JSON
result could be written. `native-actor-binding-live.json` is the earlier
read-only binding observation, not a successful live swap.

## What the pre-crash investigation established

The fresh actor had16552 per-mesh shader entries;11 referenced the donor shader
and all11 current pointers equalled it. The direct replacement helper at
image0x142c4d0 takes source/replacement **shader pointers**, not a source hash.
The ten FX binding callbacks resolved to0x13d9a20, a single `ret`.

The first preflight rejected indexing render material data by mesh index4282:
the render data had76 compact groups. Native0x15b45a0 tests metadata bit2 and
selects a deferred publication path for this actor, rather than the direct
per-mesh material-ID cache. Verification was changed to follow that distinction;
the subsequent attempt reached the actor request and crashed.

Reflection also corrected earlier shorthand: type0x126 is **CParticleMesh** and
0x1ad is **CChainLink**, not an ordinary independent skeletal garment draw.

## Why the offline checks were insufficient

The eight controller tests passed, including execution of the actual native
replacement/manager-update instructions. That did not validate the live API
context. In particular:

- Renderer publication0x15b3950 /0x15b45a0 was mocked in the pre-crash fixture
  (now executed offline as described above).
- The fixture did not exercise the actual full live component/active-node graph.
- Same main-thread identity and completed resource jobs do not establish that
  actor shader replacement is valid at this resource-update frame phase.
- No-op FX callbacks do not prove the rest of the replacement path cannot fault.

These are investigation boundaries, not a confirmed fault diagnosis. The
unbound material-registration and descriptor-upload successes remain separate
results and must not be presented as actor-binding/rendering success.

Live actor binding remains disabled. Further work on that path is offline
diagnosis of the actual actor/renderer frame/lifetime contract and fault evidence,
not another unvalidated live replacement attempt.
