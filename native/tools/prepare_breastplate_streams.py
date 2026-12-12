"""Encode fitted garment into observed seven-attribute clothing stream layouts.

This writes address-free offline streams, not a game patch. Additional position
channel and tangent-sign convention remain candidates pending shader validation.
"""
import argparse
import hashlib
import json
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"yotei-outfit"))
from torso_patch import pack_direction,unpack_direction


def tangents(positions,normals,uv,faces):
    result=np.zeros_like(positions,dtype=float); bitangents=np.zeros_like(result)
    for face in faces:
        a,b,c=face
        edge1,edge2=positions[b]-positions[a],positions[c]-positions[a]
        delta1,delta2=uv[b]-uv[a],uv[c]-uv[a]
        determinant=delta1[0]*delta2[1]-delta1[1]*delta2[0]
        if abs(determinant)<=1e-12: continue
        tangent=(edge1*delta2[1]-edge2*delta1[1])/determinant
        bitangent=(edge2*delta1[0]-edge1*delta2[0])/determinant
        area=np.linalg.norm(np.cross(edge1,edge2))
        for i in face:
            result[i]+=tangent*area; bitangents[i]+=bitangent*area
    result-=normals*np.einsum("ij,ij->i",result,normals)[:,None]
    lengths=np.linalg.norm(result,axis=1)
    for i in np.flatnonzero(lengths<=1e-10):
        axis=np.eye(3)[np.argmin(abs(normals[i]))]
        result[i]=np.cross(normals[i],axis)
    result/=np.maximum(np.linalg.norm(result,axis=1)[:,None],1e-12)
    signs=np.where(np.einsum("ij,ij->i",np.cross(normals,result),bitangents)<0,-1,1)
    return result,signs


def build_streams(positions,normals,uv,faces,joints,weights):
    count=len(positions)
    if not 3<=count<=65535 or positions.shape!=(count,3) or normals.shape!=positions.shape or uv.shape!=(count,2) or joints.shape!=(count,4) or weights.shape!=joints.shape:
        raise ValueError("unsupported attribute dimensions")
    if not all(np.isfinite(array).all() for array in (positions,normals,uv)) or faces.ndim!=2 or faces.shape[1]!=3 or faces.min()<0 or faces.max()>=count:
        raise ValueError("invalid vertex data or triangle indices")
    if np.any(joints<0) or np.any(joints>=677) or np.any(weights<0) or np.any(weights>255) or np.any(weights.sum(axis=1)!=255):
        raise ValueError("invalid Atsu joint indices or normalized weights")
    offset=(positions.min(axis=0)+positions.max(axis=0))/2
    scale=float(np.max(positions.max(axis=0)-positions.min(axis=0))/2+.05)
    quantized=np.rint((positions-offset)/scale*32767)
    if np.any(abs(quantized)>32767): raise ValueError("position overflow")
    position_stream=np.zeros((count,4),dtype="<i2"); position_stream[:,:3]=quantized.astype("<i2")
    normals=normals.astype(float); normals/=np.maximum(np.linalg.norm(normals,axis=1)[:,None],1e-12)
    tangent,sign=tangents(positions,normals,uv,faces)
    frames=np.array([(pack_direction(n,0),pack_direction(t,0)) for n,t in zip(normals,tangent)],dtype="<u4")
    uv_half=uv.astype("<f2")
    if not np.isfinite(uv_half).all(): raise ValueError("half-float UV overflow")
    decoded=position_stream[:,:3].astype(float)/32767*scale+offset
    normal_error=max(float(np.linalg.norm(unpack_direction(int(word))-normal)) for word,normal in zip(frames[:,0],normals))
    raw={"positions.bin":position_stream.tobytes(),"normal-tangent.bin":frames.tobytes(),"uv.bin":uv_half.tobytes(),
         "joints.bin":joints.astype("<i2").tobytes(),"weights.bin":weights.astype("u1").tobytes(),
         "indices.bin":faces.astype("<u2").tobytes()}
    attributes=[{"semantic":name,"file":file,"format":fmt,"stride":stride,"byte_offset":within,"count":count}
                for name,file,fmt,stride,within in (
                    ("position","positions.bin",66,8,0),("extra_position_channel_candidate","positions.bin",13,8,6),
                    ("normal","normal-tangent.bin",51,8,0),("tangent","normal-tangent.bin",51,8,4),
                    ("uv","uv.bin",23,4,0),("joints","joints.bin",70,8,0),("weights","weights.bin",56,4,0))]
    report={"status":"offline native-stream candidates, not a loadable/registered garment",
            "vertices":count,"triangles":len(faces),"position_offset":offset.tolist(),"position_scale":scale,
            "position_normalized_bounds":[((decoded-offset)/scale).min(axis=0).tolist(),((decoded-offset)/scale).max(axis=0).tolist()],
            "max_position_quantization_error":float(abs(decoded-positions).max()),"max_normal_vector_error":normal_error,
            "max_uv_half_error":float(abs(uv_half.astype(float)-uv).max()),"positive_tangent_sign_vertices":int(np.count_nonzero(sign>0)),
            "negative_tangent_sign_vertices":int(np.count_nonzero(sign<0)),"attributes":attributes,
            "limitations":["seven-attribute format matches captured material candidate metadata, not a verified shader input contract",
                           "extra position-channel candidate is zero-filled, as observed in the sampled fallback positions",
                           "packed frame high bits are zero; source-derived tangent handedness is exported separately for later validation",
                           "no per-LOD geometry simplification, native draw structure, allocation or registration is created"]}
    raw["tangent-handedness.i8"]=sign.astype("i1").tobytes()
    return raw,report


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fit",type=Path)
    args=parser.parse_args()
    output=args.fit.parent/"native-stream-candidates"; output.mkdir(exist_ok=True)
    with np.load(args.fit,allow_pickle=False) as fit:
        raw,report=build_streams(*(fit[name] for name in ("positions","normals","uv","triangles","joints","weights")))
    report["files"]=[]
    for name,data in raw.items():
        (output/name).write_bytes(data)
        report["files"].append({"file":name,"bytes":len(data),"sha256":hashlib.sha256(data).hexdigest()})
    (output/"stream-report.json").write_text(json.dumps(report,indent=2)+"\n")
    print(json.dumps(report,indent=2))
