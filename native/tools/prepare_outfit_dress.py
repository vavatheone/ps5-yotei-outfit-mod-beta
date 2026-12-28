"""Fit a skinned glTF dress (e.g. Ada Wong's Lunar Qipao from Sketchfab, CC-BY)
onto Atsu and write the same garment files as prepare_outfit_combo.py.

Pipeline: rest-pose skinning -> Atsu axes (cm) -> decimation to the slot budget
-> joint-landmark height remap + per-slice width/depth morph -> offset transfer
onto Atsu's real torso/neck surface for tight parts -> clearance passes (torso,
neck, leg capsules) -> skinning (top: weights of the fitted red top; skirt:
hips + per-leg thigh/knee so a long skirt follows the legs) -> physics, atlas
textures, streams and packet.

Needs scipy and fast_simplification (run with a venv that has them).
"""
import argparse
import contextlib
import io
import json
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.spatial import cKDTree
import fast_simplification

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parents[0]/"yotei-outfit"))
from gltf_skinned import posed
from gltf_mesh import world_matrices
from prepare_aion2_breastplate import fit_clearance, vertex_normals
from prepare_garment_upload import fnv64
import prepare_outfit_combo as combo
import convert_breastplate_textures as conv
import prepare_yotei_alpha as alpha_tool

ATSU = {"ankle": 93, "knee": 92, "thigh": 91, "hips": 1, "neck": 9}
HIPS, L_THIGH, L_KNEE, R_THIGH, R_KNEE = 1, 91, 92, 104, 105
SPINE_CHAIN = (1, 3, 4, 7)
STREAM_BUDGET = 0x2c000            # slot streams must end before the physics buffers (0x52c000)
VERTEX_BUDGET = 4608               # physics triple buffers hold 0x9000/8 positions


def smooth(x):
    x = np.clip(x, 0, 1); return x*x*(3-2*x)


def to_atsu(P):
    """glTF (m, Y up, facing +Z, left +X) -> Atsu bind (cm, Z up, forward +X, left +Y).
    Cyclic permutation: keeps winding. (Ada's slit is on her right leg in the source.)"""
    return np.c_[P[:, 2], P[:, 0], P[:, 1]]*100.0


def atsu_skeleton(path):
    sk = json.loads(Path(path).read_text())
    nodes = [{"translation": j["bind_translation_xyzw"][:3], "rotation": j["bind_rotation_xyzw"],
              "scale": j["bind_scale_xyzw"][:3], "children": j["children"]} for j in sk["joints"]]
    return sk, world_matrices(nodes)


def decimate(P, F, UV, target_verts):
    """Quadric decimation; each new vertex takes the UV of its nearest merged original."""
    if len(P) <= target_verts: return P, F, UV
    reduction = 1-target_verts/len(P)
    for _ in range(6):
        _, _, coll = fast_simplification.simplify(P.astype(np.float32), F.astype(np.int32), target_reduction=reduction, return_collapses=True)
        Q, G, mapping = fast_simplification.replay_simplification(P.astype(np.float32), F.astype(np.int32), coll)
        if len(Q) <= target_verts*1.04 or reduction > 0.97: break
        reduction = min(0.97, reduction+0.6*(len(Q)-target_verts)/len(P))
    uv = np.zeros((len(Q), 2)); best = np.full(len(Q), np.inf)
    d = np.linalg.norm(P-Q[mapping], axis=1)
    for i in np.argsort(-d):                       # nearest original wins (written last)
        uv[mapping[i]] = UV[i]; best[mapping[i]] = d[i]
    return compact(Q.astype(float), G.astype(np.int64), uv)


def compact(P, F, UV):
    """Drop degenerate faces and vertices no face uses."""
    tri = P[F]; area = np.linalg.norm(np.cross(tri[:, 1]-tri[:, 0], tri[:, 2]-tri[:, 0]), axis=1)
    F = F[(area > 1e-10) & (F[:, 0] != F[:, 1]) & (F[:, 1] != F[:, 2]) & (F[:, 2] != F[:, 0])]
    used = np.unique(F); remap = np.full(len(P), -1); remap[used] = np.arange(len(used))
    return P[used], remap[F], UV[used]


def close_seams(P, F, tol=1.2, rounds=3):
    """Pieces that meet at a seam (separate UV islands) are decimated on their
    own, so their open edges stop lining up and a crack opens. Pull every open-
    edge vertex onto the nearest open edge of a different piece."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    P = P.copy(); nv = len(P)
    A = coo_matrix((np.ones(len(F)*2), (np.r_[F[:, 0], F[:, 1]], np.r_[F[:, 1], F[:, 2]])), shape=(nv, nv))
    _, lab = connected_components(A+A.T, directed=False)
    e = np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), axis=1)
    u, cnt = np.unique(e, axis=0, return_counts=True); be = u[cnt == 1]
    if not len(be): return P, 0
    bv = np.unique(be); moved = 0
    for _ in range(rounds):
        a_, b_ = P[be[:, 0]], P[be[:, 1]]; mid = (a_+b_)/2; tree = cKDTree(mid)
        hits = tree.query_ball_point(P[bv], tol+np.linalg.norm(a_-b_, axis=1).max()/2)
        for k, v in enumerate(bv):
            best, bp = tol, None
            for ei in hits[k]:
                if lab[be[ei, 0]] == lab[v]: continue
                ab = b_[ei]-a_[ei]; t = np.clip(np.dot(P[v]-a_[ei], ab)/max(np.dot(ab, ab), 1e-12), 0, 1)
                q = a_[ei]+t*ab; d = np.linalg.norm(P[v]-q)
                if d < best: best, bp = d, q
            if bp is not None and best > 1e-4: P[v] = bp; moved += 1
    return P, moved


def drop_back_layer(P, F, UV, ref=None, near_cm=2.5):
    """Double-sided exports carry every face twice (opposite winding). Keep the
    outward-facing copy of each twin pair; the game culls back faces anyway."""
    tri = P[F]; n = np.cross(tri[:, 1]-tri[:, 0], tri[:, 2]-tri[:, 0])
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12); c = tri.mean(1)
    axis = c-np.c_[np.full(len(c), 1.0), np.zeros(len(c)), c[:, 2]]; axis[:, 2] = 0
    outward = np.einsum("ij,ij->i", n, axis) > 0
    if ref is not None:
        # away from the source body under the face, but only where that body
        # exists (Ada's mesh has holes under the dress, e.g. at the waist)
        bd, bi = ref.query(c); near = bd < near_cm
        outward[near] = np.einsum("ij,ij->i", n[near], c[near]-ref.data[bi[near]]) > 0
    d, i = cKDTree(c).query(c, k=2); twin = i[:, 1]
    paired = (d[:, 1] < 0.3) & (np.einsum("ij,ij->i", n, n[twin]) < -0.8)
    keep = ~paired | outward
    # unpaired inward faces: an inner shell (outer face just outside it, facing
    # away) is dropped; a lone inward-wound panel is flipped to face out
    inward = np.where(~paired & ~outward)[0]; outer = np.where(outward)[0]
    flip = np.zeros(len(F), bool)
    if len(inward) and len(outer):
        dd, jj = cKDTree(c[outer]).query(c[inward])
        shell = (dd < 1.5) & (np.einsum("ij,ij->i", n[inward], n[outer[jj]]) < -0.3)
        keep[inward[shell]] = False; flip[inward[~shell]] = True
    F = F.copy(); F[flip] = F[flip][:, ::-1]
    P2, F2, UV2 = compact(P, F[keep], UV)
    print(f"  back layer: dropped {int((~keep).sum())} of {len(F)} faces (incl. inner shells), flipped {int(flip.sum())} lone inward faces")
    return P2, F2, UV2


def safe_pack(original):
    def pack(vector, high):
        v = np.asarray(vector, float)
        if not np.all(np.isfinite(v)) or np.linalg.norm(v) < 1e-8: v = np.array([1.0, 0.0, 0.0])
        return original(v, high)
    return pack


def oriented_normals(V, F, center_x):
    """Vertex normals pointing away from the body's vertical axis."""
    n = vertex_normals(V, F)
    radial = V-np.c_[np.interp(V[:, 2], *center_x), np.zeros(len(V)), V[:, 2]]
    flip = np.einsum("ij,ij->i", n, radial) < 0
    n[flip] *= -1
    return n


def surface_samples(V, F, N):
    """Dense closest-point proxy: vertices, edge midpoints and face centres with normals."""
    tri = V[F]; tn = N[F]
    pts = np.concatenate([V, tri.mean(1), (tri[:, 0]+tri[:, 1])/2, (tri[:, 1]+tri[:, 2])/2, (tri[:, 2]+tri[:, 0])/2])
    nrm = np.concatenate([N, tn.mean(1), (tn[:, 0]+tn[:, 1])/2, (tn[:, 1]+tn[:, 2])/2, (tn[:, 2]+tn[:, 0])/2])
    nrm /= np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-9)
    return pts, nrm


def slice_profile(V, zs, ylimit, fallback=None):
    """Per-height (front, back, half-width) of a body point set."""
    out = []
    for z in zs:
        s = V[(abs(V[:, 2]-z) < 1.2) & (abs(V[:, 1]) < ylimit)]
        ok = len(s) > 40 and (s[:, 0].max()-s[:, 0].min()) > 6         # holes under clothes: interpolate
        out.append((s[:, 0].min(), s[:, 0].max(), abs(s[:, 1]).max()) if ok else (np.nan,)*3)
    out = np.array(out)
    for c in range(3):                              # fill gaps by interpolation
        ok = ~np.isnan(out[:, c])
        out[:, c] = np.interp(zs, zs[ok], out[ok, c]) if ok.any() else (fallback[c] if fallback else 0)
    return out


def capsule_push(P, a, b, ra, rb):
    ab = b-a; t = np.clip(((P-a)@ab)/(ab@ab), 0, 1)
    c = a+t[:, None]*ab; r = ra+(rb-ra)*t
    d = P-c; L = np.linalg.norm(d, axis=1); inside = L < r
    P = P.copy(); P[inside] = c[inside]+d[inside]/np.maximum(L[inside], 1e-6)[:, None]*r[inside, None]
    return P, int(inside.sum())


def main():
    root = HERE.parents[1]
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("gltf", type=Path)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--ribbon-meshes", default="5", help="glTF mesh indices of hanging ribbons (get swing physics)")
    ap.add_argument("--ribbon-gain", type=float, default=0.8)
    ap.add_argument("--top-meshes", default="11", help="glTF mesh indices of the upper dress (cups/neck)")
    ap.add_argument("--skirt-meshes", default="2", help="glTF mesh indices of the skirt")
    ap.add_argument("--body-meshes", default="0,6", help="glTF skin meshes of the source body (for offsets)")
    ap.add_argument("--src-landmarks", default="13,56.5,96,104.5,152.3", help="source heights (cm): ankle,knee,thigh,hips,neck")
    ap.add_argument("--fit", type=Path, default=root/"assets/aion2/star-of-the-stage-female/atsu-fit-chest2")
    ap.add_argument("--skeleton", type=Path, default=root/"toolchain/yotei-outfit-captures/atsu-skeleton-report.json")
    ap.add_argument("--target-verts", type=int, default=4000)
    ap.add_argument("--clearance", type=float, default=0.5)
    ap.add_argument("--single-sided", type=int, default=1, help="drop the duplicated back layer of double-sided exports")
    ap.add_argument("--seam-strip", default="", help="u0,v0,u1,v1: baked seam strip to repaint with fabric")
    ap.add_argument("--darken", default="", help="u0,v0,u1,v1 texture rectangle painted near-black (e.g. silver trim)")
    ap.add_argument("--choker-height", type=float, default=5.0, help="choker centre above the bottom of Atsu's neck mesh (cm)")
    ap.add_argument("--strap-offset", type=float, default=1.6, help="minimum skin gap for the top above the bust (straps)")
    ap.add_argument("--skirt-offset", type=float, default=1.2, help="minimum skin gap for the skirt")
    ap.add_argument("--back-follow", type=float, default=2.0, help="leg-follow speed for the rear skirt panel (butt)")
    ap.add_argument("--body-parts", type=Path, default=None, help="atsu-body-parts.npz (real body: fit + skin weights)")
    ap.add_argument("--leg-radius", default="7.0,6.5,5.5", help="offline leg capsule radii: hip, knee, ankle (cm)")
    ap.add_argument("--leg-follow", type=float, default=6.0, help="how fast below the hips the skirt follows the legs")
    ap.add_argument("--min-offset", type=float, default=0.9, help="tight parts: minimum distance over Atsu's skin (cm)")
    ap.add_argument("--tight", type=float, default=2.5, help="source offset (cm) below which a vertex hugs the body")
    ap.add_argument("--leg-margin", type=float, default=0.8)
    ap.add_argument("--bounds-margin", type=float, default=8.0)
    ap.add_argument("--skirt-gain", type=float, default=0.45, help="runtime spring weight scale for the skirt")
    ap.add_argument("--gloss", type=float, default=0.35, help="satin gloss written to g_texgloss")
    ap.add_argument("--texture-size", type=int, default=1024)
    ap.add_argument("--skip-textures", action="store_true")
    ap.add_argument("--extra", action="store_true", help="large outfit: streams/physics in the borrowed donor arena (build with OUTFIT_COMBO_EXTRA=1)")
    ap.add_argument("--pool", action="store_true", help="large outfit that fits the private pool: streams at 0x500000, physics ring at 0x5b1000 (build with OUTFIT_COMBO_POOL=1)")
    ap.add_argument("--preview-only", action="store_true", help="write dress-fit.npz only (no budget checks)")
    a = ap.parse_args(); a.out.mkdir(parents=True, exist_ok=True)
    combo.pack_direction = safe_pack(combo.pack_direction)

    path, g, acc, parts = posed(a.gltf)
    sel = lambda spec: [int(x) for x in spec.split(",") if x != ""]
    top_ids, skirt_ids, body_ids = sel(a.top_meshes), sel(a.skirt_meshes), sel(a.body_meshes)

    def gather(ids):
        Ps, Fs, UVs, Ns, mats, off = [], [], [], [], set(), 0
        for o in parts:
            if o["mesh"] not in ids: continue
            P = to_atsu(o["P"]); Ps.append(P); Fs.append(o["I"]+off); UVs.append(o["uv"]); off += len(P)
            mats.add(o["prim"].get("material"))
        return np.concatenate(Ps), np.concatenate(Fs), np.concatenate(UVs), mats
    rib_ids = sel(a.ribbon_meshes)
    src_uv_tris = [o["uv"][o["I"]] for o in parts if o["mesh"] in set(top_ids) | set(skirt_ids) | set(rib_ids)]
    tP, tF, tUV, tm = gather(top_ids); sP, sF, sUV, sm = gather(skirt_ids); bP, bF, _, _ = gather(body_ids)
    rP, rF, rUV, rm = gather(rib_ids) if rib_ids else (np.zeros((0, 3)), np.zeros((0, 3), np.int64), np.zeros((0, 2)), set())
    tm |= rm
    if a.single_sided:
        tri_b = bP[bF]; ref = cKDTree(np.concatenate([bP, tri_b.mean(1)]))
        tP, tF, tUV = drop_back_layer(tP, tF, tUV, ref, 2.5); sP, sF, sUV = drop_back_layer(sP, sF, sUV, ref, 8.0)
    mats = tm | sm
    if len(mats) != 1: raise ValueError(f"dress parts use several materials {mats}; one texture expected")
    material = mats.pop()

    # --- budget split and decimation (on the source shape) ---
    if len(rP):
        if a.single_sided: rP, rF, rUV = drop_back_layer(rP, rF, rUV, ref)
        rP, rF, rUV = decimate(rP, rF, rUV, 220)
    n_rib = len(rP)
    share = len(tP)/(len(tP)+len(sP))
    tP, tF, tUV = decimate(tP, tF, tUV, int((a.target_verts-n_rib)*share))
    tP, mv1 = close_seams(tP, tF)
    if n_rib:                                       # ribbon rides at the end of the top part
        tF = np.concatenate([tF, rF+len(tP)]); tP = np.concatenate([tP, rP]); tUV = np.concatenate([tUV, rUV])
    sP, sF, sUV = decimate(sP, sF, sUV, a.target_verts-len(tP))
    sP, mv2 = close_seams(sP, sF)
    print(f"seams closed: moved {mv1} top / {mv2} skirt open-edge vertices")
    print(f"decimated: top {len(tP)} v {len(tF)} t, skirt {len(sP)} v {len(sF)} t")

    # --- source body offsets (before any morph) ---
    src = [float(x) for x in a.src_landmarks.split(",")]
    sk, TW = atsu_skeleton(a.skeleton)
    tgt = [TW[ATSU[k]][2, 3] for k in ("ankle", "knee", "thigh", "hips", "neck")]
    src, tgt = src[:4], tgt[:4]                     # neck replaced by bust + choker landmarks below
    zmap = None
    zs = np.arange(0, 181, 2.0)
    bprof = slice_profile(bP, zs, 22.0)
    bcen = (zs, (bprof[:, 0]+bprof[:, 1])/2)
    bN = oriented_normals(bP, bF, bcen)
    bS, bSN = surface_samples(bP, bF, bN)
    btree = cKDTree(bS)

    def source_offset(P):
        d, i = btree.query(P); return np.einsum("ij,ij->i", P-bS[i], bSN[i])
    t_off, s_off = source_offset(tP), source_offset(sP)

    # --- Atsu target surfaces ---
    fit = np.load(a.fit/"breastplate-fit.npz")
    torso, tfaces = fit["body"].astype(float), fit["body_triangles"].astype(np.int64)
    neckz = np.load(a.fit/"atsu-head-neck.npz"); neck, nfaces = neckz["positions"].astype(float), neckz["triangles"].astype(np.int64)
    body = None
    if a.body_parts:
        bz = np.load(a.body_parts)
        body = {k: bz[k] for k in bz.files}
        Bp = body["positions"].astype(float); Bf = body["triangles"].astype(np.int64); Bg = body["group"]
        Bj = body["joints"].astype(np.int16); Bw = body["weights"].astype(float)
        good = np.isin(Bg, (64, 44, 50, 20, 22, 8, 10))   # parts whose skin streams were readable
        gi = np.where(good)[0]; _, nn_ = cKDTree(Bp[gi]).query(Bp[~good]); Bj[~good] = Bj[gi[nn_]]; Bw[~good] = Bw[gi[nn_]]
        Bn = vertex_normals(Bp, Bf)
        for g_ in np.unique(Bg):                       # orient each part outward (winding is per part)
            m_ = Bg == g_; c_ = Bp[m_].mean(0)
            if np.einsum("ij,ij->i", Bn[m_], Bp[m_]-c_).mean() < 0: Bn[m_] *= -1
        tri_ = Bp[Bf]; Bs = np.concatenate([Bp, tri_.mean(1)]); Bsn = np.concatenate([Bn, Bn[Bf].mean(1)])
        Bsn /= np.maximum(np.linalg.norm(Bsn, axis=1, keepdims=True), 1e-9)
        body.update(P=Bp, J=Bj, W=Bw, tree=cKDTree(Bp), stree=cKDTree(Bs), S=Bs, SN=Bsn, group=Bg)
        print(f"body parts: {len(Bp)} verts from groups {np.unique(Bg).tolist()}")
    atsu_pts = np.concatenate([torso, neck])
    # bust apex and choker height: Ada body / dress top -> Atsu torso / real neck
    def apex(V):
        s_ = V[(V[:, 2] > 112) & (V[:, 2] < 142) & (abs(V[:, 1]) > 3) & (abs(V[:, 1]) < 14)]
        return s_[np.argmax(s_[:, 0]), 2]
    src_bust, tgt_bust = apex(bP), apex(torso)
    src_choker = np.median(tP[tP[:, 2] > tP[:, 2].max()-3.0, 2])
    tgt_choker = neck[:, 2].min()+a.choker_height
    src += [src_bust, src_choker]; tgt += [tgt_bust, tgt_choker]
    print(f"landmarks src {np.round(src,1).tolist()} -> tgt {np.round(tgt,1).tolist()}")
    def zmap(z):
        out = np.interp(z, src, tgt)
        out = out+np.where(z > src[-1], (z-src[-1])*(tgt[-1]-tgt[-2])/(src[-1]-src[-2]), 0)
        return out+np.where(z < src[0], (z-src[0])*(tgt[1]-tgt[0])/(src[1]-src[0]), 0)
    aprof = slice_profile(atsu_pts, zs, 22.0)
    acen = (zs, (aprof[:, 0]+aprof[:, 1])/2)
    tN = oriented_normals(torso, tfaces, acen); nN = oriented_normals(neck, nfaces, acen)
    aS, aSN = surface_samples(np.concatenate([torso, neck]), np.concatenate([tfaces, nfaces+len(torso)]), np.concatenate([tN, nN]))
    keep = (aS[:, 2] > 84) & (aS[:, 2] < 170)
    aS, aSN = aS[keep], aSN[keep]; atree = cKDTree(aS)
    # torso boundary (open cut edges): projection near them is unreliable
    edges = np.sort(np.concatenate([tfaces[:, [0, 1]], tfaces[:, [1, 2]], tfaces[:, [2, 0]]]), axis=1)
    u, c = np.unique(edges, axis=0, return_counts=True); bverts = torso[np.unique(u[c == 1])]
    btree_edge = cKDTree(bverts)

    # --- morph: heights by joints, then per-slice width/depth ratio (torso range only) ---
    def morph(P):
        z = zmap(P[:, 2]); Q = P.copy(); Q[:, 2] = z
        zsrc = P[:, 2]
        fb = np.interp(zsrc, zs, bprof[:, 0]), np.interp(zsrc, zs, bprof[:, 1]), np.interp(zsrc, zs, bprof[:, 2])
        ft = np.interp(z, zs, aprof[:, 0]), np.interp(z, zs, aprof[:, 1]), np.interp(z, zs, aprof[:, 2])
        zc = np.clip(z, 88, 130)                    # outside the reliable torso data use edge ratios
        fbc = [np.interp(np.interp(zc, tgt, src), zs, bprof[:, k]) for k in range(3)]
        ftc = [np.interp(zc, zs, aprof[:, k]) for k in range(3)]
        sy = np.clip(ftc[2]/np.maximum(fbc[2], 1e-3), 0.95, 1.45)
        sx = np.clip((ftc[1]-ftc[0])/np.maximum(fbc[1]-fbc[0], 1e-3), 0.9, 1.5)
        cb = (fbc[0]+fbc[1])/2; ct = (ftc[0]+ftc[1])/2
        Q[:, 0] = ct+(P[:, 0]-cb)*sx
        Q[:, 1] = P[:, 1]*sy
        return Q
    tQ, sQ = morph(tP), morph(sP)
    stages = {"morph": tQ.copy()}
    # --- offset transfer for tight parts: cylindrical radius map of Atsu ---
    # r(z, theta) = outer surface radius around the body axis. A dress vertex
    # keeps its height and angle and moves radially to r + its source offset,
    # so nothing slides off the bust (fabric drapes straight below it).
    # torso below the neck base, the real neck mesh above it (the torso's top
    # rows are shoulders and would push a choker out into a collar)
    neck_base = TW[ATSU["neck"]][2, 3]-2.0
    # full torso (shoulders/trapezius) plus the neck: the choker has its own ring
    # fit below, and the straps must ride over the shoulders, not sink in
    surf = np.concatenate([torso, neck[(neck[:, 2] >= neck_base-1) & (neck[:, 2] < 156)]])
    ZB, TB = np.arange(80, 162, 1.0), np.radians(np.arange(-180, 180, 4.0))
    cz = lambda z: np.interp(z, *acen)
    def polar(V):
        dx = V[:, 0]-cz(V[:, 2]); return np.hypot(dx, V[:, 1]), np.arctan2(V[:, 1], dx)
    sr, st = polar(surf)
    zi = np.clip(np.rint(surf[:, 2]-ZB[0]).astype(int), 0, len(ZB)-1); ti = ((st+np.pi)/np.radians(4.0)).astype(int) % len(TB)
    rmap = np.full((len(ZB), len(TB)), np.nan)
    for z_, t_, r_ in zip(zi, ti, sr):
        if np.isnan(rmap[z_, t_]) or r_ > rmap[z_, t_]: rmap[z_, t_] = r_
    for row in range(len(ZB)):                      # fill angular holes (arm cuts) per height
        ok = ~np.isnan(rmap[row])
        if ok.sum() >= 3:
            ang = TB[ok]; rr = rmap[row, ok]
            rmap[row] = np.interp(TB, np.r_[ang-2*np.pi, ang, ang+2*np.pi], np.r_[rr, rr, rr])
    for col in range(len(TB)):                      # fill missing heights
        ok = ~np.isnan(rmap[:, col])
        if ok.any(): rmap[:, col] = np.interp(ZB, ZB[ok], rmap[ok, col])
    def radius_at(z, th):
        zf = np.clip(z-ZB[0], 0, len(ZB)-1.001); z0 = zf.astype(int); fz = zf-z0
        tf = (th+np.pi)/np.radians(4.0); t0 = np.floor(tf).astype(int) % len(TB); t1 = (t0+1) % len(TB); ft = tf-np.floor(tf)
        r0 = rmap[z0, t0]*(1-ft)+rmap[z0, t1]*ft; r1 = rmap[z0+1, t0]*(1-ft)+rmap[z0+1, t1]*ft
        return r0*(1-fz)+r1*fz
    def hug(Q, off, floor):
        r, th = polar(Q); R = radius_at(Q[:, 2], th)
        target_r = R+np.maximum(np.clip(off, 0, 3.0), floor)
        w = (1-smooth((off-a.tight)/3.0))*smooth((Q[:, 2]-86)/3.0)*(1-smooth((Q[:, 2]-158)/2.0))
        newr = r+(target_r-r)*w
        out = Q.copy(); c = cz(Q[:, 2])
        out[:, 0] = c+newr*np.cos(th); out[:, 1] = newr*np.sin(th)
        return out, w
    zt_ = zmap(tP[:, 2]); neck_base_ = TW[ATSU["neck"]][2, 3]-1.0
    top_floor = np.where(zt_ > neck_base_, 0.35, np.where(zt_ > tgt_bust+3, a.strap_offset, a.min_offset))
    tQ, tw = hug(tQ, t_off, top_floor)
    # choker: a real ring around the neck. The neck mesh is front-only, so take
    # the neck's half-width from it and assume a round neck behind.
    # only the choker band itself (black/gold accessory area of the texture,
    # u > 0.66), not the strap ends that reach it
    ring = (zt_ > tgt_choker-4.5) & (np.mod(tUV[:, 0], 1.0) > 0.66)
    if n_rib: ring[len(tP)-n_rib:] = False
    if ring.any():
        def neck_ellipse(z):
            s_ = neck[abs(neck[:, 2]-z) < 1.0]
            ry = abs(s_[:, 1]).max() if len(s_) > 10 else 6.5
            return s_[:, 0].max()-ry*0.92, ry*0.92, ry   # centre x, radius x, radius y
        rz = tQ[ring, 2]; cxs, rxs, rys = np.array([neck_ellipse(z) for z in np.clip(rz, neck[:, 2].min()+1, tgt_choker+3)]).T
        src_c = tP[ring]; ang = np.arctan2(src_c[:, 1], src_c[:, 0]-np.median(src_c[:, 0]))
        thick = np.clip(t_off[ring], 0.3, 1.2)
        tQ = tQ.copy()
        # keep the band level like the source (no droop into a V at the front)
        # level band: centre every angular slice of the band at the same height
        # (Ada's choker tilts/dips at the front with her forward neck)
        zsrc = tP[ring, 2]; sector = ((ang+np.pi)/(2*np.pi)*24).astype(int) % 24
        zmid = np.array([np.median(zsrc[sector == k]) if (sector == k).any() else np.median(zsrc) for k in range(24)])
        cen = (np.arange(24)+0.5)/24*2*np.pi-np.pi                           # smooth, circular
        zsm = np.array([np.mean([zmid[(k+d_) % 24] for d_ in (-2, -1, 0, 1, 2)]) for k in range(24)])
        za = np.interp(ang, np.r_[cen-2*np.pi, cen, cen+2*np.pi], np.r_[zsm, zsm, zsm])
        tQ[ring, 2] = tgt_choker+(zsrc-za)
        tQ[ring, 0] = cxs+(rxs+thick)*np.cos(ang); tQ[ring, 1] = (rys+thick)*np.sin(ang)
        print(f"choker ring: {int(ring.sum())} verts around the neck at z~{np.median(rz):.1f}")
    sQ, sw = hug(sQ, s_off, np.full(len(sQ), a.skirt_offset))
    stages["hug"] = tQ.copy()
    print(f"hug: top {np.mean(tw > .5)*100:.0f}% skirt {np.mean(sw > .5)*100:.0f}% of verts follow Atsu's surface")

    # --- clearance: torso, neck, leg capsules (skirt) ---
    allQ = np.concatenate([tQ, sQ])
    with contextlib.redirect_stdout(io.StringIO()):
        allQ, _, rep_t = fit_clearance(allQ, torso, tfaces, a.clearance)
        neck_cut = neck[:, 2] < 160
        nf = nfaces[neck_cut[nfaces].all(1)]
        allQ, _, rep_n = fit_clearance(allQ, neck, nf, a.clearance)
    tQ, sQ = allQ[:len(tQ)], allQ[len(tQ):]
    stages["clear"] = tQ.copy()
    for k, v in stages.items():
        band = v[(v[:, 2] > 132) & (v[:, 2] < 139) & (abs(v[:, 1]-7) < 3)]
        print(f"  stage {k}: upper-bust band verts {len(band)} front x max {band[:, 0].max() if len(band) else float('nan'):.1f}")
    srcband = tP[(abs(tP[:, 1]-7) < 3)]
    print("  source top z range near y=7:", srcband[:, 2].min().round(1), srcband[:, 2].max().round(1),
          "verts z 134-146 (source):", int(((srcband[:, 2] > 134) & (srcband[:, 2] < 146)).sum()))
    pushed = 0
    def body_push(Q, offset, rounds=6):
        n_tot = 0
        for _ in range(rounds):
            d, i = body["stree"].query(Q)
            sd = np.einsum("ij,ij->i", Q-body["S"][i], body["SN"][i])
            need = (sd < offset) & (d < 12)
            if not need.any(): break
            Q = Q.copy(); Q[need] += body["SN"][i[need]]*(offset-sd[need])[:, None]; n_tot += int(need.sum())
        return Q, n_tot
    if body is not None:
        sQ, pushed = body_push(sQ, a.skirt_offset)
        lowtop = zmap(tP[:, 2]) < tgt_bust-6
        tq2, n2 = body_push(tQ[lowtop], a.skirt_offset); tQ = tQ.copy(); tQ[lowtop] = tq2; pushed += n2
    for th, kn, an in (((L_THIGH, L_KNEE, 93), (R_THIGH, R_KNEE, 106)) if body is None else ()):
        A, K, F = TW[th][:3, 3], TW[kn][:3, 3], TW[an][:3, 3]
        rh, rk, ra = [float(x) for x in a.leg_radius.split(",")]
        sQ, n1 = capsule_push(sQ, A, K, rh+a.leg_margin, rk+a.leg_margin)
        sQ, n2 = capsule_push(sQ, K, F, rk+a.leg_margin, ra+a.leg_margin); pushed += n1+n2
    print(f"clearance: torso inside {rep_t['remaining_inside_vertices']} neck inside {rep_n['remaining_inside_vertices']}; leg capsules pushed {pushed}")

    # final seam close: fitting moved the two sides of a seam by different amounts
    tQ, m3 = close_seams(tQ, tF, tol=2.0); sQ, m4 = close_seams(sQ, sF, tol=2.0)
    print(f"final seam close: {m3} top / {m4} skirt vertices")
    # --- skinning ---
    redtop = fit["positions"].astype(float); rj, rw = fit["joints"].astype(np.int16), fit["weights"].astype(float)
    rtree = cKDTree(redtop)
    def spine_weights(Q):
        zc = np.array([TW[j][2, 3] for j in SPINE_CHAIN])
        J = np.zeros((len(Q), 4), np.int16); W = np.zeros((len(Q), 4))
        J[:] = SPINE_CHAIN
        for k in range(len(SPINE_CHAIN)):
            W[:, k] = np.clip(1-abs(Q[:, 2]-zc[k])/np.diff(zc).mean(), 0, 1)
        W[Q[:, 2] <= zc[0], 0] = 1; W[Q[:, 2] >= zc[-1], -1] = 1
        return J, W/np.maximum(W.sum(1, keepdims=True), 1e-9)
    def top_weights(Q):
        d, i = rtree.query(Q, k=4); w = 1/np.maximum(d, 0.3)**2; w /= w.sum(1, keepdims=True)
        J = np.zeros((len(Q), 4), np.int16); W = np.zeros((len(Q), 4))
        sJ, sW = spine_weights(Q)
        far = smooth((d[:, 0]-2.5)/4.0)            # beyond the red top's coverage: spine chain
        for v in range(len(Q)):
            acc_ = {}
            for k in range(4):
                for jj, ww in zip(rj[i[v, k]], rw[i[v, k]]/255.0):
                    acc_[int(jj)] = acc_.get(int(jj), 0)+w[v, k]*ww*(1-far[v])
            for jj, ww in zip(sJ[v], sW[v]): acc_[int(jj)] = acc_.get(int(jj), 0)+ww*far[v]
            best = sorted(acc_.items(), key=lambda x: -x[1])[:4]
            for k, (jj, ww) in enumerate(best): J[v, k], W[v, k] = jj, ww
        return J, W
    def skirt_weights(Q):
        hip, knee, hem = TW[HIPS][2, 3], TW[L_KNEE][2, 3], Q[:, 2].min()
        t = np.clip((hip-4-Q[:, 2])/max(hip-4-hem, 1e-6), 0, 1)
        behind = smooth((np.interp(Q[:, 2], *acen)-Q[:, 0])/4.0)      # 1 on the rear panel
        legw = smooth(t*(a.leg_follow*(1-behind)+a.back_follow*behind))
        side = 1/(1+np.exp(-Q[:, 1]/1.5))
        k = smooth((knee+6-Q[:, 2])/12.0)
        cand = np.stack([1-legw, legw*side*(1-k), legw*side*k, legw*(1-side)*(1-k), legw*(1-side)*k], 1)
        ids = np.array([HIPS, L_THIGH, L_KNEE, R_THIGH, R_KNEE], np.int16)
        order = np.argsort(-cand, axis=1)[:, :4]
        W = np.take_along_axis(cand, order, 1); J = ids[order]
        return J, W/np.maximum(W.sum(1, keepdims=True), 1e-9)
    def weight_dicts(Q, groups, k=6):
        """Per-vertex {joint: weight} from the nearest body vertices of `groups`."""
        sel_ = np.where(np.isin(body["group"], groups))[0]
        d, i = cKDTree(body["P"][sel_]).query(Q, k=k); i = sel_[i]
        w = 1/np.maximum(d, 0.5)**2; w /= w.sum(1, keepdims=True); out = []
        for v in range(len(Q)):
            acc_ = {}
            for kk in range(k):
                for jj, ww in zip(body["J"][i[v, kk]], body["W"][i[v, kk]]/255.0):
                    if jj >= 0 and ww > 0: acc_[int(jj)] = acc_.get(int(jj), 0)+w[v, kk]*ww
            tot = sum(acc_.values()) or 1.0
            out.append({j_: w_/tot for j_, w_ in acc_.items()})
        return out
    def pack4(dicts):
        J = np.zeros((len(dicts), 4), np.int16); W = np.zeros((len(dicts), 4))
        for v, acc_ in enumerate(dicts):
            best = sorted(acc_.items(), key=lambda x: -x[1])[:4]
            for kk, (jj, ww) in enumerate(best): J[v, kk], W[v, kk] = jj, ww
        return J, W/np.maximum(W.sum(1, keepdims=True), 1e-9)
    def body_weights(Q):
        return pack4(weight_dicts(Q, (64, 66, 68, 44, 50, 20, 22, 24, 26)))
    LEFT, RIGHT, TRUNK = (44, 20, 24), (50, 22, 26), (64, 66, 68)
    def leg_center(groups, z):
        Pg = body["P"][np.isin(body["group"], groups)]
        zs_ = np.arange(0, 100, 2.0); ys_ = np.array([Pg[abs(Pg[:, 2]-zz) < 2, 1].mean() if (abs(Pg[:, 2]-zz) < 2).any() else np.nan for zz in zs_])
        ok = ~np.isnan(ys_); return np.interp(z, zs_[ok], ys_[ok])
    def skirt_body_weights(Q):
        """Below the hips each vertex blends BOTH legs by its position across the
        body (0.5/0.5 at the centre), so a panel spreads the stretch of a stride
        instead of one half being dragged by the far foot."""
        wl, wr, wt = weight_dicts(Q, LEFT), weight_dicts(Q, RIGHT), weight_dicts(Q, TRUNK)
        yl, yr = leg_center(LEFT, Q[:, 2]), leg_center(RIGHT, Q[:, 2])
        sgn = np.sign(yl.mean()-yr.mean()) or 1.0
        dl_, _ = cKDTree(body["P"][np.isin(body["group"], LEFT)]).query(Q)
        dr_, _ = cKDTree(body["P"][np.isin(body["group"], RIGHT)]).query(Q)
        side = dr_**4/np.maximum(dl_**4+dr_**4, 1e-9)                               # 1 = next to the left leg
        hip = TW[HIPS][2, 3]
        h = smooth((hip-6-Q[:, 2])/12.0)                                             # 0 at the waist .. 1 at mid thigh
        mixed = []
        for v in range(len(Q)):
            acc_ = {}
            for dct, f in ((wt[v], 1-h[v]), (wl[v], h[v]*side[v]), (wr[v], h[v]*(1-side[v]))):
                for j_, w_ in dct.items(): acc_[j_] = acc_.get(j_, 0)+w_*f
            mixed.append(acc_)
        return pack4(mixed)
    tJ, tW = top_weights(tQ)
    # no face/jaw joints (>=147) on the dress: they made the choker warp with the head
    for v in np.where((tJ >= 147).any(1))[0]:
        tW[v, tJ[v] >= 147] = 0; tJ[v, tJ[v] >= 147] = 9
    tW = tW/np.maximum(tW.sum(1, keepdims=True), 1e-9)
    if 'ring' in dir() and ring.any():
        rr = np.where(ring)[0]; f_ = np.clip((tQ[rr, 2]-(tgt_choker-3))/6.0, 0, 1)
        tJ[rr] = np.array([9, 10, 7, 0], np.int16); tW[rr] = np.c_[0.75-0.25*f_, 0.15+0.25*f_, 0.10*(1-f_)+0.0, np.zeros(len(rr))]
        tW[rr] /= tW[rr].sum(1, keepdims=True)
    if body is not None:
        sJ, sW_ = skirt_body_weights(sQ)
        low = zmap(tP[:, 2]) < tgt_bust-6
        if n_rib: low[len(tQ)-n_rib:] = False
        if low.any():
            lj, lw = skirt_body_weights(tQ[low]); tJ[low], tW[low] = lj, lw      # same as the skirt: no seam
    if n_rib:
        # ribbon hangs from the neck ring: spine/neck only (arm/clavicle weights
        # from the red top pulled it off the back when the arms rose)
        rs_ = slice(len(tQ)-n_rib, len(tQ)); Rq = tQ[rs_]
        chain = (4, 7, 9); zc_ = np.array([TW[j][2, 3] for j in chain])
        Wc = np.stack([np.clip(1-abs(Rq[:, 2]-zc_[k])/8.0, 0, 1) for k in range(3)], 1)
        Wc[Rq[:, 2] <= zc_[0], 0] = 1; Wc[Rq[:, 2] >= zc_[-1], 2] = 1
        Wc /= np.maximum(Wc.sum(1, keepdims=True), 1e-9)
        tJ[rs_] = np.array(chain+(0,), np.int16); tW[rs_] = np.c_[Wc, np.zeros(len(Rq))]
    else:
        sJ, sW_ = skirt_weights(sQ)
    def quant(W):
        q = np.floor(W*255).astype(int); q[np.arange(len(W)), np.argmax(W, 1)] += 255-q.sum(1); return q.astype(np.uint8)

    positions = np.concatenate([tQ, sQ]); faces = np.concatenate([tF, sF+len(tQ)])
    normals = np.concatenate([vertex_normals(tQ, tF), vertex_normals(sQ, sF)])
    uv = np.concatenate([tUV, sUV]); uv = np.mod(uv, 1.0)
    joints = np.concatenate([tJ, sJ]); weights = np.concatenate([quant(tW), quant(sW_)])
    if a.preview_only:
        np.savez_compressed(a.out/"dress-fit.npz", positions=positions.astype(np.float32), triangles=faces.astype(np.int32),
                            uv=uv.astype(np.float32), top_count=len(tQ)); print("preview only:", len(positions), "verts"); return
    global VERTEX_BUDGET, STREAM_BUDGET
    if a.extra and a.pool: raise ValueError("--extra and --pool are mutually exclusive")
    if a.extra:
        VERTEX_BUDGET, STREAM_BUDGET = 28672, 0x180000
        combo.STREAM_BASE, combo.STREAM_LIMIT = 0x40000000, 0x40000000+0x180000
    elif a.pool:
        VERTEX_BUDGET, STREAM_BUDGET = 25600, 0x48000
        combo.STREAM_BASE, combo.STREAM_LIMIT = 0x500000, 0x548000
    if len(positions) > VERTEX_BUDGET: raise ValueError(f"{len(positions)} vertices exceed the physics buffer ({VERTEX_BUDGET})")
    lo, hi = positions.min(0)-a.bounds_margin, positions.max(0)+a.bounds_margin
    offset = (lo+hi)/2; scale = float(((hi-lo)/2).max()+0.05)
    streams = combo.encode(positions, normals, uv, faces, joints, weights, offset, scale)
    blob, offs = combo.layout(streams)
    if len(blob) > STREAM_BUDGET: raise ValueError(f"streams {len(blob):#x} exceed {STREAM_BUDGET:#x}; lower --target-verts")
    (a.out/"combo-streams.bin").write_bytes(blob)
    pk = combo.packet((a.fit/"native-private-mesh.bin").read_bytes(), offs, len(positions), len(faces)*3, offset, scale, lo, hi)
    (a.out/"native-private-mesh-combo.bin").write_bytes(pk)
    np.savez_compressed(a.out/"dress-fit.npz", positions=positions.astype(np.float32), triangles=faces.astype(np.int32),
                        uv=uv.astype(np.float32), top_count=len(tQ))

    # --- physics: skirt spring weight (scaled), cups on the top ---
    class NS: pass
    ns = NS(); ns.out = a.out
    combo.write_physics(ns, positions, len(tQ), offset, scale, json.loads(a.skeleton.read_text()))
    raw = bytearray((a.out/"combo-phys.bin").read_bytes()); head = 12+16+72+16
    for v in range(len(tQ), len(positions)):
        o = head+v*16+12; raw[o] = int(raw[o]*a.skirt_gain)
    if n_rib:
        # ribbon: swing grows from the neck ring down; radial angle points away from the back
        rs = np.arange(len(tQ)-n_rib, len(tQ)); R_ = positions[rs]
        t_ = np.clip((R_[:, 2].max()-R_[:, 2])/max(R_[:, 2].max()-R_[:, 2].min(), 1e-6), 0, 1)
        cx_ = np.interp(R_[:, 2], *acen)
        ang = (np.arctan2(R_[:, 1], R_[:, 0]-cx_) % (2*np.pi))/(2*np.pi)*255
        for k_, v in enumerate(rs):
            raw[head+v*16+12] = int(round(min(1.0, a.ribbon_gain*smooth(t_[k_]))*255))
            raw[head+v*16+13] = 0; raw[head+v*16+14] = 0
            raw[head+v*16+15] = int(ang[k_]) & 255
        print(f"ribbon: {n_rib} verts swing (max weight {a.ribbon_gain})")
    if body is not None:
        # cup weights = the body jiggle weight of the skin point under each vertex
        # (same formula as slot_body_init on the size-2 torso), so both bounce together
        T = torso; band = T[(T[:, 2] >= 122) & (T[:, 2] <= 142)]
        tips = [band[band[:, 1] > 2][np.argmax(band[band[:, 1] > 2][:, 0])], band[band[:, 1] < -2][np.argmax(band[band[:, 1] < -2][:, 0])]]
        _, ti = cKDTree(T).query(tQ)
        for v in range(len(tQ)):
            p_ = T[ti[v]]
            for side, col in ((0, 13), (1, 14)):
                tip = tips[side]; w = np.exp(-((p_[1]-tip[1])**2+(p_[2]-tip[2])**2)/(2*5.5**2))
                front = np.clip((p_[0]-(tip[0]-9))/6, 0, 1); neckf = np.clip((143-p_[2])/3, 0, 1)
                raw[head+v*16+col] = int(round(w*front*neckf*255))
        print(f"cups from body tips {np.round(tips[0],1).tolist()} {np.round(tips[1],1).tolist()}")
    (a.out/"combo-phys.bin").write_bytes(bytes(raw))
    print(f"dress: {len(positions)} verts {len(faces)} tris streams {len(blob):#x}; packet fnv64={fnv64(pk):016x}")

    if a.skip_textures: return
    m = g["materials"][material]; t = m["pbrMetallicRoughness"]["baseColorTexture"]["index"]
    base = Image.open(path.parent/g["images"][g["textures"][t]["source"]]["uri"]).convert("RGBA")
    S = a.texture_size
    base = base.resize((S, S), Image.LANCZOS)
    arr = np.asarray(base).copy(); arr[:, :, 3] = 255
    # Fill everything outside the dress's UV islands with the nearest island
    # colour: decimated triangles that straighten an island edge then sample
    # fabric instead of the tan/stretched padding of the source texture.
    from PIL import ImageDraw
    from scipy.ndimage import distance_transform_edt
    mimg = Image.new("L", (S, S), 0); dr = ImageDraw.Draw(mimg)
    for tris in src_uv_tris:
        for t3 in np.mod(tris, 1.0)*(S-1):
            dr.polygon([tuple(x) for x in t3], fill=255)
    inside = np.asarray(mimg) > 0
    _, (iy, ix) = distance_transform_edt(~inside, return_indices=True)
    arr[:, :, :3] = arr[iy, ix, :3]
    print(f"texture: islands cover {inside.mean()*100:.0f}% of the atlas; padding refilled")
    if a.seam_strip:
        # a baked seam strip of stretched non-fabric pixels inside the island:
        # decimated faces show it as blocks, so repaint it with nearby fabric
        u0, v0, u1, v1 = [float(x) for x in a.seam_strip.split(",")]
        ys_, xs_ = slice(int(v0*S), int(v1*S)), slice(int(u0*S), int(u1*S))
        sub = arr[ys_, xs_, :3].astype(int)
        fabric = (sub[:, :, 1] < 60) & (sub[:, :, 0] > 60) & (sub[:, :, 0] > sub[:, :, 1]*2)
        _, (jy, jx) = distance_transform_edt(~fabric, return_indices=True)
        arr[ys_, xs_, :3] = sub[jy, jx].astype(np.uint8)
        print(f"texture: seam strip repainted ({(~fabric).mean()*100:.0f}% of it was non-fabric)")
    if a.darken:
        u0, v0, u1, v1 = [float(x) for x in a.darken.split(",")]
        r = arr[int(v0*S):int(v1*S), int(u0*S):int(u1*S), :3].astype(float)
        lum = r.mean(2, keepdims=True)
        arr[int(v0*S):int(v1*S), int(u0*S):int(u1*S), :3] = np.rint(np.clip(8+lum*0.12, 0, 255)).astype(np.uint8)
    Image.fromarray(arr, "RGBA").save(a.out/"basecolor.png")
    if "normalTexture" in m:
        nimg = Image.open(path.parent/g["images"][g["textures"][m["normalTexture"]["index"]]["source"]]["uri"]).convert("RGB").resize((S, S), Image.LANCZOS)
    else:
        nimg = Image.new("RGB", (S, S), (128, 128, 255))
    nimg.save(a.out/"normal-opengl.png")
    lum = arr[:, :, :3].astype(float).mean(2)/255.0
    gloss = np.clip(a.gloss*(0.6+0.6*lum), 0, 1)                 # brighter satin threads shine a bit more
    rough = np.full((S, S), 150, np.uint8)
    Image.fromarray(np.stack([np.rint(gloss*255).astype(np.uint8), rough, np.zeros((S, S), np.uint8)], 2), "RGB").save(a.out/"occlusion-roughness-metallic.png")
    with contextlib.redirect_stdout(io.StringIO()):
        report = conv.convert(a.out)
    order = ["basecolor", "normal-opengl", "occlusion", "roughness", "metalness"]
    rows = {r["name"]: r for r in report["textures"]}
    tex = b"".join((a.out/"native-texture-candidates"/rows[n]["file"]).read_bytes() for n in order)
    if len(tex) != 0x415000-0x13000: raise ValueError(f"texture blob size {len(tex):#x} differs from upload layout")
    (a.out/"combo-textures.bin").write_bytes(tex)
    packed, _ = alpha_tool.build(arr)
    (a.out/"combo-alpha.bc4").write_bytes(packed)
    print(f"textures {len(tex):#x} bytes; alpha {len(packed):#x}")


if __name__ == "__main__":
    main()
