"""Propose bounded read-only heap pages near reversible scene-state changes.

These are pointer-following leads, not appearance controls. The broad snapshots
capture only the beginning of each CPU heap; this finds stable referenced objects
outside that sampled coverage.
"""
import argparse
import bisect
import json
import struct
from pathlib import Path

from compare import read_snapshot, compare

indexes = {}

def lookup(blocks, address, size):
    starts = indexes.get(id(blocks))
    if starts is None:
        starts = indexes[id(blocks)] = sorted(blocks)
    index = bisect.bisect_right(starts, address) - 1
    if index < 0:
        return None
    block = starts[index]
    data = blocks[block]
    if address - block + size > len(data):
        return None
    return data[address - block:address - block + size]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--limit", type=int, default=128)
    args = parser.parse_args()
    snapshots = [read_snapshot(args.directory / f"capture-{i:04d}" / "memory.snap") for i in range(1, 5)]
    if len({snapshot[0] for snapshot in snapshots}) != 1:
        parser.error("all four snapshots must belong to one game process")
    normal, repeat, spring, returned = [snapshot[2] for snapshot in snapshots]
    _, _, candidates = compare(normal, spring, repeat, returned)
    roots = {}
    for changed_in_block, address, before, after in candidates:
        if address >= 0x8000000000 or changed_in_block > 64 or before > 255 or after > 255:
            continue
        for at in range((address - 128) & ~7, (address + 128) & ~7, 8):
            values = [lookup(blocks, at, 8) for blocks in (normal, repeat, spring, returned)]
            if None in values or len(set(values)) != 1:
                continue
            pointer = struct.unpack("<Q", values[0])[0]
            if not 0x8000000000 <= pointer < 0x9000000000 or lookup(returned, pointer, 64) is not None:
                continue
            entry = roots.setdefault(pointer, {"pointer": hex(pointer), "references": set(), "near_changes": set()})
            entry["references"].add(at)
            entry["near_changes"].add(address)
    ordered = sorted(roots.values(), key=lambda x: (-len(x["near_changes"]), -len(x["references"]), int(x["pointer"], 16)))
    args.out.mkdir(parents=True, exist_ok=True)
    selected = ordered[:max(0, args.limit)]
    pages = sorted({int(x["pointer"], 16) & ~0x3fff for x in selected})
    for entry in selected:
        entry["references"] = [hex(x) for x in sorted(entry["references"])]
        entry["near_changes"] = [hex(x) for x in sorted(entry["near_changes"])]
    (args.out / "root-leads.json").write_text(json.dumps({"pid": snapshots[0][0][0], "base": hex(snapshots[0][0][1]),
        "candidate_words": len(candidates), "roots": selected}, indent=2) + "\n")
    (args.out / "targets.txt").write_text("".join(f"{page:#x}\n" for page in pages))
    print(f"Reversible candidates={len(candidates)}; unseen stable CPU object pointers={len(roots)}")
    print(f"Selected {len(selected)} roots across {len(pages)} 16-KiB pages; evidence saved under {args.out}")
    for entry in selected[:12]:
        print(entry["pointer"], "near", ",".join(entry["near_changes"]), "from", ",".join(entry["references"]))


if __name__ == "__main__":
    main()
