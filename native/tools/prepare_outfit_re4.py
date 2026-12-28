"""Ada Wong RE4 (Remake look, Sketchfab "Ada Wong (RE4)" by Boombeing!?, CC-BY):
red ribbed turtleneck sweater dress + black harness/belt + trousers, onto Atsu.

Differences from prepare_outfit_dress.py (qipao):
- limbs: sleeve and trouser vertices are re-placed segment by segment from
  Ada's bones (upper arm, forearm, thigh, shin) onto Atsu's, blended with
  Ada's own skin weights; the torso uses the height/slice morph + hug
- gloves (hand joints) and boots (foot joints) are cut away
- three textures are packed into one 1024 atlas (sweater | trousers / harness)
- no skirt physics (top_count = all vertices); cups bounce with the body
"""
import argparse
import contextlib
import io
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw
from scipy.spatial import cKDTree
import fast_simplification

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parents[0]/"yotei-outfit"))
import prepare_outfit_dress as D
from gltf_skinned import load, worlds
from gltf_mesh import world_matrices
from prepare_aion2_breastplate import fit_clearance, vertex_normals
from prepare_garment_upload import fnv64
import prepare_outfit_combo as combo
import convert_breastplate_textures as conv
import prepare_yotei_alpha as alpha_tool

smooth = D.smooth
SEGS = ("UA_L", "FA_L", "TH_L", "SH_L", "UA_R", "FA_R", "TH_R", "SH_R")


def to_atsu(P):
    return np.c_[P[:, 2], P[:, 0], P[:, 1]]*100.0


def decimate_attr(P, F, attrs, target):
    """Quadric decimation; every per-vertex attribute (UV, segment weights...)
    is taken from the nearest merged original vertex."""
    if len(P) <= target: return P, F, attrs
    red = 1-target/len(P)
    for _ in range(6):
        _, _, coll = fast_simplification.simplify(P.astype(np.float32), F.astype(np.int32), target_reduction=red, return_collapses=True)
        Q, G, mp = fast_simplification.replay_simplification(P.astype(np.float32), F.astype(np.int32), coll)
        if len(Q) <= target*1.04 or red > 0.97: break
        red = min(0.97, red+0.6*(len(Q)-target)/len(P))
    d = np.linalg.norm(P-Q[mp], axis=1); out = [np.zeros((len(Q),)+a.shape[1:], a.dtype) for a in attrs]
    for i in np.argsort(-d):
        for o, a in zip(out, attrs): o[mp[i]] = a[i]
    Q = Q.astype(float); G = G.astype(np.int64)
    tri = Q[G]; area = np.linalg.norm(np.cross(tri[:, 1]-tri[:, 0], tri[:, 2]-tri[:, 0]), axis=1)
    G = G[(area > 1e-10) & (G[:, 0] != G[:, 1]) & (G[:, 1] != G[:, 2]) & (G[:, 2] != G[:, 0])]
    used = np.unique(G); rm = np.full(len(Q), -1); rm[used] = np.arange(len(used))
    return Q[used], rm[G], [o[used] for o in out]


def stitch_slits(Q, F, gap=4.5, keep=None):
    """Close slits inside one piece: open-edge vertices facing another open edge
    of the same piece across a small gap (not neighbours along the edge) meet
    in the middle. keep: vertices that must not move (e.g. the collar ring)."""
    import scipy.sparse as sp
    from scipy.sparse.csgraph import dijkstra
    e = np.sort(np.r_[F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]], 1); u, c = np.unique(e, axis=0, return_counts=True); be = u[c == 1]
    if not len(be): return Q, 0
    bv = np.unique(be); idx = {v: k for k, v in enumerate(bv)}
    A = sp.csr_matrix((np.ones(len(be)*2), (np.r_[[idx[x] for x in be[:, 0]], [idx[x] for x in be[:, 1]]],
                       np.r_[[idx[x] for x in be[:, 1]], [idx[x] for x in be[:, 0]]])), shape=(len(bv), len(bv)))
    G = dijkstra(A, unweighted=True, limit=6) if len(bv) < 4000 else None
    Q = Q.copy(); tree = cKDTree(Q[bv]); moved = 0; target = Q.copy(); cnt = np.zeros(len(Q))
    for k, v in enumerate(bv):
        if keep is not None and keep[v]: continue
        for j in tree.query_ball_point(Q[v], gap):
            if j == k or (G is not None and np.isfinite(G[k, j]) and G[k, j] <= 5): continue
            w = bv[j]
            if keep is not None and keep[w]: continue
            mid = (Q[v]+Q[w])/2
            target[v] = target[v]*(cnt[v] > 0)+mid*(cnt[v] == 0) if cnt[v] == 0 else (target[v]*cnt[v]+mid)/(cnt[v]+1)
            cnt[v] += 1
    m = cnt > 0; Q[m] = target[m]; moved = int(m.sum())
    return Q, moved


def fill_holes(Q, F, UV, extra=(), max_perim=16.0, slit_ratio=2.2, slit_perim=40.0):
    """Fill small holes / narrow slits (closed open-edge loops) with a fan around
    a new centre vertex. Round openings (neck, cuffs, hem) are left alone."""
    e_dir = np.r_[F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]
    key = np.sort(e_dir, 1); u, inv, c = np.unique(key, axis=0, return_inverse=True, return_counts=True)
    bdir = e_dir[c[inv] == 1]
    nxt = {}
    for a_, b_ in bdir: nxt.setdefault(int(a_), int(b_))
    seen = set(); newP = []; newUV = []; newX = [[] for _ in extra]; newF = []; n0 = len(Q); filled = 0
    for start in list(nxt):
        if start in seen: continue
        loop = [start]; seen.add(start); v = nxt.get(start)
        while v is not None and v != start and v not in seen and len(loop) < 400:
            loop.append(v); seen.add(v); v = nxt.get(v)
        if v != start or len(loop) < 3: continue
        L = Q[loop]; perim = np.linalg.norm(np.roll(L, -1, 0)-L, axis=1).sum()
        sv = np.linalg.svd(L-L.mean(0), compute_uv=False); ratio = sv[0]/max(sv[1], 1e-6)
        if not (perim < max_perim or (ratio > slit_ratio and perim < slit_perim)): continue
        ci = n0+len(newP); newP.append(L.mean(0)); newUV.append(UV[loop].mean(0))
        for k, x in enumerate(extra): newX[k].append(x[loop].mean(0))
        for i in range(len(loop)):   # boundary edges run a->b in their face, so the fan is b->a->centre
            newF.append([loop[(i+1) % len(loop)], loop[i], ci])
        filled += 1
    if not newP: return Q, F, UV, list(extra), 0
    return (np.r_[Q, newP], np.r_[F, np.array(newF)], np.r_[UV, newUV],
            [np.r_[x, np.array(nx)] for x, nx in zip(extra, newX)], filled)


def bake_normals(parts, S, strength=1.0):
    """Tangent-space normal map: detail of the full-res fitted surface (hiQ/hiF)
    relative to the decimated in-game mesh (Q/F/uv). Bitangent = cross(N, T)
    (the stream stores only the tangent)."""
    img = np.zeros((S, S, 3)); img[..., 2] = 1.0
    for pt in parts:
        if "hiQ" not in pt: continue
        Q, F, UV = pt["Q"], pt["F"], pt["uv"]
        nL = vertex_normals(Q, F)
        # per-vertex tangent from UV derivatives
        tri = Q[F]; tuv = UV[F]
        e1, e2 = tri[:, 1]-tri[:, 0], tri[:, 2]-tri[:, 0]; d1, d2 = tuv[:, 1]-tuv[:, 0], tuv[:, 2]-tuv[:, 0]
        det = d1[:, 0]*d2[:, 1]-d2[:, 0]*d1[:, 1]; det = np.where(abs(det) < 1e-12, 1e-12, det)
        tf = (e1*d2[:, 1:2]-e2*d1[:, 1:2])/det[:, None]
        T = np.zeros_like(Q)
        for k in range(3): np.add.at(T, F[:, k], tf)
        hQ, hF = pt["hiQ"], pt["hiF"]; nH = vertex_normals(hQ, hF); htree = cKDTree(hQ)
        # hi normals point the same way as the low surface
        _, li = cKDTree(Q).query(hQ); nH[np.einsum("ij,ij->i", nH, nL[li]) < 0] *= -1
        for f in range(len(F)):
            u = tuv[f]*(S-1); x0, y0 = np.floor(u.min(0)).astype(int); x1, y1 = np.ceil(u.max(0)).astype(int)
            x0, y0 = max(x0, 0), max(y0, 0); x1, y1 = min(x1, S-1), min(y1, S-1)
            if x1 < x0 or y1 < y0: continue
            X, Y = np.meshgrid(np.arange(x0, x1+1)+0.5, np.arange(y0, y1+1)+0.5)
            (ax, ay), (bx, by), (cx, cy) = u
            den = (by-cy)*(ax-cx)+(cx-bx)*(ay-cy)
            if abs(den) < 1e-9: continue
            w0 = ((by-cy)*(X-cx)+(cx-bx)*(Y-cy))/den; w1 = ((cy-ay)*(X-cx)+(ax-cx)*(Y-cy))/den; w2 = 1-w0-w1
            m = (w0 >= -0.02) & (w1 >= -0.02) & (w2 >= -0.02)
            if not m.any(): continue
            W = np.stack([w0[m], w1[m], w2[m]], 1); vi = F[f]
            P = W@Q[vi]; N = W@nL[vi]; N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)
            Tt = W@T[vi]; Tt -= N*np.einsum("ij,ij->i", Tt, N)[:, None]; Tt /= np.maximum(np.linalg.norm(Tt, axis=1, keepdims=True), 1e-9)
            Bt = np.cross(N, Tt)
            d, i = htree.query(P, k=4); w = 1/np.maximum(d, 0.05)**2; w /= w.sum(1, keepdims=True)
            H = np.einsum("vk,vkj->vj", w, nH[i]); H /= np.maximum(np.linalg.norm(H, axis=1, keepdims=True), 1e-9)
            t = np.stack([H@np.eye(3)[0]*0, ], 0) if False else None
            tx, ty, tz = np.einsum("ij,ij->i", H, Tt), np.einsum("ij,ij->i", H, Bt), np.einsum("ij,ij->i", H, N)
            tx, ty = tx*strength, ty*strength; tz = np.sqrt(np.clip(1-tx**2-ty**2, 0.05, 1))
            yy, xx = np.nonzero(m); img[y0+yy, x0+xx] = np.stack([tx, ty, tz], 1)
    v = img/np.maximum(np.linalg.norm(img, axis=2, keepdims=True), 1e-9)
    return np.clip(np.rint((v*0.5+0.5)*255), 0, 255).astype(np.uint8)


def main():
    root = HERE.parents[1]
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("gltf", type=Path)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--fit", type=Path, default=root/"assets/aion2/star-of-the-stage-female/atsu-fit-chest2")
    ap.add_argument("--skeleton", type=Path, default=root/"toolchain/yotei-outfit-captures/atsu-skeleton-report.json")
    ap.add_argument("--body-parts", type=Path, default=root/"assets/aion2/star-of-the-stage-female/atsu-fit-chest2/atsu-body-parts.npz")
    ap.add_argument("--budget", default="2500,450,950", help="vertices: sweater, harness, trousers")
    ap.add_argument("--offset", default="0.6,1.1,0.5", help="skin gap (cm): sweater, harness, trousers")
    ap.add_argument("--bounds-margin", type=float, default=8.0)
    ap.add_argument("--gloss", type=float, default=0.12)
    ap.add_argument("--bake-strength", type=float, default=1.0)
    ap.add_argument("--no-pose-arms", dest="pose_arms", action="store_false", help="map T-pose arms rigidly (old)")
    ap.add_argument("--accessories", default="5,6,7,8", help="extra rigid meshes: holster, gun, gun2, holster2")
    ap.add_argument("--acc-budget", default="2400,2000,1400,1700", help="vertex budgets of the accessories")
    ap.add_argument("--keep-harness-back", dest="harness_drop", action="store_false", help="keep the harness layer facing the body")
    ap.add_argument("--bust-scale", type=float, default=0.85, help="bust protrusion of the fitting body (1 = chest-2 body)")
    ap.add_argument("--no-bridge", dest="bridge", action="store_false", help="let the knit follow the cleavage")
    ap.add_argument("--chest-keep", type=float, default=0.0, help="1 = keep Ada's own sweater shape over the chest (no wrap onto the body there)")
    ap.add_argument("--pants-gloss", type=float, default=0.35, help="roughness of trousers/boots (lower = shinier leather)")
    ap.add_argument("--hem-hips", type=float, default=0.35, help="share of the hips joint at the hem (rest follows the legs)")
    ap.add_argument("--hem-skirt", action="store_true", help="hem hangs from the hips (skirt physics: hang, leg collision)")
    ap.add_argument("--hem-swing", type=float, default=0.0, help="sweater hem spring weight at the hem (0 = off)")
    ap.add_argument("--hem-top", type=float, default=95.0, help="height where the hem swing starts")
    ap.add_argument("--extra", action="store_true", help="large outfit: streams/physics in the second memory block (build with OUTFIT_COMBO_EXTRA=1)")
    ap.add_argument("--pool-split", action="store_true", help="large outfit: streams in the private pool (positions 0x41a000, attributes 0x500000), physics ring in the donor arena (build with OUTFIT_COMBO_EXTRA=1 OUTFIT_COMBO_SPLIT=1)")
    ap.add_argument("--base-offset", type=float, default=1.2, help="smoothed sweater surface gap above the body (cm)")
    ap.add_argument("--skip-textures", action="store_true")
    ap.add_argument("--preview-only", action="store_true")
    a = ap.parse_args(); a.out.mkdir(parents=True, exist_ok=True)
    combo.pack_direction = D.safe_pack(combo.pack_direction)

    # ---------- source: rest-pose skinning + per-vertex Ada joints ----------
    path, g, acc = load(a.gltf); W, parent = worlds(g)
    sk = g["skins"][0]; js = np.array(sk["joints"])
    IBM = acc(sk["inverseBindMatrices"]).reshape(-1, 4, 4).transpose(0, 2, 1); Jm = np.array([W[j] for j in js])@IBM
    kids = {}
    for c, p_ in parent.items(): kids.setdefault(p_, []).append(c)
    def subtree(j):
        out, st = set(), [j]
        while st:
            x = st.pop(); out.add(x); st += kids.get(x, [])
        return out
    jpos = lambda j: to_atsu(W[j][:3, 3][None])[0]
    def mirror(j):
        q = jpos(j)*np.array([1, -1, 1]); best = min(js, key=lambda k: np.linalg.norm(jpos(k)-q)); return int(best)
    L = {"UA": 603, "FA": 611, "HA": 612, "TH": 50, "SH": 51, "FT": 52}
    Rj = {k: mirror(v) for k, v in L.items()}
    print("Ada right-side joints:", Rj)
    groups = {}
    for side, J_ in (("L", L), ("R", Rj)):
        groups["UA_"+side] = subtree(J_["UA"])-subtree(J_["FA"]); groups["FA_"+side] = subtree(J_["FA"])-subtree(J_["HA"])
        groups["HA_"+side] = subtree(J_["HA"])
        groups["TH_"+side] = subtree(J_["TH"])-subtree(J_["SH"]); groups["SH_"+side] = subtree(J_["SH"])-subtree(J_["FT"])
        groups["FT_"+side] = subtree(J_["FT"])
    # ---------- Atsu ----------
    sk_a = json.loads(a.skeleton.read_text())
    TW = world_matrices([{"translation": j["bind_translation_xyzw"][:3], "rotation": j["bind_rotation_xyzw"],
                          "scale": j["bind_scale_xyzw"][:3], "children": j["children"]} for j in sk_a["joints"]])
    tj = lambda j: TW[j][:3, 3]
    def amirror(j):
        q = tj(j)*np.array([1, -1, 1]); return int(np.argmin([np.linalg.norm(tj(k)-q) for k in range(len(TW))]))
    AT = {"UA_L": (16, 20), "FA_L": (20, 24), "TH_L": (91, 92), "SH_L": (92, 93)}
    for k in ("UA", "FA"): AT[k+"_R"] = (amirror(AT[k+"_L"][0]), amirror(AT[k+"_L"][1]))
    AT["TH_R"], AT["SH_R"] = (104, 105), (105, 106)
    def rot_between(u, v):
        u = u/np.linalg.norm(u); v = v/np.linalg.norm(v); c = np.dot(u, v); w = np.cross(u, v); s = np.linalg.norm(w)
        if s < 1e-8: return np.eye(3)
        K = np.array([[0, -w[2], w[1]], [w[2], 0, -w[0]], [-w[1], w[0], 0]])/s; ang = np.arctan2(s, c)
        return np.eye(3)+np.sin(ang)*K+(1-np.cos(ang))*K@K
    # arm pose: rotate Ada's (T-pose) arms to Atsu's arm directions with Ada's own skin
    # weights (linear blend skinning), so the shoulders bend like the original rig
    POSE = {}
    def _aff(R, c):
        M = np.eye(4); M[:3, :3] = R; M[:3, 3] = c-R@c; return M
    if a.pose_arms:
        for side, J_ in (("L", L), ("R", Rj)):
            pu, pf, ph = jpos(J_["UA"]), jpos(J_["FA"]), jpos(J_["HA"])
            du = tj(AT["UA_"+side][1])-tj(AT["UA_"+side][0]); df = tj(AT["FA_"+side][1])-tj(AT["FA_"+side][0])
            R1 = rot_between(pf-pu, du); M1 = _aff(R1, pu)
            pf1 = (M1@np.r_[pf, 1])[:3]; ph1 = (M1@np.r_[ph, 1])[:3]
            R2 = rot_between(ph1-pf1, df); M2 = _aff(R2, pf1)@M1
            for jj in subtree(J_["UA"])-subtree(J_["FA"]): POSE[jj] = M1
            for jj in subtree(J_["FA"]): POSE[jj] = M2
        print(f"arm pose: {len(POSE)} Ada joints re-posed to Atsu's arm directions")
    def jposed(j):
        q = jpos(j); return (POSE[j]@np.r_[q, 1])[:3] if j in POSE else q
    def load_mesh(mi):
        n_ = next(n for n in g["nodes"] if n.get("mesh") == mi); pr = g["meshes"][mi]["primitives"][0]
        P = acc(pr["attributes"]["POSITION"]).astype(float); ji = acc(pr["attributes"]["JOINTS_0"]).astype(int)
        wt = acc(pr["attributes"]["WEIGHTS_0"]).astype(float); wt /= np.maximum(wt.sum(1, keepdims=True), 1e-9)
        X = np.einsum("vij,vj->vi", np.einsum("vk,vkij->vij", wt, Jm[ji]), np.c_[P, np.ones(len(P))])[:, :3]
        nodes = js[ji]
        seg = np.zeros((len(P), len(SEGS)+3))      # torso, 8 limb segments, hand, foot
        for k in range(4):
            for si, s_ in enumerate(SEGS):
                seg[:, 1+si] += wt[:, k]*np.isin(nodes[:, k], list(groups[s_]))
            seg[:, 9] += wt[:, k]*(np.isin(nodes[:, k], list(groups["HA_L"]))|np.isin(nodes[:, k], list(groups["HA_R"])))
            seg[:, 10] += wt[:, k]*(np.isin(nodes[:, k], list(groups["FT_L"]))|np.isin(nodes[:, k], list(groups["FT_R"])))
        seg[:, 0] = np.clip(1-seg[:, 1:].sum(1), 0, 1)
        PA = to_atsu(X)
        if POSE:
            H = np.c_[PA, np.ones(len(PA))]; out_ = np.zeros_like(PA)
            for k in range(4):
                Ms = np.array([POSE.get(int(n), np.eye(4)) for n in nodes[:, k]])
                out_ += wt[:, k:k+1]*np.einsum("vij,vj->vi", Ms, H)[:, :3]
            PA = out_
        return dict(P=PA, I=acc(pr["indices"]).reshape(-1, 3).astype(np.int64), uv=np.mod(acc(pr["attributes"]["TEXCOORD_0"]).astype(float), 1.0),
                    seg=seg, mat=pr["material"])
    sweater, harness, pants = load_mesh(3), load_mesh(4), load_mesh(2)
    acc_ids = [int(x) for x in a.accessories.split(",") if x != ""]
    accs = [load_mesh(mi) for mi in acc_ids]
    # gloves / boots away (faces mostly driven by hand or foot joints)
    def cut(m, col, thr=0.5):
        keep = m["seg"][m["I"], col].mean(1) < thr
        P2, F2, UV2 = D.compact(m["P"], m["I"][keep], m["uv"])
        _, idx = cKDTree(m["P"]).query(P2); m.update(P=P2, I=F2, uv=UV2, seg=m["seg"][idx])
        print(f"  cut: kept {keep.sum()} of {len(keep)} faces")
    cut(sweater, 9); cut(pants, 10)
    body_ref = cKDTree(load_mesh(1)["P"])
    for m, near in ((sweater, 2.5),) + (((harness, 2.5),) if a.harness_drop else ()):
        P2, F2, UV2 = D.drop_back_layer(m["P"], m["I"], m["uv"], body_ref if near > 0 else None, near if near > 0 else 2.5)
        _, idx = cKDTree(m["P"]).query(P2); m.update(P=P2, I=F2, uv=UV2, seg=m["seg"][idx])
    # atlas: sweater left half, trousers right-top, harness right-bottom
    sweater["uv"] = sweater["uv"]*[0.5-16/1024, 1.0-16/1024]+[8/1024, 8/1024]
    CELLS = [(0.5, 0.0, 0.5, 0.375), (0.5, 0.5, 0.25, 0.5),                     # pants, harness
             (0.75, 0.5, 0.25, 0.25), (0.75, 0.75, 0.25, 0.25),                  # holster, gun
             (0.5, 0.375, 0.25, 0.125), (0.75, 0.375, 0.25, 0.125)]              # gun2, holster2
    MG = 8/1024
    for m, (x0, y0, w0, h0) in zip([pants, harness]+accs, CELLS): m["uv"] = m["uv"]*[w0-2*MG, h0-2*MG]+[x0+MG, y0+MG]
    budgets = [int(x) for x in a.budget.split(",")]; offs = [float(x) for x in a.offset.split(",")]
    parts = []
    for m, bud in zip((sweater, harness, pants), budgets):
        if m is harness:   # many small strap/buckle pieces: decimate before the fit
            P, F, (uv, seg) = decimate_attr(m["P"], m["I"], [m["uv"], m["seg"]], bud); P, _ = D.close_seams(P, F)
            parts.append(dict(P=P, F=F, uv=uv, seg=seg, budget=0, hiP=m["P"], hiF=m["I"], hiseg=m["seg"])); continue
        parts.append(dict(P=m["P"], F=m["I"], uv=m["uv"], seg=m["seg"], budget=bud))   # fit full-res, decimate after
    for m, bud in zip(accs, [int(x) for x in a.acc_budget.split(",")]):
        if len(m["P"]) > bud:
            P, F, (uv, seg) = decimate_attr(m["P"], m["I"], [m["uv"], m["seg"]], bud); P, _ = D.close_seams(P, F)
        else: P, F, uv, seg = m["P"], m["I"], m["uv"], m["seg"]
        parts.append(dict(P=P, F=F, uv=uv, seg=seg, budget=0, hiP=m["P"], hiF=m["I"], hiseg=m["seg"], acc=True, mat=m["mat"]))

    AD = {"UA_L": (L["UA"], L["FA"]), "FA_L": (L["FA"], L["HA"]), "TH_L": (L["TH"], L["SH"]), "SH_L": (L["SH"], L["FT"]),
          "UA_R": (Rj["UA"], Rj["FA"]), "FA_R": (Rj["FA"], Rj["HA"]), "TH_R": (Rj["TH"], Rj["SH"]), "SH_R": (Rj["SH"], Rj["FT"])}
    def seg_xform(name, X):
        a0, a1 = jposed(AD[name][0]), jposed(AD[name][1]); b0, b1 = tj(AT[name][0]), tj(AT[name][1])
        av, bv = a1-a0, b1-b0; ah = av/np.linalg.norm(av); s = np.linalg.norm(bv)/np.linalg.norm(av)
        d = X-a0; t = d@ah; perp = d-np.outer(t, ah)
        return b0+(perp+np.outer(t*s, ah))@rot_between(av, bv).T
    fit = np.load(a.fit/"breastplate-fit.npz"); torso, tfaces = fit["body"].astype(float), fit["body_triangles"].astype(np.int64)
    nz = np.load(a.fit/"atsu-head-neck.npz"); neck = nz["positions"].astype(float)
    # torso height map: Ada hips / neck base -> Atsu hips / neck base
    ada_hips, ada_neck = jpos(43)[2], jpos(114)[2]
    at_hips, at_neck = tj(1)[2], tj(9)[2]
    zmap = lambda z: at_hips+(z-ada_hips)*(at_neck-at_hips)/(ada_neck-ada_hips)
    print(f"torso map: Ada hips {ada_hips:.1f} neck {ada_neck:.1f} -> Atsu {at_hips:.1f} {at_neck:.1f}")
    zs = np.arange(0, 181, 2.0)
    aprof = D.slice_profile(np.concatenate([torso, neck]), zs, 22.0); acen = (zs, (aprof[:, 0]+aprof[:, 1])/2)
    def place(pt):
        X = pt["P"]; seg = pt["seg"]
        T = X.copy(); T[:, 2] = zmap(X[:, 2])                  # torso: height map (hug fixes shape)
        out = seg[:, :1]*T
        for si, s_ in enumerate(SEGS): out = out+seg[:, 1+si:2+si]*seg_xform(s_, X)
        wsum = seg[:, :9].sum(1, keepdims=True)
        return out/np.maximum(wsum, 1e-6)
    for pt in parts: pt["Q"] = place(pt)
    # thigh-high boots: Atsu's longer thighs open a gap under the hem; stretch
    # the boot tops up to just below the sweater hem
    bt = parts[2]["Q"]; sw_q = parts[0]["Q"]
    legs_hem = sw_q[(sw_q[:, 2] < at_hips-8) & (abs(sw_q[:, 1]) > 4)]
    hem = np.percentile(legs_hem[:, 2], 5) if len(legs_hem) else bt[:, 2].max()
    top = bt[:, 2].max(); goal = hem+6.0
    if goal > top:
        z0 = top-18.0; f = np.clip((bt[:, 2]-z0)/(top-z0), 0, 1)
        bt[:, 2] = bt[:, 2]+f*(goal-top); parts[2]["Q"] = bt
        print(f"boots: tops stretched {top:.1f} -> {goal:.1f} (hem {hem:.1f})")

    # ---------- fit: torso hug (cylindrical), collar ring, body push ----------
    neck_base = tj(9)[2]-1.0
    surf = np.concatenate([torso, neck[neck[:, 2] < 156]])
    ZB, TB = np.arange(80, 162, 1.0), np.radians(np.arange(-180, 180, 4.0))
    cz = lambda z: np.interp(z, *acen)
    def polar(V):
        dx = V[:, 0]-cz(V[:, 2]); return np.hypot(dx, V[:, 1]), np.arctan2(V[:, 1], dx)
    sr, st = polar(surf); zi = np.clip(np.rint(surf[:, 2]-ZB[0]).astype(int), 0, len(ZB)-1); ti = ((st+np.pi)/np.radians(4)).astype(int) % len(TB)
    rmap = np.full((len(ZB), len(TB)), np.nan)
    for z_, t_, r_ in zip(zi, ti, sr):
        if np.isnan(rmap[z_, t_]) or r_ > rmap[z_, t_]: rmap[z_, t_] = r_
    for r_ in range(len(ZB)):
        ok = ~np.isnan(rmap[r_])
        if ok.sum() >= 3: ang = TB[ok]; rr = rmap[r_, ok]; rmap[r_] = np.interp(TB, np.r_[ang-2*np.pi, ang, ang+2*np.pi], np.r_[rr, rr, rr])
    for c_ in range(len(TB)):
        ok = ~np.isnan(rmap[:, c_])
        if ok.any(): rmap[:, c_] = np.interp(ZB, ZB[ok], rmap[ok, c_])
    def radius_at(z, th):
        zf = np.clip(z-ZB[0], 0, len(ZB)-1.001); z0 = zf.astype(int); fz = zf-z0
        tf = (th+np.pi)/np.radians(4); t0 = np.floor(tf).astype(int) % len(TB); t1 = (t0+1) % len(TB); ft = tf-np.floor(tf)
        return (rmap[z0, t0]*(1-ft)+rmap[z0, t1]*ft)*(1-fz)+(rmap[z0+1, t0]*(1-ft)+rmap[z0+1, t1]*ft)*fz
    def hug(pt, floor):
        Q = pt["Q"]; torso_w = pt["seg"][:, 0]
        r, th = polar(Q); R = radius_at(Q[:, 2], th)
        w = smooth((torso_w-0.7)/0.3)*smooth((Q[:, 2]-(at_hips-14))/4.0)*(1-smooth((Q[:, 2]-neck_base)/2.0))
        newr = r+((R+floor)-r)*w; c = cz(Q[:, 2]); Q = Q.copy(); Q[:, 0] = c+newr*np.cos(th); Q[:, 1] = newr*np.sin(th); pt["Q"] = Q
    pass   # cylindrical hug disabled: it flattened folds and hard pieces
    # turtleneck: a ring on the real neck (front-only neck mesh -> assume round)
    sw = parts[0]; ring = sw["Q"][:, 2] > neck_base
    if ring.any():
        def ell(z):
            s_ = neck[abs(neck[:, 2]-z) < 1.0]; ry = abs(s_[:, 1]).max() if len(s_) > 10 else 6.5
            return s_[:, 0].max()-ry*0.92, ry*0.92, ry
        Qr = sw["Q"][ring]; zr = np.clip(Qr[:, 2], neck[:, 2].min()+1, 158)
        cxs, rxs, rys = np.array([ell(z) for z in zr]).T
        ang = np.arctan2(Qr[:, 1], Qr[:, 0]-np.median(Qr[:, 0])); thick = 0.9
        Q = sw["Q"].copy(); Q[ring, 0] = cxs+(rxs+thick)*np.cos(ang); Q[ring, 1] = (rys+thick)*np.sin(ang); sw["Q"] = Q
        print(f"turtleneck: {int(ring.sum())} verts on the neck, z {Qr[:, 2].min():.1f}..{Qr[:, 2].max():.1f}")
    bz = np.load(a.body_parts); Bp = bz["positions"].astype(float); Bf = bz["triangles"].astype(np.int64); Bg = bz["group"]
    Bj = bz["joints"].astype(np.int16); Bw = bz["weights"].astype(float)
    good = np.isin(Bg, (64, 44, 50, 20, 22, 8, 10)); gi = np.where(good)[0]
    _, nn_ = cKDTree(Bp[gi]).query(Bp[~good]); Bj[~good] = Bj[gi[nn_]]; Bw[~good] = Bw[gi[nn_]]
    Bn = vertex_normals(Bp, Bf)
    for g_ in np.unique(Bg):
        m_ = Bg == g_; c_ = Bp[m_].mean(0)
        if np.einsum("ij,ij->i", Bn[m_], Bp[m_]-c_).mean() < 0: Bn[m_] *= -1
    Bs = np.concatenate([Bp, Bp[Bf].mean(1)]); Bsn = np.concatenate([Bn, Bn[Bf].mean(1)]); Bsn /= np.maximum(np.linalg.norm(Bsn, axis=1, keepdims=True), 1e-9)
    # outer envelope only: drop samples of other parts hidden inside the torso
    Bsg = np.concatenate([Bg, Bg[Bf[:, 0]]])
    sr_, st_ = polar(Bs); inz = (Bs[:, 2] > ZB[0]+1) & (Bs[:, 2] < ZB[-1]-1)
    Rin = np.full(len(Bs), np.inf); Rin[inz] = radius_at(Bs[inz, 2], st_[inz])
    hidden = (Bsg != 64) & inz & (sr_ < Rin-0.4)
    Bs, Bsn = Bs[~hidden], Bsn[~hidden]
    print(f"body envelope: dropped {int(hidden.sum())} hidden samples")
    Bsg = Bsg[~hidden]
    if a.bust_scale < 1.0 or a.bridge:
        # knit bridges the cleavage and the bust is smaller than the chest-2 body:
        # reshape the (hidden) torso front the sweater is fitted onto
        xc = np.interp(Bs[:, 2], *acen); xb_ = Bs[:, 0]-xc
        band = (Bsg == 64) & (xb_ > 0) & (abs(Bs[:, 1]) < 20)
        tz = Bs[band & (Bs[:, 2] > 118) & (Bs[:, 2] < 145)]
        tip_z = tz[np.argmax(tz[:, 0]), 2] if len(tz) else 132.0
        z0, z1 = tip_z-13.0, tip_z+11.0
        reg = band & (Bs[:, 2] > z0-3) & (Bs[:, 2] < z1+3)
        # reference surface: the front profile just under the bust, per y
        under = band & (abs(Bs[:, 2]-z0) < 1.0)
        yb = np.arange(-20, 20.5, 1.0)
        ref = np.array([xb_[under & (abs(Bs[:, 1]-y_) < 1.0)].max() if (under & (abs(Bs[:, 1]-y_) < 1.0)).any() else np.nan for y_ in yb])
        ok = ~np.isnan(ref); ref = np.interp(yb, yb[ok], ref[ok])
        moved = 0
        for zz in np.arange(z0-3, z1+3.01, 1.0):
            sl = reg & (abs(Bs[:, 2]-zz) < 0.5)
            if sl.sum() < 5: continue
            ys, xs = Bs[sl, 1], xb_[sl]
            prof = np.array([xs[abs(ys-y_) < 0.75].max() if (abs(ys-y_) < 0.75).any() else np.nan for y_ in yb])
            okp = ~np.isnan(prof)
            if okp.sum() < 3: continue
            pts = sorted(zip(yb[okp], prof[okp])); hull = []
            for p_ in pts:                                   # upper hull in (y, x): bridges the valley
                while len(hull) >= 2 and (hull[-1][0]-hull[-2][0])*(p_[1]-hull[-2][1])-(hull[-1][1]-hull[-2][1])*(p_[0]-hull[-2][0]) >= 0: hull.pop()
                hull.append(p_)
            hy, hx = np.array(hull).T
            xh = np.interp(ys, hy, hx) if a.bridge else xs
            base_ = np.interp(ys, yb, ref)
            w_ = smooth((zz-(z0-3))/3.0)*(1-smooth((zz-(z1))/3.0))
            new = base_+np.maximum(xh-base_, 0)*a.bust_scale
            new = np.where(xh > base_, new, xs)
            nx = xs+(new-xs)*w_
            idx = np.where(sl)[0]; moved += int((abs(nx-xs) > 0.05).sum())
            Bs[idx, 0] = xc[idx]+nx
            ch = abs(nx-xs) > 0.3                                       # bridged/flattened: faces forward
            if ch.any():
                nn_ = Bsn[idx[ch]]+np.array([2.0, 0, 0]); Bsn[idx[ch]] = nn_/np.linalg.norm(nn_, axis=1, keepdims=True)
        if moved:
            regi = np.where(reg)[0]; dx = Bs[regi, 0]-(xc[regi]+xb_[regi])
            nb_ = cKDTree(Bs[regi]).query_ball_point(Bs[regi], 3.0)
            for _ in range(3): dx = np.array([dx[n_].mean() for n_ in nb_])
            Bs[regi, 0] = xc[regi]+xb_[regi]+dx
        print(f"bust: reshaped {moved} torso samples (scale {a.bust_scale}, bridge {a.bridge}), tip z {tip_z:.1f}")
    stree = cKDTree(Bs)
    # torso front (hidden in game under the outfit): the sweater keeps Ada's chest there
    xb = Bs[:, 0]-np.interp(Bs[:, 2], *acen)
    chest_front = (Bsg == 64) & (xb > 0) & (Bs[:, 2] > at_hips+10) & (Bs[:, 2] < neck_base-8) & (abs(Bs[:, 1]) < 19)
    if a.chest_keep > 0:
        cs_tree = (cKDTree(Bs[~chest_front]), Bs[~chest_front], Bsn[~chest_front])
    else: cs_tree = (stree, Bs, Bsn)
    def push(Q, off, rounds=6, T=None):
        tr, BS, BN = T if T is not None else (stree, Bs, Bsn)
        for _ in range(rounds):
            d, i = tr.query(Q); sd = np.einsum("ij,ij->i", Q-BS[i], BN[i]); need = (sd < off) & (d < 12)
            if not need.any(): break
            Q = Q.copy(); Q[need] += BN[i[need]]*(off-sd[need])[:, None]
        return Q
    # tight knit: shrink-wrap sweater (above the hem) and harness onto the real
    # torso/arms with Laplacian relaxation, so shoulders stay covered
    def neighbours(F, n):
        e = np.r_[F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]; e = np.r_[e, e[:, ::-1]]
        import scipy.sparse as sp
        A = sp.csr_matrix((np.ones(len(e)), (e[:, 0], e[:, 1])), shape=(n, n)); A.data[:] = 1
        deg = np.asarray(A.sum(1)).ravel(); return A, np.maximum(deg, 1)
    def welded(Q, F):
        import scipy.sparse as sp
        grp = cKDTree(Q).query_ball_point(Q, 0.15); canon = np.array([min(g_) for g_ in grp])
        _, cid = np.unique(canon, return_inverse=True); nc = cid.max()+1
        A, deg = neighbours(cid[F], nc)
        Avg = sp.csr_matrix((np.ones(len(Q)), (cid, np.arange(len(Q)))), shape=(nc, len(Q)))
        return cid, A, deg, Avg, np.asarray(Avg.sum(1)).ravel()
    def smooth_mesh(Q, F, iters, lam=0.5):
        cid, A, deg, Avg, cnt = welded(Q, F); Qc = (Avg@Q)/cnt[:, None]
        for _ in range(iters): Qc = Qc+lam*((A@Qc)/deg[:, None]-Qc)
        return Qc[cid]
    def wrap(pt, off, mask_w, iters=12):
        Q = pt["Q"].copy(); m = mask_w[:, None]
        # weld coincident vertices (UV seams / unwelded strips) for the graph
        grp = cKDTree(Q).query_ball_point(Q, 0.15); canon = np.array([min(g_) for g_ in grp])
        _, cid = np.unique(canon, return_inverse=True); nc = cid.max()+1
        A, deg = neighbours(cid[pt["F"]], nc)
        import scipy.sparse as sp
        Avg = sp.csr_matrix((np.ones(len(Q)), (cid, np.arange(len(Q)))), shape=(nc, len(Q)))
        cnt = np.asarray(Avg.sum(1)).ravel()
        for it in range(iters):
            d, i = stree.query(Q); sd = np.einsum("ij,ij->i", Q-Bs[i], Bsn[i])
            tgt = Q-Bsn[i]*(sd-off)[:, None]
            Q = Q+m*(tgt-Q)
            Qc = (Avg@Q)/cnt[:, None]; Q = Qc[cid]
            if it < iters-1:
                L = ((A@Qc)/deg[:, None])[cid]; Q = Q+m*0.5*(L-Q)
        pt["Q"] = Q
    # detail-preserving fit: only a smoothed copy of the sweater is wrapped onto
    # the body; folds, ribs and volume (Q - smooth(Q)) are added back on top.
    # The body under the outfit is hidden in game, so nothing pokes through.
    sw_before = sw["Q"].copy()
    zq = sw["Q"][:, 2]; ww = smooth((zq-(at_hips-6))/6.0)*(~ring)
    base = smooth_mesh(sw["Q"], sw["F"], 25); detail = sw["Q"]-base
    xr = sw["Q"][:, 0]-cz(zq)
    cmask = (smooth((xr-1.0)/4.0)*smooth((zq-(at_hips+14))/4.0)*(1-smooth((zq-(neck_base-10))/4.0))
             *smooth((18.0-abs(sw["Q"][:, 1]))/3.0)*a.chest_keep)          # bust only: not the shoulders
    print(f"chest: {int((cmask > 0.5).sum())} sweater verts keep Ada's shape")
    sw["Q"] = base; wrap(sw, a.base_offset, ww*(1-cmask))
    sw["Q"] = sw["Q"]+detail*ww[:, None]+0*detail
    sw["Q"][~(ww > 0)] = (sw_before+0)[~(ww > 0)]
    # harness / holster: hard pieces follow the sweater's local displacement
    # (nearby vertices move together, so straps and buckles keep their thickness)
    disp = sw["Q"]-sw_before; dtree = cKDTree(sw_before)
    def follow(X):
        d, i = dtree.query(X, k=12); w = 1/np.maximum(d, 0.3)**2; w /= w.sum(1, keepdims=True)
        return X+np.einsum("vk,vkj->vj", w, disp[i])
    hp = parts[1]; hp["Q"] = follow(hp["Q"]); hp["hiQ"] = follow(place(dict(P=hp["hiP"], seg=hp["hiseg"])))
    pants_before = parts[2]["Q"].copy()
    for pt, off in zip(parts, offs):
        keep_ring = pt is sw
        if pt is parts[1]: continue   # harness: rigid follow only
        if pt is parts[2]:
            base_ = smooth_mesh(pt["Q"], pt["F"], 15); Q = push(base_, off)+(pt["Q"]-base_)
            # under the dress: trousers hug the leg so the hanging hem clears them
            inner = Q[:, 2] > hem+2.0
            if inner.any():
                tight = push(smooth_mesh(pt["Q"], pt["F"], 25), 0.15)
                f_ = smooth((Q[:, 2]-(hem+2.0))/4.0)[:, None]
                Q = Q*(1-f_)+tight*f_
                print(f"trousers: {int(inner.sum())} verts under the dress pulled tight")
        else: Q = push(pt["Q"], off, T=cs_tree if keep_ring else None)
        if keep_ring and ring.any(): Q[ring] = pt["Q"][ring]
        pt["Q"] = Q
    # holster / guns: rigid pieces ride on the fitted sweater + trousers
    if accs:
        B0 = np.concatenate([sw_before, pants_before]); B1 = np.concatenate([sw["Q"], parts[2]["Q"]])
        atree = cKDTree(B0); adisp = B1-B0
        def follow2(X):
            d, i = atree.query(X, k=16); w = 1/np.maximum(d, 0.5)**2; w /= w.sum(1, keepdims=True)
            return X+np.einsum("vk,vkj->vj", w, adisp[i])
        for pt in parts[3:]:
            pt["Q"] = follow2(pt["Q"]); pt["hiQ"] = follow2(place(dict(P=pt["hiP"], seg=pt["hiseg"])))
        print(f"accessories: {len(parts)-3} rigid pieces, {sum(len(p_['Q']) for p_ in parts[3:])} verts")
    # decimate the FITTED surface (keeps vertices where Atsu's body curves)
    for pi_, (pt, off) in enumerate(zip(parts, offs)):
        if not pt["budget"]: continue
        pt["hiQ"], pt["hiF"] = pt["Q"].copy(), pt["F"].copy()
        isring = (pt["Q"][:, 2] > neck_base).astype(float) if pt is sw else np.zeros(len(pt["Q"]))
        Q, F, (uv_, seg_, rg_) = decimate_attr(pt["Q"], pt["F"], [pt["uv"], pt["seg"], isring], pt["budget"])
        Q, mv = D.close_seams(Q, F, tol=2.5)
        r_ = rg_ > 0.5
        if pt is sw:
            Q, ns = stitch_slits(Q, F, keep=r_); print(f"  slits: {ns} open-edge verts stitched")
            Q, F, uv_, (seg_, rg_), nh = fill_holes(Q, F, uv_, (seg_, rg_)); r_ = rg_ > 0.5
            print(f"  holes filled: {nh}")
        Q2 = push(Q, off*0.3 if pt is parts[2] else off, T=cs_tree if pt is sw else None)
        if r_.any(): Q2[r_] = Q[r_]
        pt.update(Q=Q2, F=F, uv=uv_, seg=seg_)
        if pt is sw: ring = r_
        print(f"  part {pi_}: {len(Q)} v {len(F)} t (seam verts moved {mv})")

    # ---------- skin weights from the real body ----------
    def wdict(Q, grp, k=6):
        sel = np.where(np.isin(Bg, grp))[0]; d, i = cKDTree(Bp[sel]).query(Q, k=k); i = sel[i]
        w = 1/np.maximum(d, 0.5)**2; w /= w.sum(1, keepdims=True)
        J = np.zeros((len(Q), 4), np.int16); Wt = np.zeros((len(Q), 4))
        for v in range(len(Q)):
            acc_ = {}
            for kk in range(k):
                for jj, ww in zip(Bj[i[v, kk]], Bw[i[v, kk]]/255.0):
                    if jj >= 0 and ww > 0 and jj < 147: acc_[int(jj)] = acc_.get(int(jj), 0)+w[v, kk]*ww
            for kk, (jj, ww) in enumerate(sorted(acc_.items(), key=lambda x: -x[1])[:4]): J[v, kk], Wt[v, kk] = jj, ww
        return J, Wt/np.maximum(Wt.sum(1, keepdims=True), 1e-9)
    upper = (64, 66, 68, 8, 10); lower = (64, 66, 68, 44, 50, 20, 22, 24, 26)
    for pt, grp in zip(parts, (upper+(44, 50), upper, lower)+(lower,)*(len(parts)-3)):
        pt["J"], pt["W"] = wdict(pt["Q"], grp)
    if ring.any():
        f_ = np.clip((sw["Q"][ring, 2]-neck_base)/8.0, 0, 1)
        sw["J"][ring] = np.array([9, 10, 7, 0], np.int16)
        sw["W"][ring] = np.c_[0.7-0.2*f_, 0.15+0.25*f_, 0.15*(1-f_), np.zeros(len(f_))]
        sw["W"][ring] /= sw["W"][ring].sum(1, keepdims=True)

    hem_mask = np.zeros(len(sw["Q"]), bool)
    if a.hem_skirt:
        HIPS = 1; zq_ = sw["Q"][:, 2]
        hem_mask = (zq_ < a.hem_top) & ~ring
        h = smooth((at_hips-6-zq_)/12.0)
        for v in np.where(hem_mask)[0]:
            hs = a.hem_hips*h[v]
            acc_ = {HIPS: hs}
            for jj, ww_ in zip(sw["J"][v], sw["W"][v]):
                if ww_ > 0: acc_[int(jj)] = acc_.get(int(jj), 0)+(1-hs)*ww_
            best = sorted(acc_.items(), key=lambda x: -x[1])[:4]
            sw["J"][v] = 0; sw["W"][v] = 0
            for kk, (jj, ww_) in enumerate(best): sw["J"][v, kk], sw["W"][v, kk] = jj, ww_
            sw["W"][v] /= sw["W"][v].sum()
        print(f"hem skirt: {int(hem_mask.sum())} sweater verts hang from the hips")

    # ---------- orientation: every face points away from the body (game culls back faces) ----------
    for pt in parts:
        tri = pt["Q"][pt["F"]]; n = np.cross(tri[:, 1]-tri[:, 0], tri[:, 2]-tri[:, 0]); c = tri.mean(1)
        d, i = stree.query(c); out = np.einsum("ij,ij->i", n, Bsn[i]) > 0
        far = d > 10
        if far.any():
            rad = c[far]-np.c_[cz(c[far, 2]), np.zeros(far.sum()), c[far, 2]]; out[far] = np.einsum("ij,ij->i", n[far], rad) > 0
        F = pt["F"].copy(); F[~out] = F[~out][:, ::-1]; pt["F"] = F
        print(f"  orientation: flipped {int((~out).sum())} of {len(F)} faces")

    # ---------- assemble ----------
    positions = np.concatenate([p_["Q"] for p_ in parts]); off_ = np.cumsum([0]+[len(p_["Q"]) for p_ in parts])
    faces = np.concatenate([p_["F"]+o for p_, o in zip(parts, off_)]); uv = np.concatenate([p_["uv"] for p_ in parts])
    joints = np.concatenate([p_["J"] for p_ in parts])
    def quant(Wt):
        q = np.floor(Wt*255).astype(int); q[np.arange(len(Wt)), np.argmax(Wt, 1)] += 255-q.sum(1); return q.astype(np.uint8)
    weights = np.concatenate([quant(p_["W"]) for p_ in parts])
    def welded_normals(Q, F):
        n_ = vertex_normals(Q, F); key = np.round(Q/0.02).astype(np.int64)
        _, cid = np.unique(key, axis=0, return_inverse=True); cid = cid.ravel()
        acc_n = np.zeros((cid.max()+1, 3)); np.add.at(acc_n, cid, n_)
        out = acc_n[cid]; return out/np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-12)
    normals = np.concatenate([welded_normals(p_["Q"], p_["F"]) for p_ in parts])
    hem_g = np.zeros(len(positions), bool); hem_g[:len(hem_mask)] = hem_mask
    # cup (chest jiggle) weights, computed here so moving vertices can be grouped:
    # order = static | cups | hem, so the runtime rewrites two short ranges per tick
    band = torso[(torso[:, 2] >= 122) & (torso[:, 2] <= 142)]
    tips = [band[band[:, 1] > 2][np.argmax(band[band[:, 1] > 2][:, 0])], band[band[:, 1] < -2][np.argmax(band[band[:, 1] < -2][:, 0])]]
    _, ti_ = cKDTree(torso).query(positions); cupw = np.zeros((len(positions), 2))
    for side in (0, 1):
        tip = tips[side]; p_ = torso[ti_]
        w = np.exp(-((p_[:, 1]-tip[1])**2+(p_[:, 2]-tip[2])**2)/(2*5.5**2))
        w *= np.clip((p_[:, 0]-(tip[0]-9))/6, 0, 1)*np.clip((143-p_[:, 2])/3, 0, 1)
        w *= np.linalg.norm(positions-p_, axis=1) < 4
        cupw[:, side] = w
    cupw[hem_g] = 0; cupq = np.rint(cupw*255).astype(np.uint8); moving = (cupq > 0).any(1) & ~hem_g
    perm = np.r_[np.where(~hem_g & ~moving)[0], np.where(moving)[0], np.where(hem_g)[0]]; inv = np.empty_like(perm); inv[perm] = np.arange(len(perm))
    positions, uv, joints, weights, normals, cupq = positions[perm], uv[perm], joints[perm], weights[perm], normals[perm], cupq[perm]
    print(f"vertex order: {int((~hem_g & ~moving).sum())} static, {int(moving.sum())} cup, {int(hem_g.sum())} hem")
    faces = inv[faces]; top_count = int((~hem_g).sum())
    np.savez_compressed(a.out/"dress-fit.npz", positions=positions.astype(np.float32), triangles=faces.astype(np.int32), uv=uv.astype(np.float32), top_count=top_count)
    print(f"outfit: {len(positions)} verts {len(faces)} tris")
    if a.preview_only: return
    vbudget, sbudget = (28672, 0x180000) if (a.extra or a.pool_split) else (D.VERTEX_BUDGET, D.STREAM_BUDGET)
    if a.pool_split:
        combo.STREAM_BASE, combo.STREAM_LIMIT = 0, 0x180000      # offsets relative to combo-streams.bin
    elif a.extra:
        combo.STREAM_BASE, combo.STREAM_LIMIT = 0x40000000, 0x40000000+0x180000
    if len(positions) > vbudget: raise ValueError(f"{len(positions)} vertices > {vbudget}")
    lo, hi = positions.min(0)-a.bounds_margin, positions.max(0)+a.bounds_margin
    offset = (lo+hi)/2; scale = float(((hi-lo)/2).max()+0.05)
    streams = combo.encode(positions, normals, uv, faces, joints, weights, offset, scale)
    blob, offs_ = combo.layout(streams)
    if len(blob) > sbudget: raise ValueError(f"streams {len(blob):#x} too big")
    if a.pool_split:
        split_pos, pos_base, rest_base = 0x33700, 0x41a000, 0x500000
        if offs_.get("positions") != 0 or offs_.get("normal-tangent") != split_pos:
            raise ValueError(f"unexpected stream block layout {offs_}")
        if split_pos > 0x36000 or len(blob) <= split_pos or len(blob)-split_pos > 0x100000:
            raise ValueError("split streams exceed the private pool regions")
        offs_ = {name: (pos_base+off if name == "positions" else rest_base+off-split_pos) for name, off in offs_.items()}
    (a.out/"combo-streams.bin").write_bytes(blob)
    pk = combo.packet((a.fit/"native-private-mesh.bin").read_bytes(), offs_, len(positions), len(faces)*3, offset, scale, lo, hi)
    (a.out/"native-private-mesh-combo.bin").write_bytes(pk)
    class NS: pass
    ns = NS(); ns.out = a.out
    # physics: no skirt; cups = body jiggle weight under each vertex
    pseudo = np.concatenate([positions, positions[-1:]])   # write_physics wants >=1 skirt vertex
    with contextlib.redirect_stdout(io.StringIO()):
        combo.write_physics(ns, pseudo, len(positions), offset, scale, sk_a)
    raw = bytearray((a.out/"combo-phys.bin").read_bytes()); head = 12+16+72+16
    n = len(positions); raw[8:12] = np.uint32(n).tobytes(); raw = raw[:head+n*16]
    raw[112:116] = np.uint32(top_count).tobytes()
    for v in range(n):
        raw[head+v*16+12] = 0; raw[head+v*16+13] = int(cupq[v, 0]); raw[head+v*16+14] = int(cupq[v, 1])
    if a.hem_swing > 0:
        # sweater-dress hem swings with the hips spring: weight 0 at the hips, 1 at the hem
        sel_ = np.arange(top_count, n) if a.hem_skirt else np.arange(len(parts[0]["Q"]))
        zq = positions[sel_, 2]; zt, zb = a.hem_top, zq.min()
        t = np.clip((zt-zq)/max(zt-zb, 1e-3), 0, 1)**1.5*a.hem_swing
        cx = positions[sel_, 0][zq < zt].mean() if (zq < zt).any() else 0.0
        ang = (np.arctan2(positions[sel_, 1], positions[sel_, 0]-cx) % (2*np.pi))/(2*np.pi)*255
        for k_, v in enumerate(sel_):
            raw[head+v*16+12] = int(round(t[k_]*255)); raw[head+v*16+15] = int(round(ang[k_])) & 255
        print(f"hem swing: {(t > 0.02).sum()} sweater verts below z={zt}")
    (a.out/"combo-phys.bin").write_bytes(bytes(raw))
    print(f"streams {len(blob):#x}; packet fnv64={fnv64(pk):016x}")
    if a.skip_textures: return
    S = 1024
    def tex_of(mi):
        m = g["materials"][mi]; t = m["pbrMetallicRoughness"]["baseColorTexture"]["index"]
        return Image.open(path.parent/g["images"][g["textures"][t]["source"]]["uri"]).convert("RGB")
    atlas = Image.new("RGB", (S, S))
    atlas.paste(tex_of(sweater["mat"]).resize((S//2-16, S-16), Image.LANCZOS), (8, 8))
    for m, (x0, y0, w0, h0) in zip([pants, harness]+accs, CELLS):
        atlas.paste(tex_of(m["mat"]).resize((int(w0*S)-16, int(h0*S)-16), Image.LANCZOS), (int(x0*S)+8, int(y0*S)+8))
    arr = np.asarray(atlas).copy()
    from scipy.ndimage import distance_transform_edt
    mimg = Image.new("L", (S, S), 0); dr = ImageDraw.Draw(mimg)
    for p_ in parts:
        for t3 in p_["uv"][p_["F"]]*(S-1): dr.polygon([tuple(x) for x in t3], fill=255)
    inside = np.asarray(mimg) > 0
    _, (iy, ix) = distance_transform_edt(~inside, return_indices=True); arr = arr[iy, ix]
    Image.fromarray(np.dstack([arr, np.full((S, S), 255, np.uint8)]), "RGBA").save(a.out/"basecolor.png")
    nimg = bake_normals(parts, S, a.bake_strength)
    nimg = nimg[iy, ix]   # pad islands like the colour
    Image.fromarray(nimg).save(a.out/"normal-opengl.png")
    lum = arr.astype(float).mean(2)/255.0
    gl = np.clip(a.gloss*(0.6+0.8*lum), 0, 1)
    rough = np.full((S, S), 170, np.uint8)
    yy, xx = np.mgrid[0:S, 0:S]
    rough[(xx >= S//2) & (yy >= int(0.375*S))] = 110                   # harness / holster / guns
    rough[(xx >= S//2) & (yy < int(0.375*S))] = int(a.pants_gloss*255)  # trousers / boots
    Image.fromarray(np.stack([np.rint(gl*255).astype(np.uint8), rough, np.zeros((S, S), np.uint8)], 2), "RGB").save(a.out/"occlusion-roughness-metallic.png")
    with contextlib.redirect_stdout(io.StringIO()):
        report = conv.convert(a.out)
    order = ["basecolor", "normal-opengl", "occlusion", "roughness", "metalness"]
    rows = {r["name"]: r for r in report["textures"]}
    tex = b"".join((a.out/"native-texture-candidates"/rows[n_]["file"]).read_bytes() for n_ in order)
    if len(tex) != 0x415000-0x13000: raise ValueError("texture blob size")
    (a.out/"combo-textures.bin").write_bytes(tex)
    packed, _ = alpha_tool.build(np.dstack([arr, np.full((S, S), 255, np.uint8)]))
    (a.out/"combo-alpha.bc4").write_bytes(packed)
    print(f"textures {len(tex):#x}; alpha {len(packed):#x}")


if __name__ == "__main__":
    main()
