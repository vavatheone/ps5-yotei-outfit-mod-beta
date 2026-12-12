"""Fetch three explicitly linked female AION2 outfit parts and inspect the GLBs.

No crawling, account access, executable downloads, or console changes.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import urllib.request

CDN = "https://26z9clbm06.ufs.sh/f/"
PARTS = (
    ("body", "gf-0108-t04-body-35105819936181",
     "M3KtUJweBx2Qc2fb7611449942c3376d1a7442fbdc8a8331769b0",
     "M3KtUJweBx2Qc1c99a7e6b8a00ab7797b8ec9f36f5e071c1af953"),
    ("pants", "gf-0108-t04-pants-272619739378924",
     "M3KtUJweBx2Qcc48f2b59f4e293615953bf46b23160c9e8522632",
     "M3KtUJweBx2Qcdaa3d183b6bd2a2309c9784d6708e26f024b87e1"),
    ("boots", "gf-0108-t04-boots-204311327336103",
     "M3KtUJweBx2Qcfe8dd111fca98a72472a4fb21febbc6f7987497e",
     "M3KtUJweBx2Qc4431e15d08b021a2e8457d0cb95974af6e2f25da"),
)


def inspect_glb(data):
    if len(data) < 20:
        raise ValueError("incomplete GLB header")
    magic, version, total = struct.unpack_from("<4sII", data)
    if magic != b"glTF" or version != 2 or total != len(data):
        raise ValueError("not a complete glTF 2 binary")
    at, document, binary_size = 12, None, 0
    while at < len(data):
        if at + 8 > len(data):
            raise ValueError("truncated GLB chunk header")
        size, kind = struct.unpack_from("<II", data, at)
        at += 8
        if size % 4 or at + size > len(data):
            raise ValueError("invalid GLB chunk length")
        if kind == 0x4e4f534a:
            if document is not None:
                raise ValueError("duplicate GLB JSON chunk")
            document = json.loads(data[at:at + size].decode("utf-8"))
        elif kind == 0x004e4942:
            binary_size += size
        at += size
    if document is None or document.get("asset", {}).get("version") != "2.0":
        raise ValueError("missing glTF 2 JSON document")
    views, accessors = document.get("bufferViews", []), document.get("accessors", [])
    buffers = document.get("buffers", [])
    for view in views:
        index = view.get("buffer", 0)
        if index >= len(buffers):
            raise ValueError("buffer view refers to a missing buffer")
        buffer = buffers[index]
        # meshopt's fallback buffer can be virtual storage populated by the
        # decoder, rather than a second embedded BIN chunk.
        fallback = buffer.get("extensions", {}).get("EXT_meshopt_compression", {}).get("fallback", False)
        limit = buffer["byteLength"] if fallback or "uri" in buffer else binary_size
        if view.get("byteOffset", 0) + view["byteLength"] > limit:
            raise ValueError("buffer view exceeds its declared/embedded buffer")
        compressed = view.get("extensions", {}).get("EXT_meshopt_compression")
        if compressed:
            if compressed["buffer"] != 0 or compressed.get("byteOffset", 0) + compressed["byteLength"] > binary_size:
                raise ValueError("meshopt source exceeds embedded binary")
    primitives = []
    for mesh in document.get("meshes", []):
        for primitive in mesh.get("primitives", []):
            attrs = primitive.get("attributes", {})
            position = accessors[attrs["POSITION"]]
            indexed = accessors[primitive["indices"]]["count"] if "indices" in primitive else position["count"]
            primitives.append({"mesh": mesh.get("name"), "vertices": position["count"],
                "triangles": indexed // 3 if primitive.get("mode", 4) == 4 else None,
                "attributes": sorted(attrs), "has_joint_weights": "JOINTS_0" in attrs and "WEIGHTS_0" in attrs,
                "bounds_min": position.get("min"), "bounds_max": position.get("max")})
    external = [item["uri"] for category in ("buffers", "images") for item in document.get(category, [])
                if "uri" in item and not item["uri"].startswith("data:")]
    return {"generator": document.get("asset", {}).get("generator"),
        "nodes": len(document.get("nodes", [])), "meshes": len(document.get("meshes", [])),
        "skins": len(document.get("skins", [])),
        "joint_counts": [len(skin.get("joints", [])) for skin in document.get("skins", [])],
        "skinned_mesh_nodes": sum("skin" in node and "mesh" in node for node in document.get("nodes", [])),
        "materials": len(document.get("materials", [])), "images": len(document.get("images", [])),
        "embedded_images": sum("bufferView" in image or image.get("uri", "").startswith("data:")
                               for image in document.get("images", [])),
        "external_dependencies": external, "extensions_required": document.get("extensionsRequired", []),
        "primitives": primitives}


def download(url, destination, kind):
    if destination.exists():
        data = destination.read_bytes()
    else:
        request = urllib.request.Request(url, headers={"User-Agent": "Yotei-Outfit-Research/1.0"})
        with urllib.request.urlopen(request, timeout=90) as response:
            data = response.read((64 << 20) + 1)
        if len(data) > 64 << 20:
            raise ValueError("selected asset exceeds 64-MiB download limit")
    inspection = inspect_glb(data) if kind == "glb" else {"json_type": type(json.loads(data)).__name__}
    if not destination.exists():
        partial = destination.with_suffix(destination.suffix + ".part")
        partial.write_bytes(data)
        partial.replace(destination)
    return {"file": destination.name, "url": url, "bytes": len(data),
            "sha256": hashlib.sha256(data).hexdigest(), "inspection": inspection}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=Path("assets/aion2/netherworld-seeker-female"))
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    report = {"outfit": "Female Netherworld Seeker / Abyssal", "parts": [], "errors": [],
              "status": "source assets only; not fitted or converted for Yotei"}
    for part, slug, glb, materials in PARTS:
        entry = {"part": part, "page": "https://aion2.gg/database/models/" + slug, "files": []}
        for kind, identifier in (("glb", glb), ("json", materials)):
            destination = args.out / f"GF_0108_T04_{part}.{kind}"
            try:
                result = download(CDN + identifier, destination, kind)
                entry["files"].append(result)
                print(f"Verified {destination} ({result['bytes']:,} bytes)")
            except Exception as error:
                report["errors"].append({"file": destination.name, "error": str(error)})
                print(f"Download/validation failed for {destination}: {error}")
        report["parts"].append(entry)
    output = args.out / "inspection.json"
    output.write_text(json.dumps(report, indent=2) + "\n")
    print(f"Inspection/source manifest: {output}")
    if report["errors"]:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
