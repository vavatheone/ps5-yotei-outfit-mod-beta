"""Read Yotei's relocated virtual type IDs and indexed class-name table."""
import argparse
from pathlib import Path
import struct

from gear_kinds import Image


class Types(Image):
    def __init__(self, path):
        super().__init__(path)
        dynamic = next(p for p in self.loads if p[0] == 2)
        tags = {}
        for off in range(dynamic[2], dynamic[2] + dynamic[5], 16):
            tag, value = struct.unpack_from("<qQ", self.data, off)
            if not tag:
                break
            tags[tag] = value
        address = tags[7]
        offset = next((p[2] + address - p[3] for p in self.loads
                       if p[0] == 1 and p[3] <= address < p[3] + p[5]), address)
        self.relative = {}
        for off in range(offset, offset + tags[8], 24):
            target, info, addend = struct.unpack_from("<QQq", self.data, off)
            if info & 0xffffffff == 8:
                self.relative[target] = addend

    def class_name(self, kind):
        if not 0 <= kind < 0x1000:
            raise ValueError("type ID outside the inspected class table")
        target = self.relative[0x2055a00 + kind * 8]
        return self.read(target, 128).split(b"\0", 1)[0].decode("ascii")

    def vtable_type(self, vtable):
        getter = self.relative[vtable + 0x28]
        raw = self.read(getter, 8)
        if raw[0] != 0xb8 or raw[5] != 0xc3:
            raise ValueError("vtable slot is not the inspected constant type-ID getter")
        kind = struct.unpack_from("<I", raw, 1)[0]
        return kind, self.class_name(kind)

    def enum_name(self, type_code, value):
        """Resolve an inspected enum formatter through the game's dispatch table.

        Script argument codes 0x1000..0x1361 index this table. Unlike class
        names, enum member arrays must not be inferred from nearby routines.
        """
        index = type_code - 0x1000
        if not 0 <= index <= 0x361:
            raise ValueError("unsupported enum type code")
        table = 0x1b8b694
        case = table + struct.unpack("<i", self.read(table + index * 4, 4))[0]
        raw = self.read(case, 32)
        if raw[:2] == b"\x89\xf7" and raw[2] == 0xe9:
            from gear_kinds import gear_name
            target = case + 7 + struct.unpack_from("<i", raw, 3)[0]
            return gear_name(self, value, target, 0x800)
        direct = raw[19:24] == bytes.fromhex("48 8b 04 c1 c3")
        shared = raw[19] == 0xe9 and self.read(case + 24 + struct.unpack_from("<i", raw, 20)[0], 5) == bytes.fromhex("48 8b 04 c1 c3")
        if not (raw[:5] == bytes.fromhex("83 fe ff 0f 84") and
                raw[9:15] == bytes.fromhex("48 63 c6 48 8d 0d") and (direct or shared)):
            raise ValueError(f"enum formatter at {case:#x} is not a supported inspected layout")
        if value == -1:
            target = case + 9 + struct.unpack_from("<i", raw, 5)[0]
            default = self.read(target, 8)
            if default[:3] != bytes.fromhex("48 8d 05") or default[7] != 0xc3:
                raise ValueError("unsupported default enum branch")
            pointer = target + 7 + struct.unpack_from("<i", default, 3)[0]
        else:
            if not 0 <= value < 4096:
                raise ValueError("enum index outside inspection bounds")
            names = case + 19 + struct.unpack_from("<i", raw, 15)[0]
            slot = names + value * 8
            pointer = self.relative.get(slot, struct.unpack("<Q", self.read(slot, 8))[0])
        return self.read(pointer, 128).split(b"\0", 1)[0].decode("ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    parser.add_argument("--vtable", type=lambda x: int(x, 0), action="append", default=[])
    parser.add_argument("--enum", nargs=2, type=lambda x: int(x, 0), action="append", default=[],
                        metavar=("TYPE_CODE", "VALUE"))
    args = parser.parse_args()
    image = Types(args.elf)
    for vtable in args.vtable:
        kind, name = image.vtable_type(vtable)
        print(f"vtable={vtable:#x} type={kind:#x} name={name}")
    for type_code, value in args.enum:
        print(f"enum={type_code:#x} value={value:#x} name={image.enum_name(type_code, value)}")
