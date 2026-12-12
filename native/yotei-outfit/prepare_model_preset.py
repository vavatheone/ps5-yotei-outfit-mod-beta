"""Generate an address-free preset from a verified spa state and group schema."""
import argparse
from pathlib import Path
import struct

from compare import read_snapshot
from prepare_mesh_mask import HEADER, ENTRY
from roots import lookup


def key_hash(keys):
    value = 0xcbf29ce484222325
    for key in keys:
        for byte in struct.pack("<Q", key):
            value = ((value ^ byte) * 0x100000001b3) & 0xffffffffffffffff
    return value


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("definitions", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--group-table", type=lambda x: int(x, 0), required=True)
    args = parser.parse_args()
    data = args.source.read_bytes()
    magic, version, pid, base, _, _, _, nodes, bits, size, count = HEADER.unpack_from(data)
    identity, _, definitions = read_snapshot(args.definitions)
    if magic != b"YOMASK01" or version != 1 or identity != (pid, base) or size != 160 or count != 2 or bits != 1224:
        raise ValueError("unexpected verified-source identity or layout")
    offset, _, _, _, flags = ENTRY.unpack_from(data, HEADER.size)
    if offset != 0x518:
        raise ValueError("expected local group flags as the first source entry")
    keys = []
    for index in range(bits):
        raw = lookup(definitions, args.group_table + index * 0x68, 8)
        if raw is None:
            raise ValueError(f"missing group key {index}")
        keys.append(struct.unpack("<Q", raw)[0])
    fingerprint = key_hash(keys)
    lines = ["/* Generated from the console-verified adult Atsu spa preset. No session addresses. */",
             "#ifndef YOTEI_MODEL_PRESET_H", "#define YOTEI_MODEL_PRESET_H", "#include <stdint.h>",
             f"#define MODEL_PRESET_BITS {bits}u", f"#define MODEL_PRESET_NODES {nodes}u",
             f"#define MODEL_PRESET_KEY_HASH UINT64_C({fingerprint:#x})",
             "static const uint8_t model_preset_flags[160] = {"]
    for start in range(0, len(flags), 16):
        lines.append("    " + ", ".join(f"0x{value:02x}" for value in flags[start:start + 16]) + ",")
    lines += ["};", "#endif", ""]
    args.output.write_text("\n".join(lines))
    print(f"Generated address-free preset: {bits} groups, schema fingerprint {fingerprint:#x}")
