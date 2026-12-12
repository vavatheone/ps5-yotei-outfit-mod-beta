"""Reconstruct one recorded frame as a coverage-aware outfit snapshot."""
import argparse
from pathlib import Path

from compare import HEADER as SNAPSHOT_HEADER, RECORD
from timeline import BLOCK, PAGE, Replay, frames, read_header


def extract(source, destination, sequence):
    replay = Replay()
    selected = None
    with source.open("rb") as stream:
        header = read_header(stream)
        for frame in frames(stream, header):
            replay.apply(frame)
            if frame["sequence"] == sequence:
                selected = frame
                break
    if selected is None:
        raise ValueError(f"frame {sequence} is absent")
    destination.parent.mkdir(parents=True, exist_ok=True)
    readable = missing = 0
    with destination.open("wb") as stream:
        stream.write(SNAPSHOT_HEADER.pack(b"YOUTFIT1", 1, header["pid"], header["base"], selected["time_ns"]))
        for page, chunks in sorted(replay.pages.items()):
            # Coalesce contiguous known blocks so pointer inspection can read
            # object fields across delta-block boundaries, without filling holes.
            offset = 0
            while offset < PAGE:
                valid = offset in chunks
                start = offset
                data = bytearray()
                while offset < PAGE and (offset in chunks) == valid:
                    if valid:
                        data.extend(chunks[offset])
                    offset += BLOCK
                size = offset - start
                stream.write(RECORD.pack(page + start, size, 0 if valid else -1))
                if valid:
                    stream.write(data)
                    readable += size
                else:
                    missing += size
    return {"frame": sequence, "elapsed_ms": (selected["time_ns"] - header["start_ns"]) / 1e6,
            "readable_bytes": readable, "missing_bytes": missing, "output": str(destination)}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--frame", type=int, required=True)
    args = parser.parse_args()
    print(extract(args.trace, args.output, args.frame))
