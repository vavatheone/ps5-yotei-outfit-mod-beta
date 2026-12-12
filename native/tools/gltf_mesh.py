"""Bounded numeric decoding for embedded, uncompressed glTF 2 binary assets."""
import json
from pathlib import Path
import struct

import numpy as np

DTYPES={5120:"i1",5121:"u1",5122:"<i2",5123:"<u2",5125:"<u4",5126:"<f4"}
COMPONENTS={"SCALAR":1,"VEC2":2,"VEC3":3,"VEC4":4,"MAT4":16}


class Glb:
    def __init__(self,path):
        raw=Path(path).read_bytes()
        if len(raw)<20 or struct.unpack_from("<4sII",raw)!=(b"glTF",2,len(raw)):
            raise ValueError("incomplete/non-glTF2 binary")
        self.document=None; self.binary=None; cursor=12
        while cursor<len(raw):
            if cursor+8>len(raw): raise ValueError("truncated chunk")
            length,kind=struct.unpack_from("<II",raw,cursor); cursor+=8
            if length%4 or cursor+length>len(raw): raise ValueError("invalid chunk range")
            chunk=raw[cursor:cursor+length]; cursor+=length
            if kind==0x4e4f534a:
                if self.document is not None: raise ValueError("duplicate JSON")
                self.document=json.loads(chunk)
            elif kind==0x004e4942:
                if self.binary is not None: raise ValueError("multiple BIN chunks")
                self.binary=chunk
        if self.document is None or self.binary is None: raise ValueError("missing JSON/BIN")
        buffers=self.document.get("buffers",[])
        if len(buffers)!=1 or "uri"in buffers[0] or buffers[0]["byteLength"]>len(self.binary):
            raise ValueError("only one embedded binary buffer is supported")
        if set(self.document.get("extensionsRequired",[])) - {"KHR_mesh_quantization"}:
            raise ValueError("required compression/extension not numerically supported")

    def accessor(self,index):
        accessor=self.document["accessors"][index]
        if "sparse"in accessor: raise ValueError("sparse accessor unsupported")
        view=self.document["bufferViews"][accessor["bufferView"]]
        if view.get("buffer",0)!=0 or view.get("extensions"):
            raise ValueError("external/compressed buffer view unsupported")
        return decode_accessor(self.binary,view,accessor)

    def worlds(self):
        return world_matrices(self.document["nodes"])


def decode_accessor(binary,view,accessor):
    dtype=np.dtype(DTYPES[accessor["componentType"]]); width=COMPONENTS[accessor["type"]]
    count=accessor["count"]; size=dtype.itemsize*width
    stride=view.get("byteStride",size); within=accessor.get("byteOffset",0)
    start=view.get("byteOffset",0)+within
    extent=within+(count-1)*stride+size
    if not 0<count<=2000000 or stride<size or stride%dtype.itemsize or within<0 or start<0 or extent>view["byteLength"] or view.get("byteOffset",0)+view["byteLength"]>len(binary):
        raise ValueError("accessor range/stride outside embedded view")
    array=np.ndarray((count,width),dtype=dtype,buffer=binary,offset=start,strides=(stride,dtype.itemsize)).copy()
    if accessor.get("normalized") and dtype.kind in "iu":
        limit=np.iinfo(dtype).max
        array=np.maximum(-1.,array.astype(float)/limit) if dtype.kind=="i" else array.astype(float)/limit
    if dtype.kind=="f" and not np.isfinite(array).all(): raise ValueError("nonfinite accessor")
    return array


def local_matrix(node):
    if "matrix"in node:
        result=np.array(node["matrix"],dtype=float).reshape((4,4),order="F")
    else:
        x,y,z,w=node.get("rotation",(0,0,0,1))
        result=np.eye(4)
        result[:3,:3]=np.array(((1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)),
                              (2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)),
                              (2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)))) @ np.diag(node.get("scale",(1,1,1)))
        result[:3,3]=node.get("translation",(0,0,0))
    if not np.isfinite(result).all(): raise ValueError("nonfinite node transform")
    return result


def world_matrices(nodes):
    parents={}
    for parent,node in enumerate(nodes):
        for child in node.get("children",[]):
            if not 0<=child<len(nodes) or child in parents: raise ValueError("invalid/multiple node parent")
            parents[child]=parent
    result={}; visiting=set()
    def visit(index):
        if index in visiting: raise ValueError("cyclic node hierarchy")
        if index in result: return result[index]
        visiting.add(index)
        parent=visit(parents[index]) if index in parents else np.eye(4)
        result[index]=parent@local_matrix(nodes[index]); visiting.remove(index)
        return result[index]
    for index in range(len(nodes)): visit(index)
    return result
