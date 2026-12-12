"""Look for stable changed u64 references to named armour-loadout records.

The observed record prefix is hash, linked pointer, value pointer, 0xffff,
then text. These are structural leads, not verified equipped-item objects.
"""
import argparse
from contextlib import ExitStack
import json
import re

import numpy as np

from arena_compare import read_header, read_record


def index_names(path):
    values = {}
    names = []
    with open(path, "rb") as stream:
        read_header(stream)
        while (record := read_record(stream)) is not None:
            address, _, data = record
            if data is None:
                continue
            for match in re.finditer(rb"loadout_[a-z0-9_]*armor[a-z0-9_]*\x00", data):
                offset = match.start()
                if offset < 26 or data[offset - 2:offset] != b"\xff\xff":
                    continue
                name = match.group()[:-1].decode("ascii")
                node = address + offset - 26
                hashed = int.from_bytes(data[offset - 26:offset - 18], "little")
                value = int.from_bytes(data[offset - 10:offset - 2], "little")
                names.append({"name": name, "node": hex(node), "hash": hex(hashed),
                              "value_pointer": hex(value)})
                for kind, number in (("hash", hashed), ("node", node),
                                     ("token", node + 24), ("text", node + 26),
                                     ("value_pointer", value)):
                    if number:
                        values.setdefault(number, []).append(f"{name}:{kind}")
    return names, values


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", nargs=4, help="original, repeat original, alternate, repeat alternate")
    args = parser.parse_args()
    names, values = index_names(args.captures[0])
    keys = np.array(list(values), dtype="<u8")
    matches = []
    with ExitStack() as stack:
        streams = [stack.enter_context(open(path, "rb")) for path in args.captures]
        identities = [read_header(stream) for stream in streams]
        if len(set(identities)) != 1:
            parser.error("captures must belong to one process")
        while True:
            records = [read_record(stream) for stream in streams]
            if all(record is None for record in records):
                break
            if any(record is None for record in records):
                parser.error("capture lengths differ")
            if len({record[:2] for record in records}) != 1:
                parser.error("capture layouts differ")
            if any(record[2] is None for record in records):
                continue
            address, size = records[0][:2]
            arrays = [np.frombuffer(record[2], dtype="<u8", count=size // 8) for record in records]
            original, repeat, alternate, alt_repeat = arrays
            stable = (original != alternate) & (original == repeat) & (alternate == alt_repeat)
            selected = stable & (np.isin(original, keys) | np.isin(alternate, keys))
            for index in np.flatnonzero(selected):
                before, after = int(original[index]), int(alternate[index])
                matches.append({"address": hex(address + int(index) * 8),
                                "before": hex(before), "after": hex(after),
                                "before_names": values.get(before, []),
                                "after_names": values.get(after, [])})
    print(json.dumps({"loadout_records": names, "stable_changed_references": matches,
                      "note": "Only aligned u64 references are checked; absence does not rule out hashed IDs, packed fields, or indirect references."}, indent=2))


if __name__ == "__main__":
    main()
