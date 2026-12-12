"""Verify native joint method descriptors in PPSA26344 v02.002.000's ELF.

A method's display name is at descriptor+0x58, NOT the start of its descriptor.
Checking its lowercase-name hash avoids accidentally assigning the next method's
handler. These are script entry points, not generally callable game-thread APIs.
"""
import argparse
import json
from pathlib import Path
import struct

from elf_types import Types
from joint_names import name_id


METHOD_NAMES = {
    0x1d88648: "GET_JOINT_POSITION",
    0x1d886b8: "GET_JOINT_ROTATION",
    0x1d88728: "GET_JOINT_SCALE",
    0x1d88798: "GET_JOINT_MATRIX",
    0x1d88808: "SET_JOINT_POSITION",
    0x1d88878: "SET_JOINT_ROTATION",
    0x1d888e8: "SET_JOINT_SCALE",
    0x1d88958: "SET_JOINT_MAT_POS_ROT",
}


def inspect(image):
    methods = []
    for slot, expected_name in METHOD_NAMES.items():
        name = image.read(image.relative[slot], 96).split(b"\0", 1)[0].decode("ascii")
        record = slot - 0x58
        identifier = struct.unpack("<Q", image.read(record, 8))[0]
        if name != expected_name or identifier != name_id(name.lower()):
            raise ValueError(f"unsupported method descriptor at {record:#x}")
        handler = image.relative[record + 0x10]
        if not any(segment[0] == 1 and segment[1] & 1 and
                   segment[3] <= handler < segment[3] + segment[5] for segment in image.loads):
            raise ValueError(f"handler outside executable image at {record:#x}")
        methods.append({"name": name, "descriptor": hex(record), "handler": hex(handler),
                        "identifier": hex(identifier), "name_hash_verified": True})
    return methods


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    args = parser.parse_args()
    print(json.dumps(inspect(Types(args.elf)), indent=2))
