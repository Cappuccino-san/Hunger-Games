"""Fix hand & finger vertex weights on all 16 D01-D04 tributes using TRUE child-joint segments.

Fixes the UE5 FBX bone-tail bug where Blender's ARMATURE_AUTO gave middle_*, ring_*, and *_03
zero vertices because FBX bone tails point +Z into empty air instead of along each finger.
Preserves wrist seam weights with lowerarm_l/r and saves both .blend and .fbx.
"""
import os
import math
import bpy
from mathutils import Vector

REPO = r"D:\SN850X\Home\Documents\Projects\Hunger-Games"
BLEND_DIR = os.path.join(REPO, "Tools", "BlenderSources", "Tributes")
FBX_DIR = os.path.join(REPO, "Content", "External", "BlenderCharacters")

TARGETS = [
    f"SKM_Tribute_D0{d}_{g}_{v}"
    for d in (1, 2, 3, 4)
    for g in ("Male", "Female")
    for v in ("A", "B")
]

FINGERS = ("index", "middle", "ring", "pinky")


def point_to_seg_dist(p, a, b):
    ab = b - a
    l2 = ab.length_squared
    if l2 < 1e-8:
        return (p - a).length
    t = max(0.0, min(1.0, (p - a).dot(ab) / l2))
    proj = a + ab * t
    return (p - proj).length


def build_true_hand_segments(arm, side):
    """Build true anatomical (head -> child.head) segments in world space."""
    mw = arm.matrix_world
    bones = arm.data.bones
    def bpos(name):
        return mw @ bones[name].head_local

    wrist = bpos(f"hand_{side}")
    knuckles = [bpos(f"{f}_01_{side}") for f in FINGERS]
    knuckle_mid = sum(knuckles, Vector((0.0, 0.0, 0.0))) / len(knuckles)

    segs = []
    # Palm segment (wrist -> knuckle row), plus side palm pads so palm stays solid
    segs.append((f"hand_{side}", wrist, knuckle_mid, 2.4))
    segs.append((f"hand_{side}", wrist, bpos(f"index_01_{side}") * 0.7 + wrist * 0.3, 2.2))
    segs.append((f"hand_{side}", wrist, bpos(f"pinky_01_{side}") * 0.7 + wrist * 0.3, 2.2))

    for f in FINGERS:
        p1 = bpos(f"{f}_01_{side}")
        p2 = bpos(f"{f}_02_{side}")
        p3 = bpos(f"{f}_03_{side}")
        tip = p3 + (p3 - p2) * 0.85
        segs.append((f"{f}_01_{side}", p1, p2, 1.35))
        segs.append((f"{f}_02_{side}", p2, p3, 1.25))
        segs.append((f"{f}_03_{side}", p3, tip, 1.30))

    t1 = bpos(f"thumb_01_{side}")
    t2 = bpos(f"thumb_02_{side}")
    t3 = bpos(f"thumb_03_{side}")
    ttip = t3 + (t3 - t2) * 0.90
    segs.append((f"thumb_01_{side}", t1, t2, 1.75))
    segs.append((f"thumb_02_{side}", t2, t3, 1.55))
    segs.append((f"thumb_03_{side}", t3, ttip, 1.55))

    return wrist, segs


def fix_hand_side(arm, mesh, side):
    hand_bone_names = [f"hand_{side}"]
    for f in FINGERS + ("thumb",):
        for s in ("01", "02", "03"):
            hand_bone_names.append(f"{f}_{s}_{side}")

    # Ensure all vertex groups exist
    vg_map = {}
    for bname in hand_bone_names:
        vg = mesh.vertex_groups.get(bname)
        if vg is None:
            vg = mesh.vertex_groups.new(name=bname)
        vg_map[bname] = vg
    hand_vg_indices = {vg.index for vg in vg_map.values()}

    wrist, raw_segs = build_true_hand_segments(arm, side)
    mmw = mesh.matrix_world

    # Gather all hand vertices & compute mesh hand length along X to fit skeleton segments to mesh hand size
    hand_verts = []
    for v in mesh.data.vertices:
        w_sum = 0.0
        for g in v.groups:
            if g.group in hand_vg_indices:
                w_sum += g.weight
        if w_sum > 1e-4:
            p = mmw @ v.co
            hand_verts.append((v.index, p, w_sum))

    if not hand_verts:
        return {}

    # Measure true mesh reach from wrist along X (right = -X, left = +X)
    sign_x = -1.0 if side == "r" else 1.0
    mesh_reach = max((p.x - wrist.x) * sign_x for _, p, _ in hand_verts)
    skel_reach = max(max((a.x - wrist.x) * sign_x, (b.x - wrist.x) * sign_x) for _, a, b, _ in raw_segs)
    scale_x = max(0.70, min(1.15, mesh_reach / max(1.0, skel_reach)))

    # Scale segment endpoints smoothly around wrist so fingertips land INSIDE the actual mesh fingertips!
    segs = []
    for bname, a, b, sigma in raw_segs:
        a_fit = Vector((wrist.x + (a.x - wrist.x) * scale_x, a.y, a.z))
        b_fit = Vector((wrist.x + (b.x - wrist.x) * scale_x, b.y, b.z))
        segs.append((bname, a_fit, b_fit, sigma))

    # Clear old hand weights on those vertices first
    vert_indices = [vi for vi, _, _ in hand_verts]
    for vg in vg_map.values():
        vg.remove(vert_indices)

    counts = {bname: 0 for bname in hand_bone_names}
    for vi, p, w_total in hand_verts:
        # Compute Gaussian weight per bone (take max across multiple palm sub-segments)
        best_score = {}
        for bname, a, b, sigma in segs:
            d = point_to_seg_dist(p, a, b)
            score = math.exp(-(d * d) / (2.0 * sigma * sigma))
            if score > best_score.get(bname, 0.0):
                best_score[bname] = score

        # Keep top 3 bones for crisp, clean finger articulation without cross-finger mud
        top = sorted(best_score.items(), key=lambda kv: kv[1], reverse=True)[:3]
        s_sum = sum(sc for _, sc in top)
        if s_sum < 1e-12:
            vg_map[f"hand_{side}"].add([vi], w_total, 'REPLACE')
            counts[f"hand_{side}"] += 1
        else:
            for bname, sc in top:
                w = w_total * (sc / s_sum)
                if w > 0.01:
                    vg_map[bname].add([vi], w, 'REPLACE')
                    if w > 0.20:
                        counts[bname] += 1
    return counts


for name in TARGETS:
    blend_path = os.path.join(BLEND_DIR, f"{name}.blend")
    fbx_path = os.path.join(FBX_DIR, f"{name}.fbx")
    if not os.path.exists(blend_path):
        print(f"SKIP missing: {blend_path}")
        continue

    bpy.ops.wm.open_mainfile(filepath=blend_path)
    arm = next((o for o in bpy.data.objects if o.type == 'ARMATURE'), None)
    mesh = next((o for o in bpy.data.objects if o.type == 'MESH'), None)
    if not (arm and mesh):
        print(f"SKIP incomplete: {name}")
        continue

    c_r = fix_hand_side(arm, mesh, "r")
    c_l = fix_hand_side(arm, mesh, "l")

    bpy.ops.wm.save_as_mainfile(filepath=blend_path)

    bpy.ops.object.select_all(action='DESELECT')
    arm.select_set(True)
    mesh.select_set(True)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.export_scene.fbx(
        filepath=fbx_path,
        use_selection=True,
        path_mode='COPY',
        embed_textures=True,
        add_leaf_bones=False,
        axis_forward='-Y',
        axis_up='Z',
    )
    active_r = sum(1 for v in c_r.values() if v > 0)
    active_l = sum(1 for v in c_l.values() if v > 0)
    print(f"FIXED {name}: active_hand_bones R={active_r}/16 L={active_l}/16 | mid_r={c_r.get('middle_01_r',0)}/{c_r.get('middle_02_r',0)}/{c_r.get('middle_03_r',0)} ring_r={c_r.get('ring_01_r',0)}/{c_r.get('ring_02_r',0)}/{c_r.get('ring_03_r',0)}")
