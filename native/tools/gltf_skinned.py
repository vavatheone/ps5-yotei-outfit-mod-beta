"""Rest-pose skinned positions for every mesh of a glTF (applies joint world * inverseBind)."""
import json
import numpy as np
from pathlib import Path
def load(path):
    p=Path(path); g=json.loads(p.read_text()); B=(p.parent/g['buffers'][0]['uri']).read_bytes()
    def acc(i):
        a=g['accessors'][i]; v=g['bufferViews'][a['bufferView']]; n={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4,'MAT4':16}[a['type']]
        dt={5126:np.float32,5123:np.uint16,5125:np.uint32,5121:np.uint8,5122:np.int16}[a['componentType']]
        off=v.get('byteOffset',0)+a.get('byteOffset',0); stride=v.get('byteStride',0); cnt=a['count']; isz=np.dtype(dt).itemsize*n
        if stride and stride!=isz:
            raw=np.frombuffer(B,np.uint8,count=stride*cnt,offset=off).reshape(cnt,stride)[:,:isz].copy(); out=raw.view(dt).reshape(cnt,n)
        else: out=np.frombuffer(B,dt,count=cnt*n,offset=off).reshape(cnt,n)
        if a.get('normalized') and dt!=np.float32: out=out.astype(float)/np.iinfo(dt).max
        return out
    return p,g,acc
def local(n):
    if 'matrix' in n: return np.array(n['matrix'],float).reshape(4,4).T
    T=np.eye(4); T[:3,3]=n.get('translation',[0,0,0])
    x,y,z,w=n.get('rotation',[0,0,0,1]); R=np.array([[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],[2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],[2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]])
    S=np.diag(n.get('scale',[1,1,1])); M=np.eye(4); M[:3,:3]=R@S; return T@M
def worlds(g):
    parent={}
    for i,n in enumerate(g['nodes']):
        for c in n.get('children',[]): parent[c]=i
    W={}
    def w(i):
        if i in W: return W[i]
        m=local(g['nodes'][i]); W[i]=(w(parent[i])@m) if i in parent else m; return W[i]
    for i in range(len(g['nodes'])): w(i)
    return W,parent
def posed(path):
    p,g,acc=load(path); W,parent=worlds(g); out=[]
    for ni,n in enumerate(g['nodes']):
        if 'mesh' not in n: continue
        m=g['meshes'][n['mesh']]
        for pr in m['primitives']:
            P=acc(pr['attributes']['POSITION']).astype(float); Ph=np.c_[P,np.ones(len(P))]
            if 'skin' in n and 'JOINTS_0' in pr['attributes']:
                sk=g['skins'][n['skin']]; IBM=acc(sk['inverseBindMatrices']).reshape(-1,4,4).transpose(0,2,1)
                J=np.array([W[j] for j in sk['joints']])@IBM
                ji=acc(pr['attributes']['JOINTS_0']).astype(int); wt=acc(pr['attributes']['WEIGHTS_0']).astype(float)
                wt=wt/np.maximum(wt.sum(1,keepdims=True),1e-9)
                M=np.einsum('vk,vkij->vij',wt,J[ji]); X=np.einsum('vij,vj->vi',M,Ph)[:,:3]
                N=None
            else:
                X=(W[ni]@Ph.T).T[:,:3]
            out.append(dict(mesh=n['mesh'],name=m.get('name',''),mat=g['materials'][pr['material']]['name'] if 'material' in pr else '',
                            P=X,I=acc(pr['indices']).reshape(-1,3).astype(int),uv=acc(pr['attributes']['TEXCOORD_0']).astype(float),prim=pr))
    return p,g,acc,out
if __name__=='__main__':
    import sys
    p,g,acc,out=posed(sys.argv[1])
    for o in out: print(o['mesh'],o['mat'][-24:],len(o['P']),o['P'].min(0).round(2),o['P'].max(0).round(2))
