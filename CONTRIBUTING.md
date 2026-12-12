# Contributing

Thanks for helping. This is a personal research and fan project, so please keep it non-commercial and don't share outfit data you don't have the rights to.

## Reporting a problem

Open an issue with the **Bug report** template and attach the logs from the console:

- `/data/yotei-outfit/watcher.log`, as `log.txt` (manager plus outfit program output)
- `/data/yotei-outfit/manager-child.log`, as `manager-child.txt` (last outfit program)

See "Logs and reporting issues" in the README for how to download them.

## Development setup

```sh
python3 -m venv .venv && .venv/bin/pip install -r requirements.txt
scripts/build.sh                      # builds dist/console/
PS5=<ps5-ip> scripts/deploy.sh        # uploads and restarts the manager
```

You need LLVM `clang`, `ld.lld` and `llvm-objcopy`. The PS5 payload SDK is vendored in `toolchain/`.

## Rules that keep the game stable

- **Build everything in one run.** The manager and every outfit's `setup`/`equip`/`detach` payloads must come from the same source. The equip payloads check the hook bytes the manager put into the game.
- **The in-game hooks have fixed size limits.** These are checked by `validate_control_hook.py` (for example, the control hook is limited to 0xe00 bytes). They sit in a small scratch area after the game's own data, and there is no room to grow them.
- **Never write to game memory you don't own.** Large outfits write only into the borrowed spa-clothing block, behind `donor_guard_ok()`. Keep that guard in front of any new write path.
- **Writes larger than a page must be page-chunked** (`slot_wr`). A single large unaligned write corrupts page tails.
- **Keep per-tick work small.** The physics loop runs at about 60 Hz from the payload, and every kernel read or write costs game frame time. Write only the vertices that moved.
- **Keep the logs.** Log state changes with the `MANAGER`/`CHILD` prefixes so bug reports can be read without a debugger.
- **Test on the console before you open a pull request,** and say which outfit and scene you tested in.

## Adding an outfit

1. Put the source model in `assets/<name>/source/`, with its license file.
2. Generate the outfit data with one of the `native/tools/prepare_outfit_*.py` generators. Use `--extra` for outfits over about 4,600 vertices.
3. Add `outfits/<id>/outfit.txt`: `name`, `desc`, `kind=garment`, `chest`, `order`, `hide=` the body groups to hide, and `show=321` for borrowed-memory outfits. Add a `preview.jpg` too.
4. Add a line to `OUTFITS` in `scripts/build.sh` with the generator's `packet fnv64`.
5. Credit the model's author in the README.

## Pull requests

- One topic per pull request, with a short description and what you tested in game.
- Python: keep the generators runnable with the packages listed above.
- C: the build uses `-Wall -Wextra -Werror`, so it must compile clean.
