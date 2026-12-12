"""Bake the public Questlog costume tint equations into portable PBR textures.

BaseColor is sRGB; Cstm, ARM and metadata colours are linear. This reproduces
the observed viewer's sequential RGBA mask mixes for the selected default dye,
not the complete Unreal/Yotei lighting, detail or anisotropic shader.
"""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from PIL import Image


def srgb_to_linear(value):
    value=np.asarray(value,dtype=float)
    return np.where(value<=.04045,value/12.92,((value+.055)/1.055)**2.4)


def linear_to_srgb(value):
    value=np.clip(np.asarray(value,dtype=float),0,1)
    return np.where(value<=.0031308,12.92*value,1.055*value**(1/2.4)-.055)


def tint_basecolour(base,mask,material,dyes=None):
    """Equivalent to successive mix(dyed, originalBase*tint[i], dyeMask[i])."""
    base=np.asarray(base)
    mask=np.asarray(mask)
    if base.ndim!=3 or base.shape[2]!=4 or mask.shape!=base.shape or base.dtype!=np.uint8 or mask.dtype!=np.uint8:
        raise ValueError("matching RGBA8 base-colour and linear mask arrays required")
    scalar=material.get("scalars",{}); vectors=material.get("vectors",{})
    original=srgb_to_linear(base[:,:,:3]/255.)
    dyed=original.copy()
    enabled=scalar.get("Use_ColorCustom",1)>0
    dyes={} if dyes is None else dyes
    for channel,name in enumerate("RGBA"):
        slot=round(scalar.get(f"CustomMask{name}_Use",0))
        if not enabled or slot not in (1,2,3,4): continue
        tint=np.asarray(dyes.get(slot,vectors.get(f"CustomMask{name}_Color",(1,1,1)))[:3],dtype=float)
        strength=float(scalar.get(f"CustomMask{name}_Value",1))
        if tint.shape!=(3,) or not np.isfinite(tint).all() or np.any(tint<0) or not np.isfinite(strength):
            raise ValueError("invalid linear dye colour/strength")
        alpha=mask[:,:,channel,None]/255.*strength
        dyed=dyed*(1-alpha)+(original*tint)*alpha
    result=base.copy()
    result[:,:,:3]=np.rint(linear_to_srgb(dyed)*255).astype(np.uint8)
    return result


def bake(source,output):
    if not output.is_dir(): raise ValueError("output directory must already exist")
    data=json.loads((source/"resource.json").read_text())
    material=data["data"]["parts"]["torso"]["mesh"]["materials"]["Armor_Aniso"]
    textures=material["textures"]
    with Image.open(source/textures["BaseColor"]) as image: base=np.asarray(image.convert("RGBA"))
    with Image.open(source/textures["Cstm"]) as image:
        if image.size!=(base.shape[1],base.shape[0]): raise ValueError("selected source mask/base dimensions differ")
        mask=np.asarray(image.convert("RGBA"))
    dyed=tint_basecolour(base,mask,material)
    Image.fromarray(base).save(output/"basecolor-source.png")
    Image.fromarray(dyed).save(output/"basecolor.png")
    with Image.open(source/textures["ARM"]) as image: arm=image.convert("RGB")
    arm.save(output/"occlusion-roughness-metallic.png")
    with Image.open(source/textures["NormalBase"]) as image: normal=np.array(image.convert("RGB"))
    normal[:,:,1]=255-normal[:,:,1] # viewer normalScale=(1,-1); glTF expects +Y
    Image.fromarray(normal).save(output/"normal-opengl.png")
    report={"source":"Questlog public dressing-room costume shader m_ in EU2OnQ9X.js",
            "item_id":"40100101","material":"Armor_Aniso","tints":"default resource vectors (no user dye override)",
            "basecolour_colourspace":"sRGB decoded to linear for dye mixing, then encoded to sRGB",
            "mask_colourspace":"linear RGBA8, no sRGB transform",
            "mix_order":"R, G, B, A; each mixes current result towards ORIGINAL base * channel tint",
            "linear_default_tints":{name:material["vectors"][f"CustomMask{name}_Color"][:3] for name in "RGBA"},
            "mask_strength":{name:material["scalars"].get(f"CustomMask{name}_Value",1) for name in "RGBA"},
            "mask_dye_slots":{name:material["scalars"].get(f"CustomMask{name}_Use",0) for name in "RGBA"},
            "alpha_preserved":bool(np.array_equal(base[:,:,3],dyed[:,:,3])),
            "changed_rgb_pixels":int(np.count_nonzero(np.any(base[:,:,:3]!=dyed[:,:,:3],axis=2))),
            "arm_channels":{"R":"ambient occlusion","G":"roughness","B":"metalness"},
            "normal_conversion":"source RGB with green inverted to match viewer normalScale(1,-1)",
            "limitations":["anisotropy and detail-normal overlays not reproduced","viewer lighting/tone mapping not baked",
                           "not a Yotei native GPU texture or material"],"files":[]}
    for name in ("basecolor-source.png","basecolor.png","occlusion-roughness-metallic.png","normal-opengl.png"):
        raw=(output/name).read_bytes()
        report["files"].append({"file":name,"bytes":len(raw),"sha256":hashlib.sha256(raw).hexdigest()})
    (output/"material-bake-report.json").write_text(json.dumps(report,indent=2)+"\n")
    print(json.dumps(report,indent=2))
    return report


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source",type=Path,default=Path("assets/aion2/star-of-the-stage-female"))
    parser.add_argument("--output",type=Path,default=Path("assets/aion2/star-of-the-stage-female/atsu-fit-chest2"))
    args=parser.parse_args()
    bake(args.source,args.output)
