"""Build preserved size 1 and rounder size 2 packages and three-way previews."""
import argparse
import hashlib
import json
import math
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from compare import read_snapshot
from mesh_skin import decode_mesh,preview
from torso_patch import build,jacobian
from torso_preview import TORSO_MESHES,quantize,check_faces,write_obj
from torso_shapes import deform

SIZE1_SHA256="a050aea67e229f9683b2bb7a327598bdda64cbaf2342f5ec98308cfc44957856"


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("metadata",type=Path)
    parser.add_argument("streams",type=Path)
    parser.add_argument("--output",type=Path,required=True)
    args=parser.parse_args()
    if not args.output.is_dir(): parser.error("output directory must exist")
    identity,_,metadata=read_snapshot(args.metadata)
    other,_,streams=read_snapshot(args.streams)
    if identity!=other: parser.error("capture identities differ")
    reports=[]
    for preset in (1,2):
        package,summary=build(metadata,streams,.4,preset)
        digest=hashlib.sha256(package).hexdigest()
        if preset==1 and digest!=SIZE1_SHA256:
            raise ValueError("size 1 changed from the deployed original preset")
        (args.output/f"torso-size{preset}.bin").write_bytes(package)
        reports.append({"preset":preset,"sha256":digest,"package_bytes":len(package),"lods":summary})
    for lod,address in enumerate(TORSO_MESHES):
        mesh,original,faces,_=decode_mesh(metadata,streams,address,677)
        for preset in (0,1,2):
            _,proposed=quantize([deform(v,.4,preset) for v in original],mesh["position_offset_scale"])
            flips=check_faces(original,proposed,faces)
            if flips: raise ValueError(f"preset {preset} LOD {lod}: {flips} flipped faces")
            if preset:
                changed=[i for i,v in enumerate(original) if deform(v,.4,preset)!=tuple(v)]
                minimum=min(float(np.linalg.det(jacobian(original[i],.4,preset))) for i in changed)
                info=reports[preset-1]["lods"][lod]
                info.update({"min_jacobian_determinant":minimum,"flipped_triangles":flips,
                             "max_displacement":max(math.dist(a,b) for a,b in zip(original,proposed))})
            if lod==0:
                prefix=args.output/f"atsu-chest-size{preset}"
                preview(proposed,faces,prefix.with_suffix(".png"),reference=original,label=f"Size {preset}")
                write_obj(prefix.with_suffix(".obj"),proposed,faces)
    comparison=Image.new("RGB",(1800,900),"#20242b")
    draw=ImageDraw.Draw(comparison)
    for preset in (0,1,2):
        with Image.open(args.output/f"atsu-chest-size{preset}.png") as image:
            comparison.paste(image.resize((600,450)),(preset*600,40))
            comparison.paste(image.crop((600,0,1200,900)).resize((260,390)),(preset*600+170,500))
        draw.text((preset*600+30,15),f"SIZE {preset}: "+("Original" if preset==0 else "Preserved current" if preset==1 else "Larger / rounder proposal"),fill="white")
    comparison.save(args.output/"atsu-chest-presets.png")
    (args.output/"torso-presets-report.json").write_text(json.dumps(reports,indent=2)+"\n")
    print(json.dumps(reports,indent=2))


if __name__=="__main__": main()
