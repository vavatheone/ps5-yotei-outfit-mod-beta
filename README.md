# yotei-outfit-mod

![Outfit manager on the PS5](docs/images/manager.jpg)

Custom outfits for Atsu in **Ghost of Yōtei** (PPSA26344 v02.002.000) on a jailbroken PS5. It's a personal, non-commercial fan project and research code.

A resident payload (the **outfit manager**) hooks the running game. It switches Atsu to her spa (base) look, hides the body parts an outfit covers, and draws an imported garment through the game's own mesh, material and skinning records. Cloth physics runs from the payload (skirt and hem springs, chest jiggle).

Nothing is installed permanently. Everything lives in game memory and is undone when the outfit comes off or the game restarts.

## Outfits

| id | name | vertices | memory |
|---|---|---|---|
| `naked` | Naked | Atsu's own body | none |
| `red-aion2` | AION2 Red | 4,206 | 8 MB private pool |
| `ada-lunar-qipao` | Ada Lunar Qipao | 6,380 (full source) | 8 MB private pool |
| `ada-re4-hd` | Ada RE4 | 26,325 | borrowed game memory |

### Memory layouts

`red-aion2` and `ada-lunar-qipao` keep their vertex streams, textures, physics ring buffers and (where enabled) body-jiggle buffers in the owned 8 MB native-pool mapping. The qipao uses `OUTFIT_COMBO_POOL=1`: streams at pool offset `0x500000` and the six physics ring buffers in the free tail `0x5b1000..0x600000`. Neither outfit depends on game-streamed memory.

`ada-re4-hd` is too large for all of its data to fit the 8 MB pool. Its static vertex streams live in two private-pool regions (`OUTFIT_COMBO_SPLIT=1`: positions at `0x41a000`, the other attributes at `0x500000`), and only its physics ring buffers live in the spa clothing group's streamed geometry block (model group 321, about 3.8 MB of the game's own memory):

- The game loads that block while the group is shown (`show=321` in `outfit.txt`) and unloads it on its own when the spa look ends.
- The draw filter excludes every native draw from that block while an outfit is worn.
- A guard stops all writes into the block if the group is hidden, its records move, or its pages change.
- Every physics tick rewrites the whole ring buffer before pointing the six LOD records at it, so an in-place native re-stream is repaired before the next draw.
- Code: `native/yotei-outfit/donor_arena.inc`, `OUTFIT_COMBO_EXTRA=1` and `OUTFIT_COMBO_SPLIT=1`.

### Reliability watchdog

The equip program checks every ~100 ms that the garment is still published:

- group 321 is still shown (the group is toggled back on, or the manager re-applies),
- the six mesh slots still point at the imported records,
- the actor shader bindings and renderer material cache still use the private material,
- for `ada-re4-hd`, the borrowed arena is still mapped/owned and all six donor LOD records still match (its static streams are private, and the physics ring is rewritten in full every tick).

If a check fails, the equip program restores what it safely can, exits, and the manager starts a fresh replay (with a short cooldown if removals keep happening).

## On the console

1. Jailbreak, with an FTP server on port 2121 and an ELF loader on 9021 (for example etaHEN).
2. Start the game and load a save.
3. Send the manager: `nc <ps5-ip> 9021 < dist/console/yotei-outfit.elf`, or use `scripts/deploy.sh`.
4. Controls:
   - **R3 + D-pad Left:** turn the outfit on or off.
   - **R3 + L1:** open the outfit page in the PS5 browser.
   - From a computer: `http://<ps5-ip>:8174`.

The manager keeps its settings in `/data/yotei-outfit/manager.cfg`, and each outfit in `/data/yotei-outfit/outfits/<id>/`. Each outfit folder holds:
- `outfit.txt` and `preview.jpg`
- `native-private-mesh.bin`
- the `setup.elf`, `equip.elf` and `detach.elf` payloads

## Building

Requirements: macOS or Linux, LLVM `clang`, `ld.lld` and `llvm-objcopy` (Homebrew `llvm` + `lld`), and Python 3.

```sh
scripts/build.sh                      # -> dist/console/ (manager + every outfit)
PS5=<PS-IP> scripts/deploy.sh   # upload and (re)start the manager
```

- The PS5 payload SDK is vendored in `toolchain/ps5-payload-sdk`. To use another copy, set `PS5_PAYLOAD_SDK`.
- Every outfit payload must be built in the same run as the manager. The equip payloads verify the hook bytes the manager installed in the game.

## Making outfit data (generators)

The generators need these Python packages:

```sh
python3 -m venv .venv && .venv/bin/pip install -r requirements.txt
```

| outfit | command |
|---|---|
| Ada RE4 | `.venv/bin/python native/tools/prepare_outfit_re4.py assets/ada/re4/source/scene.gltf --out assets/ada/re4/out --pool-split --budget 10500,3200,9000 --acc-budget 1800,1400,900,1200 --hem-skirt --hem-swing 0.8 --bust-scale 0.72` |
| Lunar Qipao | `.venv/bin/python native/tools/prepare_outfit_dress.py assets/ada/lunar-qipao/source/scene.gltf --out assets/ada/lunar-qipao/out --pool --target-verts 20000 --darken 0.68,0.0,0.96,0.40 --seam-strip 0.335,0.0,0.40,0.90 --body-parts assets/aion2/star-of-the-stage-female/atsu-fit-chest2/atsu-body-parts.npz` |
| AION2 Red | `.venv/bin/python native/tools/prepare_outfit_combo.py` |

Each generator prints a `packet fnv64=...`. Put that value in `scripts/build.sh` as the outfit's hash, then rebuild.

## Layout

```
native/yotei-outfit/   payload sources: hooks, manager, equip/physics, build-control.sh, manager-ui/
native/tools/          outfit generators (glTF -> Yōtei vertex streams, textures, physics)
assets/ada/            Sketchfab source models + generated outfit data (out/)
assets/aion2/          AION2 source pieces + Atsu fit data (body, neck, skeleton fit)
outfits/<id>/          outfit.txt + preview.jpg per outfit
console-data/          chest-size packages and the garment upload image the manager uses
toolchain/             PS5 payload SDK, skeleton report, chest-size capture
docs/research/         research notes written during development
scripts/               build.sh, deploy.sh
```

## Logs and reporting issues

The manager and the outfit programs log everything they do. The logs are on the console, under `/data/yotei-outfit/`:

| file | what it contains |
|---|---|
| `/data/yotei-outfit/watcher.log` | Manager log: every state change (`MANAGER ...`), plus the outfit programs' output (`CHILD ...`). **This is the one to attach.** |
| `/data/yotei-outfit/manager-child.log` | Full output of the last outfit program (`setup.elf`, `equip.elf` or `detach.elf`). |
| `/data/yotei-outfit/manager.cfg` | Current settings (selected outfit, chest size, auto re-apply). |

To download them, use any FTP client on port 2121, for example:

```sh
curl -s ftp://<ps5-ip>:2121/data/yotei-outfit/watcher.log -o log.txt
curl -s ftp://<ps5-ip>:2121/data/yotei-outfit/manager-child.log -o manager-child.txt
```

**If you have a problem, please open an issue** and attach:

1. `log.txt` (the `watcher.log` above), downloaded right after the problem happened
2. `manager-child.txt`, if an outfit failed to go on or come off
3. which outfit, what you did (cutscene, fast travel, respawn…), and a screenshot if it's visual
4. your firmware version and the game version (Ghost of Yōtei v02.002.000 is the one tested)

The issue template (`.github/ISSUE_TEMPLATE/bug_report.md`) asks for exactly this.

## Use of AI

This project was built with help from AI coding assistants. They were used for:

- reverse-engineering support: reading disassembly and memory dumps, and drafting the notes in `docs/research/`
- writing and refactoring payload code (hooks, manager, equip/physics) and the Python outfit generators code.
- build scripts, the manager web UI, and documentation, including this README

Every change was reviewed by a person, then built and tested on a real PS5 running the game. AI output can still be wrong. If something looks off, check it against the logs and the research notes, and please open an issue.

## Contributing

See `CONTRIBUTING.md`.

## Known limits

- Each outfit switch permanently uses 6 internal mesh handles; a game session starts with about 1,000. Restarting the game resets them.
- One borrowed block holds at most 28,672 vertices (physics ring layout); `ada-lunar-qipao` uses the private-pool layout (25,600 vertices max).
- The game's dirt and wetness effect is drawn over the garment's texture layout.

## Credits and licenses

- **Code:** GPL-3.0-or-later (see `LICENSE`). The payload links the PS5 payload SDK, which is GPL-3.0.
- **Ada Wong (RE4)** – This work is based on "Ada Wong (RE4)" (https://sketchfab.com/3d-models/ada-wong-re4-41e26c3369b343869f1f313d88e07aa0) by Boombeing!? (https://sketchfab.com/Clockman97) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/). Original files and license in `assets/ada/re4/source/`.
- **Ada Wong – Lunar Qipao (Resident Evil 4)** – This work is based on "Ada Wong - Lunar Qipao (Resident Evil 4)" (https://sketchfab.com/3d-models/ada-wong-lunar-qipao-resident-evil-4-605b1e109e6349128e927fa1d28c47ad) by aVe-susel (https://sketchfab.com/aVe-susel) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/). Original files and license in `assets/ada/lunar-qipao/source/`.
  - **Changes made** (both models): re-posed from T-pose to Atsu's pose, refitted and reskinned to Atsu's body and skeleton, partly decimated (Ada RE4), bust and hem reshaped, textures re-packed into one atlas with generated normal/gloss maps, and converted to the game's vertex format. The modified data is in each `out/` folder.
  - The CC-BY license covers the model authors' work. The characters themselves (Ada Wong, Resident Evil) are © CAPCOM.
- **AION2** garment pieces (`assets/aion2/`) are extracted from the AION2 game and remain the property of their owner (NCSOFT). They are kept here for personal use only and aren't covered by this repository's license.
- **Ghost of Yōtei** is © Sony Interactive Entertainment / Sucker Punch Productions. This project contains no game code or game files. The captures in `toolchain/` are measurements of Atsu's skeleton and chest made from memory.
