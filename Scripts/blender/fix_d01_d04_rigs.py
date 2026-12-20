"""Batch-fix UE5 Root skeleton rigging, Phase 1 anatomical upper-body/vest/elbow/twist weights,
and live twist-bone COPY_ROTATION constraints for D01-D04 AI3D tributes (pure UE5 LBS).

Usage:
  # Full re-rig (scale + A->T bind + 16/16 hand weights + Phase 1 upper-body/vest/twist + constraints):
  blender --background --python Scripts/blender/fix_d01_d04_rigs.py

  # Fast Phase 1 pilot pass on already-T-posed .blend rigs (preserves 16/16 hand weights):
  blender --background --python Scripts/blender/fix_d01_d04_rigs.py -- --phase1-only --ids D02_Male_A,D04_Female_B
"""
import os
import sys
import math
import bpy
from mathutils import Vector, Matrix, Quaternion

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

REPO = r"D:\SN850X\Home\Documents\Projects\Hunger-Games"
TRIBUTE_BLEND_DIR = os.path.join(REPO, "Tools", "BlenderSources", "Tributes")
TRIBUTE_FBX_DIR = os.path.join(REPO, "Content", "External", "BlenderCharacters")
REF_FBX_MALE = os.path.join(TRIBUTE_FBX_DIR, "SKM_Tribute_D05_Male_A.fbx")
REF_FBX_FEMALE = os.path.join(TRIBUTE_FBX_DIR, "SKM_Tribute_D05_Female_A.fbx")

TRIBUTES = [
    f"D0{d}_{g}_{v}"
    for d in (1, 2, 3, 4)
    for g in ("Male", "Female")
    for v in ("A", "B")
]

# Child bone mapping so temporary weight-computing armature has clean limb segments
SEGMENT_CHILD = {
    "pelvis": "spine_01",
    "spine_01": "spine_02",
    "spine_02": "spine_03",
    "spine_03": "neck_01",
    "neck_01": "head",
    "clavicle_l": "upperarm_l",
    "upperarm_l": "lowerarm_l",
    "lowerarm_l": "hand_l",
    "hand_l": "middle_01_l",
    "clavicle_r": "upperarm_r",
    "upperarm_r": "lowerarm_r",
    "lowerarm_r": "hand_r",
    "hand_r": "middle_01_r",
    "thigh_l": "calf_l",
    "calf_l": "foot_l",
    "foot_l": "ball_l",
    "thigh_r": "calf_r",
    "calf_r": "foot_r",
    "foot_r": "ball_r",
}


def smoothstep(e0, e1, x):
    if e1 == e0:
        return 1.0 if x >= e1 else 0.0
    t = max(0.0, min(1.0, (x - e0) / (e1 - e0)))
    return t * t * (3.0 - 2.0 * t)


def ensure_vg(mesh, name):
    vg = mesh.vertex_groups.get(name)
    if vg is None:
        vg = mesh.vertex_groups.new(name=name)
    return vg


def collect_descendants(arm_data, root_name):
    out = set()
    stack = [root_name]
    while stack:
        cur = stack.pop()
        if cur in out:
            continue
        out.add(cur)
        b = arm_data.edit_bones.get(cur)
        if b:
            for ch in b.children:
                stack.append(ch.name)
    return out


# ==============================================================================
# PHASE 1: TWIST BONE CONSTRAINTS & ANATOMICAL SHOULDER / VEST / ELBOW WEIGHTS
# ==============================================================================

def setup_twist_bone_constraints(arm):
    """Install UE5-matched local-X twist constraints on upperarm_twist_01 and lowerarm_twist_01.

    In the UE5 Root skeleton, upperarm, upperarm_twist_01, lowerarm, lowerarm_twist_01, and hand
    all share local +X as their longitudinal limb roll axis:
      - lowerarm_twist_01_{l/r} copies +50% of hand_{l/r} local X roll (eliminates forearm spiraling).
      - upperarm_twist_01_{l/r} counter-rotates -50% of upperarm_{l/r} local X roll in XZY Euler order
        (gimbal-lock-free on overhead Y-elevation) and clamps to +/-40 deg for clean deltoid stability.
    """
    bpy.ops.object.select_all(action='DESELECT')
    arm.select_set(True)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='POSE')

    for side in ("r", "l"):
        # 1. Distal forearm twist: +50% of hand local-X pronation/supination roll
        pb_ltw = arm.pose.bones.get(f"lowerarm_twist_01_{side}")
        if pb_ltw and f"hand_{side}" in arm.pose.bones:
            for c in list(pb_ltw.constraints):
                pb_ltw.constraints.remove(c)
            c_roll = pb_ltw.constraints.new('COPY_ROTATION')
            c_roll.name = "Twist_Forearm_Roll"
            c_roll.target = arm
            c_roll.subtarget = f"hand_{side}"
            c_roll.euler_order = 'XYZ'
            c_roll.use_x = True
            c_roll.use_y = False
            c_roll.use_z = False
            c_roll.invert_x = False
            c_roll.mix_mode = 'REPLACE'
            c_roll.target_space = 'LOCAL'
            c_roll.owner_space = 'LOCAL'
            c_roll.influence = 0.50

        # 2. Proximal deltoid stabilization: -50% counter-twist of upperarm local-X roll
        pb_utw = arm.pose.bones.get(f"upperarm_twist_01_{side}")
        if pb_utw and f"upperarm_{side}" in arm.pose.bones:
            for c in list(pb_utw.constraints):
                pb_utw.constraints.remove(c)
            c_stab = pb_utw.constraints.new('COPY_ROTATION')
            c_stab.name = "Twist_Upperarm_Stabilize"
            c_stab.target = arm
            c_stab.subtarget = f"upperarm_{side}"
            c_stab.euler_order = 'XZY'  # Y-elevation (overhead) is outer axis -> zero gimbal flip
            c_stab.use_x = True
            c_stab.use_y = False
            c_stab.use_z = False
            c_stab.invert_x = True
            c_stab.mix_mode = 'REPLACE'
            c_stab.target_space = 'LOCAL'
            c_stab.owner_space = 'LOCAL'
            c_stab.influence = 0.50

            c_lim = pb_utw.constraints.new('LIMIT_ROTATION')
            c_lim.name = "Twist_Upperarm_Clamp"
            c_lim.use_limit_x = True
            c_lim.min_x = -math.radians(40.0)
            c_lim.max_x = math.radians(40.0)
            c_lim.use_limit_y = True
            c_lim.min_y = 0.0
            c_lim.max_y = 0.0
            c_lim.use_limit_z = True
            c_lim.min_z = 0.0
            c_lim.max_z = 0.0
            c_lim.owner_space = 'LOCAL'

    bpy.ops.object.mode_set(mode='OBJECT')


def rebuild_arm_and_shoulder_side(arm, mesh, side):
    """Rebuild clavicle, shoulder/vest/armpit, upperarm_twist_01, elbow crease, and lowerarm_twist_01 weights.

    Key anatomical rules:
      - Ribcage & tactical vest side-walls below the armpit fold stay anchored to spine_03/spine_02
        (zero upperarm pull on vest straps or side seams during overhead reach).
      - Shoulder cap transitions smoothly spine_03 -> clavicle -> upperarm_twist_01 -> upperarm.
      - Elbow hinge blends over a tight anatomical +/-2.3 cm (outer olecranon) to +/-3.1 cm (inner crease)
        with ZERO lowerarm_twist_01 contamination in the proximal 25% of the forearm.
      - Forearm twist ramps cleanly from t_l = 0.25 -> 0.95 to eliminate mid-forearm spiraling.
    """
    mw = arm.matrix_world
    mmw = mesh.matrix_world
    bones = arm.data.bones

    p_clav = mw @ bones[f"clavicle_{side}"].head_local
    p_shldr = mw @ bones[f"upperarm_{side}"].head_local
    p_elbow = mw @ bones[f"lowerarm_{side}"].head_local
    p_wrist = mw @ bones[f"hand_{side}"].head_local
    p_sp2 = mw @ bones["spine_02"].head_local
    p_sp3 = mw @ bones["spine_03"].head_local

    # Side sign: right = -1 (-X), left = +1 (+X)
    sx = -1.0 if side == "r" else 1.0

    arm_bone_names = [
        f"clavicle_{side}",
        f"upperarm_{side}",
        f"upperarm_twist_01_{side}",
        f"lowerarm_{side}",
        f"lowerarm_twist_01_{side}",
    ]
    hand_name = f"hand_{side}"
    sp2_name = "spine_02"
    sp3_name = "spine_03"

    vg_map = {n: ensure_vg(mesh, n) for n in arm_bone_names + [hand_name, sp2_name, sp3_name]}
    arm_vg_indices = {vg_map[n].index for n in arm_bone_names}
    hand_vg_idx = vg_map[hand_name].index
    sp2_vg_idx = vg_map[sp2_name].index
    sp3_vg_idx = vg_map[sp3_name].index

    # Never touch finger vertex groups (preserves 16/16 finger articulation)
    finger_vg_indices = {
        g.index for g in mesh.vertex_groups
        if g.name.endswith(f"_{side}") and any(k in g.name for k in ("thumb_", "index_", "middle_", "ring_", "pinky_"))
    }

    x_clav = p_clav.x * sx
    x_shldr = p_shldr.x * sx
    x_elbow = p_elbow.x * sx
    x_wrist = p_wrist.x * sx
    upper_len = max(1.0, x_elbow - x_shldr)
    lower_len = max(1.0, x_wrist - x_elbow)

    counts = {n: 0 for n in arm_bone_names}

    for v in mesh.data.vertices:
        p = mmw @ v.co
        px = p.x * sx

        if px < 2.0:
            continue

        w_arm = 0.0
        w_hand = 0.0
        w_sp2 = 0.0
        w_sp3 = 0.0
        w_finger = 0.0
        for g in v.groups:
            if g.group in arm_vg_indices:
                w_arm += g.weight
            elif g.group == hand_vg_idx:
                w_hand += g.weight
            elif g.group == sp2_vg_idx:
                w_sp2 += g.weight
            elif g.group == sp3_vg_idx:
                w_sp3 += g.weight
            elif g.group in finger_vg_indices:
                w_finger += g.weight

        if w_finger > 0.05:
            continue

        # Process any vertex with existing arm weight OR in the shoulder/armpit/arm tube
        in_arm_zone = (px > x_shldr - 6.0) and (p.z > p_shldr.z - 16.0) and (p.z < p_shldr.z + 16.0)
        if w_arm < 1e-4 and not in_arm_zone:
            continue

        # Include spine_03 (and spine_02 in lower ribcage/vest) in budget so we can cleanly
        # push leaked arm/clavicle weight back onto the torso/vest side wall!
        in_vest_ribcage = (px < x_shldr + 1.5) and (p.z < p_shldr.z - 3.5)
        redistrib_sp3 = (px > x_clav + 1.0) and (p.z > p_sp2.z - 6.0) and (p.z < p_shldr.z + 16.0)
        redistrib_sp2 = in_vest_ribcage and (p.z < p_sp3.z - 2.0) and (w_sp2 > 0.0)
        redistrib_wrist = (px > x_wrist - 3.2) and (px < x_wrist + 1.2) and (w_hand > 0.0)

        w_budget = w_arm
        if redistrib_sp3:
            w_budget += w_sp3
        if redistrib_sp2:
            w_budget += w_sp2
        if redistrib_wrist:
            w_budget += w_hand

        if w_budget < 1e-4:
            continue

        for n in arm_bone_names:
            vg_map[n].remove([v.index])
        if redistrib_sp3:
            vg_map[sp3_name].remove([v.index])
        if redistrib_sp2:
            vg_map[sp2_name].remove([v.index])
        if redistrib_wrist:
            vg_map[hand_name].remove([v.index])

        new_w = {}

        if px < x_shldr - 1.0:
            # TORSO / TACTICAL VEST / COLLAR / ARMPIT ZONE
            # 1. Below armpit fold (ribcage / vest side): lock solidly to spine_03 / spine_02!
            # 2. Upper shoulder strap / trapezius / deltoid root: smooth spine_03 -> clavicle -> upperarm_twist_01.
            z_above_armpit = smoothstep(p_shldr.z - 8.5, p_shldr.z - 1.5, p.z)
            z_deltoid_cap = smoothstep(p_shldr.z - 6.0, p_shldr.z + 1.5, p.z)
            t_clav_x = smoothstep(x_clav + 3.0, x_shldr - 2.0, px)
            t_shldr_x = smoothstep(x_shldr - 5.5, x_shldr - 0.5, px)

            w_ua_tw = t_shldr_x * z_deltoid_cap * 0.35
            w_cl = (1.0 - w_ua_tw) * t_clav_x * z_above_armpit * 0.72
            w_torso = max(0.0, 1.0 - w_ua_tw - w_cl)

            new_w[f"upperarm_twist_01_{side}"] = w_ua_tw
            new_w[f"clavicle_{side}"] = w_cl
            if redistrib_sp2:
                t_sp3 = smoothstep(p_sp2.z - 2.0, p_sp3.z + 1.0, p.z)
                new_w[sp3_name] = w_torso * t_sp3
                new_w[sp2_name] = w_torso * (1.0 - t_sp3)
            elif redistrib_sp3:
                new_w[sp3_name] = w_torso
            else:
                new_w[f"clavicle_{side}"] += w_torso

        elif px < x_elbow:
            # UPPER ARM ZONE (shoulder -> elbow)
            t_u = (px - x_shldr) / upper_len

            # Smooth armpit underside transition so armpit rolls cleanly without a sharp V-crease
            armpit_under = (1.0 - smoothstep(p_shldr.z - 6.5, p_shldr.z - 1.0, p.z)) * (1.0 - smoothstep(0.0, 0.28, t_u))
            w_sp3_armpit = armpit_under * 0.42 if redistrib_sp3 else 0.0
            w_clav_hold = (1.0 - smoothstep(0.0, 0.26, t_u)) * (0.34 - 0.14 * armpit_under)

            # Tight anatomical elbow crease (crisper on outer olecranon p.y > p_elbow.y, smoother on inner crease)
            elbow_half = 2.3 if p.y > p_elbow.y else 3.1
            w_elbow_in = smoothstep(x_elbow - elbow_half, x_elbow + elbow_half, px)

            rem = max(0.0, 1.0 - w_sp3_armpit - w_clav_hold - w_elbow_in)
            # Proximal deltoid (upperarm_twist_01) -> distal bicep/tricep (upperarm)
            t_distal = smoothstep(0.20, 0.66, t_u)
            if w_sp3_armpit > 1e-4:
                new_w[sp3_name] = w_sp3_armpit
            new_w[f"clavicle_{side}"] = w_clav_hold
            new_w[f"upperarm_twist_01_{side}"] = rem * (1.0 - t_distal)
            new_w[f"upperarm_{side}"] = rem * t_distal
            new_w[f"lowerarm_{side}"] = w_elbow_in

        else:
            # FOREARM ZONE (elbow -> wrist)
            t_l = (px - x_elbow) / lower_len

            # Tight anatomical elbow crease exit
            elbow_half = 2.3 if p.y > p_elbow.y else 3.1
            w_elbow_out = 1.0 - smoothstep(x_elbow - elbow_half, x_elbow + elbow_half, px)
            w_hand_seam = smoothstep(x_wrist - 2.4, x_wrist + 1.0, px) if redistrib_wrist else 0.0

            rem = max(0.0, 1.0 - w_elbow_out - w_hand_seam)
            # ZERO lowerarm_twist_01 in proximal 25% of forearm -> clean elbow, zero spiraling!
            # Linear-smooth ramp from t_l = 0.25 -> 0.95 distributes 50% wrist roll evenly down the radius.
            t_lin = max(0.0, min(1.0, (t_l - 0.25) / 0.70))
            t_twist = 0.5 * t_lin + 0.5 * smoothstep(0.25, 0.95, t_l)

            new_w[f"upperarm_{side}"] = w_elbow_out
            new_w[f"lowerarm_{side}"] = rem * (1.0 - t_twist)
            new_w[f"lowerarm_twist_01_{side}"] = rem * t_twist
            if redistrib_wrist and w_hand_seam > 1e-4:
                new_w[hand_name] = w_hand_seam

        s = sum(new_w.values())
        if s > 1e-8:
            for bname, w_rel in new_w.items():
                w_final = w_budget * (w_rel / s)
                if w_final > 0.005:
                    vg_map[bname].add([v.index], w_final, 'ADD')
                    if bname in counts and w_final > 0.15:
                        counts[bname] += 1

    return counts


def apply_phase1_upperbody_and_twist(arm, mesh):
    """Apply pure UE5 LBS, anatomical shoulder/vest/armpit/elbow/twist weights, twist constraints, and weapon sockets."""
    for mod in mesh.modifiers:
        if mod.type == 'ARMATURE':
            mod.use_deform_preserve_volume = False

    c_r = rebuild_arm_and_shoulder_side(arm, mesh, "r")
    c_l = rebuild_arm_and_shoulder_side(arm, mesh, "l")
    setup_twist_bone_constraints(arm)
    try:
        import add_weapon_sockets
        add_weapon_sockets.ensure_weapon_sockets(arm)
    except Exception as exc:
        print(f"WARN: could not ensure weapon sockets: {exc}", flush=True)
    return c_r, c_l


# ==============================================================================
# FULL RIGGING PIPELINE + PHASE-1-ONLY MODE
# ==============================================================================

def run_phase1_only(tid):
    blend_p = os.path.join(TRIBUTE_BLEND_DIR, f"SKM_Tribute_{tid}.blend")
    fbx_out = os.path.join(TRIBUTE_FBX_DIR, f"SKM_Tribute_{tid}.fbx")
    if not os.path.exists(blend_p):
        print(f"MISSING BLEND: {blend_p}", flush=True)
        return False

    bpy.ops.wm.open_mainfile(filepath=blend_p)
    arm = next((o for o in bpy.data.objects if o.type == 'ARMATURE'), None)
    mesh = next((o for o in bpy.data.objects if o.type == 'MESH'), None)
    if not (arm and mesh):
        print(f"INCOMPLETE BLEND: {blend_p}", flush=True)
        return False

    c_r, c_l = apply_phase1_upperbody_and_twist(arm, mesh)

    bpy.ops.wm.save_as_mainfile(filepath=blend_p)
    bpy.ops.object.select_all(action='DESELECT')
    mesh.select_set(True)
    arm.select_set(True)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.export_scene.fbx(
        filepath=fbx_out,
        use_selection=True,
        object_types={'ARMATURE', 'MESH'},
        add_leaf_bones=False,
        bake_anim=False,
        path_mode='COPY',
        embed_textures=True,
        mesh_smooth_type='FACE',
    )
    print(
        f"PHASE1 OK {tid} | "
        f"R: clav={c_r['clavicle_r']} ua={c_r['upperarm_r']} ua_tw={c_r['upperarm_twist_01_r']} la={c_r['lowerarm_r']} la_tw={c_r['lowerarm_twist_01_r']} | "
        f"L: clav={c_l['clavicle_l']} ua={c_l['upperarm_l']} ua_tw={c_l['upperarm_twist_01_l']} la={c_l['lowerarm_l']} la_tw={c_l['lowerarm_twist_01_l']}",
        flush=True,
    )
    return True


def fix_single_tribute(tid):
    blend_p = os.path.join(TRIBUTE_BLEND_DIR, f"SKM_Tribute_{tid}.blend")
    fbx_out = os.path.join(TRIBUTE_FBX_DIR, f"SKM_Tribute_{tid}.fbx")
    ref_fbx = REF_FBX_FEMALE if "Female" in tid else REF_FBX_MALE

    if not os.path.exists(blend_p):
        print(f"MISSING BLEND: {blend_p}", flush=True)
        return False

    bpy.ops.wm.open_mainfile(filepath=blend_p)
    mesh_objs = [o for o in bpy.data.objects if o.type == 'MESH']
    if not mesh_objs:
        print(f"NO MESH in {blend_p}", flush=True)
        return False
    mesh_obj = max(mesh_objs, key=lambda o: len(o.data.vertices))
    mesh_obj.name = f"SKM_Tribute_{tid}"

    mesh_obj.parent = None
    for mod in list(mesh_obj.modifiers):
        if mod.type == 'ARMATURE':
            mesh_obj.modifiers.remove(mod)
    mesh_obj.vertex_groups.clear()
    for o in list(bpy.data.objects):
        if o != mesh_obj:
            bpy.data.objects.remove(o, do_unlink=True)

    before = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=ref_fbx)
    imported = [o for o in bpy.data.objects if o not in before]
    arm_ue = next((o for o in imported if o.type == 'ARMATURE'), None)
    ref_meshes = [o for o in imported if o.type == 'MESH']
    ref_h = max((o.dimensions.z for o in ref_meshes), default=192.4)
    for rm in ref_meshes:
        bpy.data.objects.remove(rm, do_unlink=True)

    if not arm_ue:
        print(f"NO REF ARMATURE in {ref_fbx}", flush=True)
        return False
    arm_ue.name = "Root"

    bpy.context.view_layer.update()
    cur_h = mesh_obj.dimensions.z
    if cur_h < 50.0:
        scale_factor = ref_h / max(cur_h, 1e-4)
        mesh_obj.scale = (
            mesh_obj.scale.x * scale_factor,
            mesh_obj.scale.y * scale_factor,
            mesh_obj.scale.z * scale_factor,
        )
        bpy.ops.object.select_all(action='DESELECT')
        mesh_obj.select_set(True)
        bpy.context.view_layer.objects.active = mesh_obj
        bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

    vs = [mesh_obj.matrix_world @ v.co for v in mesh_obj.data.vertices]
    min_z = min(v.z for v in vs)
    min_x = min(v.x for v in vs)
    max_x = max(v.x for v in vs)
    cx = 0.5 * (min_x + max_x)
    mesh_obj.location.x -= cx
    mesh_obj.location.z -= min_z
    bpy.ops.object.select_all(action='DESELECT')
    mesh_obj.select_set(True)
    bpy.context.view_layer.objects.active = mesh_obj
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

    vs = [mesh_obj.matrix_world @ v.co for v in mesh_obj.data.vertices]
    vs_sorted_x = sorted(vs, key=lambda v: v.x)
    hand_r_tip = sum(vs_sorted_x[:20], Vector()) / 20.0
    hand_l_tip = sum(vs_sorted_x[-20:], Vector()) / 20.0

    shldr_l = arm_ue.matrix_world @ arm_ue.data.bones["upperarm_l"].head_local
    shldr_r = arm_ue.matrix_world @ arm_ue.data.bones["upperarm_r"].head_local
    dir_l_mesh = (hand_l_tip - shldr_l).normalized()
    dir_r_mesh = (hand_r_tip - shldr_r).normalized()
    q_l = Vector((1.0, 0.0, 0.0)).rotation_difference(dir_l_mesh)
    q_r = Vector((-1.0, 0.0, 0.0)).rotation_difference(dir_r_mesh)

    arm_apose = arm_ue.copy()
    arm_apose.data = arm_ue.data.copy()
    arm_apose.name = "Arm_APose_Temp"
    bpy.context.scene.collection.objects.link(arm_apose)

    bpy.ops.object.select_all(action='DESELECT')
    arm_apose.select_set(True)
    bpy.context.view_layer.objects.active = arm_apose
    bpy.ops.object.mode_set(mode='EDIT')

    ebones = arm_apose.data.edit_bones
    for eb in ebones:
        if eb.name.startswith("ik_") or "twist" in eb.name:
            eb.use_deform = False
        else:
            eb.use_deform = True

    for pname, cname in SEGMENT_CHILD.items():
        pb = ebones.get(pname)
        cb = ebones.get(cname)
        if pb and cb and (cb.head - pb.head).length > 1.0:
            pb.tail = cb.head.copy()
    if "head" in ebones:
        ebones["head"].tail = ebones["head"].head + Vector((0.0, 0.0, 18.0))

    left_chain = collect_descendants(arm_apose.data, "upperarm_l")
    right_chain = collect_descendants(arm_apose.data, "upperarm_r")
    mat_l = Matrix.Translation(shldr_l) @ q_l.to_matrix().to_4x4() @ Matrix.Translation(-shldr_l)
    mat_r = Matrix.Translation(shldr_r) @ q_r.to_matrix().to_4x4() @ Matrix.Translation(-shldr_r)

    for bname in left_chain:
        eb = ebones.get(bname)
        if eb:
            eb.head = mat_l @ eb.head
            eb.tail = mat_l @ eb.tail
    for bname in right_chain:
        eb = ebones.get(bname)
        if eb:
            eb.head = mat_r @ eb.head
            eb.tail = mat_r @ eb.tail

    bpy.ops.object.mode_set(mode='OBJECT')

    bpy.ops.object.select_all(action='DESELECT')
    mesh_obj.select_set(True)
    arm_apose.select_set(True)
    bpy.context.view_layer.objects.active = arm_apose
    try:
        bpy.ops.object.parent_set(type='ARMATURE_AUTO')
        bind_mode = "ARMATURE_AUTO"
    except Exception as e:
        print(f"  [Rig] ARMATURE_AUTO fallback ({e}), using ARMATURE_ENVELOPE", flush=True)
        bpy.ops.object.parent_set(type='ARMATURE_ENVELOPE')
        bind_mode = "ARMATURE_ENVELOPE"

    deform_segs = []
    for b in arm_apose.data.bones:
        if b.use_deform:
            p0 = arm_apose.matrix_world @ b.head_local
            p1 = arm_apose.matrix_world @ b.tail_local
            vg = mesh_obj.vertex_groups.get(b.name)
            if vg is None:
                vg = mesh_obj.vertex_groups.new(name=b.name)
            deform_segs.append((p0, p1, vg))

    stray = 0
    for v in mesh_obj.data.vertices:
        if not v.groups:
            wco = mesh_obj.matrix_world @ v.co
            best_d2 = 1e18
            best_vg = None
            for p0, p1, vg in deform_segs:
                seg = p1 - p0
                l2 = seg.length_squared
                t = max(0.0, min(1.0, (wco - p0).dot(seg) / l2)) if l2 > 1e-6 else 0.0
                proj = p0 + seg * t
                d2 = (wco - proj).length_squared
                if d2 < best_d2:
                    best_d2 = d2
                    best_vg = vg
            if best_vg:
                best_vg.add([v.index], 1.0, 'REPLACE')
                stray += 1

    bpy.ops.object.select_all(action='DESELECT')
    arm_apose.select_set(True)
    bpy.context.view_layer.objects.active = arm_apose
    bpy.ops.object.mode_set(mode='POSE')
    mw = arm_apose.matrix_world
    for bname, q_inv in (("upperarm_l", q_l.inverted()), ("upperarm_r", q_r.inverted())):
        pb = arm_apose.pose.bones.get(bname)
        if pb:
            cur_w = mw @ pb.matrix
            new_rot = q_inv.to_matrix().to_4x4() @ cur_w.to_3x3().to_4x4()
            pb.matrix = mw.inverted() @ (Matrix.Translation(cur_w.translation) @ new_rot)
    bpy.context.view_layer.update()
    bpy.ops.object.mode_set(mode='OBJECT')

    bpy.ops.object.select_all(action='DESELECT')
    mesh_obj.select_set(True)
    bpy.context.view_layer.objects.active = mesh_obj
    for mod in list(mesh_obj.modifiers):
        if mod.type == 'ARMATURE':
            bpy.ops.object.modifier_apply(modifier=mod.name)
    mesh_obj.parent = None
    bpy.data.objects.remove(arm_apose, do_unlink=True)

    bpy.ops.object.select_all(action='DESELECT')
    mesh_obj.select_set(True)
    arm_ue.select_set(True)
    bpy.context.view_layer.objects.active = arm_ue
    bpy.ops.object.parent_set(type='ARMATURE')

    # Rebuild 16/16 hand/finger weights + Phase 1 upper-body/vest/elbow/twist weights + twist constraints
    try:
        import fix_hand_weights as fhw
        fhw.fix_hand_side(arm_ue, mesh_obj, "r")
        fhw.fix_hand_side(arm_ue, mesh_obj, "l")
    except Exception as e:
        print(f"  [Warn] hand weights helper skipped: {e}", flush=True)

    c_r, c_l = apply_phase1_upperbody_and_twist(arm_ue, mesh_obj)

    non_empty = set()
    for v in mesh_obj.data.vertices:
        for g in v.groups:
            if g.weight > 0.01:
                non_empty.add(g.group)

    bpy.ops.file.pack_all()
    bpy.ops.wm.save_as_mainfile(filepath=blend_p)

    bpy.ops.object.select_all(action='DESELECT')
    mesh_obj.select_set(True)
    arm_ue.select_set(True)
    bpy.ops.export_scene.fbx(
        filepath=fbx_out,
        use_selection=True,
        object_types={'ARMATURE', 'MESH'},
        add_leaf_bones=False,
        bake_anim=False,
        path_mode='COPY',
        embed_textures=True,
        mesh_smooth_type='FACE',
    )
    print(
        f"OK {tid}: {bind_mode}, active_vgroups={len(non_empty)}, stray={stray}, h={mesh_obj.dimensions.z:.1f}cm | "
        f"twist R(ua={c_r['upperarm_twist_01_r']},la={c_r['lowerarm_twist_01_r']}) L(ua={c_l['upperarm_twist_01_l']},la={c_l['lowerarm_twist_01_l']})",
        flush=True,
    )
    return True


def parse_args():
    ids = TRIBUTES
    phase1_only = False
    if "--" in sys.argv:
        args = sys.argv[sys.argv.index("--") + 1:]
        if "--phase1-only" in args:
            phase1_only = True
        if "--ids" in args:
            val = args[args.index("--ids") + 1]
            ids = [x.strip() for x in val.split(",") if x.strip()]
    return ids, phase1_only


if __name__ == "__main__":
    ids, phase1_only = parse_args()
    ok = 0
    for tid in ids:
        if phase1_only:
            if run_phase1_only(tid):
                ok += 1
        else:
            if fix_single_tribute(tid):
                ok += 1
    print(f"DONE: Fixed {ok}/{len(ids)} tribute rigs (phase1_only={phase1_only})!", flush=True)
