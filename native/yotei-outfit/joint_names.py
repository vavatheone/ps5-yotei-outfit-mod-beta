"""Read a captured joint-ID table and test anatomical name candidates.

The game's observed string ID is a zero-seed 64-bit polynomial hash (base 101),
cross-checked against c_root, c_spine1, l_arm and r_arm. Hash matches are name
leads, not proof of a bone's deformation influence or suitability for scaling.
"""
import argparse
import itertools
import json
from pathlib import Path
import string
import struct

from compare import read_snapshot
from roots import lookup


def name_id(text):
    result = 0
    for value in text.encode("ascii"):
        result = (result * 101 + value) & 0xffffffffffffffff
    return result


def short_name(value):
    inverse = {ord(c) % 101: c for c in string.ascii_lowercase + string.digits + "_"}
    chars = []
    while value and len(chars) < 9:
        char = inverse.get(value % 101)
        if char is None or value < ord(char):
            return None
        chars.append(char)
        value = (value - ord(char)) // 101
    return "".join(reversed(chars)) if not value else None


def candidates():
    anatomy = ("root", "hips", "spine", "neck", "head", "clavicle", "shoulder", "arm", "forearm",
               "elbow", "wrist", "hand", "upleg", "leg", "thigh", "knee", "foot", "ball", "toebase",
               "breast", "breasts", "bust", "boob", "boobs", "nipple", "chest", "pectoral", "pec",
               "breastbase", "breasttip", "breast_base", "breast_tip", "chestupper", "chest_upper",
               "chestlower", "chest_lower", "upperchest", "upper_chest")
    suffixes = ("", "_jnt", "_joint", "_scale", "_roll", "_jiggle", "_base", "_tip", "_end",
                "_helper", "_physics", "_ik", "_l", "_r", "_left", "_right")
    for prefix, token, suffix, number in itertools.product(
            ("", "c_", "l_", "r_", "L_", "R_", "C_", "left_", "right_"),
            anatomy, suffixes, ("", "0", "1", "2", "3", "4", "5", "01", "02", "03")):
        yield prefix + token + suffix + number
    for side, finger, number in itertools.product(("l", "r"), ("thumb", "index", "middle", "ring", "pinky"), range(6)):
        yield f"{side}_{finger}{number}"


def prefixed_names(identifier):
    """Invert up to nine trailing characters after a constrained name prefix."""
    prefixes = {"c_", "l_", "r_"}
    stems = ("spine", "neck", "head", "hips", "breast", "bust", "chest", "pec", "clavicle",
             "shoulder", "arm", "forearm", "hand", "thumb", "index", "middle", "ring", "pinky",
             "upleg", "leg", "foot", "toe", "ball", "skirt", "cloth", "hair", "face", "eye",
             "brow", "cheek", "lip", "jaw", "nose", "ear", "prop", "weapon", "back", "scapula")
    for side, stem, number, separator in itertools.product(
            ("c_", "l_", "r_"), stems, ("", "1", "2", "3"), ("", "_")):
        prefixes.add(side + stem + number + separator)
    matches = set()
    mask = (1 << 64) - 1
    for prefix in prefixes:
        hashed = name_id(prefix)
        for length in range(1, 10):
            remainder = (identifier - hashed * pow(101, length, 1 << 64)) & mask
            suffix = short_name(remainder)
            if suffix and len(suffix) == length:
                text = prefix + suffix
                if name_id(text) == identifier:
                    matches.add(text)
    return sorted(matches)


def inspect(blocks, address, count):
    if not 0 < count <= 4096:
        raise ValueError("joint count outside inspection limit")
    raw = lookup(blocks, address, count * 8)
    if raw is None:
        raise ValueError("joint-ID table not fully covered by the snapshot")
    names = {}
    for text in candidates():
        names.setdefault(name_id(text), set()).add(text)
    rows = []
    anatomical = []
    for index, (identifier,) in enumerate(struct.iter_unpack("<Q", raw)):
        matches = sorted(set(names.get(identifier, [])) | set(prefixed_names(identifier)))
        inferred = short_name(identifier)
        row = {"index": index, "identifier": hex(identifier), "candidate_matches": matches,
               "short_hash_inverse": inferred}
        rows.append(row)
        if any(any(term in text.lower() for term in ("breast", "bust", "boob", "nipple", "pectoral", "chest"))
               for text in matches):
            anatomical.append(row)
    return {"joint_count": count, "candidate_named_joints": sum(bool(row["candidate_matches"]) for row in rows),
            "breast_chest_candidates": anatomical, "joints": rows,
            "note": "No match does not prove a joint is absent; naming may differ. No transforms were modified."}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("snapshot", type=Path)
    parser.add_argument("--address", type=lambda x: int(x, 0), required=True)
    parser.add_argument("--count", type=int, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    identity, _, blocks = read_snapshot(args.snapshot)
    report = {"pid": identity[0], "base": hex(identity[1]), **inspect(blocks, args.address, args.count)}
    args.output.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({key: value for key, value in report.items() if key != "joints"}, indent=2))
