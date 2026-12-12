"""Compare same-process outfit snapshots. Values are candidates, not wardrobe IDs.

Take A and A-repeat without changing gear; change ONE item, then take B.
Usage: python3 compare.py A/memory.snap B/memory.snap --repeat A-repeat/memory.snap
"""
import argparse
import bisect
import struct
from pathlib import Path

HEADER = struct.Struct("<8sIIQQ")
RECORD = struct.Struct("<QIi")


def read_snapshot(path):
    blocks = {}
    with path.open("rb") as stream:
        raw = stream.read(HEADER.size)
        if len(raw) != HEADER.size:
            raise ValueError(f"{path}: incomplete header")
        magic, version, pid, base, timestamp = HEADER.unpack(raw)
        if magic != b"YOUTFIT1" or version != 1:
            raise ValueError(f"{path}: unsupported format")
        while raw := stream.read(RECORD.size):
            if len(raw) != RECORD.size:
                raise ValueError(f"{path}: incomplete record")
            address, size, rc = RECORD.unpack(raw)
            if not 0 < size <= 0x10000:
                raise ValueError(f"{path}: invalid record size")
            if rc:
                continue
            data = stream.read(size)
            if len(data) != size or address in blocks:
                raise ValueError(f"{path}: truncated or duplicate record")
            blocks[address] = data
    return (pid, base), timestamp, blocks


def compare(first, second, repeat=None, returned=None):
    candidates = []
    common_bytes = changed_words = 0
    for address, old in first.items():
        new = second.get(address)
        if new is None or len(new) != len(old):
            continue
        stable = repeat.get(address) if repeat is not None else None
        if repeat is not None and (stable is None or len(stable) != len(old)):
            continue
        restored = returned.get(address) if returned is not None else None
        if returned is not None and (restored is None or len(restored) != len(old)):
            continue
        common_bytes += len(old)
        if old == new:
            continue
        changes = []
        for off in range(0, len(old) - 3, 4):
            before, after = old[off:off + 4], new[off:off + 4]
            if before == after:
                continue
            changed_words += 1
            if stable is not None and stable[off:off + 4] != before:
                continue
            if restored is not None and restored[off:off + 4] != before:
                continue
            changes.append((address + off, int.from_bytes(before, "little"), int.from_bytes(after, "little")))
        for entry in changes:
            candidates.append((len(changes), *entry))
    candidates.sort()
    return common_bytes, changed_words, candidates


def filter_ordinary_change(entries, extra, stable=None, returned=None):
    starts, stable_starts = sorted(extra), sorted(stable) if stable is not None else []
    return_starts = sorted(returned) if returned is not None else []

    def word(blocks, keys, address):
        index = bisect.bisect_right(keys, address) - 1
        if index < 0:
            return None
        block = keys[index]
        offset = address - block
        if offset + 4 > len(blocks[block]):
            return None
        return int.from_bytes(blocks[block][offset:offset + 4], "little")

    selected = []
    for entry in entries:
        _, address, before, _ = entry
        value = word(extra, starts, address)
        if value is None or value == before:
            continue
        if stable is not None and word(stable, stable_starts, address) != value:
            continue
        if returned is not None and word(returned, return_starts, address) != before:
            continue
        selected.append(entry)
    return selected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("first", type=Path)
    parser.add_argument("second", type=Path)
    parser.add_argument("--repeat", type=Path)
    parser.add_argument("--return-to", type=Path, help="capture after returning to the original appearance")
    parser.add_argument("--also-changed", type=Path, help="retain candidates that differ in an ordinary outfit-change capture too")
    parser.add_argument("--also-stable", type=Path, help="require ordinary-change values to match this capture, e.g. after closing menus")
    parser.add_argument("--also-returned", type=Path, help="require the original value after restoring the ordinary outfit")
    parser.add_argument("--limit", type=int, default=60)
    args = parser.parse_args()
    try:
        identity, _, first = read_snapshot(args.first)
        other_identity, _, second = read_snapshot(args.second)
        if identity != other_identity:
            raise ValueError("snapshots must come from the same game PID and runtime base")
        repeat = None
        if args.repeat:
            repeat_identity, _, repeat = read_snapshot(args.repeat)
            if identity != repeat_identity:
                raise ValueError("repeat capture must come from the same game process")
        returned = None
        if args.return_to:
            return_identity, _, returned = read_snapshot(args.return_to)
            if identity != return_identity:
                raise ValueError("return capture must come from the same game process")
        common, changed, entries = compare(first, second, repeat, returned)
        if args.also_changed:
            extra_identity, _, extra = read_snapshot(args.also_changed)
            if identity != extra_identity:
                raise ValueError("ordinary-change capture must come from the same game process")
            stable = None
            if args.also_stable:
                stable_identity, _, stable = read_snapshot(args.also_stable)
                if identity != stable_identity:
                    raise ValueError("stable ordinary-change capture must come from the same game process")
            ordinary_returned = None
            if args.also_returned:
                return_identity, _, ordinary_returned = read_snapshot(args.also_returned)
                if identity != return_identity:
                    raise ValueError("ordinary outfit return capture must come from the same game process")
            entries = filter_ordinary_change(entries, extra, stable, ordinary_returned)
        elif args.also_stable or args.also_returned:
            raise ValueError("--also-stable and --also-returned require --also-changed")
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(f"pid={identity[0]} base={identity[1]:#x}; compared {common / 1048576:.1f} MiB")
    print(f"changed u32 words={changed}; candidates after all requested filters={len(entries)}")
    for count, address, before, after in entries[:args.limit]:
        print(f"{address:#014x}: {before:#010x} -> {after:#010x} (changed words in block={count})")
    print("Candidates include UI state, pointers, and unrelated data. Repeat controlled changes before identifying an outfit field.")


if __name__ == "__main__":
    main()
