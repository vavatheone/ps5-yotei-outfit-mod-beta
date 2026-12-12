"""Prepare a same-session mesh-bitfield delta from outside/inside snapshots.

This produces research input only; it does not write into the console process.
"""
import argparse
from pathlib import Path
import struct

from compare import read_snapshot
from roots import lookup

HEADER = struct.Struct("<8sIIQQQQIIII")
ENTRY = struct.Struct("<IIQ160s160s")


def prepare(before, after, hero):
    identity, _, outside = read_snapshot(before)
    other, _, inside = read_snapshot(after)
    if identity != other:
        raise ValueError("mesh sources must belong to the same PID and runtime base")
    roots = []
    for blocks in (outside, inside):
        pointer = lookup(blocks, hero + 0x480, 8)
        if pointer is None:
            raise ValueError("hero mesh-set pointer is not captured")
        mesh = struct.unpack("<Q", pointer)[0]
        data = lookup(blocks, mesh, 0x40)
        if data is None or struct.unpack_from("<Q", data)[0] != hero:
            raise ValueError("mesh-set owner is not the selected hero")
        roots.append((mesh, struct.unpack_from("<Q", data, 8)[0], struct.unpack_from("<I", data, 16)[0]))
    if roots[0] != roots[1]:
        raise ValueError("mesh identity/metadata/count changed across source states")
    entries = []
    counts = []
    for offset in (0x518, 0x530):
        rows = []
        for blocks in (outside, inside):
            data = lookup(blocks, hero + offset, 24)
            if data is None:
                raise ValueError("bitfield descriptor is not captured")
            bits, _, pointer, flags, _ = struct.unpack("<IIQII", data)
            size = ((bits + 63) // 64) * 8
            if bits != 1224 or size != 160 or flags != 5:
                raise ValueError("bitfield layout differs from the inspected session")
            raw = lookup(blocks, pointer, size)
            if raw is None:
                raise ValueError("bitfield data is not captured")
            rows.append((bits, pointer, raw))
        if rows[0][:2] != rows[1][:2]:
            raise ValueError("bitfield storage changed across source states")
        old, new = rows[0][2], rows[1][2]
        changed = sum((a ^ b).bit_count() for a, b in zip(old, new))
        if not 0 < changed <= 128:
            raise ValueError("unexpectedly empty or broad bitfield delta")
        if old[153:] != new[153:]:
            raise ValueError("source delta touches padding beyond the declared bit count")
        entries.append(ENTRY.pack(offset, 0, rows[0][1], old, new))
        counts.append((hex(offset), changed))
    mesh, info, nodes = roots[0]
    header = HEADER.pack(b"YOMASK01", 1, identity[0], identity[1], hero, mesh, info, nodes, 1224, 160, 2)
    return header + b"".join(entries), counts


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--hero", type=lambda x: int(x, 0), required=True)
    args = parser.parse_args()
    data, counts = prepare(args.before, args.after, args.hero)
    args.output.write_bytes(data)
    print(f"Prepared {len(data)}-byte same-session source; changed bits by field: {counts}")
