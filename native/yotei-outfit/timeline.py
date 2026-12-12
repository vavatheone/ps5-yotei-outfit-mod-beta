"""Stream/replay a passive YOTRACE1 recording with explicit watch coverage."""
import argparse
import json
from pathlib import Path
import struct

HEADER = struct.Struct("<8sIIQQIIII")
FRAME = struct.Struct("<QIHH")
RECORD = struct.Struct("<QIi")
PAGE = 0x4000
BLOCK = 128


def exact(stream, size):
    value = stream.read(size)
    if len(value) != size:
        raise ValueError("truncated trace")
    return value


def read_header(stream):
    magic, version, pid, base, start, interval, seconds, pages, block = HEADER.unpack(exact(stream, HEADER.size))
    if magic != b"YOTRACE1" or version != 1 or block != BLOCK or not 1 <= pages <= 128:
        raise ValueError("unsupported trace header")
    return dict(pid=pid, base=base, start_ns=start, interval_ms=interval, seconds=seconds, page_limit=pages)


def frames(stream, header):
    previous_time = header["start_ns"]
    sequence = 0
    while True:
        raw = stream.read(FRAME.size)
        if not raw:
            return
        if len(raw) != FRAME.size:
            raise ValueError("truncated frame header")
        timestamp, number, page_count, count = FRAME.unpack(raw)
        if number != sequence or timestamp < previous_time or page_count > header["page_limit"]:
            raise ValueError("invalid frame sequence/time/coverage")
        watched = struct.unpack(f"<{page_count}Q", exact(stream, page_count * 8))
        if len(set(watched)) != page_count or any(address % PAGE for address in watched):
            raise ValueError("duplicate or unaligned watched pages")
        records = []
        for _ in range(count):
            address, size, rc = RECORD.unpack(exact(stream, RECORD.size))
            if not 0 < size <= PAGE or address // PAGE * PAGE not in watched or (address % PAGE) + size > PAGE:
                raise ValueError("record outside watched coverage")
            if rc == 0 and (size != BLOCK or address % BLOCK):
                raise ValueError("unexpected delta block layout")
            data = exact(stream, size) if rc == 0 else None
            records.append((address, size, rc, data))
        yield dict(time_ns=timestamp, sequence=number, watched=set(watched), records=records)
        previous_time = timestamp
        sequence += 1


class Replay:
    def __init__(self):
        self.pages = {}

    def apply(self, frame):
        self.pages = {page: self.pages.get(page, {}) for page in frame["watched"]}
        for address, _, rc, data in frame["records"]:
            page = address // PAGE * PAGE
            if rc:
                self.pages[page] = {}
            else:
                self.pages[page][address % PAGE] = data

    def read(self, address, size):
        result = bytearray()
        for at in range(address, address + size):
            page = at // PAGE * PAGE
            offset = at % PAGE
            block = self.pages.get(page, {}).get(offset // BLOCK * BLOCK)
            if block is None:
                return None
            result.append(block[offset % BLOCK])
        return int.from_bytes(result, "little")


def summarize(path, extra=()):
    transitions = []
    last = {}
    replay = Replay()
    count = errors = changed_blocks = 0
    final_time = 0
    with path.open("rb") as stream:
        header = read_header(stream)
        base = header["base"]
        watches = {"hero": (base + 0x53c4308, 8), "hide_gear_list_count": (base + 0x50927c0, 4),
                   "scene_counter_574": (base + 0x6e3d574, 4),
                   "scene_counter_57c": (base + 0x6e3d57c, 4),
                   "scene_counter_580": (base + 0x6e3d580, 4)}
        watches.update({hex(address): (address, size) for address, size in extra})
        for frame in frames(stream, header):
            replay.apply(frame)
            values = {name: replay.read(address, size) for name, (address, size) in watches.items()}
            hero = values["hero"]
            values["hero_proxy"] = replay.read(hero + 0x38, 8) if hero else None
            manager = replay.read(hero + 0x788, 8) if hero else None
            values["hero_gadget_manager"] = manager
            values["gadget_visibility_mod_list"] = replay.read(manager + 0x2378, 8) if manager else None
            values["gadget_visibility_mod_count"] = replay.read(manager + 0x2380, 4) if manager else None
            values["gadget_binding_230"] = replay.read(manager + 0x230, 8) if manager else None
            values["gadget_binding_240"] = replay.read(manager + 0x240, 8) if manager else None
            changes = {name: {"before": last.get(name), "after": value}
                       for name, value in values.items() if name not in last or value != last[name]}
            elapsed = (frame["time_ns"] - header["start_ns"]) / 1e6
            if changes:
                transitions.append(dict(frame=frame["sequence"], elapsed_ms=elapsed, changes=changes))
            last = values
            count += 1
            errors += sum(record[2] != 0 for record in frame["records"])
            changed_blocks += sum(record[2] == 0 for record in frame["records"])
            final_time = elapsed
    return {"header": header, "frames": count, "elapsed_ms": final_time,
            "changed_blocks": changed_blocks, "unreadable_events": errors, "transitions": transitions}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path)
    parser.add_argument("--watch", action="append", default=[], help="address:size (4 or 8 bytes)")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    watches = []
    for spec in args.watch:
        address, size = (int(value, 0) for value in spec.split(":"))
        if size not in (4, 8):
            parser.error("watch size must be 4 or 8")
        watches.append((address, size))
    result = summarize(args.trace, watches)
    if args.output:
        args.output.write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps({**result, "transitions": result["transitions"][:100]}, indent=2))
