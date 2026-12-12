"""Build an address-free, exact-byte torso patch from verified offline captures.

The console runner resolves group 64 / its six mesh pointers on every run.
Normal/tangent components are observed signed 10:10:10 values; high two bits
and position stream's trailing two bytes are preserved exactly.
"""
import argparse
import json
import math
from pathlib import Path
import struct

import numpy as np

from compare import read_snapshot
from mesh_skin import decode_mesh
from skeleton_report import covered_bytes
from torso_preview import TORSO_MESHES, enlarge, quantize, check_faces
from torso_shapes import deform

HEADER = struct.Struct("<8s4I")
RECORD = struct.Struct("<6I3Q")
MAGIC = b"YOTOR01\0"


def fnv(raw):
    result = 0xcbf29ce484222325
    for value in raw:
        result = ((result ^ value) * 0x100000001b3) & 0xffffffffffffffff
    return result


def unpack_direction(word):
    values = [(word >> shift) & 1023 for shift in (0,10,20)]
    return np.array([max(-1., (value-1024 if value >= 512 else value)/511.) for value in values])


def pack_direction(vector, original):
    vector = np.asarray(vector, dtype=float)
    length = np.linalg.norm(vector)
    if not math.isfinite(length) or length < 1e-8:
        raise ValueError("invalid direction")
    values = np.rint(np.clip(vector / length, -1, 1) * 511).astype(int)
    return (original & 0xc0000000) | sum((int(value) & 1023) << shift for value,shift in zip(values,(0,10,20)))


def jacobian(vertex, amount, preset=1):
    point = np.array(vertex, dtype=float)
    columns = []
    for axis in range(3):
        delta = np.zeros(3)
        delta[axis] = 1e-4
        columns.append((np.array(deform(point+delta,amount,preset))-np.array(deform(point-delta,amount,preset)))/2e-4)
    return np.array(columns).T


def update_frame(vertex, normal_word, tangent_word, amount, preset=1):
    matrix = jacobian(vertex, amount, preset)
    if np.linalg.det(matrix) <= 0.1:
        raise ValueError("deformation has invalid local Jacobian")
    normal = np.linalg.solve(matrix.T, unpack_direction(normal_word))
    normal /= np.linalg.norm(normal)
    tangent = matrix @ unpack_direction(tangent_word)
    tangent -= normal * np.dot(tangent, normal)
    return pack_direction(normal,normal_word), pack_direction(tangent,tangent_word)


def build(metadata, streams, amount, preset=1):
    records, summaries = [], []
    for lod,address in enumerate(TORSO_MESHES):
        mesh, vertices, faces, _ = decode_mesh(metadata,streams,address,677)
        count = len(vertices)
        encoded, proposed = quantize([deform(v,amount,preset) for v in vertices],mesh["position_offset_scale"])
        if check_faces(vertices,proposed,faces):
            raise ValueError("face inversion/collapse")
        pos = next(a for a in mesh["attributes"] if a["format"] == 66)
        frames = [a for a in mesh["attributes"] if a["format"] == 51]
        if len(frames) != 2 or any(a["stride"] != 8 or a["count"] != count for a in frames):
            raise ValueError("unsupported normal/tangent streams")
        if int(frames[1]["pointer"],0) != int(frames[0]["pointer"],0)+4:
            raise ValueError("normal/tangent pair is not interleaved")
        old_positions = covered_bytes(streams,int(pos["pointer"],0),count*8)
        old_frames = covered_bytes(streams,int(frames[0]["pointer"],0),count*8)
        new_positions, new_frames = bytearray(old_positions), bytearray(old_frames)
        modified = 0
        for index, vertex in enumerate(vertices):
            # Preserve every byte outside the deformation support.
            if deform(vertex,amount,preset) == tuple(vertex):
                continue
            start = index * 8
            new_positions[start:start+6] = encoded[index*6:index*6+6]
            normal,tangent = struct.unpack_from("<II",old_frames,start)
            struct.pack_into("<II",new_frames,start,*update_frame(vertex,normal,tangent,amount,preset))
            modified += 1
        old_bounds = covered_bytes(metadata,address+0x20,24)
        bounds = list(struct.unpack("<6f",old_bounds))
        offset = mesh["position_offset_scale"]
        for axis in range(3):
            values = [(v[axis]-offset[axis])/offset[3] for v in proposed]
            bounds[axis] = min(bounds[axis],min(values)-1/32767)
            bounds[axis+3] = max(bounds[axis+3],max(values)+1/32767)
        new_bounds = struct.pack("<6f",*bounds)
        for kind,attribute,original,replacement in ((0,0,old_bounds,new_bounds),
                (1,mesh["attributes"].index(pos),old_positions,bytes(new_positions)),
                (2,mesh["attributes"].index(frames[0]),old_frames,bytes(new_frames))):
            record = RECORD.pack(lod,kind,attribute,count,len(original),0,
                                 int(mesh["identifier"],0),fnv(original),fnv(replacement))
            records.append(record+original+replacement)
        summaries.append({"lod":lod,"vertices":count,"modified_vertices":modified,
                          "normal_encoding":"SNORM10x3; high bits preserved",
                          "position_trailing_bytes_preserved":True})
    body = b"".join(records)
    return HEADER.pack(MAGIC,1,6,len(records),HEADER.size+len(body))+body,summaries


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("metadata",type=Path)
    parser.add_argument("streams",type=Path)
    parser.add_argument("--amount",type=float,default=.4)
    parser.add_argument("--preset",type=int,choices=(1,2),default=1)
    parser.add_argument("--output",type=Path,required=True)
    args = parser.parse_args()
    identity,_,metadata = read_snapshot(args.metadata)
    other,_,streams = read_snapshot(args.streams)
    if identity != other:
        parser.error("capture process identities differ")
    patch,summary = build(metadata,streams,args.amount,args.preset)
    args.output.write_bytes(patch)
    print(json.dumps({"package":str(args.output),"bytes":len(patch),"amount":args.amount,"lods":summary},indent=2))
