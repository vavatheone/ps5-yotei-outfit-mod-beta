# Appearance investigation — expanded-arena checkpoint

**Latest update: revision 7 cutscene-baseline repair is deployed/armed.**
The user confirmed revision-6 respawn recovery works. Revision 7 addresses
partial cutscene resets that could overwrite the original outfit baseline.
Its 17 emulation tests pass; actual cutscene recovery awaits gameplay validation.
The already-corrupted mask-only baseline requires one armour re-selection.

**Current hotkey: R3 + D-pad Right (0x24), revision 6.** The previous Down
hotkey is obsolete. The resident watcher has been uploaded and confirmed
running/armed on PID 104; actual death/respawn recovery needs gameplay testing.

**LATEST STATUS: the native model-group toggle now works visually.**
The adult Atsu spa body, hair, hands/legs, and swords are verified in screenshots;
toggle-off restores blue armour and the mask. Revision 5 uses a schema-checked,
address-free spa preset, saving the current outfit's group flags on activation.
Read-only audits found all 111 observed hero gear selection/activation records
and 384 native gear-stat accumulator bytes unchanged while on and after off.
Individual bonus effects in combat have not been exercised. See the final
section for the verified mechanism and standalone deployment instructions;
earlier failed gadget/profile and raw-bitfield hypotheses remain as history.

## Requested behaviour

- Toggle with **R3 + D-pad Right** (updated from the original Down request).
- Apply the adult/current Atsu hot-spring-style visual appearance, including
  removal of the visible armour/mask/clothing layers.
- Preserve equipped items, armour upgrades, inventory, and gameplay bonuses.
- Toggle back to the currently equipped visual appearance.

This calls for a visual/component override, not a loadout/unequip operation.
A `CHideGearMod`-based prototype was implemented and tested in PID 114.
**It hides too much: the user reported everything except hair disappearing.**
It has been turned off and disarmed. Default builds now refuse to re-arm the
overbroad mask. A body-preserving implementation remains unresolved.

All captures below have PID 114, runtime base 0x400000, and the original
resource-pool constant 0x125800000. Captures 0001–0007 each contain 144.8 MiB
of readable data; their heap coverage is bounded.

| Capture | User-reported state |
| --- | --- |
| 0001 | Original armour, gameplay |
| 0002 | Repeat original armour, gameplay |
| 0003 | Hot spring, changed appearance |
| 0004 | Dressed again after leaving spring |
| 0005 | Different body armour, gear/pause menu |
| 0006 | Same different body armour, back in gameplay |
| 0007 | Original body armour restored, gameplay |
| 0008 | VM map metadata only; 32-byte snapshot with no memory records |
| 0009 | Original armour, expanded 620-MiB arena baseline |
| 0010 | Repeat original armour, expanded 620-MiB arena baseline |
| 0011 | Same alternate armour as 0005/0006, gameplay, expanded arena |
| 0012 | Repeat alternate armour, gameplay, expanded arena |
| 0013 | Original armour restored, gameplay, expanded arena |
| 0014 | Second hot-spring visit, changed appearance, expanded arena |
| 0015 | Repeat second hot-spring appearance, expanded arena |
| 0016 | Second hot-spring appearance, original globals/bounded-heap coverage |
| 0017 | Dressed again after second spring, expanded arena |
| 0018 | Dressed again after second spring, original coverage |
| 0019 | Two targeted definition pages, 32 KiB total, dressed state |

The snapshots live under `toolchain/yotei-outfit-captures/`.

## Filtering results

- 0001 → 0003: 2,319,043 changed u32 words.
- Original repeat and dressed-again return filters: 5,479 candidates.
- Also different in 0005: 1,394 candidates.
- Also different in 0006 alone: 1,055 candidates.
- Different in 0005 **and identical between 0005 and 0006**: 457 candidates.
- Also returned to the original value in 0007: 106 candidates.

The final filter removes some menu transitions but does not prove that the
remaining values control appearance. It also excludes legitimate appearance
objects rebuilt when menus close; this is a prioritization heuristic.

Reproduce the strict filter from the repository root:

```sh
python3 native/yotei-outfit/compare.py \
  toolchain/yotei-outfit-captures/capture-0001/memory.snap \
  toolchain/yotei-outfit-captures/capture-0003/memory.snap \
  --repeat toolchain/yotei-outfit-captures/capture-0002/memory.snap \
  --return-to toolchain/yotei-outfit-captures/capture-0004/memory.snap \
  --also-changed toolchain/yotei-outfit-captures/capture-0005/memory.snap \
  --also-stable toolchain/yotei-outfit-captures/capture-0006/memory.snap \
  --also-returned toolchain/yotei-outfit-captures/capture-0007/memory.snap
```

## Rejected or weak leads

- Runtime 0x4f9dad8 was previously identified as a counter; it fails the new
  menu-to-game stability filter.
- Runtime 0x57c3ee0 (ELF VA 0x53c3ee0) is used as a linked-list head:
  instructions at 0xe0fa8d–0xe0fa9e read the old head, replace it with r14,
  link the old head through `[r14]`, and decrement a nearby counter. This is
  list-management evidence, not an armour identifier.
- Exact RIP references were absent for several other scalar candidates.
  They may be indexed fields; absence does not establish their meaning.
- `/mnt/sandbox/PPSA26344_000/app0/k9.psp` was read through FTP: 4,135,904
  bytes, header `PSP\0`, no matching printable appearance/equipment strings.
  Its contents have not been decoded.

## Screenshot attempt

The separate ps5-mcp helper built successfully and was briefly run. Its native
screenshot request failed: `sceScreenshotCaptureForCoreDump not found`.
No image was obtained. The helper accepted `server_shutdown` with confirmation
after the attempt. No virtual-controller session was opened.

## Next controlled comparison

The seven-capture intersection contains floating-point data, allocator markers,
and small scalars; it has not identified an appearance setter. Runtime
0x719372c has an exact decrement reference at ELF VA 0x143a812, indicating
counter use. Other examined surviving scalars have no exact RIP references.

## Confirmed coverage gap and expanded baseline

The metadata-only capture confirms a writable, non-executable mapping
`[0x1000000000,0x1026c00000)` (620 MiB, prot=3, type=4). The old heap filter
only sampled mappings in `[0x8000000000,0x9000000000)`, excluding this arena.
Twenty stable pointer-like values near double-return candidates land in the
excluded arena; one is unaligned and likely numeric rather than a pointer.
These are leads, not verified character-object references.

`yotei-outfit-arena.elf` now captures that mapping after checking VM bounds,
permissions, original pool value, and process lifetime. It refuses a mapping
larger than 640 MiB. Captures 0009 and 0010 each read all 620 MiB without
unreadable records. Of 9,920 common 64-KiB blocks, 5,704 (356.5 MiB) are
byte-identical between baselines. Captures remain non-atomic.

The expanded arena contains 14,734 matching printable appearance-related
strings (including duplicate asset paths). More focused searches found these
loadout names:

- `loadout_undying_armor`, `loadout_archer_armor`, `loadout_stealth_armor`
- `loadout_kimono_armor`, `loadout_scavenged_armor`, `loadout_traveler_armor`
- `loadout_gunner_armor`, `loadout_ghost_armor_upgrade`, `loadout_melee_armor`
- `loadout_ronin_armor`, `loadout_spiderlily_armor`
- `loadout_all_armor`, `loadout_all_armor_tier_01`, `loadout_all_armor_tier_02`,
  `loadout_all_armor_tier_all`

They are located around runtime 0x101518cf1a–0x101518d21a in capture 0009.
Their presence does not identify the currently equipped loadout or a setter.

## Alternate-armour arena comparison

Captures 0011 and 0012 each read all 620 MiB without unreadable records,
still PID 114. Comparing 0009/0010 against 0011/0012:

| Filter | Changed u32 words |
| --- | ---: |
| Original 0009 versus alternate 0011 | 40,772,095 |
| Also stable in original repeat 0010 | 26,518,121 |
| Also stable in alternate repeat 0012 | 5,284,575 |
| Both values in 0–255 (ranking heuristic only) | 1,478,385 |

Large persistent changes can be asset loading, allocator state, and scene data.
There is no verified outfit field. `arena_compare.py` processes one record per
input at a time, avoiding millions of Python tuples for this larger dataset.
The ranked small-scalar report is at
`toolchain/yotei-outfit-captures/arena-leads.json`; its 20 entries are only the
highest-ranked subset, not the complete candidate set.

`loadout_refs.py` extracts the observed hash/link/value/0xffff/name records
around the loadout names. It checks aligned u64 changes against their hashes,
node/token/text pointers, and nonzero value pointers, requiring both repeats
to be stable. It found **no matching stable changed references** in the arena.
This does not rule out indirect references, narrower IDs, unaligned data,
or a current character object outside the arena.

The original-armour return was captured as 0013, all 620 MiB readable, PID 114.
Adding `--returned capture-0013/memory.snap` retains **464,600 changed u32
words**, of which 257,168 have both values in 0–255. Results are saved at
`toolchain/yotei-outfit-captures/arena-return-leads.json`. This remains a broad
candidate set, not a visual-layer switch. Its `both_stable_changes` total
includes the return filter when `--returned` is provided.

A focused runtime-name search in 0013 found onsen mission/assets but no named
hide/show/override/remove-armour or mask control. String-search absence cannot
rule out an unnamed component flag or a hashed script operation.

## Second hot-spring visit

0014 and 0015 each read the full 620-MiB arena without unreadable data.
0016 recaptures the original 144.8-MiB coverage while still in the spring.
All three remain PID 114 with the original pool constant.

Comparing original 0009/0010 against spring 0014/0015 and requiring the
original value in **pre-spring** dressed capture 0013 leaves 12,090,481 u32
words (1,578,924 with both values in 0–255). This is an additional original
baseline-consistency filter, **not** a return from the second spring visit.
The report is `arena-spring-pre-return-leads.json` under the capture directory.

Revisiting the original-coverage snapshots gives a more specific comparison:
start with 0001→0003, require the original repeat 0002 and dressed-again 0004,
require the same spring value in 0016 and original value in 0007. This retains
1,208 candidates. Requiring 0005 and 0006 to equal the original value removes
ordinary-armour-swap changes and leaves **988 spring-specific candidates**.
Scene state and synchronization can still explain these; they are not verified
visual-layer fields.

Additional static checks:

- Runtime 0x7552d18 has exact `inc`/`dec` refs at ELF VAs 0x15ecced,
  0x15eebeb, and 0x15ef082: counter usage, not a proven visibility flag.
- Runtime 0x723d574/0x723d57c/0x723d580 have multiple reads and writes across
  unrelated code ranges; they have not been attributed to appearance.
- Runtime 0x54927c0 has indexed-use reads and updates around ELF
  0xdbe2f4–0xdd2cb6, not an identified appearance setter.
- Runtime mesh names include separate adult/current Atsu torso, limb, and
  costume groups. Names alone do not prove which are active or that hiding
  a clothing group would reveal complete geometry underneath.

0017 and 0018 supply the actual second-spring return. Requiring 0018 to equal
the original value reduces the 988 original-coverage candidates to **633**.
The expanded-arena dual-repeat comparison with return 0017 leaves **209,553**
u32 candidates (59,165 with both values in 0–255). The report is saved as
`arena-spring-return-leads.json` in the capture directory.

## Identified gear-hiding mechanism

The spring-only list count at runtime 0x54927c0 is a **list length**, not a
visibility toggle to patch directly. Its backing array at 0x1020153e00 points
to object 0x101f9cb5e0 in spring captures 0014/0015. The object has:

- Runtime vtable 0x20dac88 (ELF VA 0x1cdac88).
- Virtual type-ID getter at ELF 0xff9c70 returning 0x2e7.
- Name-table entry ELF 0x2057138 resolving through a RELATIVE relocation to
  `CHideGearMod`. The type-name table base is 0x2055a00.
- Owner/target pointer at +0x38: hero entity 0x1023592640.
- Enabled byte +0x40 = 1; selection mask +0x60 = 0x0fffffff.
- Source key +0x30 = 0xb8e14e33aa481ee4.

The hero's definition refers to resource 0x1020b10f20, whose name record is
`hero`. The current-hero global at **ELF VA 0x53c4308** (runtime 0x57c4308)
is independently used by native callers of the same constructor.

The modifier targets persistent hero-linked `CGear`/`CCharmGear` components
(type IDs 0x23a/0x23b). Selected components have +0x120 set in the spring and
cleared in 0017; some acquire temporary objects at +0x128 that are released
on return. The modifier itself is freed after leaving the spring; its old
address must never be treated as a reusable toggle.

Resolved engine entry points (all ELF VAs; add runtime base):

| Function | Address |
| --- | --- |
| Game allocation used by native callers | 0x16aed50 |
| CHideGearMod constructor, 0x68-byte object | 0xdc9fb0 |
| Enable/disable existing modifier | 0xdca3b0 |
| Non-deleting destructor | 0xdca460 |
| Deleting destructor | 0xdca5c0 |
| Gear-side effect update, not called directly by our code | 0xdbf5c0 |

Constructor arguments observed in native code: storage, hero, selection mask,
pointer/count list descriptor, source key, enabled. The script wrapper at
0x5f9320 calls it at 0x5f93c5 and uses the same default source key seen in the
spring object. Do not mistake the nearby wrapper at 0x61ba30, which calls
another modifier constructor, for this entry point.

## Standalone control prototype

`build-control.sh` builds independent observer, toggle-arm, and off payloads.
They do not link FG or modify resource-pool constants. The in-game hook uses
1,296 bytes of code plus a small state structure in verified zero padding at
0x757e000/0x757f000. Input GOT ELF 0x1e7a0f8 is verified against the game's
resolved `scePadReadState` export before forwarding is installed.

The observer was installed with appearance changes disabled. On the console,
it reported a connected controller, successful reads, and this call chain:

```
0x160f1a0 → 0x16131e2 → 0xf3e606 → 0xf3e263 → 0xaf
```

These are ELF VAs. 0xaf is the return from the executable startup call into
main; 0xf3e606 follows main-loop input update. Observed thread ID: 101747.
Arming checks the expected input caller, startup/main-loop frame, and current
hero vtable; game calls are restricted to the observed thread.

The prototype forwards normal controller data and edge-detects R3 + Down
(button mask 0x44). On first activation it creates and owns a new modifier
using the observed spring selection mask and a private source key. Subsequent
presses use the game's enable/disable routine. It follows the current-hero
global and manages its own reference if the hero changes. It does not write
equipment selection, inventory, upgrade, or stat fields directly.

The arm payload completed successfully in PID 114. At arming, active=0,
modifier=0, toggles=0, failures=0. At that checkpoint, no visual result or stat
preservation had been verified by a key press. The off payload requests restoration
on the same main-loop callback and then disarms; the forwarding hook remains
resident until game exit.

## First visual test: overbroad hide mask — restored

The user tested the chord and reported that all geometry except hair vanished.
The observer recorded 7 toggles, failures=0, and active=1. The off payload then
received engine acknowledgement; a subsequent observer read confirmed mode=0
and active=0. The modifier object is 0x1022520a40, disabled and still owned by
the prototype. The input forwarding observer remains installed.

This invalidates the first prototype as implemented. Subsequent investigation
found that it did not preserve the spring's filter argument, so this test does
**not** establish that the exact native argument combination is insufficient.
It is not a successful clothing-only toggle, regardless of passing ABI tests.

`gear_kinds.py` interprets the ELF's mask-name routine at 0xf818a0. Verified
labels include bits 0–9 as ArmorHead, ArmorMaskHalf, ArmorMaskFull, ArmorChest,
and ArmorAcc1–6; bits 10–24 are weapon types; bits 25–27 are Quiver, Saddle,
and Shamisen. The tested 0x0fffffff mask is named **All**. Merely switching to
the armour mask is not yet a verified fix for the missing body.

`elf_types.py` resolves reflected class names from relocated virtual type-ID
getters. Further spring/return scans found 3 CGearMod, 2 CGearSlotMod, and
445 CGearCosmetic objects. The inspected modifier fields did not change across
the spring return. A spring-only CCmAnimated instance at 0x1020d66500 belongs
to a **CCameraDriver**, so it must not be assumed to be Atsu's body.

## Working screenshot route, including HDR

Native compositor signature scanning still fails on this firmware. The
Create-button route works with ps5-mcp's non-exclusive virtual pad:

1. Run the existing ps5-mcp helper.
2. `pad_open` with `exclusive=false, dismiss_prompt=true`. This preserves the
   physical controller; the helper dismisses its own controller prompt.
3. Request screenshot `mode=system`. With HDR enabled it creates JPEG XR and
   reports that it cannot decode it **on the console**, returning the exact path.
4. Download that path and decode **on the host** using `fetch_screen.py` and
   imagecodecs. No HDR setting changes are required.
5. Shut down the helper, closing its virtual controller.

The first attempt used `dismiss_prompt=false` and captured a controller prompt;
`restored-screen.png` is that UI-obstructed image. The corrected second capture
is **`toolchain/yotei-outfit-captures/restored-screen-clean.png`**. It visibly
shows Atsu restored with body, armour, and mask. Its original 3840×2160 JPEG XR
is retained alongside the preview; the decoder produced uint8 RGBA directly.
The temporary helper/controller was then shut down successfully.

Host decoder installed outside the project at:
`/var/folders/yl/ysj1vx7s7px79h8j6bf56bcm0000gn/T/opencode/jxr-decoder`.

Next: identify the actual body/model configuration used during the spring and
combine a body-preserving appearance override with the already-working input
binding. Do not re-enable the All mask as the requested finished feature.

## Third spring visit and corrected filter argument

- 0020: full 620-MiB arena, PID 114, visually confirmed spring state.
- Screenshot: `capture-0020/spring-screen.png` (original JPEG XR retained).
  It shows adult Atsu's face and exposed shoulders in the spring, with an EXIT
  prompt. No controller overlay obscures the character.
- 0021: 9 targeted CPU definition pages, 144 KiB, all readable. These include
  candidate mission and character definitions outside the initial heap sample.
- Screenshot helper was shut down and its non-exclusive virtual pad closed.

Object scans and metadata are saved in `spring-actor-leads.json`,
`spring-all-so.json`, and `spring-swap-leads.json`. A new-header-only scan is
insufficient: visible characters can reuse persistent objects across scene
transitions. No candidate CSo definition has been verified as the spring body.

**Implementation error identified:** the original hook passed
0x3154494654554f59 as a supposed private source key. The native script wrapper
and actual spring modifier use **0xb8e14e33aa481ee4** in that constructor
argument. It is passed to the mesh-effect/filter path and must not be changed
merely to identify our modifier. Ownership is already tracked by our reference.
The precise downstream filter semantics still need validation; the initial
attribution of the missing body solely to the All gear mask was premature.

The hook now preserves the native argument. `yotei-outfit-filter.elf` repaired
the existing session while mode=0/active=0: it verified that resident machine
code differed from the corrected build only in the known cold-constructor
immediate, patched that immediate, and repaired +0x30 of the owned disabled
modifier after checking its vtable/refcount/marker. The callback remains
disarmed. No appearance was activated by the repair.

The binary validator now rejects the old private identifier as a constructor
filter argument. Its successful result checks the argument and blob structure,
not whether the model looks correct.

## Second visual test: native argument retained — still hair only

After the user exited the spring, the corrected callback was armed for a
controlled test. The next chord raised the toggle count to 8. The user again
reported only hair visible, with swords and the body missing. Thus preserving
the native filter argument **does not fix this approach** outside the spring.

The off payload was sent immediately. It acknowledged restoration, and the
observer independently reported mode=0, active=0, toggles=8, failures=0, PID 114,
with the same owned modifier at 0x1022520a40. No stat/bonus-preservation test was
performed. The requested appearance toggle is not implemented successfully.

Do not repeat either of these hide-only tests. The next missing piece is the
body-rendering/appearance configuration used by the spring; it must be identified
before another clothing-removal build is offered as a fix. Existing captures,
targeted definitions, and the verified spring screenshot are available for that
investigation without another broad capture sequence.

## Continuous before-entry recording: missing body attachment identified

The user proposed recording continuously while entering the spa. A separate
passive recorder was implemented; it does not write or call into the game.
It samples selected pages every 100 ms, writes changed 128-byte blocks, and
records each frame's explicit watch set. Limits: 300 seconds, 128 pages,
256 MiB output. It captures at least three seconds before emitting READY.

Session `/data/yotei-outfit/recording-0001`, PID 114:

- 486 frames over 48.66 seconds; trace file 16,088,520 bytes.
- 87 fixed pages; 105 total watched before entry, 114 afterwards.
- Zero unreadable events.
- Entry transition observed at frame 343, elapsed 34,342.73 ms.
- Hide-gear list count 0→1; gadget visibility-mod count 2→13.
- Hero and manager pointers remain unchanged.
- Several previously empty binding slots acquire **0x1020bc11c0**.

Local trace, timeline, report, and reconstructed frames are under
`toolchain/yotei-outfit-captures/recordings/recording-0001/`.
Frames 300/330 are outside; 400/450 are inside. Reconstructed snapshots retain
only actually watched/readable bytes and do not fill unknown memory with zeros.

**Correction to earlier labels:** hero +0x788, runtime **0x1019372aa0**, is
reflected type **CGadgetManager (0x27b)**, not an unidentified renderer context.
Its list at +0x2378 contains **CGadgetMod (0x27c)** visibility modifiers. The
timeline output now uses these names.

Targeted captures 0022/0023 identify the new binding target:

- Runtime 0x1020bc11c0, vtable 0x20d9ec0: **CGadget (0x16)**.
- Its parent at +0x40 is the current hero.
- Definition at +0x30: 0x80305b7b90, serialized type **SGadgetData (0x3f2)**.
- Gadget kind at definition +0x360: **0x12**.
- Style at gadget +0x608: **UINT64_MAX**; state +0x610: **2**.
- Actual/preferred managers at +0x620/+0x628 both point to the hero's manager.
- Manager binding pointers +0x230 and +0x240 both point to this gadget in spa.

The native registered factory table (ELF globals 0x4ff5790 / count 0x4ff5798)
contains kind 0x12/style UINT64_MAX: creator 0x101db8dda0, source definition
0x80454ee9c0. This supports creating the attachment through the native factory
rather than copying a transient object or changing inventory.

Native paths resolved from script wrappers:

| Purpose | ELF VA | Evidence |
| --- | --- | --- |
| Ensure gadget(manager, kind, style, optional context) | 0xd3b1f0 | wrappers 0x61d7d0 and 0x61a3e0 |
| Set gadget state(gadget, state, manager) | 0xcdf3f0 | ensure path and destroy wrapper |
| Destroy/remove spawnable gadget | 0xefa300 | DESTROY_GADGET wrapper 0x5fb560 |

The ensure path defaults the optional context to the manager, creates the
registered gadget, and places it in state 2 for an active owner. The destroy
wrapper sets state -1 with a null manager, then calls the native destroy path.

## Body-aware prototype — installed disarmed, visual test pending

The new callback requests kind 0x12/style UINT64_MAX through the native factory
**before** hiding gear. It waits for the observed manager binding slots and
state 2; only then enables its owned hide modifier. Failure to create/bind the
body leaves gear visible and cancels its own attachment. Existing native spa
attachments are not taken over or deleted. The off path restores gear and
removes only the attachment created by this callback.

Seven Unicorn tests execute the actual compiled x86-64 blob with mocked native
calls: creation-before-hide, factory failure, pre-existing native ownership,
held-button debounce/restoration, bind timeout, native-event adoption, and
cancellation during pending creation. They pass. This is **host emulation**,
not verification of the PS5's rendered output or equipment bonuses.

The body-aware blob is 3,154 bytes. The old 1,296-byte observer was fingerprinted,
detached from the input GOT, allowed to quiesce, replaced and verified, then
reattached in TRACE mode. State revision is now 2. At installation, mode=0,
active=0, body_owned=0, body_pending=0; the native spa body was not changed.

Next: user exits the spa; verify native body removal/factory availability, arm
the body-aware test, and inspect its first activation/restoration with screenshots.

## Cached-gadget/profile hypothesis disproved; full rollback

After the user exited, kind 0x12 remained cached with the same object and lifecycle
state 2. Thus the binding-pointer transition did not establish object creation
or body identity. The pending body-aware test was immediately disarmed before
asking the user to press anything.

Targeted captures 0024–0026 compared the same gadget outside with the in-spa
capture 0022 and read its profile descriptors. Its profile changes from index 0
(0x80305b80b8) to index 40 (0x80305bb178, hash 0xb5db1cbd4dbf0744). A revised
controlled prototype reused the cached object, called the native profile setter
at ELF 0xce9740, required three stable samples, and hid only armour bits 0–9
(0x3ff) so weapons remained visible. It saved and restored the original profile
and did not destroy the cached native object.

The host emulation suite was extended to 8 cases and passed, but the actual
console screenshot **`body-profile-test.png`** still showed floating hair and
weapons, with the body absent. Native profile persistence and successful call
execution were **not** evidence of selecting the right visual object.

The original profile was restored using the native setter, the hide modifier
disabled, and the callback disarmed. Final appearance state was active=0,
body_owned=0, body_pending=0, all profile tracking cleared; toggle count 9,
failures=0. Again, zero engine-call failures did not mean visual correctness.

### Conclusive enum decoding

The script metadata for ENSURE_GADGET identifies its first argument as enum type
**0x11e8 (GADGETK)**. The generated enum-name dispatcher starts at ELF 0xf87a00;
its signed jump table is at 0x1b8b694. Enum index 0x1e8 selects formatter case
0xf8a7a4, whose member-name pointer array is at **0x205c3b0**.

Entry **0x12 is `Interact`**, not a body-model enum. The earlier nearby
Body/Costume/Head strings belong to a different enum and cannot identify a
GADGETK value. `elf_types.py --enum 0x11e8 0x12` reproduces this result. The
same dispatch method cross-checks `--enum 0x126f 0x8` as `ArmorChest`.

The cached object/profile changes are consequently an interaction-controller
lead, not the missing nude body geometry. All statements above describing it
as a body attachment were provisional and are superseded by this correction.
Injector arming now refuses this known-wrong candidate even if a test build is
requested. The historical callback is retained only for research/emulation.

### Cleanup verified on console

`yotei-outfit-detach.elf` independently resolved the original scePadReadState
export, restored its GOT entry, and waited for callback quiescence. The call
counter stopped at 310,393; a second invocation confirmed original input is
being used. The padding page at 0x757c000 was returned to RW (protection 3).
Inactive private bytes and the disabled owned modifier remain until game exit;
they are not called and have no active visibility effect.

The final screenshot **`after-profile-rollback.png`** visibly confirms Atsu's
body, blue armour, mask, and swords restored near the spa. Its JPEG XR original
is retained. The temporary screenshot helper and non-exclusive pad were closed.

The actual body mesh/skin-appearance path remains unidentified. Continue from
the existing transition trace and verified enum/type decoder; do not repeat
kind-0x12 activation tests or label them a finished appearance feature.

## Model-side investigation after the user clarified the remaining goal

The established partial behaviour is armour/mask hiding with weapons retained.
The remaining goal is the spa body/model appearance, preserving equipped gear.
No additional interaction-gadget tests were performed in this phase.

### Native metadata and geometry access

- The MESH_SET property supplies an inspected native access path from a CSo
  to the reference at **CSo +0x480**. Its setter at 0x1264ae0 reads source CSo
  +0x480; its getter is 0x1023750. The setter's receiver is not established as
  the hero, so it has not been called as a hero-model replacement API.
- The hero's reference is **0x1023951100**, owner pointer 0x1023592640,
  metadata **0x807b625130**, count field **1795**. The same identity is present
  outside (0017) and inside (0020). Targeted capture 0027 reads the metadata.
- Adjacent bit-vector descriptors at hero +0x518 and +0x530 each declare 1224
  bits / 160 rounded storage bytes, with buffers 0x10220d0f80 and 0x1023951160.
  Source differences are 18 and 38 bits respectively. Their exact semantics
  and whether/how they participate in rendering are still unverified.
- `CSectionBindOverride` has a separate pool at ELF 0x6d98d98, initialized
  around 0x14debda. Allocation near 0xd0e087 uses a non-reflected header with
  refs at +0, marker at +4, owner at +0x18, linked-list fields +0x38/+0x40.
  The inspected hero +0x770 list head is zero in both source snapshots.
- SET_OVERRIDE_GEAR_ADDWORLDK writes hero +0x3cd0; it is -1 in all four traced
  before/inside frames. Its argument is enum type 0x12c6; initial names are
  SinglePlayer/Legends. It has not been invoked as a costume selector.

### Bounded model-adjacent bitfield test — no rendered change

`prepare_mesh_mask.py` produced a 736-byte same-session source from 0017/0020.
The read-only check verified PID/base, hero/vtable, model identity, metadata
count, bit counts, buffer pointers, and all affected outside-baseline bits.

The data-only experiment backed up the live buffers, applied just the recorded
56-bit delta while preserving unrelated bits, and verified immediate readback.
It installed no hook and called no game function. **`mesh-mask-test.png` still
showed the normal clothed model.** A follow-up check showed the modified bytes
had persisted, so the lack of visible change cannot simply be attributed to
immediate overwrite. This is not a verified visibility/model override.

The restore payload merged back only the saved delta bits and removed its
active backup. A new read-only check passed the original outside baseline.
The input observer remained detached with its counter stopped at 310,393.
Apply is now disabled; checking/restoration tools are retained for research.

The passive recorder was extended to include +0x480's unreflected data and
the adjacent pointer-backed regions; its earlier reflected-object-only
discovery would otherwise miss them. No second recording was started yet.

### Asset-format leads (read-only)

The torso group files read through FTP are 57-byte SMBS records, including
`atsu_proto.atsu_body_torso_grp.xmesh`, belly, and chestupper variants. Their
headers contain distinct 128-bit IDs but do not establish renderable geometry
or active selection. Public related-engine references reviewed:

- https://github.com/ForeverVirus/GOT_Model_Viewer (heuristic xmesh reader)
- https://github.com/coolab342/Ghost-of-Tsushima-Toolkit-for-Blender
- https://zenhax.com/viewtopic.php@t=14183.html (PS4 XPPS/mesh/skeleton workflow)

These are format-research leads, not verified Yotei runtime offsets. No external
model parser was executed and no game asset was overwritten.

Next: resolve the native section/model binding operation and map renderable
body parts to it. Do not equate adjacency to the mesh-set reference or a stable
memory delta with a verified appearance control.

## Successful native model-group toggle (revisions 4 and 5)

### Actual operation: hierarchical object groups with binding invalidation

The local flags at hero +0x518 and effective/hierarchical flags at +0x530
are updated through native **CSo group-state functions**, not a model swap or
an inventory loadout change. Simply copying bitfields omitted the required
propagation/animation-binding notifications, explaining the earlier no-op test.

Resolved native entry points, ELF VAs:

- **0x14211b0**: toggle selected group by index; installed as virtual slot
  +0x220 in the hero's vtable.
- **0x1421270**: clear/enable local group, propagate effective state, notify
  animation/binding clients and queue refresh when needed.
- **0x1421430**: set/disable local group and its effective descendant range.
- Native gear update code at 0xdc5032/0xdc504d uses those same group functions.

The hero's effective source is found through context +0x5d0's alias key. The
alias registry's ELF globals are 0x540c470 (bucket count) and 0x540c478 (buckets).
For PID 114, alias 0x11331789d43af798 resolves to source definition
**0x807b592570**. Its group table is **0x807b592980**, count **1224**, stride
**0x68**; each group stores a key and parent/start/end fields at +0x14/+0x16/+0x18.
Targeted captures 0028 and 0029 cover the source header and complete schema.

The first successful delta applied 18 local group changes from 0017→0020
through **native callbacks on the verified main-loop thread**:

```
8, 10, 20, 22, 32, 34, 36, 38, 44, 50, 64,
321, 330, 338, 340, 342, 612, 1119
```

It did not enable CHideGearMod, call gadget factories/profile setters, or edit
the equipment selection/stat fields. **`native-group-test.png`** clearly shows
the adult spa body outside the spa interaction, including hair, hands, legs,
and swords. Multiple chord toggles were observed with no callback failures.

### Revision 5: standalone address-free preset and current-outfit restoration

`model_preset.h` contains only the verified spa local-state bits, expected model
node count (1795), expected group count (1224), and FNV64 group-key schema
fingerprint **0x96b38d4c54f8f217**. It contains no session pointers. Generated by
`prepare_model_preset.py` from the captured group schema and verified spa flags.

`yotei-outfit-model.elf` discovers the running title, installs/updates its
forwarding hook while disarmed, resolves the **current** hero/group source,
checks the schema and fingerprints, and arms **R3 + D-pad Down**. It can be
sent after launching the supported build normally; no source manifest or
snapshot upload is required for the main payload. A new process must receive
the payload again. Restart deployment has not yet been exercised on console.

On every activation, it computes the delta from the live current outfit to
the preset, saving those original local flags. It changes only differing
groups through the native toggle; restoration calls the same native operation
in reverse order. Max 32 differing groups bounds this release. A schema/model
mismatch causes refusal. Native scene/gear updates take precedence; the hook
does not repeatedly overwrite them. If the hero/model identity changes, the
old configuration stops applying and the payload can be sent again.

The held hotkey triggers once; while armed its chord bits are consumed to
avoid also triggering normal game actions. Normal input is forwarded otherwise.
The code fits the verified 4-KiB slot: revision 5 is **2,562 bytes**. The old
failed gadget/profile code is excluded from the current blob by default.

### Verification and console end-state

- Nine Unicorn tests execute the compiled revision-5 x86 blob with mocked
  native group calls: apply/restore, hold debounce, current-outfit baseline,
  partial rollback, descriptor mismatch, off command, native-scene takeover,
  native-gear precedence, and chord consumption. All pass (host emulation).
- Seven binary-relocation validation tests pass; actual flat blob validation
  also passes. SDK builds use `-Wall -Wextra -Werror`.
- Console activation of revision 5 applied 18 groups with failures=0.
- `model-v5-on.png` is foliage-obstructed and is not visual evidence.
- **`model-v5-verified.png`** visibly confirms the spa body with swords in
  normal gameplay. **`model-v5-restored.png`** visibly confirms the original
  blue armour, mask, and swords restored afterwards. JPEG XR originals retained.
- The read-only `equipment-audit` tools compare 111 captured live CGear/
  CCharmGear object address/definition/slot/activation records and native
  gear-stat accumulator arrays `[hero+0x3040, hero+0x31c0)` (384 bytes).
  Both were **unchanged** during appearance activation and after restoration.
  This is not an exhaustive test of individual bonuses in combat.
- At the last restoration checkpoint: mode=0, active=0, model_active=0,
  toggles=18, failures=0; the forwarding hook remains resident and can be armed.
- Every temporary screenshot pad/helper was shut down after capture.

Primary deployment: `native/yotei-outfit/yotei-outfit-model.elf`.
Off/disarm: `native/yotei-outfit/yotei-outfit-off.elf`.
Restore input hook/page protection after off: `yotei-outfit-detach.elf`.

## Resident launch watcher update (PS5 powered off; local verification only)

The user requested that the ELF wait/listen for Yotei and run whenever the
title is running. The **model ELF** now has a resident wrapper; diagnostic and
off/detach ELFs remain one-shot tools. The verified in-game model hook/preset
is unchanged by this lifecycle update.

- Run once per console boot, before or after launching PPSA26344.
- Singleton `flock` at `/data/yotei-outfit/watcher.lock`; duplicate launches exit.
- Poll once per second; require the same ready hero for two polls, then verify
  the complete model schema before installing the input callback.
- Process lifetime uses PID plus kernel process start time, rejecting zombie/
  exiting processes. A closed title returns the watcher to waiting; relaunches
  get a fresh installation/configuration.
- Waits through missing/loading/unsupported models and active native spa events.
- Does not reinstall an active appearance; already-armed same-model callbacks
  are left alone. Inactive callbacks can be reconfigured after hero replacement.
- Retries failed readiness/installation at a bounded cadence (roughly five
  seconds); diagnostics go to `/data/yotei-outfit/watcher.log`, rotated above
  4 MiB. Loader standard streams are released after startup.
- `/data/yotei-outfit/watcher.stop` ends the watcher, leaving an installed game
  callback intact. Off/detach automatically request watcher stop and wait for
  acknowledgement before operating on the callback.
- Reboot removes the resident watcher. Boot persistence requires launching it
  again through Payload Manager; its startup configuration was not modified.

Local verification: SDK `-Wall -Wextra -Werror` builds pass; 10 lifecycle-policy
assertions pass; all 9 compiled x86 model-hook emulation tests pass; flat-hook
validation still reports the same 2,562-byte model callback.

The PS5 was powered off. **No upload, watcher execution, title-relaunch test,
or new console verification was performed for this change.** The remote
Payload Manager file at `/data/pldmgr/payloads/local/yotei-outift/yotei-outfit-model.elf`
is the earlier one-shot version until the newly built ELF is uploaded.

## Revision 6: Right hotkey, respawn recovery, and actual watcher deployment

The user paused the AION2 asset work, requested deletion/replacement of the old
ELF, changed the hotkey to R3 + Right, and reported having to reopen the old
payload after death. The following changes were made:

- Chord is now **0x24 = R3 | D-pad Right**; the old 0x44 chord is forwarded
  normally and does not toggle.
- `model_poll()` validates configuration even while the appearance is OFF.
  Previously it returned immediately when inactive, leaving stale respawn data
  looking armed. Invalid configurations clear the old delta/preset-ready flag
  and enter TRACE without writing to invalid/freed hero data.
- The watcher now compares the full resolved source/alias/group table,
  metadata, effective-buffer pointer, and bit count while inactive. A respawn
  can replace these even if hero/mesh/local-buffer addresses are unchanged.
  A compatible model is then reconfigured automatically after the normal
  readiness/retry delay. Active valid overrides are left alone.
- Compiled hook: 2,578 bytes; SDK build passes. Fourteen x86 emulation tests
  pass, including inactive death, active death, source-only replacement,
  effective-buffer replacement, re-arm simulation, and old-hotkey rejection.
  These tests do not substitute for a real death/respawn gameplay check.

Contrary to the earlier powered-off checkpoint, FTP was now reachable. The
current title was PID **104**, and its prior callback was revision 5 (Down,
one-shot Payload Manager copy). Off/disarm acknowledged the appearance was
already restored. The installed directory contained only the intended model ELF.

The old `/data/pldmgr/payloads/local/yotei-outift/yotei-outfit-model.elf` was
deleted and replaced with the resident revision-6 ELF, **112,488 bytes**.
Remote readback matched the local file byte-for-byte; SHA-256:

```
d30a9c65aab826e864164144251d77f430fe6cede6008d7c95888872eeff1a9f
```

FTP nuance: DELE returns `226 File deleted`, which `ftplib.delete()` treats as
unexpected despite successful deletion. The first attempt restored the prior
file through its rollback handler. The subsequent successful replacement used
`sendcmd("DELE ...")`, accepting the server's 226 response, then verified upload.

The new model ELF was launched. `watcher.log` confirms watcher PID **145**,
target PID 104, installation attempt 1 result=0, native preset schema match,
callback revision=6, and **"R3 + D-pad Right" ready**. The callback retained
the old cumulative counters (21 toggles, 8 old failures); these are not failures
introduced by the watcher installation. No new appearance activation or forced
character death was performed during deployment.

Current expectation: after respawn, wait a few seconds and use the Right chord
without reopening the ELF. The runtime watcher is verified to start and arm;
actual respawn/relaunch behaviour remains to be exercised by gameplay.

## User-confirmed respawn; revision 7 partial-cutscene baseline repair

The user confirmed the Right hotkey and death/respawn recovery work. They then
reported cutscenes leaving the spa body with only a mask visible, and further
presses toggling that mask without restoring armour. Body-proportion research
was deferred until this appearance-state bug is resolved.

Live PID 104 showed revision 6, inactive appearance, and only **2 saved groups**
instead of the original 18-group outfit delta. This matches the failure path:
`model_poll()` previously abandoned active state on partial native resets,
leaving other owned spa groups applied. The next activation then captured that
mixed state as its new baseline, losing the original armour visibility flags.

Revision 7 changes:

- Retain the original group delta while a native hide/appearance event is active.
  Do not replace its baseline or restore over the native event mid-cinematic.
- After that event ends, restore all saved outfit groups through native calls.
- If only some active groups are reset without a native-event counter, restore
  the remaining saved outfit delta instead of merely clearing active ownership.
- Off commands retain their pending state until restoration succeeds, instead
  of acknowledging an unrestored appearance during a native event.
- Incompatible hero/model changes still invalidate configuration without writing
  stale groups, preserving the revision-6 respawn recovery path.

The user was asked to reselect body armour (another item, then back) once to
recover the **already-lost** baseline. The off tool cannot reconstruct the old
18-group outfit from a 2-group mask delta. The screenshot
`cutscene-recovery-current.png` confirms that current mixed state remains; it
is not a restoration success screenshot. No guessed outfit baseline was forced.

SDK build and flat-blob validation pass: callback is 2,646 bytes. Seventeen
compiled-hook Unicorn tests pass, including full restoration after partial
reset, repeated toggle without a mask-only baseline, deferred off command,
temporary cutscene source changes, and the existing death/hotkey cases.

The installed Payload Manager ELF was replaced and verified byte-for-byte,
112,488 bytes, SHA-256:

```
ba1eb238ad46f1575f7ce4894fc261498e905742e28fe5a0f2d0f4f698802777
```

Resident watcher PID 150 detected Yotei PID 104, upgraded to callback revision 7,
and logged successful preset configuration and Right-hotkey readiness. The
temporary screenshot helper/controller was shut down. Actual revision-7
cutscene recovery needs gameplay confirmation after the one-time armour reset.

The user subsequently confirmed armour re-selection. Screenshot
`revision7-armour-restored.png` independently verifies the blue body armour,
mask, and swords restored. The temporary screenshot pad/helper was closed.
Revision 7 remains armed with appearance OFF (PID 104); the next verification
is a normal-gameplay cutscene while the spa preset is ON, followed by inspection
of its restoration and a complete on/off toggle. This real cutscene test has
not yet occurred.

## Read-only proportion research: skeleton and evaluation-scoped setter

Continued at the user's request while the real cutscene test is deferred.
Captures 0030–0032 belong to PID 104, base `0x400000`, original resource pool.
Recovered 677 joint IDs, 132 candidate names, and a complete acyclic hierarchy
from 1,192 duplicate-containing parent records. No tested breast/chest/bust
name matched. No isolated breast influence or size control has been established.

Static tracing verifies GET/SET_JOINT_SCALE at `0x614170`/`0x614230` on CJointThunk
(type `0x269`, vtable `0x1cfe258`). The method name pointer is at descriptor+`0x58`;
the lowercase polynomial-101 name hash at descriptor+0 verifies this association.
The temporary evaluation owner at thunk+`0x170` is installed in `0xae7290` and
cleared before the callback returns. It cannot be treated as a persistent
hotkey-callable API. Scale writes also update native per-joint bookkeeping.

The later live diagnostic found zero registered joint callbacks and a different
hero/driver from capture 0032, confirming old dynamic addresses must not be reused.
It found the same source/reference skeleton. No scale setter was called, no
transform or bind pose was written, and no new main appearance payload deployed.

See [`JOINT_SCALE_RESEARCH.md`](JOINT_SCALE_RESEARCH.md) for verified addresses,
capture coverage, actual handler mappings, lifecycle contract and reproduction
commands. The next missing evidence is the spa mesh's skin-influence/morph data;
scaling a generic spine joint is not an isolated proportion control.

## Torso mesh recovered; offline localized enlargement preview

Captures 0033–0037 (PID 104) trace source group 64's `[192,198)` mesh range through
the 16,552-entry source+`0xc0` mesh array. Exported recognizable adult torso
geometry in all six LODs (2,677 / 1,363 / 570 / 245 / 152 / 82 vertices).
Mesh identifier is `0x11389628e86da227`; actual skin streams contain ordinary
spine/shoulder/body joint indices. LOD0's 19 positive-weight influences include
no breast-specific or unnamed torso-helper bone. Weights are four direct u8
weights summing to 255, not the shifted convention in an external PC importer.

The targeted read-only probe now accepts explicitly requested mesh-stream pages
in `[0x9000000000,0xa000000000)`, subject to its existing complete readable/nonexec
VM checks and bounded manifest. The console accepted these CPU reads. No game
write or GPU update was attempted.

`mesh_skin.py` exports reference mesh/skin reports and OBJ/PNG. `torso_preview.py`
creates localized offline proposals, quantized into the existing vertex layout.
All six LODs pass quantization limits and local no-inversion/no-collapse checks.
LOD0 changes 290 vertices, maximum displacement ~3.35 reference units. Amount 0.4
is a falloff parameter, not a measured percentage-volume change. The fixed-camera
comparison is `toolchain/yotei-outfit-captures/atsu-torso-comparison.png`.

Three decoder and five deformation tests pass; the SDK snapshot payload build
passes. A live toggle still needs actual draw/stream ownership validation,
packed normal/tangent handling, bounds updates, coherent GPU-visible writes and
exact original-byte restoration. See `MESH_PROPORTION_RESEARCH.md`. These preview
images are offline renders, not evidence of a deployed body-proportion change.

## Reversible torso apply/restore: live pulse verified

Implemented modes 17–20 (check/apply/restore/ten-second pulse), retaining the
2,646-byte revision-7 spa hook. Signed packed 10:10:10 normals were identified by
near-unit length and ~0.99988 median geometric-normal agreement. The builder
updates normals by inverse-transpose Jacobian, tangents by Jacobian plus
orthogonalization, preserves packed high bits/position trailing bytes and
extends bounds. Three new frame tests pass.

A 164,024-byte address-free package passed current-pointer/schema, read/write VM
and exact-byte preflight on PID 104. A stopped-title transaction saves an fsynced
ownership journal before writing, reads back updates and rolls back failures.
Native host tests cover partial writes, corruption, mixed owned data and rollback.
The existing 17 model-hook tests and SDK build pass.

The ten-second console pulse rendered visible enlargement and automatically
restored originals. A fresh preflight then matched every original position,
lighting-frame and bounds record. Evidence: `torso-live-before.png`,
`torso-live-pulse.png`, `torso-live-restored.png` (HDR originals retained).
Character/camera moved between captures. Full animation, distance/LOD, cutscene
and respawn testing remains pending.

Separate apply/restore ELFs are installed and download-verified in the existing
`yotei-outift` Payload Manager directory. Current geometry is restored. Main spa
ELF was not replaced; screenshot helper/pad shut down. Final build additionally
expires journals only for provably exited/reused processes; its console preflight
passes, but expiry awaits a new-title test. See `TORSO_CONTROL.md` for usage,
installed hashes and ownership/restore semantics.

## Revision 8: R3 + L1 original/enlarged size toggle

User requested a controller chord for size. Added `0x404` (R3 `0x4` + L1 `0x400`)
with release-to-retrigger edge detection, one pending request maximum and full
chord consumption. Individual L1/R3 presses forward unchanged; size wins over
simultaneous Right-spa chord. Shared state appends six u32 fields for enable,
held, request, acknowledgement, status and active ownership. Older-state upgrade
initializes them explicitly; the ctypes emulation layout was extended as well.

The callback only queues a request. The resident watcher services it at ~100 ms
intervals using the existing apply/restore transaction in its own process. This
avoids suspending the title or doing file/GPU-stream work inside the pad callback.
The watcher also attempts restoration when the spa preset switches off and on
watcher stop. Native ownership/schema checks remain authoritative.

Live input produced queued requests, but initial attempts exposed that torso
stream LOD1 now straddled adjacent VM entries. The old single-entry coverage
check falsely refused it. Fixed complete contiguous RW/nonexec coverage and
added native coverage checks for adjacent mappings, gaps, read-only and executable
entries. Exact bytes/schema checks remain unchanged. Standalone preflight passed.

After restarting the watcher, queued diagnostic requests 8/9 applied and restored
through the new resident path. Fresh original-byte preflight passed afterward.
Current state: PID104, revision8, mode3, spa active, torso enabled, request=ack=9,
torso active0/status3 (restored); watcher PID182. No new screenshot helper started.
The physical chord's edge/consumption is additionally covered by compiled-hook
emulation; final queue-cycle tests used mode21, not synthetic pad injection.

All 21 model-hook tests and native transfer/VM tests pass. SDK/flat-code validation
passes: 2,770-byte/684-instruction hook. Revision8 main ELF (129,640 bytes) and
updated apply/restore ELFs are installed/download-verified in `yotei-outift`.
Current main SHA-256:
`5f08607683bb6b459a1af9a877aaf961be4d2f15c40ea56c8585cff8a72b744e`.

## Revision 9: preserve size 1, add larger/rounder size 2

User requested the existing enlargement be saved as size1 and a larger, circular
size2 with upper/lower fullness. Verified current package locally and on-console,
then regenerated size1 with identical SHA-256
`a050aea67e229f9683b2bb7a327598bdda64cbaf2342f5ec98308cfc44957856`.
It is installed as `torso-size1.bin`; legacy `torso-patch.bin` is unchanged.

Added an independent rounded size2 function, using a blended spherical-cap
target plus outer-width and vertical expansion. Initial singular and near-singular
prototype mappings were rejected offline before deployment. Final size2 passes
all six LODs: no flipped/collapsed faces or quantization overflow; sampled minimum
Jacobian determinant ~0.399. Lighting vectors and bounds use existing update logic.
Package `torso-size2.bin` SHA-256:
`1965f8a0047e756951f8fbbbe8c367e5992b3d9a0ad2d16dfe3fc4bb7671d181`.

Revision9 uses preset IDs 0 original / 1 preserved / 2 larger-rounder, with R3+L1
cycling 0→1→2→0. State layout is unchanged, but `torso_active` is now the preset
ID. Size1→2 restores originals before applying size2; failed restoration blocks
the following apply. The planned `config.ini` chest mapping uses these same IDs;
the INI itself is deferred as the user described.

On PID104, physical input requests28/29 selected sizes1/2 successfully. Screenshot
`torso-size2-live.png` (HDR original retained) shows actual size2, confirmed by
observer active2/status2. Diagnostic requests30/31/32 verified 2→0→1→2; fresh
original-byte preflight passed at 0. Size2 is left selected, watcher PID191.
Screenshot helper/virtual pad shut down. Offline three-way comparison is
`atsu-chest-presets.png`; full per-LOD report is `torso-presets-report.json`.

Four new shape tests, three packed-frame tests, five original-preview tests,
native preset transition tests and all 21 compiled-hook tests pass. SDK build
passes; hook remains 2,770 bytes / 684 instructions. Main revision9 and separate
apply/restore ELFs installed/download-verified. Main SHA-256:
`9372b83546a1bb703ea38d8780634936f09322de9582ac4ed56f390877b9d5f0`.
See `CHEST_PRESETS.md` for package details, remaining coverage and reproduction.

## Size 2 refinement: gently closer to the centre

User requested both breasts slightly squeezed inward. Refined the currently
selected size2 with up to 0.85 reference-unit medial displacement per side,
using the existing support falloff. The round shape's depth/height are unchanged
by this extra displacement; central seam and outer joins remain blended. Size1
remains byte-identical to its frozen package hash.

Six shape tests pass, including inward movement, bilateral symmetry, preserved
depth/height, seam noncrossing and positive frame Jacobian. Full package building
passes all six LOD quantization/face/frame checks; minimum Jacobian ~0.386 and
LOD0 maximum displacement ~4.282. Updated size2 package SHA-256:
`e9be7dff6e8911f8f994ceebf5febe98f1341e582d40d3d4f4c4efe399897d4d`.

Stopped the watcher and verified original-byte preflight before replacing the
package; restarted it to invalidate cached profile hashes. Download verification
passed for the new size2 and preserved size1. Requests42–46 exercised
0→1→2→0→1→2; fresh original-byte preflight passed at 0. Refined size2 is left
selected on PID104, request=ack=46, status2. Existing revision9 executable files
are unchanged. No screenshot helper started; the existing live size2 screenshot
predates this refinement, while the regenerated offline preview includes it.

## AION2 Star of the Stage breastplate: exact source, fit and runtime blocker

User resumed AION2 work with Questlog's dressing room and selected Star of the
Stage (Breastplate). Resolved exact catalogue item40100101, female resource
`armor:GF_Flower_01`, through the viewer's public dressingRoom catalogue/resource
endpoints. Downloaded the actual 620,836-byte torso GLB and ten distinct material
textures. Provenance/hashes retained in assets/aion2/star-of-the-stage-female/.

The GLB contains the garment (Armor_Aniso,1,659 referenced vertices/2,931 triangles)
and a separate AION2 body primitive. Exported the garment only, avoiding body
replacement. Numeric glTF decoder handles the actual uncompressed/KHR-quantized
layout. Source rig has93 joints with up to8 influences; indices cannot be copied
to Atsu's skeleton. Offline landmark fitting plus nearest-triangle barycentric
target-weight transfer produces4 influences summing255; max discarded ~1.404%.

Clearance fitting reduces supported vertex and face-centre penetrations to0 on
the chest2 reference torso; open neck/arm boundary samples remain unclassified.
No full collision/animation claim. Exported NPZ,OBJ/MTL and a self-contained
464,936-byte GLB with target hierarchy, inversebinds and embedded basecolour.
Actual rest-pose skinning roundtrip validates the exported coordinate/bind setup.
Z-buffered source-basecolour preview is
`assets/aion2/star-of-the-stage-female/atsu-fit-chest2/textured-fit-preview.png`.
It is offline and does not reproduce dyes/anisotropy/full game materials.

Read-only captures0038–0040 (PID104) identify mesh+0x10 as SShader(type0x3da),
binding compiled SFxFile(type0x3d7), with keyed resources referencing packed32-byte
GPU texture descriptors. Audited garment capacity against18 sampled groups.
Groups64/321/342 fit vertex/index counts and position quantization; this is not
verified draw ownership. Group64 is the body and cannot be treated as an
independent clothing overlay. Native per-garment material/texture allocation and
draw attachment remain unimplemented; no clothing apply ELF or game write was
performed. During one read-only observer sample the native appearance-event
counter was active; it was not overridden.

Seven new decoder/fitting tests pass. Detailed sources, metrics, native binding
addresses, actual blocker and reproduction commands are in the asset README.
Working spa/chest payloads were not rebuilt or replaced by this AION2 work.

## AION2 red dye correction and native shader replacement trace

User correctly noted the offline white breastplate should be red. Located the
public viewer's exact costume-dye GLSL: BaseColor is sRGB-decoded, Cstm is linear,
and sequential R/G/B/A mixes target ORIGINAL_BASE*channel_tint. Default RGB tints
are linear(0.3125,0,0); A is linear grey(0.588542). Implemented a tested portable
bake preserving source alpha, plus ARM channels and normal-green conversion.
The fitted preview is now red. Fitting invokes the bake on regeneration; GLB
embeds three images and is1,681,204 bytes with skin/rest-pose roundtrip verified.
Four new material tests and seven existing decoder/fit tests pass.

Statically hash-verified TRY_SET_RUNTIME_SHADER_PARAM/REPLACE_SHADER/
REPLACE_SHADER_PROXY/SET_SHADER_GROUP wrappers at0x6125c0/0x6125f0/0x5f0220/0x612600.
Traced direct replacement0x142c4d0, manager updater0xdd5080 and mesh-node
updater0x126d4f0. They update live bindings, enforce effect/layout compatibility
and refer to registered resource tables; they do not establish an external
GLB/texture loader by themselves. No calls made.

Read-only captures0041–0043(PID104,80/48/32KiB) followed a newly resolved hero
0x102221e5a0, shader manager0x1020915880 and mesh set0x101f701160. Group321's
audited mesh shader id0x9a126470ff5945d7 matches render node491, not its first
node482. Named shader lookup reached from the source root was empty in the
captured snapshot. Detailed addresses/provenance and generated native reports
are in assets/aion2/star-of-the-stage-female/MATERIAL_BINDING.md.

Updated red preview remains offline; no AION2 garment is applied in-game. Native
per-garment GPU resources/draw ownership/registration and reversible attachment
remain required. No game writes or SDK payload changes in this phase.

## AION2 native texture format / mip-chain conversion

Captured descriptor and texture leads0044–0047(PID104). The candidate clothing
material has1024-square BC1_UNORM/BC4_UNORM/BC5_UNORM resources, GFX10 formats
169/175/177, non-XOR SW_4KB_S(mode5), baseMip0/lastMip10, non-DCC. Descriptor
addresses0x1004ad3ec0/0x1004ad3f00/0x1004ad3fc0 resolve to0xaa382a0000/
0xaa38420000/0xaa38ea0000. VM-only capture0045 confirms CPU RW/nonexec mappings.
Extended the bounded read-only target probe to explicitly listed0xa0..0xb0
texture pages, retaining all PID/pool/VM/read limits; SDK snapshot build passes.

Implemented native texture descriptor/BC decoding and AddrLib-derived4KiB
standard tiling equations. Initial base-address image included smaller mips;
corrected the layout: shared4KiB tail and smaller mips precede mip0, whose offsets
are0x2b000(BC1/4) and0x56000(BC5). Recovered coherent native red woven colour,
grayscale and rawRG images. Native BC1 mip1/2/4/10 differ from box-filtered mip0
by only~1.12/1.42/2.00/1.00 RGB bytes on average, supporting the actual mip layout.

Prepared all11 mip levels for source red BC1, normal BC5 and three separate BC4
scalar candidates. Shared-tail regions do not alias; every generated chain
roundtrips byte-exactly. BC1 mip0 cutout classification is preserved; covered RGB
error~1.175 bytes. BC5 storedRG error~0.778 bytes. Candidate files and reports are
under atsu-fit-chest2/native-texture-candidates/. Seven texture-layout/BC/mip tests
and three conversion tests pass. Source working spa/chest payloads not redeployed.

This is texture conversion, not an in-game import. Donor resource ownership,
isolated native draw/LOD attachment, allocation/registration, shader UNORM/sRGB
handling, BC4 semantics, tangent/normal orientation and alpha-test variant remain
unverified. No texture/descriptor/game-buffer writes were made. Detailed sources,
addresses, hashes, captures, conversion proof and reproduction are in
assets/aion2/star-of-the-stage-female/NATIVE_TEXTURES.md.

## AION2 draw/skin correlation, stream conversion and private-memory probe

Read-only captures0048–0051 resolve node491's472 vertices/221 triangles to source
record4287, the sixth/lowest detail of6060/3370/1719/943/728/472 vertices. Body
node31 independently matches82 vertices/120 triangles, its lowest detail. Thus
the node/material key correspondence was not evidence for the high-detail draw.
Group321 contains59 mesh records/multiple materials; a single high-LOD capacity
check cannot justify replacement. Fallback skin uses global Atsu IDs/direct u8
weights(sum255). Its triangles+1 monotonic u16 table0..65535 is consistent with
a triangle sampling CDF, not a bone palette.

Created address-free native-stream candidates for the fitted1659-vertex garment:
SNORM16 positions, packed signed normals/tangents, halfUV, i16x4 joints, u8x4
weights and u16 indices. Quantization/skin checks pass; tangent sign and extra
channel convention remain candidates. Three native-stream host tests pass.

Static tracing identifies hash-keyed resource-slot factory0x15ac620 and its
streaming-loader call sites0x15aaefc/0x15ac217. Not executed: slot creation alone
does not establish texture ownership/load/unload or safe global-pool growth.

Built guarded main-thread private direct-memory preparation/release commands,
callbackrevision11(blob3538 bytes/834 instructions). Ten emulation tests exercise
memory API ABI, errors/rollback/retry/ownership and thread exclusion; all21 model
tests pass. SDK build passes. Console allocation of8MiB failed with0x80020023;
availability query reports total13794MiB, largest-free0, queryrc0x8002000c.
Release command confirms no retained mapping/physical allocation. No garment
buffers/textures/materials bound. Next route needs the existing game's GPU-pool
allocator rather than assuming free system direct memory.

Before upgrade, old torso restore already failed because source GPU pointer
0x902cc42e30 was unmapped(status4). No stale/unmapped writes were attempted.
Latest observer PID104, revision11, spaactive1, chest0, memorycmd0/status3/address0/
bytes0. Updated main/apply/restore ELFs installed/download-verified. Main SHA256:
`ab828f6852b5c981a76b95298696e057a946a9b2e8eb0280c383bada44d4718e`.
See assets/aion2/star-of-the-stage-female/DRAW_AND_MEMORY.md for full findings,
installed hashes, native preparation limitations and reproduction.

## Native streaming pool: capacity exists; context and reclaim ownership pending

Added standalone mode24 `yotei-outfit-gpu-pool-info.elf`. It reads the native
pool's header, u16 free-ID array and virtual free chain, validates counts,
unique/ranged IDs, extent bounds and linked-list ownership flags, and requires
matching rereads plus process-start/original-pool checks. It does not allocate,
write/suspend the title, or send hook commands. Two live PID104 samples report
1360 and1367 free128KiB pages =170 and170.875MiB. Proposed8MiB needs64 pages.
First-fit virtual candidate0xb499f20000 is explicitly not reserved.

Resource singleton image0x7150f20, virtual allocator+0xab0/image0x71519d0;
physical+0xad8, freeIDs+0xae0, freecount+0xae8, capacity+0xaf0(37568).
Mapped the separate reserve0x942f90, physical page commit0x15a86c0 and retirement
inside resource update0x15bb750(callsites0x1113ee1/0x1114f92). Map calls resolve
to sceKernelBatchMap2(stub0x17e74d0/GOT0x1e7a088/NIDkBJzF8x4SyE); observed
native map protection0xd3,128KiB entries, flags0x10. The update uses a four-entry
retirement-history ring and separate virtual/map/physical-ID queues.

Important release contract: owner0 mapping-retirement records still decrement
texture_slot+0x78 at0x15bbdcf. No generic ownerless sentinel was observed.
Fabricating owner0/slot0 would touch an existing texture. Virtual-free alone
does not release mapped pages. No raw pool mutation or native call was made;
correct serialized update context and a valid independent owner remain required.

Corrected the earlier failed direct-memory availability reporting: rc0x8002000c
means the initialized zero outputs were not a measured largest-free value. New
diagnostic output labels failed/unavailable queries `unknown`; no callback ABI
change. The separate allocation failure itself remains verified.

SDK build/flat-code checks pass unchanged3538-byte callback. New C validators
pass ASan/UBSan. Offline inspector verifies full target ELF hash and17 exact
trace instructions. Both downloaded pool reports pass independent ID/accounting
checks. Latest observer revision11, spaactive1, chest2/status2, native-eventwait1,
garmentcmd0/bytes0. No user chord injected. Full evidence/next steps are in
GPU_POOL_RESEARCH.md; live/static JSON archived with the AION2 fit assets.

## Verified resource post-wait context and successful8MiB native-pool round trip

Traced native sync0x15b0c10 from resource-pump callsite0x15bb8c2. It drains job
groups1090/ff8/f18/e20 and resets parents. Standalone mode25 temporarily wraps
that call, always forwarding sync before observing. Live602 calls: tid101655,
zero switches/overlap/bad contexts/nonempty jobs/unexpected parent refs. Counts
after wait are0,0,0,0; parent refs1,1,1. Original call/protection restored.

Standalone mode27 then ran an unused8MiB memory transaction at the same native
post-wait point: reserve via0x942f90; claim64 pool IDs with counter accounting;
sceKernelBatchMap2 maps64*128KiB with native protection0xd3/flags0x10; first/last
4KiB CPU patterns verify; batch unmap; return IDs/counter; release VA0x943090.
Actual result: status3 rc0 processed64 probe1 pages1360→1360 owned0 mapped0 VA0,
released0xb499f20000.600 calls again on tid101655 with all context checks clean.
No GPU commands referenced this allocation, so immediate unused-buffer release
did not require fabricating a native texture retirement/refcount record.

Independent mode24 audit confirms original sync target0x19b0c10 and free virtual
span starting0xb499f20000. Later free count1347 is ongoing gameplay streaming;
the within-transaction1360/1360 comparison proves no net page consumption.
Mode28 recovery reports no remaining journal. No garment bindings performed.

New diagnostic-only scratch: trace272 bytes/75 instructions at0x757ee00, state
0x757fc00; memory1228 bytes/269 instructions at0x757d640(after actual BSS end
0x757d605), state0x757fd00. Main callback revision11/3538 bytes unchanged.
Callsite page is execute-only4; stop/patch restores exact original protection,
uses torso.lock against watcher stop/resume races, and fsyncs a PID/start/hash
journal before installation. Mode26 handles trace recovery;28 retries owned
memory cleanup. Unknown/failed map/unmap preserves ownership, duplicate commands
cannot overwrite held allocations; code retained after detach for delayed calls.

SDK/three flat-code checks pass. Six actual trace-blob and ten actual pool-blob
emulation tests pass, including ABI, context, partial-map rollback and cleanup
failure/retry. Static inspector now verifies25 instructions and full ELF hash.
Full details: RESOURCE_POOL_TEST.md. Persistent owned upload storage and native
texture/material/draw/LOD attachment and GPU retirement remain outstanding.

## Actual garment upload verified across normal native resource updates

Built an address-free8MiB image with14 sections: seven fitted geometry/skin/sign
streams, five tiled/mipmapped red-material texture candidates and two metadata
documents. Used extent4300002 bytes. Source reports' SHA256/counts checked.
Image SHA256b787a7113ea4cb52144a6a6ae4538a32cf569f597e1789f2a217e127030bc84a;
FNV64825a3d44ae17acc7. Native parser validates exact size/header/table/payload,
every section hash, names, bounds, alignment and nonoverlap before allocation.

Added pool command3(retain unused mapping) and mode29 garment-upload-test;
mode30 recovers retained ownership. Backend1304 bytes/289 instructions, state
still240 bytes, previous reserved word now release-before count. Old1228-byte
backend migration is limited to exact known idle code and unpatched callsite.
Twelve compiled pool tests and six trace tests pass. Parser passes ASan/UBSan
including the actual image and malformed content/offset/name/hash cases.

Actual console result PID104:64 pages mapped at0xb499f20000; claim1377→1313.
All8MiB transferred in16KiB chunks with immediate byte comparison. Completed
image held2seconds, then all8MiB re-read/compared. Upload/hold/reverification
window spans153 normal resource updates(counters6→159), not a claim that the
last byte itself had aged153 updates. No overlaps/thread/context anomalies.
Release1368→1432(+64), owned0/mapped0/address0. Recovery finds no journal.
Independent pool audit confirms original sync target and restored free span.

Archived native-upload.{bin,json}, native-upload-live.json and
native-gpu-pool-after-upload.json with fit assets. Native data-upload FNV matches
host package. Upload was not connected to any texture/material/draw. The owned
mapping was fully released; actual garment still not visible. Main callback
remains revision11/3538 bytes, no hotkey injected or installed menu changed.
Details/reproduction: GARMENT_UPLOAD.md. Next: native texture/material instances
and draw/LOD binding with appropriate retirement once GPU commands use storage.

## Native material registration/external textures and relocated private SRDs

Resolved SFx+b8/SShader+30 arrays as texture-parameter hashes and32-byte texture
records. A record's+0x10 nonzero external-object branch in0x15b0790 reads its
SRD at object+0x18 and packed format/classification+0x40. File-key branch instead
rebinds+8 through the global texture pool. Thus a private+8 pointer alone would
be overwritten. Material register0x15b0790 assigns SShader+0x88 banked handle;
unregister0x15b0d10 clears/returns it. Neither was called by these tools yet.
Independent clone must not reuse donor's+0x88 handle or texture-reference table.

Resolved script enum0x1251's24 names via relative32 table0x1b9154c: HSV/sweat/
skin/wrinkle/UV/masked-wipe gameplay controls, not arbitrary texture upload.
Static inspector validates full ELF hash and20 material/streaming instructions;
reports in native-material-contracts.json. Flag+0x5b bit0 is set before async
loading and cleared on completion, not an established persistent-residency pin.

Read-only mode31 resolves cached keys0x819602aa335ec59a/5a4/59d by native hash
lookup to slots25680/25688/25682.46158 total slots; descriptor addresses match
older capture, metadata keys match. SRDs remain1024x1024/full mip range while
metadata resident-mip field is4. No cache descriptors or metadata modified.

Added optional16-section descriptor upload image with five native SRD templates
and fixups. C relocation checks whole plan first, changes only address words,
updates all hashes and revalidates. Mode32 uploads/compares all8MiB twice; an
independent Python reconstruction decodes descriptor fields and matches the full
relocated-image FNV. Source SHA256044bfa621bc8753a1fe61283a6b8128db34a5329d4287a6916102fa18aaa2585.
Source FNV654ad8aea3a9118f; successful runtime FNV132a6aa57ddcd09f.

Initial test verified image but old cleanup equality guard retained64 IDs after
unmapping; matching recovery released them. Traced deferred retirement budget
credit0x15ad9bb versus later free-ID return0x15bc064: budget+0x6f0 is independent
of free-IDcount+0xae8 during streaming. Revised1340-byte/292-instruction native
component preserves both counters' exact deltas with bounds/duplicate-ID guards.
Fifteen compiled tests pass, including3 new deferred-accounting regressions.

Corrected live run:16 sections verified twice over153-update window; claim
1362→1298, release1369→1433, owned0/mapped0/address0. Five SRDs point to imported
BC1/BC5/BC4 maps with dimensions/swizzle/mips/selectors preserved. Recovery finds
no journal; independent audit confirms original callback and restored free VA.
Descriptor relocation/refusal tests pass ASan/UBSan; SDK/flat-code checks pass.
Main callback unchanged revision11/3538 bytes. No native material registration,
cache publication or draw binding performed; garment still not visible.
Full details and archived evidence: MATERIAL_TEXTURE_INTEGRATION.md.

## Independent native material registration: successful real-console round trip

Implemented mode33 material-test and34 material-recover. Current adult source
resolved afresh through model schema/group321; source SShader0x3da and SFx0x3d7,
nine wildcard texture parameters/reference entries validated. Private fixture
at owned mapping+0x600000 contains a cloned SShader with independent identity/
invalid initial handle, private texture/reference arrays, and five copied-prefix
external records with inline private SRDs/validated format/classification. Three
primary texture slots use external objects; six file-backed donor details remain
in this unused registration fixture. This is not a texture-destructor/GPU test.

Native post-wait command4 rechecks source generation and an existing empty bank
slot, calls register0x15b0790, verifies its own banked handle/private references
and external SRD pointers, then calls unregister0x15b0d10 and checks slot clear,
native invalid handle and exact free-count restoration. No bank refill/table
grow is allowed for this test. Command5 recovers matching material ownership;
generic mapping cleanup refuses while a material remains registered. Cleanup
does not depend on the old hero once slot ownership is established.

Actual PID104 result: private shader0xb49a520000, source0x807c3aa2e0,
FX0x80268beb60. Independent handle0x6f2d vs donor0x6692; bank1 free4316→4316,
status3 verified1 registered0. Source shader0xb0 bytes and five external records
unchanged. Physical claim1542→1478, release1364→1428; owned0/mapped0/address0.
Original callback restored; recovery finds no journal; independent inventory
confirms original sync target/free virtual span. No actor shader replacement or
draw binding was invoked, and the imported garment is still not visible.

Native component2391 bytes/526 instructions fits2496-byte slot; state336 bytes
after appended96-byte material data. Known idle1340-byte migration hash checked,
including zero extension bytes and no ownership/session. Main callback unchanged
revision11/3538 bytes. Full SDK/flat-code checks pass. Five tests execute actual
native register/unregister instructions under Unicorn with mocked sync/bank and
kernel dependencies; test failed unregister protects mapping and matching cleanup
works even after hero changes. All15 pool tests also pass with new ABI.

Archived native-material-test-live.json, native-material-test-audit.json and
native-gpu-pool-after-material.json. Full scope/reproduction/remaining actor and
draw/LOD/GPU retirement work: MATERIAL_REGISTRATION_TEST.md.

## Actor binding attempt crashed PID104; live path disabled

Read-only mode35 resolved current actor/mgr from model source and observed16552
per-mesh entries,11 donor-pointer matches, no current overrides. All ten FX
callbacks target image0x13d9a20(single ret). Corrected full replacement ABI:
0x142c4d0(hero,sourceShaderPointer,replacementShaderPointer), not source hash.
Types0x126/0x1ad are CParticleMesh/CChainLink. Initial cache preflight refused
mesh-index4282 into a76-group render cache; native metadata bit2 selects the
deferred0x15b45a0 publication branch, so direct-cache assumptions were removed.

Mode36 then published a same-callback apply/restore actor request using a held
private material and mapping. It did not complete; PID104 disappeared and the
user confirmed a game crash. Last output was actor "native apply/restore"
incomplete, then resource "owned garment upload" incomplete. No successful
actor-binding result was recorded and no fault RIP/core dump is available.
The crash could occur in the request guard or native call path; exact cause
is unresolved. Offline tests did not validate real renderer publication,
full component/node traversal or this actor operation's frame-phase contract.

Preserved failed source/blobs/ELFs in actor-binding-crash/failed-build.tgz,
old80-byte session(PID104, pool2446 bytes, actor1535 bytes), and watcher log.
Archive SHA256c83d82d5877142c90ee3a8a887239b07767b1329a8a3ae6ed85009a735b59e8c.
Archived old journal locally and as console resource-trace-session.pid104-crashed.bin,
readback-matched both copies, then removed only stale active filename. No
old-process pointer restoration applied to relaunched PID306.

Hard-disabled modes36/37 before process lookup/memory operations; also disabled
actor staging/commands/cleanup/fixture host helpers. Rebuilt and verified the
disabled payload prints refusal without changing game memory. New PID306 source
watcher detected/armed normal revision11 controls; observer mode3/status1,
no pending commands. Read-only pool audit confirms original sync target0x19b0c10
and original callsite. No live actor experiment was retried after the crash.
Details, evidence scope and unresolved boundaries: ACTOR_BINDING_FAILURE.md.
