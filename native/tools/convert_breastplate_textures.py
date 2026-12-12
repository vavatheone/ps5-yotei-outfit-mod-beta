"""Prepare address-free BC/SW4KB_S texture candidates, never a console patch.

Uses the observed 1024-square native clothing layouts. BC4 shader semantics,
normal-map handedness, descriptor ownership and upload/binding remain unverified.
"""
import argparse
import hashlib
import io
import json
from pathlib import Path
import struct

import numpy as np
from PIL import Image

from bake_aion2_material import srgb_to_linear,linear_to_srgb
from yotei_texture import decode_bc,pack_mip_chain,unpack_mip_chain


def encode_bc4(values):
    height,width=values.shape
    padded=np.pad(values,((0,(-height)%4),(0,(-width)%4)),mode="edge")
    blocks=padded.reshape(padded.shape[0]//4,4,padded.shape[1]//4,4).transpose(0,2,1,3).reshape(-1,16).astype(np.int16)
    a,b=blocks.max(axis=1),blocks.min(axis=1)
    palette=np.stack([a,b,*[((8-i)*a+(i-1)*b)//7 for i in range(2,8)]],axis=1)
    indices=np.argmin(np.abs(blocks[:,:,None]-palette[:,None,:]),axis=2)
    packed=np.zeros(len(blocks),dtype=np.uint64)
    for i in range(16): packed|=indices[:,i].astype(np.uint64)<<(3*i)
    output=np.empty((len(blocks),8),dtype=np.uint8); output[:,0]=a; output[:,1]=b
    for i in range(6): output[:,i+2]=(packed>>(8*i))&255
    return output.tobytes()


def pillow_bc(image,mode):
    stream=io.BytesIO()
    image.save(stream,format="DDS",pixel_format=mode)
    data=stream.getvalue()
    if data[:4]!=b"DDS ": raise ValueError("encoder did not return DDS")
    if mode=="DXT1":
        if data[84:88]!=b"DXT1": raise ValueError("unexpected BC1 encoding")
        return data[128:]
    if data[84:88]!=b"DX10" or struct.unpack_from("<I",data,128)[0] not in (82,83):
        raise ValueError("unexpected BC5 encoding")
    return data[148:]


def downsample(array):
    height,width=array.shape[:2]
    reshaped=array.reshape(max(1,height//2),2 if height>1 else 1,max(1,width//2),2 if width>1 else 1,*array.shape[2:])
    return reshaped.mean(axis=(1,3))


def color_mips(rgba):
    result=[]; current=rgba
    while True:
        result.append(current)
        if current.shape[:2]==(1,1): return result
        alpha=current[:,:,3:4]/255.
        premultiplied=srgb_to_linear(current[:,:,:3]/255.)*alpha
        new_alpha=downsample(alpha)
        rgb=downsample(premultiplied)/np.maximum(new_alpha,1e-12)
        current=np.concatenate((np.rint(linear_to_srgb(rgb)*255),np.rint(new_alpha*255)),axis=2).astype(np.uint8)


def normal_mips(rgb):
    result=[]; vector=rgb/255.*2-1
    while True:
        vector/=np.maximum(np.linalg.norm(vector,axis=2)[:,:,None],1e-12)
        result.append(np.rint(np.clip(vector*.5+.5,0,1)*255).astype(np.uint8))
        if vector.shape[:2]==(1,1): return result
        vector=downsample(vector)


def scalar_mips(values):
    result=[]; current=values.astype(float)
    while True:
        result.append(np.rint(current).astype(np.uint8))
        if current.shape==(1,1): return result
        current=downsample(current)


def convert(directory):
    output=directory/"native-texture-candidates"; output.mkdir(exist_ok=True)
    with Image.open(directory/"basecolor.png") as image: rgba=np.asarray(image.convert("RGBA"))
    with Image.open(directory/"occlusion-roughness-metallic.png") as image: arm=np.asarray(image.convert("RGB"))
    with Image.open(directory/"normal-opengl.png") as image: normals=np.asarray(image.convert("RGB"))
    if rgba.shape!=(1024,1024,4) or arm.shape!=(1024,1024,3) or normals.shape!=arm.shape:
        raise ValueError("observed target candidate requires 1024-square inputs")
    sources=[("basecolor",169,color_mips(rgba)),("normal-opengl",177,normal_mips(normals)),
             *[(name,175,scalar_mips(arm[:,:,channel])) for channel,name in enumerate(("occlusion","roughness","metalness"))]]
    report={"status":"offline format candidates only; not registered/bound/uploaded to game", "textures":[],
            "limitations":["native BC4 material parameter meaning has not been identified",
                           "candidate BC1 carries source sRGB bytes, while native descriptor is UNORM; shader colour-space handling unresolved",
                           "native tangent/normal-map handedness and alpha-test material variant need verification",
                           "no GPU memory ownership or resource registration established"]}
    for name,fmt,images in sources:
        levels=[]
        for image in images:
            if fmt==169:
                binary_alpha=image.copy(); binary_alpha[:,:,3]=np.where(image[:,:,3]>=85,255,0)
                encoded=pillow_bc(Image.fromarray(binary_alpha),"DXT1")
            elif fmt==177: encoded=pillow_bc(Image.fromarray(image),"BC5")
            else: encoded=encode_bc4(image)
            levels.append(encoded)
        packed,layout=pack_mip_chain(levels,1024,1024,16 if fmt==177 else 8)
        if unpack_mip_chain(packed,1024,1024,16 if fmt==177 else 8,10)!=levels:
            raise ValueError("mip chain roundtrip failed")
        raw=decode_bc(levels[0],1024,1024,fmt)
        if fmt==169:
            if not np.array_equal(raw[:,:,3]>=85,rgba[:,:,3]>=85): raise ValueError("BC1 threshold coverage changed")
            covered=rgba[:,:,3]>=85
            error=np.abs(raw[:,:,:3].astype(float)-rgba[:,:,:3])[covered].mean()
        elif fmt==177: error=np.abs(raw[:,:,:2].astype(float)-images[0][:,:,:2]).mean()
        else: error=np.abs(raw[:,:,0].astype(float)-images[0]).mean()
        path=output/f"{name}.sw4ks-bc{1 if fmt==169 else 5 if fmt==177 else 4}"
        path.write_bytes(packed)
        Image.fromarray(raw).save(output/f"{name}-roundtrip.png")
        report["textures"].append({"name":name,"file":path.name,"format":fmt,"swizzle_mode":5,
                                   "width":1024,"height":1024,"last_mip":10,"bytes":len(packed),
                                   "sha256":hashlib.sha256(packed).hexdigest(),"mip0_offset":layout[0]["offset"],
                                   "mip_levels":layout,"mean_absolute_byte_error_mip0":float(error),
                                   "error_scope":"covered pixels only" if fmt==169 else "stored channels"})
    (output/"conversion-report.json").write_text(json.dumps(report,indent=2)+"\n")
    print(json.dumps({"status":report["status"],"textures":[{k:v for k,v in row.items() if k!="mip_levels"} for row in report["textures"]]},indent=2))
    return report


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory",type=Path)
    args=parser.parse_args()
    convert(args.directory)
