"""Index reflected object headers for selected types in a snapshot.

A surviving header does not prove continued object identity; memory can be
reused. Definitions and owner links require independent checks.
"""
import argparse
import json
from pathlib import Path
import struct

import numpy as np

from compare import read_snapshot
from elf_types import Types
from roots import lookup


def vtables(image, kinds):
    result = {}
    for slot, function in image.relative.items():
        if not 0 <= function < 0x17e8d0c:
            continue
        raw = image.read(function, 6)
        if raw[0] != 0xb8 or raw[5] != 0xc3:
            continue
        kind = struct.unpack_from("<I", raw, 1)[0]
        if kind in kinds:
            candidate = slot - 0x28
            try:
                resolved, name = image.vtable_type(candidate)
            except (KeyError, ValueError):
                continue
            if resolved == kind:
                result[candidate] = (kind, name)
    return result


def scan(blocks, base, table, comparison=None):
    objects = []
    runtime = {address + base: value for address, value in table.items()}
    keys = np.array(list(runtime), dtype="<u8")
    for address, data in blocks.items():
        words = np.frombuffer(data, dtype="<u8", count=len(data) // 8)
        for index in np.flatnonzero(np.isin(words, keys)):
            at = address + int(index) * 8
            raw = lookup(blocks, at, 0x100)
            if raw is None or raw[12:16] != bytes.fromhex("96addfbe"):
                continue
            kind, name = runtime[struct.unpack_from("<Q", raw)[0]]
            after = lookup(comparison, at, 0x100) if comparison is not None else None
            survives = bool(after and after[:8] == raw[:8] and after[12:16] == raw[12:16])
            objects.append({"address": hex(at), "kind": hex(kind), "name": name,
                            "same_header_in_comparison": survives,
                            "fields": {hex(off): hex(struct.unpack_from("<Q", raw, off)[0])
                                       for off in (0x30, 0x38, 0x40, 0x48, 0x90, 0x98, 0xf8)}})
    return objects


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    parser.add_argument("snapshot", type=Path)
    parser.add_argument("--compare", type=Path)
    parser.add_argument("--kind", type=lambda x: int(x, 0), action="append", required=True)
    parser.add_argument("--new-only", action="store_true")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--limit", type=int, default=30)
    args = parser.parse_args()
    identity, _, blocks = read_snapshot(args.snapshot)
    comparison = None
    if args.compare:
        other, _, comparison = read_snapshot(args.compare)
        if identity != other:
            parser.error("comparison must belong to the same process")
    image = Types(args.elf)
    result = scan(blocks, identity[1], vtables(image, set(args.kind)), comparison)
    counts = {}
    for obj in result:
        counts[obj["name"]] = counts.get(obj["name"], 0) + 1
    if args.new_only:
        result = [obj for obj in result if not obj["same_header_in_comparison"]]
    report = {"pid": identity[0], "counts_before_header_filter": counts, "selected": result}
    if args.output:
        args.output.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({**report, "selected": result[:max(0, args.limit)]}, indent=2))
