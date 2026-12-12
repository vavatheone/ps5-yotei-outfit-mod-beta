"""Prepare a private BC4 alpha chain matching the imported BC1 coverage.

Texture slot8's observed parameter hash matches g_texalpha exactly. This
preparation does not publish any game pointer or claim a rendered result.
"""
import argparse
import hashlib
import json
from pathlib import Path
import numpy as np
from PIL import Image
from convert_breastplate_textures import encode_bc4,scalar_mips
from prepare_garment_upload import fnv64
from yotei_texture import pack_mip_chain,unpack_mip_chain,decode_bc


def build(rgba):
    if rgba.shape!=(1024,1024,4) or rgba.dtype!=np.uint8:
        raise ValueError("expected1024-square RGBA8 imported basecolor")
    coverage=np.where(rgba[:,:,3]>=85,255,0).astype(np.uint8)
    levels=[encode_bc4(level) for level in scalar_mips(coverage)]
    packed,layout=pack_mip_chain(levels,1024,1024,8)
    if unpack_mip_chain(packed,1024,1024,8,10)!=levels:
        raise ValueError("alpha tiled chain roundtrip differs")
    decoded=decode_bc(levels[0],1024,1024,175)[:,:,0]
    if not np.array_equal(decoded,coverage):raise ValueError("base alpha coverage changed in BC4")
    report={"status":"offline BC4 alpha candidate; not published",
        "parameter_name":"g_texalpha","parameter_hash":"0x29c702a1bdb9f131","slot":8,
        "format":175,"swizzle_mode":5,"width":1024,"height":1024,"last_mip":10,
        "threshold_matches_imported_bc1":85,"covered_pixels":int(np.count_nonzero(coverage)),
        "bytes":len(packed),"mip0_offset":layout[0]["offset"],
        "sha256":hashlib.sha256(packed).hexdigest(),"fnv64":f"{fnv64(packed):016x}",
        "rgba_sha256":hashlib.sha256(rgba.tobytes()).hexdigest(),
        "limitation":"native alpha threshold/pass behavior and visual result still require verification"}
    return packed,report


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument("fit",type=Path);args=parser.parse_args()
    with Image.open(args.fit/"basecolor.png") as source:rgba=np.asarray(source.convert("RGBA"))
    packed,report=build(rgba)
    (args.fit/"native-alpha-candidate.sw4ks-bc4").write_bytes(packed)
    (args.fit/"native-alpha-candidate.json").write_text(json.dumps(report,indent=2)+"\n")
    print(json.dumps(report,indent=2))
