"""Build owned SMesh-compatible records for the fitted imported breastplate.

Output is an address-free staging component, not a registered/equipped garment.
It uses captured donor format/control fields but owns its attribute tables and
GPU buffer descriptors. No original stream pointer is retained in those tables.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
from prepare_garment_upload import fnv64

PAYLOAD_OFFSET = 0x700000
RECORD_BYTES = 0x200
SHADER_OFFSET = 0x600000
ALLOCATION_BYTES = 0x800000
FORMATS = (66, 13, 51, 51, 23, 70, 56)
STRIDES = (8, 8, 8, 8, 4, 8, 4)
WIDTHS = (6, 2, 4, 4, 4, 8, 4)
SWIZZLES = (940, 516, 940, 940, 556, 4012, 4012)
STREAMS = ("positions", "positions", "normal-tangent", "normal-tangent", "uv", "joints", "weights")
ALIASES = (0, 6, 0, 4, 0, 0, 0)


def q(data, offset):
    return struct.unpack_from("<Q", data, offset)[0]


def validate_upload(image, report):
    if len(image) != ALLOCATION_BYTES or hashlib.sha256(image).hexdigest() != report["sha256"]:
        raise ValueError("upload image differs from its report")
    sections = {row["name"]: row for row in report["sections"]}
    if len(sections) != len(report["sections"]):
        raise ValueError("duplicate upload section")
    for row in sections.values():
        start, size = row["offset"], row["bytes"]
        if start < 4096 or size <= 0 or start+size > PAYLOAD_OFFSET:
            raise ValueError("upload section overlaps private mesh staging or is out of bounds")
        if hashlib.sha256(image[start:start+size]).hexdigest() != row["sha256"]:
            raise ValueError("upload section content differs")
    metadata = sections["geometry-metadata"]
    geometry = json.loads(image[metadata["offset"]:metadata["offset"]+metadata["bytes"]])
    vertices, triangles = geometry["vertices"], geometry["triangles"]
    if not 0 < vertices <= 65535 or not 0 < triangles <= 100000:
        raise ValueError("unsupported imported geometry count")
    if report["vertices"] != vertices or report["triangles"] != triangles:
        raise ValueError("geometry and upload reports disagree")
    indices = sections["indices"]
    if indices["bytes"] != triangles*6:
        raise ValueError("index section size differs from triangle count")
    if any(index[0] >= vertices for index in struct.iter_unpack("<H", image[indices["offset"]:indices["offset"]+indices["bytes"]])):
        raise ValueError("imported triangle index exceeds vertex count")
    for i, (name, alias, stride, width) in enumerate(zip(STREAMS, ALIASES, STRIDES, WIDTHS)):
        section = sections[name]
        if alias+(vertices-1)*stride+width > section["bytes"]:
            raise ValueError("attribute exceeds its owned stream")
        attribute = report["attributes"][i]
        if (attribute["format"], attribute["stride"], attribute["count"], attribute["upload_offset"]) != (
                FORMATS[i], stride, vertices, section["offset"]+alias):
            raise ValueError("imported attribute layout differs from captured shader input")
    position = list(geometry["position_offset"])+[geometry["position_scale"]]
    bounds = [geometry["position_normalized_bounds"][side][axis] for side in range(2) for axis in range(3)]
    if not all(math.isfinite(value) for value in position+bounds) or position[3] <= 0:
        raise ValueError("invalid imported position quantization")
    if any(not -1 <= bounds[axis] <= bounds[axis+3] <= 1 for axis in range(3)):
        raise ValueError("imported normalized bounds are invalid")
    return sections, vertices, triangles, position, bounds


def build(image, upload, capture):
    sections, vertices, triangles, position, bounds = validate_upload(image, upload)
    rows = {row["index"]: row for row in capture["matches"]}
    if not capture["read_only"] or any(index not in rows for index in range(4282, 4288)):
        raise ValueError("missing captured primary donor LOD chain")
    source_shader = int(capture["source_shader"], 0)
    payload = bytearray(6*RECORD_BYTES)
    fixups, records = [], []
    def pointer(offset, target):
        struct.pack_into("<Q", payload, offset, target)
        fixups.append({"offset": offset, "target_offset": target, "kind": "pointer64"})
    for lod in range(6):
        row = rows[4282+lod]
        template = row["mesh_template"]
        header, attrs, descriptors = (bytes.fromhex(template[key]) for key in ("header", "attributes", "descriptors"))
        if (len(header), template["attribute_count"], len(attrs), template["descriptor_count"], len(descriptors)) != (0xd0, 7, 168, 7, 112):
            raise ValueError("unsupported donor mesh record size")
        if q(header, 0x10) != source_shader or int(row["current_shader"], 0) != source_shader:
            raise ValueError("donor shader binding differs from captured baseline")
        if struct.unpack_from("<H", header, 0x70)[0] != 7 or header[0x7c] != 7:
            raise ValueError("donor header/table counts disagree")
        if any(header[0x90:]):
            raise ValueError("unsupported donor auxiliary data; cloning would retain unknown references")
        source_vertices = struct.unpack_from("<I", attrs, 20)[0]
        offset = lod*RECORD_BYTES
        payload[offset:offset+0xd0] = header
        # Keep the supported donor's control bytes, replace geometry-dependent
        # bounds, quantization, index count, resource identity and all streams.
        struct.pack_into("<6f", payload, offset+0x20, *bounds)
        struct.pack_into("<4f", payload, offset+0x38, *position)
        struct.pack_into("<Q", payload, offset+0x50, 0x594f54454d455348+lod)
        struct.pack_into("<I", payload, offset+0x74, triangles*3)
        pointer(offset+0x10, SHADER_OFFSET)
        pointer(offset+0x58, sections["indices"]["offset"])
        pointer(offset+0x60, PAYLOAD_OFFSET+offset+0xd0)
        pointer(offset+0x68, PAYLOAD_OFFSET+offset+0x180)
        for i in range(7):
            address, fmt, swizzle, stride, count = struct.unpack_from("<Q4I", attrs, i*24)
            words = struct.unpack_from("<4I", descriptors, i*16)
            if (fmt, swizzle, stride, count) != (FORMATS[i], SWIZZLES[i], STRIDES[i], source_vertices):
                raise ValueError("donor attribute format/count differs")
            expected = (address & 0xffffffff, (address >> 32) | (stride << 16), count, (fmt << 12) | swizzle)
            if words != expected:
                raise ValueError("donor CPU/GPU descriptors disagree or use unsupported flags")
            target = sections[STREAMS[i]]["offset"]+ALIASES[i]
            attr = offset+0xd0+i*24
            struct.pack_into("<Q4I", payload, attr, target, fmt, swizzle, stride, vertices)
            fixups.append({"offset": attr, "target_offset": target, "kind": "pointer64"})
            descriptor = offset+0x180+i*16
            struct.pack_into("<4I", payload, descriptor, target, stride << 16, vertices, words[3])
            fixups.append({"offset": descriptor, "target_offset": target, "kind": "buffer48"})
        records.append({"lod": lod, "binding_index": row["index"], "original_mesh": row["definition"],
                        "mesh_offset": PAYLOAD_OFFSET+offset, "source_vertices": source_vertices,
                        "vertices": vertices, "indices": triangles*3})
    data = bytes(payload)
    report = {"status": "address-free private SMesh staging; not attached to any actor or draw",
              "payload_offset": PAYLOAD_OFFSET, "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(),
              "fnv64": f"{fnv64(data):016x}",
              "upload_sha256": upload["sha256"], "source_identity": {key: capture[key] for key in ("pid", "start_sec", "start_usec")},
              "relocation_required": True, "records": records, "fixups": fixups,
              "limitations": ["all six donor LOD slots use the same imported geometry; no simplified LODs",
                              "native renderer instance attachment and node activation are not implemented here",
                              "no GPU lifetime or retirement contract is established by staging"]}
    return data, report


def relocate(data, report, base):
    if not base or base & 0x1ffff or base+ALLOCATION_BYTES > 1 << 48:
        raise ValueError("expected a 128KiB-aligned owned 48-bit mapping")
    if len(data) != report["bytes"] or hashlib.sha256(data).hexdigest() != report["sha256"]:
        raise ValueError("private mesh payload differs from relocation report")
    output = bytearray(data)
    for fixup in report["fixups"]:
        offset, target, kind = fixup["offset"], fixup["target_offset"], fixup["kind"]
        if not 0 <= target < ALLOCATION_BYTES or not 0 <= offset <= len(output)-8:
            raise ValueError("private mesh fixup out of bounds")
        value = base+target
        if kind == "pointer64":
            if q(output, offset) != target: raise ValueError("pointer fixup precondition differs")
            struct.pack_into("<Q", output, offset, value)
        elif kind == "buffer48":
            low, high = struct.unpack_from("<2I", output, offset)
            if low != target or high & 0xffff: raise ValueError("buffer fixup precondition differs")
            struct.pack_into("<2I", output, offset, value & 0xffffffff, (high & 0xffff0000) | (value >> 32))
        else:
            raise ValueError("unknown private mesh fixup")
    for lod in range(6):
        offset=lod*RECORD_BYTES
        flags=q(output,offset+0x18)
        index_count=struct.unpack_from("<I",output,offset+0x74)[0]
        # Match native0x15b3070: clear the borrowed nonresident bit46 and low24
        # triangle field, then publish the owned resident geometry's count.
        struct.pack_into("<Q",output,offset+0x18,(flags&~((1<<46)|0xffffff))|(index_count//3))
    return bytes(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fit", type=Path)
    parser.add_argument("--capture", type=Path, required=True)
    args = parser.parse_args()
    upload = json.loads((args.fit/"native-descriptor-upload.json").read_bytes())
    image = (args.fit/"native-descriptor-upload.bin").read_bytes()
    capture = json.loads(args.capture.read_bytes())
    data, report = build(image, upload, capture)
    (args.fit/"native-private-mesh.bin").write_bytes(data)
    (args.fit/"native-private-mesh.json").write_text(json.dumps(report, indent=2)+"\n")
    print(f"Prepared {len(report['records'])} private mesh records ({len(data)} bytes); not equipped")
    print(f"SHA256 {report['sha256']}")
    print(f"FNV64 {report['fnv64']}")
