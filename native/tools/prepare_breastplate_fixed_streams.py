"""Build corrected garment vertex streams for the native armour shader.

Verified on console (Dec 2026, PPSA26344 02.002):
- format 23 UV is 16_16_UNORM (donor 3644..64355), and the group321 armour
  material samples its material texture at UV*15 (constant block row0 =
  (15,0,0,15)), so the atlas UV is stored as uv/15;
- format 13 at position+6 (16_FLOAT) must be 1.0 (0x3C00, donor and body);
  0 renders the garment black;
- joints stay positive global skeleton indices (no remap needed).
Halter strap strips above the cup tips face the neck (AION draws them
double-sided; Yotei culls back faces), so triangles above `flip_z` whose
face normal points toward the neck axis get reversed winding and negated
vertex normals. The fit left the halter straps/neck ring inside the neck and trapezius (open
torso boundary). Either clamp them radially outside the neck (`strap_push`
margin, plus optional `side_push`) or glue them onto the torso surface with an
offset along the skin normal (`surface`).
The streams are written over the owned upload section 0x1000..0xd000.
"""
import argparse
from pathlib import Path
import numpy as np

BASE=0x1000;SIZE=0x12000
SECTIONS={"positions":(4096,13272),"normal-tangent":(17408,13272),"uv":(30720,6636),"joints":(37376,13272),"weights":(50688,6636),"indices":(57344,17586)}
UV_SCALE=15.0

# Atsu skeleton joints the garment uses that the group321 donor's draws do not
# (only donor-referenced joints have matrices); remapped to the nearest donor
# ancestor (or c_spine for c_hips). Derived from the live donor dump.
JOINT_REMAP={1:2,9:7,10:7,14:7,16:7,54:53}

def _neck_axis(body):
    return body[body[:,2]>body[:,2].max()-1.6][:,:2].mean(0)

def _surface_snap(P,body,bt,offset,z0=145.0):
    """Lift vertices above z0 along the local skin normal to clear the torso by offset."""
    fn=np.cross(body[bt[:,1]]-body[bt[:,0]],body[bt[:,2]]-body[bt[:,0]])
    vn=np.zeros_like(body)
    for k in range(3): np.add.at(vn,bt[:,k],fn)
    vn/=np.linalg.norm(vn,axis=1,keepdims=True)+1e-12
    if (vn*(body-body.mean(0))).sum(1).mean()<0: vn=-vn
    moved=P.copy();sel=np.nonzero(P[:,2]>=z0)[0]
    for i in sel:
        d=np.linalg.norm(body-P[i],axis=1);k=np.argsort(d)[:4];w=1/(d[k]+1e-6);w/=w.sum()
        base=(body[k]*w[:,None]).sum(0);nn=(vn[k]*w[:,None]).sum(0);nn/=np.linalg.norm(nn)+1e-12
        # The open neck cut has upward normals; keep the lift mostly
        # horizontal there (the header's position bounds end at z~150.3).
        nn[2]=min(nn[2],0.25);nn/=np.linalg.norm(nn)+1e-12
        ramp=np.clip((P[i,2]-z0)/1.5,0,1)
        # Move only along the skin normal, until clear by `offset` (keeps width).
        depth=offset-float(np.dot(P[i]-base,nn))
        if depth>0: moved[i]=P[i]+nn*depth*ramp
    print(f"surface snap offset {offset}: {len(sel)} vertices")
    return moved

def _neck_clamp(P,body,margin,side_push):
    axis=_neck_axis(body)
    bd=body[:,:2]-axis;br=np.linalg.norm(bd,axis=1);bth=np.arctan2(bd[:,1],bd[:,0])
    d2=P[:,:2]-axis;r=np.linalg.norm(d2,axis=1);th=np.arctan2(d2[:,1],d2[:,0])
    moved=P.copy();changed=0
    for i in np.nonzero(P[:,2]>=145.0)[0]:
        dth=np.abs((bth-th[i]+np.pi)%(2*np.pi)-np.pi)
        near=(np.abs(body[:,2]-P[i,2])<1.0)&(dth<np.radians(12))
        if not near.any(): continue
        target=br[near].max()+margin
        if r[i]<target: moved[i,:2]=axis+d2[i]/max(r[i],1e-6)*target;changed+=1
    print(f"neck clamp margin {margin}: {changed} vertices moved")
    if side_push:
        d2=moved[:,:2]-axis;r=np.linalg.norm(d2,axis=1)
        ang=np.degrees(np.abs(np.arctan2(d2[:,1],d2[:,0])))
        extra=side_push*np.clip((P[:,2]-145.0)/2.0,0,1)*np.clip((ang-10.0)/20.0,0,1)
        moved[:,:2]=axis+d2/np.maximum(r,1e-6)[:,None]*(r+extra)[:,None]
        print(f"side push {side_push}: {int((extra>0.01).sum())} vertices")
    return moved

NECK_LINE=np.array([[-0.67,146.26],[0.61,150.95],[1.83,155.66]])  # (x,z) of c_neck/c_neck1/c_neck2 bind pose

def _neck_centre(z):
    return float(np.interp(z,NECK_LINE[:,1],NECK_LINE[:,0])),0.0

def _route(P,Q,body,vn,neck_radius,lift,shoulder_lift,z_lo=146.0,z_hi=148.5):
    """Neck route: below z_lo keep the skin-lifted strap; above z_hi place the
    strap on a ring of neck_radius around the real neck line (from the bind-
    pose neck joints), keeping each vertex's angle; blend in between."""
    moved=Q.copy()
    for i in np.nonzero(P[:,2]>=145.0)[0]:
        q=Q[i].copy()
        d=np.linalg.norm(body-q,axis=1);k=np.argsort(d)[:4];ww=1/(d[k]+1e-6);ww/=ww.sum()
        base=(body[k]*ww[:,None]).sum(0);nn=(vn[k]*ww[:,None]).sum(0);nn/=np.linalg.norm(nn)+1e-12
        nn[2]=min(nn[2],0.25);nn/=np.linalg.norm(nn)+1e-12
        f=float(np.clip((P[i,2]-145.0)/(P[:,2].max()-145.0+1e-6),0,1));want=lift+(shoulder_lift-lift)*f*f*(3-2*f)
        depth=want-float(np.dot(q-base,nn));skin=q+nn*max(depth,0.0)
        cx,cy=_neck_centre(q[2]);dx,dy=q[0]-cx,q[1]-cy;r=max(np.hypot(dx,dy),1e-6)
        ring=np.array([cx+dx/r*neck_radius,cy+dy/r*neck_radius,q[2]])
        t=float(np.clip((q[2]-z_lo)/(z_hi-z_lo),0,1));t=t*t*(3-2*t)
        moved[i]=skin*(1-t)+ring*t;ROUTE_BLEND[i]=t
    return moved

def neck_surface_grid(head,body,z_lo=146.0,z_hi=162.0,dz=0.5,dth=10.0):
    """Outer neck radius r(z,theta) about the vertical axis through the origin,
    from Atsu's captured head/face mesh (live mesh 15386, front of the neck
    from z~147.5, back from ~155.5) plus the torso top (back of the neck up to
    the torso cut at z~150.6). Empty bins are filled along z, then theta."""
    pts=np.concatenate([head[(head[:,2]>=z_lo-1)&(head[:,2]<=z_hi+1)],body[body[:,2]>=147.0]])
    zs=np.arange(z_lo,z_hi+dz/2,dz);ths=np.radians(np.arange(-180,180,dth))
    r=np.hypot(pts[:,0],pts[:,1]);a=np.arctan2(pts[:,1],pts[:,0])
    grid=np.full((len(zs),len(ths)),np.nan)
    for i,z in enumerate(zs):
        kz=np.abs(pts[:,2]-z)<=dz
        for j,t in enumerate(ths):
            k=kz&(np.abs((a-t+np.pi)%(2*np.pi)-np.pi)<=np.radians(dth*0.75))&(r<14.0)
            if k.any(): grid[i,j]=r[k].max()
    for j in range(len(ths)):
        col=grid[:,j];ok=~np.isnan(col)
        if ok.sum()>=2: grid[:,j]=np.interp(zs,zs[ok],col[ok])
    for i in range(len(zs)):
        row=grid[i];ok=~np.isnan(row)
        if ok.sum()>=2: grid[i]=np.interp(ths,ths[ok],row[ok],period=2*np.pi)
    return zs,ths,grid

def _neck_fit(Q,P,grid,gap,z0=147.0,z1=149.0):
    """Pull strap vertices above the shoulders radially onto the real neck
    surface + gap, keeping each strap's thickness (offset above its local
    inner side) and its height/angle; smooth blend in over z0..z1."""
    zs,ths,G=grid;moved=Q.copy()
    sel=np.nonzero(Q[:,2]>=z0)[0]
    if not len(sel): return moved
    r=np.hypot(Q[sel,0],Q[sel,1]);a=np.arctan2(Q[sel,1],Q[sel,0])
    zi=np.clip(np.interp(Q[sel,2],zs,np.arange(len(zs))),0,len(zs)-1)
    ti=((a-ths[0])/(ths[1]-ths[0]))%len(ths)
    z_a=np.floor(zi).astype(int);z_b=np.minimum(z_a+1,len(zs)-1);fz=zi-z_a
    t_a=np.floor(ti).astype(int)%len(ths);t_b=(t_a+1)%len(ths);ft=ti-np.floor(ti)
    surf=(G[z_a,t_a]*(1-fz)*(1-ft)+G[z_b,t_a]*fz*(1-ft)+G[z_a,t_b]*(1-fz)*ft+G[z_b,t_b]*fz*ft)
    inner=np.empty(len(sel))
    for n,i in enumerate(sel):
        k=(np.abs(Q[sel,2]-Q[i,2])<0.8)&(np.abs((a-a[n]+np.pi)%(2*np.pi)-np.pi)<np.radians(8))
        inner[n]=r[k].min()
    thick=np.clip(r-inner,0,1.0)
    target=surf+gap+thick
    t=np.clip((Q[sel,2]-z0)/(z1-z0),0,1);t=t*t*(3-2*t)
    ok=~np.isnan(surf)
    newr=np.where(ok,r*(1-t)+target*t,r)
    moved[sel,0]=Q[sel,0]/np.maximum(r,1e-6)*newr;moved[sel,1]=Q[sel,1]/np.maximum(r,1e-6)*newr
    print(f"neck fit gap {gap}: {int(ok.sum())} strap vertices, mean radius {r[ok].mean():.2f} -> {newr[ok].mean():.2f}")
    return moved

ROUTE_BLEND={}

def neck_weights(joints,weights,blend):
    """Blend the neck-wrapped strap section onto c_neck(9)/c_neck1(10) so it
    follows head/neck motion; keep the two strongest original influences."""
    j=joints.copy();w=weights.astype(float).copy()
    for i,t in blend.items():
        if t<=0: continue
        order=np.argsort(-w[i]);keep=order[:2]
        jj=[int(j[i,keep[0]]),int(j[i,keep[1]]),9,10];ww=[w[i,keep[0]]*(1-t),w[i,keep[1]]*(1-t),255*t*0.6,255*t*0.4]
        tot=sum(ww);q=np.floor(np.array(ww)/tot*255).astype(int);q[np.argmax(ww)]+=255-q.sum()
        j[i]=jj;w[i]=q
    return j,w.astype(np.uint8)

def _hug(P,body,bt,stretch,lift,neck_top_radius,margin=0.35,torso_margin=0.0,shoulder_lift=None,neck_lift=None,route=None):
    """Skin-hugging straps: smooth vertical stretch above the cup tips, a small
    lift along the skin normal where the torso surface exists, and above the
    torso's cut a wrap around the neck at a radius tapering from the cut ring
    to neck_top_radius (+margin)."""
    Q=P.copy();z0,z1=144.0,147.0
    t=np.clip((Q[:,2]-z0)/(z1-z0),0,1);w=t*t*(3-2*t)          # smoothstep
    Q[:,2]=np.where(Q[:,2]>z0,z0+(Q[:,2]-z0)*(1+(stretch-1)*w),Q[:,2])
    cut=body[:,2].max();axis=_neck_axis(body)
    ring=body[body[:,2]>cut-1.6];ring_r=float(np.median(np.linalg.norm(ring[:,:2]-axis,axis=1)))
    fn=np.cross(body[bt[:,1]]-body[bt[:,0]],body[bt[:,2]]-body[bt[:,0]]);vn=np.zeros_like(body)
    for k in range(3): np.add.at(vn,bt[:,k],fn)
    vn/=np.linalg.norm(vn,axis=1,keepdims=True)+1e-12
    if (vn*(body-body.mean(0))).sum(1).mean()<0: vn=-vn
    zmax=Q[:,2].max();moved=Q.copy()
    if torso_margin>0:
        # Body section: keep at least torso_margin off the skin (stomach and
        # under-bust skin was poking through in game).
        for i in np.nonzero(P[:,2]<145.0)[0]:
            q=Q[i];d=np.linalg.norm(body-q,axis=1);k=np.argsort(d)[:4];ww=1/(d[k]+1e-6);ww/=ww.sum()
            base=(body[k]*ww[:,None]).sum(0);nn=(vn[k]*ww[:,None]).sum(0);nn/=np.linalg.norm(nn)+1e-12
            depth=torso_margin-float(np.dot(q-base,nn))
            if depth>0: moved[i]=q+nn*depth
    if route:
        moved=_route(P,moved,body,vn,route,lift,shoulder_lift if shoulder_lift is not None else 1.5,z_lo=149.5,z_hi=151.0)
        print(f"hug(route) stretch {stretch} neck radius {route} lift {lift}->{shoulder_lift} torso margin {torso_margin}")
        return moved
    if neck_top_radius<=0:
        # Skin mode (verified to reach the neck): lift every strap vertex along
        # the nearest torso normal (kept mostly horizontal at the open neck
        # cut), ramping lift -> shoulder_lift from the cup tips to the top.
        top=P[:,2].max();sl=lift if shoulder_lift is None else shoulder_lift
        for i in np.nonzero(P[:,2]>=145.0)[0]:
            q=Q[i];d=np.linalg.norm(body-q,axis=1);k=np.argsort(d)[:4];ww=1/(d[k]+1e-6);ww/=ww.sum()
            base=(body[k]*ww[:,None]).sum(0);nn=(vn[k]*ww[:,None]).sum(0);nn/=np.linalg.norm(nn)+1e-12
            nn[2]=min(nn[2],0.25);nn/=np.linalg.norm(nn)+1e-12
            f=float(np.clip((P[i,2]-145.0)/max(top-145.0,1e-6),0,1))
            sm=lambda x:x*x*(3-2*x)
            if neck_lift is None: want=lift+(sl-lift)*sm(f)
            elif f<0.6: want=lift+(sl-lift)*sm(f/0.6)          # rise over the shoulder
            else: want=sl+(neck_lift-sl)*sm((f-0.6)/0.4)         # ease back at the neck
            depth=want-float(np.dot(q-base,nn))
            if depth>0: moved[i]=q+nn*depth
        print(f"hug(skin) stretch {stretch} lift {lift}->{sl}->{neck_lift} torso margin {torso_margin}")
        return moved
    for i in np.nonzero(P[:,2]>=145.0)[0]:
        q=Q[i]
        if q[2]<cut-0.8:
            d=np.linalg.norm(body-q,axis=1);k=np.argsort(d)[:4];ww=1/(d[k]+1e-6);ww/=ww.sum()
            base=(body[k]*ww[:,None]).sum(0);nn=(vn[k]*ww[:,None]).sum(0);nn/=np.linalg.norm(nn)+1e-12
            want=lift
            if shoulder_lift is not None:
                # Ramp from `lift` at the cup tips to `shoulder_lift` over the
                # collarbone/trapezius (in-game shoulders are fuller).
                f=np.clip((q[2]-146.0)/max(cut-1.0-146.0,1e-6),0,1);want=lift+(shoulder_lift-lift)*f
            depth=want-float(np.dot(q-base,nn))
            if depth>0: moved[i]=q+nn*depth
        else:
            f=np.clip((q[2]-cut)/max(zmax-cut,1e-6),0,1)
            target=ring_r*(1-f)+neck_top_radius*f+margin
            d2=q[:2]-axis;r=np.linalg.norm(d2)
            moved[i,:2]=axis+d2/max(r,1e-6)*target
    print(f"hug stretch {stretch} lift {lift}->{shoulder_lift} neck radius {ring_r:.2f}->{neck_top_radius} torso margin {torso_margin}")
    return moved

def build(image,fit,strap_push,flip_z,uv_scale=UV_SCALE,remap=False,straps_first=False,side_push=0.0,surface=0.0,z_stretch=1.0,neck=None,torso_margin=0.0,shoulder_lift=None,neck_lift=None,route=None,neck_grid=None,neck_gap=None):
    out=bytearray(image[BASE:BASE+SIZE])
    n=len(fit["positions"])
    pos=np.frombuffer(image[SECTIONS["positions"][0]:SECTIONS["positions"][0]+n*8],dtype="<i2").reshape(-1,4).copy()
    P0=fit["positions"].astype(float);body=fit["body"].astype(float)
    P=P0.copy()
    if neck is not None:
        moved=_hug(P0,body,fit["body_triangles"].astype(np.int64),z_stretch,surface or 0.5,neck,torso_margin=torso_margin,shoulder_lift=shoulder_lift,neck_lift=neck_lift,route=route)
        z_stretch=1.0;surface=0.0;strap_push=0.0;side_push=0.0
        if neck_grid is not None and neck_gap is not None and neck_gap>=0:
            moved=_neck_fit(moved,P0,neck_grid,neck_gap)
    if z_stretch!=1.0:
        # The fit ends the halter at the reference torso's cut (z~150.3);
        # Atsu's neck/trapezius in game sits higher. Stretch the strap section
        # above the cup tips upward so it reaches the neck.
        hi=P[:,2]>145.0;P[hi,2]=145.0+(P[hi,2]-145.0)*z_stretch
    if neck is not None: pass
    elif surface: moved=_surface_snap(P,body,fit["body_triangles"].astype(np.int64),surface)
    elif strap_push or side_push: moved=_neck_clamp(P,body,strap_push,side_push)
    else: moved=P
    pos[:,3]=np.int16(0x3c00)  # positions quantized later against the shared header
    if route and ROUTE_BLEND:
        jo,wo=SECTIONS["joints"][0],SECTIONS["weights"][0]
        jj=np.frombuffer(image[jo:jo+n*8],dtype="<i2").reshape(-1,4).copy();ww=np.frombuffer(image[wo:wo+n*4],dtype="u1").reshape(-1,4).copy()
        jj,ww=neck_weights(jj,ww,ROUTE_BLEND)
        out[jo-BASE:jo-BASE+n*8]=jj.astype("<i2").tobytes();out[wo-BASE:wo-BASE+n*4]=ww.tobytes()
        print(f"neck weights on {sum(1 for t in ROUTE_BLEND.values() if t>0)} strap vertices");ROUTE_BLEND.clear()
    if remap:
        jo=SECTIONS["joints"][0]
        joints=np.frombuffer(image[jo:jo+n*8],dtype="<i2").reshape(-1,4).copy()
        for old,new in JOINT_REMAP.items(): joints[joints==old]=new
        o=jo-BASE;out[o:o+n*8]=joints.tobytes()
    if flip_z is not None:
        t=fit["triangles"].astype(np.int64);P=fit["positions"].astype(float);body=fit["body"].astype(float)
        axis=body[body[:,2]>body[:,2].max()-1.6][:,:2].mean(0)
        fn=np.cross(P[t[:,1]]-P[t[:,0]],P[t[:,2]]-P[t[:,0]]);cen=P[t].mean(1)
        flip=(cen[:,2]>=flip_z)&((fn[:,:2]*(cen[:,:2]-axis)).sum(1)<0)
        idx=np.frombuffer(image[SECTIONS["indices"][0]:SECTIONS["indices"][0]+len(t)*6],dtype="<u2").reshape(-1,3).copy()
        if not np.array_equal(idx,t): raise ValueError("index buffer does not match fit triangles")
        idx[flip]=idx[flip][:,[0,2,1]]
        o=SECTIONS["indices"][0]-BASE;out[o:o+len(t)*6]=idx.tobytes()
        verts=np.unique(t[flip]);keep=np.setdiff1d(np.arange(n),np.unique(t[~flip]))
        verts=np.intersect1d(verts,keep)  # only vertices used exclusively by flipped faces
        frames=np.frombuffer(image[SECTIONS["normal-tangent"][0]:SECTIONS["normal-tangent"][0]+n*8],dtype="<u4").reshape(-1,2).copy()
        def neg(word):
            vals=[(int(word)>>sh)&1023 for sh in (0,10,20)]
            return (int(word)&0xc0000000)|sum((((-((v-1024) if v>=512 else v))&1023)<<sh) for v,sh in zip(vals,(0,10,20)))
        for v in verts: frames[v,0]=neg(frames[v,0])
        o=SECTIONS["normal-tangent"][0]-BASE;out[o:o+n*8]=frames.tobytes()
        print(f"flip_z={flip_z}: {int(flip.sum())} strap triangles reversed, {len(verts)} normals negated")
    if straps_first:
        io=SECTIONS["indices"][0]-BASE;tri=np.frombuffer(bytes(out[io:io+len(fit["triangles"])*6]),dtype="<u2").reshape(-1,3)
        P=fit["positions"].astype(float);cz=P[tri.astype(np.int64)][:,:,2].mean(1)
        order=np.r_[np.nonzero(cz>=144)[0],np.nonzero(cz<144)[0]]
        out[io:io+len(tri)*6]=tri[order].tobytes()
    uv=np.clip(fit["uv"].astype(float)/uv_scale,0,1)
    o=SECTIONS["uv"][0]-BASE;out[o:o+n*4]=np.rint(uv*65535).astype("<u2").tobytes()
    return out,moved

def header_for(points,original_packet):
    """Shared private-mesh dequantization covering every variant (offset=AABB
    centre, scale=max half extent+0.05, like the original packet)."""
    lo=points.min(0);hi=points.max(0);offset=(lo+hi)/2;scale=float(((hi-lo)/2).max()+0.05)
    import struct
    packet=bytearray(original_packet)
    for lod in range(6):
        b=lod*512
        struct.pack_into("<3f",packet,b+0x20,*((lo-offset)/scale));struct.pack_into("<3f",packet,b+0x2c,*((hi-offset)/scale))
        struct.pack_into("<3f",packet,b+0x38,*offset);struct.pack_into("<f",packet,b+0x44,scale)
    return offset,scale,bytes(packet)

def quantize(out,moved,offset,scale):
    q=np.rint((moved-offset)/scale*32767)
    if np.any(abs(q)>32767): raise ValueError("position outside shared header")
    o=SECTIONS["positions"][0]-BASE;n=len(moved)
    pos=np.frombuffer(bytes(out[o:o+n*8]),dtype="<i2").reshape(-1,4).copy()
    pos[:,:3]=q.astype("<i2");pos[:,3]=np.int16(0x3c00);out[o:o+n*8]=pos.tobytes()
    return bytes(out)

if __name__=="__main__":
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("fit",type=Path);ap.add_argument("output",type=Path)
    ap.add_argument("--strap-push",type=float,nargs="+",default=[0.0])
    ap.add_argument("--uv-scale",type=float,nargs="+",default=None,help="per set UV divisor (default 15)")
    ap.add_argument("--remap",action="store_true",help="legacy joint remap (not needed; global ids work)")
    ap.add_argument("--z-stretch",type=float,nargs="+",default=None,help="per set strap vertical stretch above z=145")
    ap.add_argument("--neck",type=float,nargs="+",default=None,help="per set skin-hug mode: neck radius at strap top (<0 = off)")
    ap.add_argument("--torso-margin",type=float,nargs="+",default=None,help="per set skin clearance for the body section (hug mode)")
    ap.add_argument("--shoulder-lift",type=float,nargs="+",default=None,help="per set lift over collarbone/trapezius (hug mode)")
    ap.add_argument("--neck-lift",type=float,nargs="+",default=None,help="per set lift at the top of the strap (skin mode)")
    ap.add_argument("--route",type=float,nargs="+",default=None,help="per set neck-route radius around the bind-pose neck line (0=off)")
    ap.add_argument("--neck-mesh",type=Path,help="captured head/neck mesh npz (positions) for --neck-gap")
    ap.add_argument("--neck-gap",type=float,nargs="+",default=None,help="per set gap over the real neck surface (<0 = off; hug mode)")
    ap.add_argument("--packet-out",type=Path,help="write the matching private-mesh header packet here")
    ap.add_argument("--surface",type=float,nargs="+",default=None,help="per set torso-surface snap offset (0=off)")
    ap.add_argument("--side-push",type=float,nargs="+",default=None,help="per set extra side/back strap push")
    ap.add_argument("--straps-first",type=int,nargs="+",default=None,help="per set 0/1")
    ap.add_argument("--flip-z",type=float,nargs="+",default=None,help="per set; omit for none")
    args=ap.parse_args()
    image=(args.fit/"native-descriptor-upload.bin").read_bytes()
    fit=np.load(args.fit/"breastplate-fit.npz")
    flips=args.flip_z or [None]*len(args.strap_push)
    flips=[None if f is not None and f<0 else f for f in flips]
    if len(flips)!=len(args.strap_push): ap.error("--flip-z needs one value per --strap-push (use -1 for none)")
    scales=args.uv_scale or [UV_SCALE]*len(args.strap_push)
    firsts=args.straps_first or [0]*len(args.strap_push)
    sides=args.side_push or [0.0]*len(args.strap_push)
    surfaces=args.surface or [0.0]*len(args.strap_push)
    stretches=args.z_stretch or [1.0]*len(args.strap_push)
    necks=[None if x<0 else x for x in (args.neck or [-1.0]*len(args.strap_push))]
    margins=args.torso_margin or [0.0]*len(args.strap_push)
    shoulders=args.shoulder_lift or [None]*len(args.strap_push)
    necklifts=args.neck_lift or [None]*len(args.strap_push)
    routes=args.route or [0.0]*len(args.strap_push)
    grid=neck_surface_grid(np.load(args.neck_mesh)["positions"].astype(float),fit["body"].astype(float)) if args.neck_mesh else None
    gaps=args.neck_gap or [None]*len(args.strap_push)
    built=[build(image,fit,push,flip,scale,args.remap,bool(first),side,surf,zs,nk,tm,sl,nl,ro or None,grid,gp) for push,flip,scale,first,side,surf,zs,nk,tm,sl,nl,ro,gp in
           zip(args.strap_push,flips,scales,firsts,sides,surfaces,stretches,necks,margins,shoulders,necklifts,routes,gaps)]
    original_packet=(args.fit/"native-private-mesh.bin").read_bytes()
    offset,hscale,packet=header_for(np.concatenate([m for _,m in built]+[fit["positions"].astype(float)]),original_packet)
    blob=b"".join(quantize(o,m,offset,hscale) for o,m in built)
    import sys;sys.path.insert(0,str(Path(__file__).resolve().parent))
    from prepare_garment_upload import fnv64
    print(f"shared header offset={offset.round(3).tolist()} scale={hscale:.4f} packet fnv64={fnv64(packet):016x}")
    if args.packet_out: args.packet_out.write_bytes(packet)
    args.output.write_bytes(blob)
    print(f"{len(args.strap_push)} stream set(s), {len(blob)} bytes -> {args.output}")
