"""Bounded-memory, dual-repeat comparison for large arena snapshots (requires NumPy).

Ranks small scalar changes in low-change blocks; rankings are research heuristics,
not verified armour fields. All inputs must have identical snapshot record layouts.
"""
import argparse
from contextlib import ExitStack
import heapq
import json
from pathlib import Path

import numpy as np

from compare import HEADER, RECORD


def read_header(stream):
    raw = stream.read(HEADER.size)
    if len(raw) != HEADER.size:
        raise ValueError("incomplete snapshot header")
    magic, version, pid, base, _ = HEADER.unpack(raw)
    if magic != b"YOUTFIT1" or version != 1:
        raise ValueError("unsupported snapshot format")
    return pid, base


def read_record(stream):
    raw = stream.read(RECORD.size)
    if not raw:
        return None
    if len(raw) != RECORD.size:
        raise ValueError("incomplete snapshot record")
    address, size, rc = RECORD.unpack(raw)
    if not 0 < size <= 0x10000:
        raise ValueError("invalid snapshot record size")
    data = stream.read(size) if rc == 0 else None
    if data is not None and len(data) != size:
        raise ValueError("truncated snapshot record data")
    return address, size, data


def stable_changes(original, original_repeat, alternate, alternate_repeat, returned=None):
    changed = original != alternate
    first_stable = changed & (original == original_repeat)
    both_stable = first_stable & (alternate == alternate_repeat)
    if returned is not None:
        both_stable &= original == returned
    return changed, first_stable, both_stable


def analyze(paths, limit=100):
    totals = dict(compared_bytes=0, changed_words=0, original_stable_changes=0,
                  both_stable_changes=0, small_scalar_changes=0, skipped_records=0)
    top = []
    with ExitStack() as stack:
        streams = [stack.enter_context(path.open("rb")) for path in paths]
        identities = [read_header(stream) for stream in streams]
        if len(set(identities)) != 1:
            raise ValueError("captures must belong to the same PID and runtime base")
        previous_end = None
        while True:
            records = [read_record(stream) for stream in streams]
            if all(record is None for record in records):
                break
            if any(record is None for record in records):
                raise ValueError("capture record counts differ")
            layouts = {(record[0], record[1]) for record in records}
            if len(layouts) != 1:
                raise ValueError("capture record layouts differ; address matching is required")
            address, size = records[0][:2]
            if previous_end is not None and address < previous_end:
                raise ValueError("snapshot records overlap or are out of order")
            previous_end = address + size
            if any(record[2] is None for record in records):
                totals["skipped_records"] += 1
                continue
            arrays = [np.frombuffer(record[2], dtype="<u4", count=size // 4) for record in records]
            changed, first_stable, both_stable = stable_changes(*arrays)
            count = int(np.count_nonzero(both_stable))
            totals["compared_bytes"] += size
            totals["changed_words"] += int(np.count_nonzero(changed))
            totals["original_stable_changes"] += int(np.count_nonzero(first_stable))
            totals["both_stable_changes"] += count
            small = both_stable & (arrays[0] <= 255) & (arrays[2] <= 255)
            totals["small_scalar_changes"] += int(np.count_nonzero(small))
            # Keep at most limit candidates per block and globally; never build a
            # Python object for every changed word in a multi-hundred-MiB arena.
            indices = np.flatnonzero(small)[:limit]
            top.extend((count, address + int(index) * 4, int(arrays[0][index]), int(arrays[2][index]))
                       for index in indices)
            top = heapq.nsmallest(limit, top)
    return {"pid": identities[0][0], "base": hex(identities[0][1]), "totals": totals,
            "ranked_small_scalars": [{"stable_changes_in_block": n, "address": hex(a),
                                       "original": old, "alternate": new}
                                      for n, a, old, new in top]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("original", "original_repeat", "alternate", "alternate_repeat"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--returned", type=Path)
    parser.add_argument("--limit", type=int, default=100)
    parser.add_argument("--json-output", type=Path)
    args = parser.parse_args()
    if args.limit < 1:
        parser.error("--limit must be positive")
    paths = [args.original, args.original_repeat, args.alternate, args.alternate_repeat]
    if args.returned:
        paths.append(args.returned)
    try:
        result = analyze(paths, args.limit)
        if args.json_output:
            args.json_output.write_text(json.dumps(result, indent=2) + "\n")
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
