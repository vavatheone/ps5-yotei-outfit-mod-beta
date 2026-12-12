"""Combine the fitted red halter top with the Chic Black and White skirt
(questlog skin 40057102, armor:GF_Tweed_01 pants, Armor material only) into
one garment for the existing private mesh slot.

Outputs (in --out):
  skirt-fit.npz                 fitted skirt (Atsu bind space)
  basecolor.png, normal-opengl.png, occlusion-roughness-metallic.png
                                1024 atlas: top in the left half, skirt right
  native-texture-candidates/    BC/SW4KB_S sections (convert_breastplate_textures)
  combo-textures.bin            basecolor|normal|occlusion|roughness|metalness,
                                written over upload offsets 0x13000..0x415000
  combo-alpha.bc4               private g_texalpha (upload offset 0x450000)
  combo-streams.bin             seven-attribute streams at upload 0x500000
  native-private-mesh-combo.bin six LOD records pointing at those streams
The skirt has no physics in Yotei: its panels are skinned to hips (1) and the
thighs (91 left, 104 right), more thigh towards the hem, so it swings with the legs.
"""
import argparse
import io
import contextlib
import json
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parents[0]/"yotei-outfit"))
from gltf_mesh import Glb, world_matrices
from bake_aion2_material import tint_basecolour
from prepare_aion2_breastplate import fit_clearance, refine_face_clearance, vertex_normals
from prepare_breastplate_streams import tangents
from prepare_garment_upload import fnv64
from torso_patch import pack_direction
import prepare_breastplate_fixed_streams as fixed
import convert_breastplate_textures as conv
import prepare_yotei_alpha as alpha_tool

STREAM_BASE = 0x500000
STREAM_LIMIT = 0x600000
HIPS, SPINE, L_THIGH, R_THIGH = 1, 2, 91, 104
AXIS = np.array(((0., 1., 0.), (1., 0., 0.), (0., 0., 1.)))


def smooth(x):
    x = np.clip(x, 0, 1); return x*x*(3-2*x)


def load_skirt(glb_path):
    g = Glb(glb_path); doc = g.document
    prim = next(p for p in doc["meshes"][0]["primitives"] if doc["materials"][p["material"]]["name"] == "Armor")
    idx = np.asarray(g.accessor(prim["indices"])).ravel()
    used = np.unique(idx); rev = np.full(len(g.accessor(prim["attributes"]["POSITION"])), -1); rev[used] = np.arange(len(used))
    faces = rev[idx].reshape(-1, 3)[:, [0, 2, 1]]  # axis swap flips handedness
    P = np.asarray(g.accessor(prim["attributes"]["POSITION"]))[used].astype(float)
    N = np.asarray(g.accessor(prim["attributes"]["NORMAL"]))[used].astype(float)
    UV = np.asarray(g.accessor(prim["attributes"]["TEXCOORD_0"]))[used].astype(float)
    W = g.worlds(); names = {n.get("name"): i for i, n in enumerate(doc["nodes"])}
    bones = {k: W[names[k]][:3, 3] for k in ("Bip001-Pelvis", "Bip001-L-Thigh", "Bip001-R-Thigh")}
    return P, N, UV, faces, bones


def fit_skirt(P, N, bones, skeleton, body, body_faces, clearance, drop, stretch=1.0):
    nodes = [{"translation": j["bind_translation_xyzw"][:3], "rotation": j["bind_rotation_xyzw"],
              "scale": j["bind_scale_xyzw"][:3], "children": j["children"]} for j in skeleton["joints"]]
    TW = world_matrices(nodes)
    src_pelvis = AXIS@bones["Bip001-Pelvis"]
    src_hw = abs((AXIS@bones["Bip001-L-Thigh"])[1]-(AXIS@bones["Bip001-R-Thigh"])[1])
    tgt_hw = abs(TW[L_THIGH][1, 3]-TW[R_THIGH][1, 3])
    lateral = tgt_hw/src_hw
    tgt_hips = TW[HIPS][:3, 3]
    Q = P@AXIS.T
    out = np.empty_like(Q)
    # Pelvis-relative: hip-width scale sideways and front/back, unit height,
    # then sit the waistband `drop` below the AION pelvis-relative height.
    out[:, 0] = tgt_hips[0]+(Q[:, 0]-src_pelvis[0])*lateral*0.85
    out[:, 1] = (Q[:, 1]-src_pelvis[1])*lateral
    out[:, 2] = tgt_hips[2]+(Q[:, 2]-src_pelvis[2])-drop
    top = out[:, 2].max(); out[:, 2] = top-(top-out[:, 2])*stretch   # lengthen towards mid-thigh
    n = (N@AXIS.T)/np.array([lateral*0.85, lateral, stretch])
    with contextlib.redirect_stdout(io.StringIO()):
        out, _, rep = fit_clearance(out, body, body_faces, clearance)
    return out, n/np.linalg.norm(n, axis=1, keepdims=True), {"lateral_scale": lateral, "clearance": rep}


def skirt_weights(P):
    top, hem = P[:, 2].max(), P[:, 2].min()
    t = smooth((top-1.5-P[:, 2])/max(top-1.5-hem, 1e-6))       # 0 waistband .. 1 hem
    side = 1/(1+np.exp(-P[:, 1]/3.0))                             # 1 = left (+y)
    thigh = 0.0*t      # legs push the skirt through runtime thigh-capsule collision instead
    wl, wr = thigh*side, thigh*(1-side)
    waist = smooth((P[:, 2]-(top-3.0))/3.0)*0.3*(1-t)             # upper band follows spine a little
    hips = 1-wl-wr-waist
    J = np.tile(np.array([HIPS, L_THIGH, R_THIGH, SPINE], dtype=np.int16), (len(P), 1))
    W = np.stack([hips, wl, wr, waist], 1)
    q = np.floor(W*255).astype(int); q[np.arange(len(P)), np.argmax(W, 1)] += 255-q.sum(1)
    return J, q.astype(np.uint8)


def bake_skirt(source, resource, pattern=False):
    mat = resource["data"]["parts"]["pants"]["mesh"]["materials"]["Armor"]; tex = mat["textures"]
    base = np.asarray(Image.open(source/tex["BaseColor"]).convert("RGBA"))
    # Resize each mask channel on its own: an RGBA resize premultiplies by the
    # (mostly zero) A dye channel and wipes R/G/B, leaving the skirt undyed.
    raw = np.asarray(Image.open(source/tex["Cstm"]).convert("RGBA"))
    mask = np.stack([np.asarray(Image.fromarray(raw[:, :, c]).resize(base.shape[1::-1], Image.BILINEAR)) for c in range(4)], 2)
    dyed = tint_basecolour(base, mask, mat)
    # Optional tweed dots (off: the in-game AION2 reference is plain black satin).
    # PatternR tiled 10x (UVScale 10) over the R-dyed cloth, lifting
    # it towards PatternR_Color (dark grey) where the pattern is bright.
    sc = mat["scalars"]
    if pattern and sc.get("PatternR_USE", 0) and "PatternR_Texture" in tex:
        from bake_aion2_material import srgb_to_linear, linear_to_srgb
        pat = np.asarray(Image.open(source/tex["PatternR_Texture"]).convert("L"), dtype=float)/255.
        h, w = dyed.shape[:2]; reps = int(sc.get("PatternR_UVScale", 10))
        tile = np.asarray(Image.fromarray((pat*255).astype(np.uint8)).resize((max(1, w//reps), max(1, h//reps)), Image.LANCZOS), dtype=float)/255.
        tiled = np.tile(tile, (h//tile.shape[0]+1, w//tile.shape[1]+1))[:h, :w]
        colour = np.asarray(mat["vectors"]["PatternR_Color"][:3], dtype=float)
        lin = srgb_to_linear(dyed[:, :, :3]/255.)
        lo_, hi_ = np.percentile(tile, 60), tile.max()          # keep only the motif highlights
        motif = np.clip((tiled-lo_)/max(hi_-lo_, 1e-6), 0, 1)
        amount = (motif*mask[:, :, 0]/255.)[:, :, None]
        lin = lin*(1-amount)+np.maximum(lin, colour)*amount
        dyed = dyed.copy(); dyed[:, :, :3] = np.rint(linear_to_srgb(lin)*255).astype(np.uint8)
    arm = Image.open(source/tex["ARM"]).convert("RGB").resize(base.shape[1::-1], Image.BILINEAR)
    normal = np.array(Image.open(source/tex["NormalBase"]).convert("RGB")); normal[:, :, 1] = 255-normal[:, :, 1]
    return Image.fromarray(dyed), arm, Image.fromarray(normal)


def weave(size=1024, period=6.0):
    """Twill weave height field + gradient (atlas pixels) for a woven-cloth look."""
    y, x = np.mgrid[0:size, 0:size].astype(float)
    w = 2*np.pi/period
    h = 0.6*np.sin(w*(x+y)/1.5) + 0.4*np.sin(w*x)*np.sin(w*y)
    gy, gx = np.gradient(h)
    return h, gx, gy


def fabric(normal_img, base_img, cols, strength, tint):
    """Bake a fine weave into the normal map and a faint thread variation into
    the base colour for the atlas columns `cols` (slice)."""
    h, gx, gy = weave()
    n = np.asarray(normal_img.convert("RGB"), dtype=float)/127.5-1
    n[:, cols, 0] -= gx[:, cols]*strength
    n[:, cols, 1] -= gy[:, cols]*strength
    n /= np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-6)
    b = np.asarray(base_img, dtype=float).copy()
    b[:, cols, :3] *= (1+tint*h[:, cols, None])
    return (Image.fromarray(np.rint((n+1)*127.5).clip(0, 255).astype(np.uint8)),
            Image.fromarray(np.rint(b).clip(0, 255).astype(np.uint8), base_img.mode))


def atlas(left, right, mode):
    a = Image.new(mode, (1024, 1024))
    a.paste(left.convert(mode).resize((512, 1024), Image.LANCZOS), (0, 0))
    a.paste(right.convert(mode).resize((512, 1024), Image.LANCZOS), (512, 0))
    return a


def encode(positions, normals, uv_atlas, faces, joints, weights, offset, scale):
    n = len(positions)
    q = np.rint((positions-offset)/scale*32767)
    if np.any(abs(q) > 32767): raise ValueError("position outside header")
    pos = np.zeros((n, 4), "<i2"); pos[:, :3] = q; pos[:, 3] = np.int16(0x3c00)
    nn = normals/np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-12)
    tan, _ = tangents(positions, nn, uv_atlas, faces)
    nt = np.array([(pack_direction(a, 0), pack_direction(b, 0)) for a, b in zip(nn, tan)], "<u4")
    uv = np.rint(np.clip(uv_atlas/fixed.UV_SCALE, 0, 1)*65535).astype("<u2")
    return {"positions": pos.tobytes(), "normal-tangent": nt.tobytes(), "uv": uv.tobytes(),
            "joints": joints.astype("<i2").tobytes(), "weights": weights.astype("u1").tobytes(),
            "indices": faces.astype("<u2").tobytes()}


def layout(streams):
    blob = bytearray(); offs = {}
    for name in ("positions", "normal-tangent", "uv", "joints", "weights", "indices"):
        blob += b"\0"*((-len(blob)) % 256); offs[name] = STREAM_BASE+len(blob); blob += streams[name]
    blob += b"\0"*((-len(blob)) % 4096)
    if STREAM_BASE+len(blob) > STREAM_LIMIT: raise ValueError("combined streams exceed free region")
    return bytes(blob), offs


def packet(template, offs, vertices, indices, offset, scale, lo, hi):
    p = bytearray(template)
    targets = [offs["positions"], offs["positions"]+6, offs["normal-tangent"], offs["normal-tangent"]+4,
               offs["uv"], offs["joints"], offs["weights"]]
    for lod in range(6):
        b = lod*512
        struct.pack_into("<3f", p, b+0x20, *((lo-offset)/scale)); struct.pack_into("<3f", p, b+0x2c, *((hi-offset)/scale))
        struct.pack_into("<3f", p, b+0x38, *offset); struct.pack_into("<f", p, b+0x44, scale)
        struct.pack_into("<Q", p, b+0x58, offs["indices"]); struct.pack_into("<I", p, b+0x74, indices)
        for i, t in enumerate(targets):
            struct.pack_into("<Q", p, b+0xd0+i*24, t); struct.pack_into("<I", p, b+0xd0+i*24+20, vertices)
            w = list(struct.unpack_from("<4I", p, b+0x180+i*16))
            w[0] = t & 0xffffffff; w[1] = (w[1] & 0xffff0000) | (t >> 32); w[2] = vertices
            struct.pack_into("<4I", p, b+0x180+i*16, *w)
    return bytes(p)


def write_physics(a, positions, top_count, offset, scale, skeleton):
    """combo-phys.bin for the runtime spring simulation:
    'YOPHYS01', u32 N, f32 offset[3], f32 scale, f32 hips_bind_rot[9] (row-major,
    columns = joint axes in bind space), f32 chest_bind_rot[9], then N x
    (f32 bind position[3], u8 skirt, u8 cup_left, u8 cup_right, u8 radial angle)."""
    nodes = [{"translation": j["bind_translation_xyzw"][:3], "rotation": j["bind_rotation_xyzw"],
              "scale": j["bind_scale_xyzw"][:3], "children": j["children"]} for j in skeleton["joints"]]
    TW = world_matrices(nodes)
    rot = lambda j: (TW[j][:3, :3]/np.linalg.norm(TW[j][:3, :3], axis=0)).astype("<f4")
    n = len(positions); w = np.zeros((n, 4), np.uint8)
    top, sk = positions[:top_count], positions[top_count:]
    zt, zb = sk[:, 2].max()-1.5, sk[:, 2].min()
    t = np.clip((zt-sk[:, 2])/(zt-zb), 0, 1)
    w[top_count:, 0] = np.rint(t**1.5*255)
    cx = sk[:, 0].mean()
    w[top_count:, 3] = np.rint((np.arctan2(sk[:, 1], sk[:, 0]-cx) % (2*np.pi))/(2*np.pi)*255).astype(np.uint8)
    for side, col in ((1, 1), (-1, 2)):
        half = top[(top[:, 1]*side > 2) & (top[:, 2] > 122) & (top[:, 2] < 142)]
        tip = half[np.argmax(half[:, 0])]
        d2 = ((top[:, 1]-tip[1])**2+(top[:, 2]-tip[2])**2)
        front = np.clip((top[:, 0]-(tip[0]-9))/6, 0, 1)
        neck = np.clip((143-top[:, 2])/3, 0, 1)
        w[:top_count, col] = np.rint(np.exp(-d2/(2*5.5**2))*front*neck*255)
        print(f"cup {'left' if side>0 else 'right'} tip {tip.round(1)} weighted verts {(w[:top_count, col] > 20).sum()}")
    head = (struct.pack("<8sI4f", b"YOPHYS02", n, *offset, scale)+rot(1).tobytes()+rot(7).tobytes()
            +struct.pack("<3fI", *TW[1][:3, 3], top_count))
    body = b"".join(struct.pack("<3f4B", *p, *ww) for p, ww in zip(positions.astype(np.float32), w))
    (a.out/"combo-phys.bin").write_bytes(head+body)
    print(f"physics: skirt verts {(w[:,0]>0).sum()}, blob {len(head)+len(body)} bytes")


def main():
    root = HERE.parents[1]
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--top", type=Path, default=root/"assets/aion2/star-of-the-stage-female/atsu-fit-chest2")
    ap.add_argument("--skirt-source", type=Path, default=root/"assets/aion2/chic-black-and-white-female")
    ap.add_argument("--skeleton", type=Path, default=root/"toolchain/yotei-outfit-captures/atsu-skeleton-report.json")
    ap.add_argument("--out", type=Path, default=root/"assets/aion2/outfit-red-top-chic-skirt")
    ap.add_argument("--neck-gap", type=float, default=0.6)
    ap.add_argument("--clearance", type=float, default=1.1, help="skirt clearance over skin (top uses 0.6)")
    ap.add_argument("--drop", type=float, default=2.0, help="lower the skirt waistband by this much (cm)")
    ap.add_argument("--stretch", type=float, default=1.2, help="skirt length factor")
    ap.add_argument("--bounds-margin", type=float, default=8.0, help="extra position range (cm) for physics offsets")
    ap.add_argument("--skirt-gloss", type=float, default=0.10, help="max gloss of the skirt fabric (g_texgloss)")
    ap.add_argument("--top-gloss", type=float, default=-1.0, help="max gloss of the top (g_texgloss); <0 keeps the AO")
    ap.add_argument("--weave", type=float, default=0.35, help="weave normal strength (0 = off)")
    ap.add_argument("--weave-tint", type=float, default=0.06, help="weave base-colour variation")
    ap.add_argument("--skip-textures", action="store_true")
    a = ap.parse_args(); a.out.mkdir(parents=True, exist_ok=True)

    fit = np.load(a.top/"breastplate-fit.npz"); image = (a.top/"native-descriptor-upload.bin").read_bytes()
    grid = fixed.neck_surface_grid(np.load(a.top/"atsu-head-neck.npz")["positions"].astype(float), fit["body"].astype(float))
    with contextlib.redirect_stdout(io.StringIO()):
        _, top_pos = fixed.build(image, fit, 0.0, None, fixed.UV_SCALE, False, False, 0.0, 0.5, 2.0, 0.0, 0.6, 2.0, 0.4, None, grid, a.neck_gap)
    top_faces = fit["triangles"].astype(np.int64)

    resource = json.loads((a.skirt_source/"resource.json").read_text())
    glb = a.skirt_source/resource["data"]["parts"]["pants"]["mesh"]["file"]
    P, N, UV, faces, bones = load_skirt(glb)
    body = fit["body"].astype(float); bfaces = fit["body_triangles"].astype(np.int64)
    sk_pos, sk_n, rep = fit_skirt(P, N, bones, json.loads(a.skeleton.read_text()), body, bfaces, a.clearance, a.drop, a.stretch)
    sk_n = vertex_normals(sk_pos, faces, sk_n)
    J, Wt = skirt_weights(sk_pos)
    np.savez_compressed(a.out/"skirt-fit.npz", positions=sk_pos.astype(np.float32), normals=sk_n.astype(np.float32),
                        uv=UV.astype(np.float32), triangles=faces.astype(np.uint16), joints=J, weights=Wt)
    print(f"skirt: {len(sk_pos)} verts {len(faces)} tris lateral x{rep['lateral_scale']:.3f} "
          f"z[{sk_pos[:,2].min():.1f},{sk_pos[:,2].max():.1f}] inside-after-fit {rep['clearance']['remaining_inside_vertices']}")

    positions = np.concatenate([top_pos, sk_pos])
    normals = np.concatenate([fit["normals"].astype(float), sk_n])
    uv = np.concatenate([fit["uv"].astype(float)*[0.5, 1.0], UV*[0.5, 1.0]+[0.5, 0.0]])
    tris = np.concatenate([top_faces, faces+len(top_pos)])
    joints = np.concatenate([fit["joints"].astype(np.int16), J]); weights = np.concatenate([fit["weights"], Wt])
    if len(positions) > 65535: raise ValueError("too many vertices for u16 indices")
    lo, hi = positions.min(0)-a.bounds_margin, positions.max(0)+a.bounds_margin   # room for physics offsets
    offset = (lo+hi)/2; scale = float(((hi-lo)/2).max()+0.05)
    streams = encode(positions, normals, uv, tris, joints, weights, offset, scale)
    blob, offs = layout(streams)
    (a.out/"combo-streams.bin").write_bytes(blob)
    pk = packet((a.top/"native-private-mesh.bin").read_bytes(), offs, len(positions), len(tris)*3, offset, scale, lo, hi)
    (a.out/"native-private-mesh-combo.bin").write_bytes(pk)
    write_physics(a, positions, len(top_pos), offset, scale, json.loads(a.skeleton.read_text()))
    print(f"combo: {len(positions)} verts {len(tris)} tris streams {len(blob):#x} bytes at {STREAM_BASE:#x}; "
          f"packet fnv64={fnv64(pk):016x}")

    if a.skip_textures: return
    base, arm, normal = bake_skirt(a.skirt_source, resource)
    base.save(a.out/"skirt-basecolor.png")
    base_atlas = atlas(Image.open(a.top/"basecolor.png"), base, "RGBA")
    # The 'occlusion' section is bound to the Yotei material's g_texgloss slot.
    # A mostly-white AO there made the skirt look wet: write a low fabric gloss
    # (from the skirt's own roughness) into that channel instead.
    armv = np.asarray(arm.convert("RGB")).copy()
    gloss = np.clip((1-armv[:, :, 1]/255.)*a.skirt_gloss, 0, 1)
    armv[:, :, 0] = np.rint(gloss*255).astype(np.uint8)
    arm_atlas = np.asarray(atlas(Image.open(a.top/"occlusion-roughness-metallic.png"), Image.fromarray(armv), "RGB")).copy()
    if a.top_gloss >= 0:   # top: same treatment (its AO in g_texgloss read as wet plastic)
        t = arm_atlas[:, :512]
        t[:, :, 0] = np.rint(np.clip((1-t[:, :, 1]/255.)*a.top_gloss, 0, 1)*255).astype(np.uint8)
    Image.fromarray(arm_atlas).save(a.out/"occlusion-roughness-metallic.png")
    normal_atlas = atlas(Image.open(a.top/"normal-opengl.png"), normal, "RGB")
    if a.weave > 0:
        normal_atlas, base_atlas = fabric(normal_atlas, base_atlas, slice(512, 1024), a.weave, a.weave_tint)
    normal_atlas.save(a.out/"normal-opengl.png"); base_atlas.save(a.out/"basecolor.png")
    with contextlib.redirect_stdout(io.StringIO()):
        report = conv.convert(a.out)
    order = ["basecolor", "normal-opengl", "occlusion", "roughness", "metalness"]
    rows = {r["name"]: r for r in report["textures"]}
    tex = b"".join((a.out/"native-texture-candidates"/rows[n]["file"]).read_bytes() for n in order)
    if len(tex) != 0x415000-0x13000: raise ValueError(f"texture blob size {len(tex):#x} differs from upload layout")
    (a.out/"combo-textures.bin").write_bytes(tex)
    packed, _ = alpha_tool.build(np.asarray(Image.open(a.out/"basecolor.png").convert("RGBA")))
    (a.out/"combo-alpha.bc4").write_bytes(packed)
    print(f"textures {len(tex):#x} bytes fnv64={fnv64(tex):016x}; alpha {len(packed):#x} fnv64={fnv64(packed):016x}")


if __name__ == "__main__":
    main()
