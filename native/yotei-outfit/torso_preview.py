"""Prepare a localized adult torso enlargement preview entirely offline.

PPSA26344 captured torso mesh candidate, source group 64, six observed LODs.
Exports original and proposed meshes/images. Does not create or send a patch.
The region is fitted to the inspected reference mesh in centimetre-like units;
it is not a general character/body detection algorithm.
"""
import argparse
from collections import Counter
import hashlib
import json
import math
from pathlib import Path
import struct

from compare import read_snapshot
from mesh_skin import decode_mesh, preview


TORSO_MESHES = (0x8032b04630, 0x8032b04840, 0x8032b04a50,
                0x8032b04c60, 0x8032b04e70, 0x8032b05080)


def smoothstep(value):
    value = max(0.0, min(1.0, value))
    return value * value * (3.0 - 2.0 * value)


def enlarge(vertex, amount):
    if not math.isfinite(amount) or not 0 <= amount <= 0.75:
        raise ValueError("preview amount must be finite and in [0,0.75]")
    x, y, z = vertex
    center_y = math.copysign(7.5, y)
    radius_sq = ((y - center_y) / 7.0) ** 2 + ((z - 132.5) / 10.0) ** 2
    if radius_sq >= 1 or x <= 6 or not amount:
        return tuple(vertex)
    falloff = (1.0 - radius_sq) ** 3 * smoothstep((x - 6.0) / 6.0)
    scale = amount * falloff
    return (x + (x - 6.0) * scale,
            y + (y - center_y) * scale * 0.6,
            z + (z - 132.5) * scale * 0.5)


def quantize(vertices, offset):
    raw, decoded = bytearray(), []
    for vertex in vertices:
        values = tuple(round((value - offset[axis]) / offset[3] * 32767) for axis, value in enumerate(vertex))
        if any(value < -32767 or value > 32767 for value in values):
            raise ValueError("proposed position would exceed existing quantization bounds")
        raw.extend(struct.pack("<3h", *values))
        decoded.append(tuple(value / 32767 * offset[3] + offset[axis] for axis, value in enumerate(values)))
    return bytes(raw), decoded


def face_normal(vertices, face):
    a, b, c = (vertices[index] for index in face)
    u, v = [b[i] - a[i] for i in range(3)], [c[i] - a[i] for i in range(3)]
    return (u[1]*v[2]-u[2]*v[1], u[2]*v[0]-u[0]*v[2], u[0]*v[1]-u[1]*v[0])


def check_faces(before, after, faces):
    flipped = 0
    for face in faces:
        old, new = face_normal(before, face), face_normal(after, face)
        old_area, new_area = sum(v*v for v in old), sum(v*v for v in new)
        if old_area <= 1e-12:
            continue
        if new_area <= 1e-12 or sum(a*b for a,b in zip(old,new)) <= 0:
            flipped += 1
    return flipped


def write_obj(path, vertices, faces):
    with path.open("w") as output:
        output.write("# Offline adult torso preview, not a game patch\n")
        for vertex in vertices:
            output.write("v " + " ".join(f"{value:.7f}" for value in vertex) + "\n")
        for face in faces:
            output.write("f " + " ".join(str(index+1) for index in face) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("metadata", type=Path)
    parser.add_argument("streams", type=Path)
    parser.add_argument("skeleton", type=Path)
    parser.add_argument("--output", type=Path, required=True, help="existing output directory")
    parser.add_argument("--amount", type=float, default=0.4)
    args = parser.parse_args()
    if not args.output.is_dir():
        parser.error("output directory must already exist")
    metadata_id, _, metadata = read_snapshot(args.metadata)
    streams_id, _, streams = read_snapshot(args.streams)
    skeleton = json.loads(args.skeleton.read_text())
    if metadata_id != streams_id or metadata_id != (skeleton["pid"], int(skeleton["base"], 0)):
        parser.error("inputs need matching process/base identity")
    report = {"offline_only": True, "amount": args.amount, "pid": metadata_id[0],
              "base": hex(metadata_id[1]), "lods": [],
              "note": "Proposed geometry, not a deployed modification. Normals/tangents are not patched."}
    for lod, address in enumerate(TORSO_MESHES):
        mesh, original, faces, weights = decode_mesh(metadata, streams, address, skeleton["joint_count"])
        proposed = [enlarge(vertex, args.amount) for vertex in original]
        encoded, proposed = quantize(proposed, mesh["position_offset_scale"])
        flipped = check_faces(original, proposed, faces)
        if flipped:
            raise ValueError(f"LOD {lod} has {flipped} inverted/collapsed triangles")
        changed = [i for i, (old, new) in enumerate(zip(original, proposed))
                   if max(abs(a-b) for a,b in zip(old,new)) > 1e-6]
        bone_weight = Counter()
        for index in changed:
            for joint, weight in weights[index]:
                bone_weight[joint] += weight
        report["lods"].append({"lod": lod, "mesh": hex(address), "identifier": mesh["identifier"],
            "vertices": len(original), "triangles": len(faces), "changed_vertices": len(changed),
            "max_displacement": max(math.dist(a,b) for a,b in zip(original,proposed)),
            "quantization_overflow": False, "inverted_or_collapsed_triangles": flipped,
            "proposed_position_xyz_sha256": hashlib.sha256(encoded).hexdigest(),
            "affected_bones": [{"index": joint, "names": skeleton["joints"][joint]["candidate_matches"],
                                "weight_byte_units": count} for joint,count in bone_weight.most_common()]})
        for suffix, vertices in (("original", original), ("proposed", proposed)):
            prefix = args.output / f"atsu-torso-lod{lod}-{suffix}"
            write_obj(prefix.with_suffix(".obj"), vertices, faces)
            preview(vertices, faces, prefix.with_suffix(".png"), reference=original,
                    label="Original" if suffix == "original" else "Offline proposal")
        if lod == 0:
            from PIL import Image, ImageDraw
            before_path = args.output / "atsu-torso-lod0-original.png"
            after_path = args.output / "atsu-torso-lod0-proposed.png"
            with Image.open(before_path) as before, Image.open(after_path) as after:
                comparison = Image.new("RGB", (1200, 950), "#20242b")
                comparison.paste(before.resize((600,450)), (0,50))
                comparison.paste(after.resize((600,450)), (600,50))
                # Larger side-only views underneath make projection changes clear.
                comparison.paste(before.crop((600,0,1200,900)).resize((300,450)), (150,500))
                comparison.paste(after.crop((600,0,1200,900)).resize((300,450)), (750,500))
                draw = ImageDraw.Draw(comparison)
                draw.text((30,20), "ORIGINAL - captured torso", fill="white")
                draw.text((630,20), "PROPOSED - offline only; same camera/scale", fill="white")
                comparison.save(args.output / "atsu-torso-comparison.png")
    (args.output / "atsu-torso-preview-report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({"offline_only": True, "amount": args.amount,
                      "lods": [{k:v for k,v in lod.items() if k != "affected_bones"} for lod in report["lods"]]}, indent=2))
