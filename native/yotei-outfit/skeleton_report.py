"""Join captured joint names, bind transforms and validated parent relationships.

Offline only. Reads the reference's parent stream, not similarly sized adjacent
runtime arrays. Every joint needs an unambiguous parent and an acyclic ancestry.
"""
import argparse
import bisect
import json
import math
from pathlib import Path
import struct

from compare import read_snapshot


def covered_bytes(blocks, address, size):
    """Read across adjacent captured pages; never fill unreadable gaps."""
    if size < 0:
        raise ValueError("negative read size")
    starts = sorted(blocks)
    result = bytearray()
    while len(result) < size:
        cursor = address + len(result)
        index = bisect.bisect_right(starts, cursor) - 1
        if index < 0:
            raise ValueError(f"uncaptured memory at {cursor:#x}")
        start = starts[index]
        offset = cursor - start
        chunk = blocks[start][offset:offset + size - len(result)]
        if not chunk:
            raise ValueError(f"uncaptured memory at {cursor:#x}")
        result.extend(chunk)
    return bytes(result)


def parse_parents(raw, count):
    if not 0 < count <= 4096 or len(raw) % 4:
        raise ValueError("unsupported joint count or parent stream size")
    parents = {}
    for index, flags in struct.iter_unpack("<HH", raw):
        if index >= count:
            raise ValueError(f"parent stream joint {index} outside skeleton")
        parent = flags & 0x7fff
        parent = -1 if parent == 0x7fff else parent
        if parent >= count or parents.get(index, parent) != parent:
            raise ValueError(f"invalid or conflicting parent for joint {index}")
        parents[index] = parent
    if len(parents) != count:
        raise ValueError("incomplete parent coverage")
    for start in range(count):
        seen = set()
        cursor = start
        while cursor != -1:
            if cursor in seen:
                raise ValueError(f"cycle in ancestry of joint {start}")
            seen.add(cursor)
            cursor = parents[cursor]
    return [parents[index] for index in range(count)]


def build_report(names, pose_identity, pose_blocks, hierarchy_identity, hierarchy_blocks,
                 transforms, hierarchy, hierarchy_end):
    expected = (names["pid"], int(names["base"], 0))
    if pose_identity != expected or hierarchy_identity != expected:
        raise ValueError("all inputs must belong to the same process/base")
    count = names["joint_count"]
    if len(names["joints"]) != count or [row["index"] for row in names["joints"]] != list(range(count)):
        raise ValueError("joint-name report indices do not match count")
    if not 0 < hierarchy_end - hierarchy <= 4096 * 4 * 8:
        raise ValueError("unsupported parent stream bounds")
    parents = parse_parents(covered_bytes(hierarchy_blocks, hierarchy, hierarchy_end - hierarchy), count)
    raw = covered_bytes(pose_blocks, transforms, count * 48)
    rows = []
    for index, row in enumerate(names["joints"]):
        values = struct.unpack_from("<12f", raw, index * 48)
        if not all(math.isfinite(value) for value in values):
            raise ValueError(f"nonfinite bind transform for joint {index}")
        rows.append({**row, "parent": parents[index],
                     "children": [child for child, parent in enumerate(parents) if parent == index],
                     "bind_rotation_xyzw": values[:4], "bind_translation_xyzw": values[4:8],
                     "bind_scale_xyzw": values[8:]})
    return {"pid": expected[0], "base": names["base"], "joint_count": count,
            "parent_stream_records": (hierarchy_end - hierarchy) // 4,
            "roots": [index for index, parent in enumerate(parents) if parent == -1],
            "joints": rows,
            "note": "Bind/reference transforms, not active animation or proven skin influences. No writes."}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("names", type=Path)
    parser.add_argument("pose_snapshot", type=Path)
    parser.add_argument("hierarchy_snapshot", type=Path)
    for argument in ("transforms", "hierarchy", "hierarchy-end"):
        parser.add_argument("--" + argument, required=True, type=lambda value: int(value, 0))
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    names = json.loads(args.names.read_text())
    pose_id, _, pose = read_snapshot(args.pose_snapshot)
    hierarchy_id, _, hierarchy = read_snapshot(args.hierarchy_snapshot)
    report = build_report(names, pose_id, pose, hierarchy_id, hierarchy,
                          args.transforms, args.hierarchy, args.hierarchy_end)
    args.output.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({key: value for key, value in report.items() if key != "joints"}, indent=2))
