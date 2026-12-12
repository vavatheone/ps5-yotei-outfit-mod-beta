"""Offline inspection/export of the observed Yotei skinned mesh layout.

Only accepts the captured SNORM16 position / UINT16x4 skin-index /
UNORM8x4 skin-weight layout. No console communication or game writes.
"""
import argparse
from collections import Counter
import json
import math
from pathlib import Path
import struct

from compare import read_snapshot
from skeleton_report import covered_bytes


def decode_mesh(metadata, streams, address, joint_count):
    header = covered_bytes(metadata, address, 0xd0)
    attr_address = struct.unpack_from("<Q", header, 0x60)[0]
    attr_count = struct.unpack_from("<H", header, 0x70)[0]
    index_count = struct.unpack_from("<I", header, 0x74)[0]
    index_address = struct.unpack_from("<Q", header, 0x58)[0]
    offset = struct.unpack_from("<4f", header, 0x38)
    if not 0 < attr_count <= 16 or not 0 < index_count <= 3000000 or index_count % 3:
        raise ValueError("unsupported attribute or triangle count")
    if not all(math.isfinite(value) for value in offset) or offset[3] <= 0:
        raise ValueError("invalid position quantization")
    attrs = []
    for index in range(attr_count):
        pointer, fmt, gpu_format, stride, count = struct.unpack(
            "<Q4I", covered_bytes(metadata, attr_address + index * 24, 24))
        if not 0 < count <= 1000000 or not 0 < stride <= 256:
            raise ValueError("attribute count/stride outside inspection limits")
        attrs.append({"pointer": hex(pointer), "format": fmt, "gpu_format": gpu_format,
                      "stride": stride, "count": count})

    def unique_attribute(fmt, stride):
        matches = [attr for attr in attrs if attr["format"] == fmt and attr["stride"] == stride]
        if len(matches) != 1:
            raise ValueError(f"expected one attribute format={fmt} stride={stride}")
        return matches[0]

    pos = unique_attribute(66, 8)
    ids = unique_attribute(70, 8)
    weights = unique_attribute(56, 4)
    count = pos["count"]
    if ids["count"] != count or weights["count"] != count:
        raise ValueError("skin and position vertex counts differ")
    positions_raw = covered_bytes(streams, int(pos["pointer"], 0), (count - 1) * 8 + 6)
    ids_raw = covered_bytes(streams, int(ids["pointer"], 0), count * 8)
    weights_raw = covered_bytes(streams, int(weights["pointer"], 0), count * 4)
    vertices, influences = [], []
    bone_vertices, bone_weight = Counter(), Counter()
    for index in range(count):
        xyz = struct.unpack_from("<3h", positions_raw, index * 8)
        vertices.append(tuple(max(-1.0, value / 32767.0) * offset[3] + offset[axis]
                              for axis, value in enumerate(xyz)))
        joints = struct.unpack_from("<4h", ids_raw, index * 8)
        weight = struct.unpack_from("<4B", weights_raw, index * 4)
        if sum(weight) != 255:
            raise ValueError(f"unexpected weight encoding at vertex {index}")
        pairs = []
        for joint, amount in zip(joints, weight):
            if joint < -1 or joint >= joint_count or (joint == -1 and amount):
                raise ValueError(f"invalid weighted joint at vertex {index}")
            if amount:
                pairs.append((joint, amount))
                bone_vertices[joint] += 1
                bone_weight[joint] += amount
        influences.append(pairs)
    index_raw = covered_bytes(streams, index_address, index_count * 2)
    indices = struct.unpack("<" + "H" * index_count, index_raw)
    if max(indices) >= count:
        raise ValueError("triangle index outside vertex stream")
    faces = [indices[index:index + 3] for index in range(0, index_count, 3)]
    report = {"mesh": hex(address), "identifier": hex(struct.unpack_from("<Q", header)[0]),
              "vertices": count, "triangles": len(faces), "attributes": attrs,
              "position_offset_scale": offset,
              "bounds": [[min(v[axis] for v in vertices), max(v[axis] for v in vertices)] for axis in range(3)],
              "bone_usage": [{"joint": joint, "weighted_vertices": bone_vertices[joint],
                              "total_weight_byte_units": bone_weight[joint]}
                             for joint in sorted(bone_vertices)],
              "weight_encoding": "four direct UNORM8 weights, sum=255 at every vertex",
              "note": "Captured reference mesh. Geometry export is offline; no game changes."}
    return report, vertices, faces, influences


def preview(vertices, faces, path, *, reference=None, label="Original captured geometry"):
    from PIL import Image, ImageDraw
    image = Image.new("RGB", (1200, 900), "#20242b")
    draw = ImageDraw.Draw(image)
    reference = vertices if reference is None else reference
    z_min, z_max = min(v[2] for v in reference), max(v[2] for v in reference)
    for panel, (horizontal, depth, view) in enumerate(((1, 0, "Front projection"), (0, 1, "Side projection"))):
        center = (min(v[horizontal] for v in reference) + max(v[horizontal] for v in reference)) / 2
        scale = min(750 / max(z_max - z_min, 1), 500 / max(max(v[horizontal] for v in reference) - min(v[horizontal] for v in reference), 1))
        projected = [(panel * 600 + 300 + (v[horizontal] - center) * scale,
                      820 - (v[2] - z_min) * scale) for v in vertices]
        for face in sorted(faces, key=lambda f: sum(vertices[i][depth] for i in f)):
            a, b, c = (vertices[index] for index in face)
            u, v = [b[i] - a[i] for i in range(3)], [c[i] - a[i] for i in range(3)]
            normal = (u[1]*v[2]-u[2]*v[1], u[2]*v[0]-u[0]*v[2], u[0]*v[1]-u[1]*v[0])
            length = math.sqrt(sum(n*n for n in normal))
            shade = int(90 + 140 * abs(normal[depth]) / length) if length else 90
            draw.polygon([projected[i] for i in face], fill=(shade, int(shade*.85), int(shade*.73)))
        draw.text((panel * 600 + 30, 25), view + " - " + label, fill="white")
    image.save(path)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("metadata", type=Path)
    parser.add_argument("streams", type=Path)
    parser.add_argument("--mesh", required=True, type=lambda value: int(value, 0))
    parser.add_argument("--skeleton", type=Path, required=True)
    parser.add_argument("--output-prefix", type=Path, required=True)
    args = parser.parse_args()
    metadata_id, _, metadata = read_snapshot(args.metadata)
    streams_id, _, streams = read_snapshot(args.streams)
    skeleton = json.loads(args.skeleton.read_text())
    if metadata_id != streams_id or metadata_id != (skeleton["pid"], int(skeleton["base"], 0)):
        parser.error("metadata, streams and skeleton need matching process/base identity")
    report, vertices, faces, influences = decode_mesh(metadata, streams, args.mesh, skeleton["joint_count"])
    for bone in report["bone_usage"]:
        bone["name_candidates"] = skeleton["joints"][bone["joint"]]["candidate_matches"]
    report["vertex_influences"] = influences
    args.output_prefix.with_suffix(".json").write_text(json.dumps(report, indent=2) + "\n")
    with args.output_prefix.with_suffix(".obj").open("w") as output:
        output.write("# Captured reference mesh; offline read-only research export\n")
        for vertex in vertices:
            output.write("v " + " ".join(f"{value:.7f}" for value in vertex) + "\n")
        for face in faces:
            output.write("f " + " ".join(str(index + 1) for index in face) + "\n")
    preview(vertices, faces, args.output_prefix.with_suffix(".png"))
    print(json.dumps({key: value for key, value in report.items() if key not in ("attributes", "vertex_influences")}, indent=2))
