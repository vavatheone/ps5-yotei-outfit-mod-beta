"""Decode and prepare an offline Atsu fit of Star of the Stage's garment.

Exports the actual Armor_Aniso geometry, preserving UVs and material sources.
This is a fitting proposal, not a Yotei runtime patch or material conversion.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import sys

import numpy as np

from gltf_mesh import Glb,world_matrices
from bake_aion2_material import bake

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"yotei-outfit"))
from compare import read_snapshot
from mesh_skin import decode_mesh,preview
from torso_patch import jacobian
from torso_shapes import deform


def nearest_surface(points,vertices,faces):
    """Closest triangle points and barycentrics, including edge/vertex regions."""
    triangles=vertices[np.asarray(faces)]
    a,b,c=triangles[:,0],triangles[:,1],triangles[:,2]
    ab,ac=b-a,c-a
    aa=np.einsum("ij,ij->i",ab,ab); cc=np.einsum("ij,ij->i",ac,ac)
    cross=np.einsum("ij,ij->i",ab,ac); denominator=aa*cc-cross*cross
    result=[]
    for start in range(0,len(points),32):
        p=points[start:start+32,None,:]
        ap=p-a
        dot0=np.einsum("pfi,fi->pf",ap,ab); dot1=np.einsum("pfi,fi->pf",ap,ac)
        safe=np.where(abs(denominator)>1e-12,denominator,1.)
        u=(cc*dot0-cross*dot1)/safe; v=(aa*dot1-cross*dot0)/safe
        bary=np.stack((1-u-v,u,v),axis=2)
        candidate=a+u[:,:,None]*ab+v[:,:,None]*ac
        distance=np.sum((candidate-p)**2,axis=2)
        distance[(bary.min(axis=2)<0)|(abs(denominator)[None,:]<=1e-12)]=np.inf
        for first,second,bi,bj in ((a,b,0,1),(a,c,0,2),(b,c,1,2)):
            edge=second-first
            length=np.maximum(np.einsum("ij,ij->i",edge,edge),1e-20)
            t=np.clip(np.einsum("pfi,fi->pf",p-first,edge)/length,0,1)
            closest=first+t[:,:,None]*edge
            squared=np.sum((closest-p)**2,axis=2)
            replace=squared<distance
            edge_bary=np.zeros_like(bary); edge_bary[:,:,bi]=1-t; edge_bary[:,:,bj]=t
            candidate=np.where(replace[:,:,None],closest,candidate)
            bary=np.where(replace[:,:,None],edge_bary,bary)
            distance=np.minimum(distance,squared)
        selected=np.argmin(distance,axis=1)
        for i,index in enumerate(selected):
            result.append((int(index),candidate[i,index],bary[i,index],float(np.sqrt(distance[i,index]))))
    return result


def quantize_weights(weights):
    selected=np.argsort(-weights,axis=1)[:,:4]
    values=np.take_along_axis(weights,selected,axis=1)
    totals=values.sum(axis=1)
    if np.any(totals<=0): raise ValueError("unweighted fitted vertex")
    scaled=values/totals[:,None]*255
    rounded=np.floor(scaled).astype(int)
    for row in range(len(rounded)):
        order=np.argsort(-(scaled[row]-rounded[row]))
        rounded[row,order[:255-int(rounded[row].sum())]]+=1
    return selected.astype(np.uint16),rounded.astype(np.uint8),1-totals


def vertex_normals(vertices,faces,fallback=None):
    faces=np.asarray(faces)
    triangles=np.asarray(vertices)[faces]
    geometric=np.cross(triangles[:,1]-triangles[:,0],triangles[:,2]-triangles[:,0])
    normals=np.zeros_like(vertices,dtype=float)
    for corner in range(3): np.add.at(normals,faces[:,corner],geometric)
    length=np.linalg.norm(normals,axis=1)
    if fallback is not None: normals[length<1e-10]=fallback[length<1e-10]
    return normals/np.maximum(np.linalg.norm(normals,axis=1)[:,None],1e-12)


def surface_clearance(points,body,faces,body_normals):
    closest=nearest_surface(points,body,faces)
    triangles=np.array([entry[0] for entry in closest])
    bary=np.array([entry[2] for entry in closest])
    normals=(body_normals[np.asarray(faces)[triangles]]*bary[:,:,None]).sum(axis=1)
    normals/=np.maximum(np.linalg.norm(normals,axis=1)[:,None],1e-12)
    projected=np.array([entry[1] for entry in closest])
    signed=np.einsum("ij,ij->i",points-projected,normals)
    return signed,normals,closest


def supported_surface_samples(closest,faces):
    """The open neck/arm cut edges do not define an inside/outside volume."""
    edges=Counter(tuple(sorted((face[i],face[(i+1)%3]))) for face in faces for i in range(3))
    supported=[]
    for triangle,_,bary,_ in closest:
        face=faces[triangle]
        boundary=False
        for opposite in range(3):
            edge=tuple(sorted((face[(opposite+1)%3],face[(opposite+2)%3])))
            if bary[opposite]<=1e-7 and edges[edge]==1: boundary=True
        supported.append(not boundary)
    return np.array(supported,dtype=bool)


def fit_clearance(points,body,faces,clearance=.3,iterations=8):
    """Resolve vertex penetrations against this open reference torso only.

    Positive normal clearance does not establish collision-free triangles or
    animation; callers also report face-centre samples and unresolved vertices.
    """
    body_normals=vertex_normals(body,faces)
    current=np.array(points,copy=True,dtype=float)
    signed_before,_,initial_closest=surface_clearance(current,body,faces,body_normals)
    initial_support=supported_surface_samples(initial_closest,faces)
    for _ in range(iterations):
        signed,normals,near=surface_clearance(current,body,faces,body_normals)
        support=supported_surface_samples(near,faces)
        correction=np.clip(clearance-signed,0,2.)
        correction[~support]=0
        if correction.max()<1e-4: break
        current+=correction[:,None]*normals
    signed,_,closest=surface_clearance(current,body,faces,body_normals)
    support=supported_surface_samples(closest,faces)
    report={"clearance_target":clearance,"initial_inside_vertices":int(np.count_nonzero((signed_before<0)&initial_support)),
            "remaining_inside_vertices":int(np.count_nonzero((signed<-.001)&support)),
            "below_target_vertices":int(np.count_nonzero((signed<clearance-.001)&support)),
            "open_boundary_unclassified_vertices":int(np.count_nonzero(~support)),
            "minimum_supported_vertex_clearance":float(signed[support].min()) if np.any(support) else None,
            "maximum_clearance_displacement":float(np.linalg.norm(current-points,axis=1).max()),
            "note":"Interpolated closest-surface normals on an open torso; not a full collision/animation proof."}
    return current,closest,report


def refine_face_clearance(points,garment_faces,body,body_faces,clearance=.3,iterations=8):
    """Resolve supported face-centre penetrations missed by vertex-only fitting."""
    current=np.array(points,copy=True)
    body_normals=vertex_normals(body,body_faces)
    faces=np.asarray(garment_faces)
    for _ in range(iterations):
        signed,normals,closest=surface_clearance(current[faces].mean(axis=1),body,body_faces,body_normals)
        support=supported_surface_samples(closest,body_faces)
        deficit=np.where(support,np.clip(clearance-signed,0,1.5),0)
        if deficit.max()<.002: break
        # A shared vertex follows its incident penetrating faces. Subsequent
        # closest-surface checks correct local re-entry on curved body regions.
        movement=np.zeros_like(current); counts=np.zeros(len(current))
        changed=deficit>.002
        for corner in range(3):
            np.add.at(movement,faces[changed,corner],normals[changed]*deficit[changed,None])
            np.add.at(counts,faces[changed,corner],1)
        current+=movement/np.maximum(counts[:,None],1)
        current,_,_=fit_clearance(current,body,body_faces,clearance,iterations=3)
    return current


def write_obj(path,positions,normals,uvs,faces):
    with path.open("w") as output:
        output.write("# Offline fit proposal; not installed into Yotei\nmtllib breastplate.mtl\nusemtl Armor_Aniso\n")
        for p in positions: output.write("v "+" ".join(f"{value:.7f}" for value in p)+"\n")
        for uv in uvs: output.write(f"vt {uv[0]:.7f} {1-uv[1]:.7f}\n")
        for n in normals: output.write("vn "+" ".join(f"{value:.7f}" for value in n)+"\n")
        for face in faces: output.write("f "+" ".join(f"{i+1}/{i+1}/{i+1}" for i in face)+"\n")


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source",type=Path,default=Path("assets/aion2/star-of-the-stage-female"))
    parser.add_argument("--metadata",type=Path,default=Path("toolchain/yotei-outfit-captures/capture-0035/memory.snap"))
    parser.add_argument("--streams",type=Path,default=Path("toolchain/yotei-outfit-captures/capture-0037/memory.snap"))
    parser.add_argument("--skeleton",type=Path,default=Path("toolchain/yotei-outfit-captures/atsu-skeleton-report.json"))
    parser.add_argument("--chest",type=int,choices=(0,1,2),default=2)
    parser.add_argument("--clearance",type=float,default=.3)
    args=parser.parse_args()
    output=args.source/f"atsu-fit-chest{args.chest}"
    output.mkdir(exist_ok=True)
    glb=Glb(args.source/"GF_Flower_01_body.glb")
    document=glb.document
    mesh_node=next(i for i,node in enumerate(document["nodes"]) if "mesh"in node and "skin"in node)
    if not np.allclose(glb.worlds()[mesh_node],np.eye(4),atol=1e-5):
        raise ValueError("nonidentity source mesh transform needs explicit handling")
    primitive=next(p for p in document["meshes"][document["nodes"][mesh_node]["mesh"]]["primitives"]
                   if document["materials"][p["material"]]["name"]=="Armor_Aniso")
    attributes=primitive["attributes"]
    indices=glb.accessor(primitive["indices"]).ravel()
    used=np.unique(indices); reverse=np.full(glb.accessor(attributes["POSITION"]).shape[0],-1,dtype=int)
    reverse[used]=np.arange(len(used))
    faces=reverse[indices].reshape((-1,3))[:,[0,2,1]] # axis swap reflects handedness
    source=glb.accessor(attributes["POSITION"])[used].astype(float)
    normals=glb.accessor(attributes["NORMAL"])[used].astype(float)
    uvs=glb.accessor(attributes["TEXCOORD_0"])[used]
    skeleton=json.loads(args.skeleton.read_text())
    target_nodes=[{"translation":row["bind_translation_xyzw"][:3],"rotation":row["bind_rotation_xyzw"],
                   "scale":row["bind_scale_xyzw"][:3],"children":row["children"]} for row in skeleton["joints"]]
    target_worlds=world_matrices(target_nodes); source_worlds=glb.worlds()
    by_name={node.get("name"):i for i,node in enumerate(document["nodes"])}
    axis=np.array(((0.,1.,0.),(1.,0.,0.),(0.,0.,1.)))
    source_hips=axis@source_worlds[by_name["Bip001-Pelvis"]][:3,3]
    source_neck=axis@source_worlds[by_name["Bip001-Neck"]][:3,3]
    target_hips=target_worlds[1][:3,3]; target_neck=target_worlds[9][:3,3]
    z_scale=(target_neck[2]-target_hips[2])/(source_neck[2]-source_hips[2])
    source_shoulders=[source_worlds[by_name[f"Bip001-{side}-UpperArm"]][0,3] for side in ("L","R")]
    y_scale=abs((target_worlds[15][1,3]-target_worlds[52][1,3])/(source_shoulders[0]-source_shoulders[1]))
    offset_hips=target_hips[0]-source_hips[0]; offset_neck=target_neck[0]-source_neck[0]
    slope=(offset_neck-offset_hips)/(source_neck[2]-source_hips[2])
    converted=source@axis.T
    baseline=converted.copy()
    baseline[:,0]+=offset_hips+(converted[:,2]-source_hips[2])*slope
    baseline[:,1]*=y_scale
    baseline[:,2]=target_hips[2]+(converted[:,2]-source_hips[2])*z_scale
    positions=np.array([deform(point,.4,args.chest) for point in baseline])
    linear=np.array(((1,0,slope),(0,y_scale,0),(0,0,z_scale)))@axis
    normals=normals@np.linalg.inv(linear)
    for i,point in enumerate(baseline):
        if args.chest: normals[i]=np.linalg.solve(jacobian(point,.4,args.chest).T,normals[i])
    normals/=np.maximum(np.linalg.norm(normals,axis=1)[:,None],1e-12)
    identity,_,metadata=read_snapshot(args.metadata); other,_,streams=read_snapshot(args.streams)
    if identity!=other or identity!=(skeleton["pid"],int(skeleton["base"],0)): raise ValueError("target capture identities differ")
    _,body,body_faces,body_influences=decode_mesh(metadata,streams,0x8032b04630,skeleton["joint_count"])
    body=np.array([deform(point,.4,args.chest) for point in body])
    if not np.isfinite(args.clearance) or not 0<=args.clearance<=1:
        parser.error("clearance must be in [0,1]")
    uncorrected_positions=positions.copy()
    positions,closest,clearance_report=fit_clearance(positions,body,body_faces,args.clearance)
    initial_clearance_report=clearance_report
    positions=refine_face_clearance(positions,faces,body,body_faces,args.clearance)
    positions,closest,clearance_report=fit_clearance(positions,body,body_faces,args.clearance)
    clearance_report["initial_inside_vertices"]=initial_clearance_report["initial_inside_vertices"]
    clearance_report["initial_vertex_resolution_maximum_displacement"]=initial_clearance_report["maximum_clearance_displacement"]
    clearance_report["maximum_clearance_displacement"]=float(np.linalg.norm(positions-uncorrected_positions,axis=1).max())
    normals=vertex_normals(positions,faces,normals)
    centroid_signed,_,centroid_closest=surface_clearance(positions[faces].mean(axis=1),body,body_faces,vertex_normals(body,body_faces))
    centroid_support=supported_surface_samples(centroid_closest,body_faces)
    clearance_report["inside_supported_face_centres"]=int(np.count_nonzero((centroid_signed<-.001)&centroid_support))
    clearance_report["open_boundary_unclassified_face_centres"]=int(np.count_nonzero(~centroid_support))
    clearance_report["minimum_supported_face_centre_clearance"]=float(centroid_signed[centroid_support].min()) if np.any(centroid_support) else None
    dense=np.zeros((len(body),skeleton["joint_count"]))
    for vertex,influences in enumerate(body_influences):
        for joint,weight in influences: dense[vertex,joint]=weight/255
    transferred=np.array([sum(dense[body_faces[triangle][corner]]*bary[corner] for corner in range(3))
                          for triangle,_,bary,_ in closest])
    joints,weights,dropped=quantize_weights(transferred)
    np.savez_compressed(output/"breastplate-fit.npz",positions=positions.astype(np.float32),
                        normals=normals.astype(np.float32),uv=uvs.astype(np.float32),
                        triangles=faces.astype(np.uint16),joints=joints,weights=weights,
                        body=body.astype(np.float32),body_triangles=np.asarray(body_faces,dtype=np.uint16))
    bake(args.source,output)
    (output/"breastplate.mtl").write_text("newmtl Armor_Aniso\nKd 1 1 1\nmap_Kd basecolor.png\n# Default RGBA dye masks baked in linear colour space.\n# Anisotropic lighting is not reproduced by this basic MTL.\n")
    write_obj(output/"breastplate-fit.obj",positions,normals,uvs,faces)
    combined=np.concatenate((body,positions))
    combined_faces=[*body_faces,*[(np.array(face)+len(body)).tolist() for face in faces]]
    preview(combined,combined_faces,output/"fit-preview.png",label="Offline garment fit proposal")
    distance=np.array([entry[3] for entry in closest])
    report={"status":"offline proposal only; not applied to console","item_id":"40100101","resource":"armor:GF_Flower_01",
            "material":"Armor_Aniso","chest_preset":args.chest,"vertices":len(positions),"triangles":len(faces),
            "source_skin_joints":len(document["skins"][0]["joints"]),
            "target_joint_ids":sorted(int(j) for j in np.unique(joints[weights>0])),
            "weights_sum_255":bool(np.all(weights.sum(axis=1)==255)),
            "max_discarded_skin_weight":float(dropped.max()),"median_surface_distance":float(np.median(distance)),
            "max_surface_distance":float(distance.max()),"z_scale":float(z_scale),"lateral_scale":float(y_scale),
            "bounds":[positions.min(axis=0).tolist(),positions.max(axis=0).tolist()],"clearance":clearance_report,
            "remaining":["visual fit and clipping adjustment under animation","native donor/draw-group selection",
                         "Yotei material/texture conversion and per-garment binding","reversible native overlay loader"]}
    (output/"fit-report.json").write_text(json.dumps(report,indent=2)+"\n")
    print(json.dumps(report,indent=2))


if __name__=="__main__": main()
