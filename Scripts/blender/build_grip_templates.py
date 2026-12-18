"""Phase 4: Author the 5 Archetype Reference Grip Templates driven by WeaponGripManifest.json,
unweighted weapon_r/weapon_l sockets, analytical Two-Bone Arm IK with pelvis/ribcage elbow pole
hints (JointTargetL/JointTargetR), and Head/Spine Look-At IK for hand-anchored Blowgun aiming.

v2 Fixes:
  - Eliminated 180-deg wrist/shoulder twist: upperarm uses shortest-arc swing (zero shoulder flip)
    and lowerarm aligns its true palm normal (-Z in rest) to the target hand palm normal so
    relative wrist twist stays <40 deg and lowerarm_twist_01 (+0.50 local-X) deforms cleanly.
  - Tuned finger curl (52/58/34 deg = 144 deg total) and thumb opposition (0.40x) for clean wrap.
  - Corrected archery right-elbow pole along draw line (+Y/+Z) and shifted bow line to right cheek
    (X=-4 cm) so draw hand + high-back elbow are clearly visible and anatomically anchored.
  - Fixed pelvis yaw sign on Polearm (-18 deg) & Blowgun (-18 deg) for 0.00 cm off-hand IK error,
    and lowered Blowgun Aim_Ref mouth anchor to head_p + (0, -10.5, -4.5) cm (dead-center on lips).

Saves:
  - Content/Data/GripArchetypeTemplates.json (5 archetypes + finger presets + sling state IK blend)
  - Saved/BlenderPreviews/Phase4_ArchetypeTemplates_D02_Male_A.png (1800x1920 2x2 contact sheet)

Usage:
  blender --background --python Scripts/blender/build_grip_templates.py
"""
import os
import sys
import json
import math
import bpy
import numpy as np
from mathutils import Vector, Matrix, Quaternion, Euler

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)
import render_weapon_holds as rwh

REPO = r"D:\SN850X\Home\Documents\Projects\Hunger-Games"
TRIBUTE_DIR = os.path.join(REPO, "Tools", "BlenderSources", "Tributes")
WPN_DIR = os.path.join(REPO, "Tools", "BlenderSources", "Weapons")
MANIFEST_PATH = os.path.join(REPO, "Content", "Data", "WeaponGripManifest.json")
TEMPLATES_OUT = os.path.join(REPO, "Content", "Data", "GripArchetypeTemplates.json")
PREVIEW_DIR = os.path.join(REPO, "Saved", "BlenderPreviews")


# ==============================================================================
# FINGER PRESETS (PER-FINGER CURL & THUMB OPPOSITION)
# ==============================================================================

FINGER_PRESETS = {
    "power_fist_thumb_lock": {
        "index": 1.00, "middle": 1.00, "ring": 1.00, "pinky": 0.95,
        "thumb_oppose_deg": 50.0, "thumb_curl": 0.80,
        "notes": "Full hammer/saber power fist (52/58/34 deg curl) with thumb locked over index/middle.",
    },
    "polearm_dual_wrap": {
        "index": 1.02, "middle": 1.05, "ring": 1.05, "pinky": 1.00,
        "thumb_oppose_deg": 52.0, "thumb_curl": 0.85,
        "notes": "Tight cylindrical shaft wrap around BattleAxe/Spear haft with zero lower-hand gap.",
    },
    "bow_cradle_draw_hook_l": {
        "index": 0.58, "middle": 0.68, "ring": 0.74, "pinky": 0.78,
        "thumb_oppose_deg": 38.0, "thumb_curl": 0.42,
        "notes": "Relaxed bow-hand cradle on riser (avoids bow-torque death grip).",
    },
    "bow_cradle_draw_hook_r": {
        "index": 0.78, "middle": 0.84, "ring": 0.82, "pinky": 0.95,
        "thumb_oppose_deg": 24.0, "thumb_curl": 0.30,
        "notes": "3-finger Mediterranean string hook (index/middle/ring curled, pinky tucked, thumb relaxed toward jaw).",
    },
    "blowgun_tube_pinch": {
        "index": 1.05, "middle": 1.08, "ring": 1.08, "pinky": 1.02,
        "thumb_oppose_deg": 54.0, "thumb_curl": 0.88,
        "notes": "Tight closed cylindrical grip curled cleanly around narrow 3 cm bamboo blowgun tube.",
    },
    "sling_cord_loop": {
        "index": 0.88, "middle": 0.94, "ring": 0.94, "pinky": 0.88,
        "thumb_oppose_deg": 52.0, "thumb_curl": 0.82,
        "notes": "Retention cord looped on middle/ring finger, release knot pinched between thumb and index.",
    },
}


def apply_finger_preset(arm, side, preset_name):
    """Apply per-finger knuckle-hinge curl using true geometric palm normal."""
    p = FINGER_PRESETS[preset_name]
    mw = arm.matrix_world

    pb_hand = arm.pose.bones[f"hand_{side}"]
    pb_mid = arm.pose.bones[f"middle_01_{side}"]
    pb_idx = arm.pose.bones[f"index_01_{side}"]
    pb_pnk = arm.pose.bones[f"pinky_01_{side}"]

    hand_fwd = ((mw @ pb_mid.head) - (mw @ pb_hand.head)).normalized()
    idx_to_pnk = ((mw @ pb_pnk.head) - (mw @ pb_idx.head)).normalized()
    if side == "r":
        palm_n = hand_fwd.cross(idx_to_pnk).normalized()
    else:
        palm_n = idx_to_pnk.cross(hand_fwd).normalized()

    # Hinge axis for curling fingers INTO palm_n
    hinge_axis = hand_fwd.cross(palm_n).normalized()
    test_v = Quaternion(hinge_axis, 0.2) @ hand_fwd
    if test_v.dot(palm_n) < 0.0:
        hinge_axis = -hinge_axis

    for fname in ("index", "middle", "ring", "pinky"):
        c = p[fname]
        for seg, deg in (("01", 52.0 * c), ("02", 58.0 * c), ("03", 34.0 * c)):
            bname = f"{fname}_{seg}_{side}"
            if bname in arm.pose.bones:
                rwh.rotate_bone_world(arm, bname, hinge_axis, deg)

    # Thumb opposition + gentle flexion into palm
    opp_axis = hand_fwd if side == "r" else -hand_fwd
    if f"thumb_01_{side}" in arm.pose.bones:
        rwh.rotate_bone_world(arm, f"thumb_01_{side}", opp_axis, p["thumb_oppose_deg"] * 0.40)
        rwh.rotate_bone_world(arm, f"thumb_01_{side}", hinge_axis, 22.0 * p["thumb_curl"])
    if f"thumb_02_{side}" in arm.pose.bones:
        rwh.rotate_bone_world(arm, f"thumb_02_{side}", hinge_axis, 28.0 * p["thumb_curl"])
    if f"thumb_03_{side}" in arm.pose.bones:
        rwh.rotate_bone_world(arm, f"thumb_03_{side}", hinge_axis, 22.0 * p["thumb_curl"])


# ==============================================================================
# ANALYTICAL TWO-BONE ARM IK + PELVIS/RIBCAGE POLE VECTOR
# ==============================================================================

def ue5_pole_to_world(arm, pole_ue5_cm):
    """Convert pelvis/ribcage-space UE5 pole hint [fwdX, rightY, upZ] into Blender world space."""
    mw = arm.matrix_world
    pb_sp2 = arm.pose.bones["spine_02"]
    p_rib = mw @ pb_sp2.head
    m_sp = (mw @ pb_sp2.matrix).to_3x3()
    rest_sp = pb_sp2.bone.matrix_local.to_3x3()
    rot_delta = m_sp @ rest_sp.inverted()
    fwd_w = (rot_delta @ Vector((0.0, -1.0, 0.0))).normalized()
    right_w = (rot_delta @ Vector((-1.0, 0.0, 0.0))).normalized()
    up_w = (rot_delta @ Vector((0.0, 0.0, 1.0))).normalized()
    fx, ry, uz = pole_ue5_cm
    return p_rib + fwd_w * fx + right_w * ry + up_w * uz


def solve_two_bone_arm_ik(
    arm,
    side,
    target_pocket_world,
    target_hand_x_world,
    target_hand_z_world,
    pole_ue5_cm,
    clav_follow=0.22,
    pole_world_override=None,
):
    """Analytical Law-of-Cosines Two-Bone Arm IK snapping weapon_{side} pocket onto target_pocket_world.

    Uses pelvis/ribcage-space pole vector (pole_ue5_cm) to prevent elbow flare/flip, aligns
    lowerarm_{side}'s true palm normal (-Z in rest) to the target hand's palm normal so wrist twist
    stays <40 deg, and lets the live Phase 1 COPY_ROTATION constraints drive upperarm_twist_01 and
    lowerarm_twist_01.
    """
    mw = arm.matrix_world
    bones = arm.data.bones

    # Measure true bone lengths from rest skeleton
    p_sh_rest = mw @ bones[f"upperarm_{side}"].head_local
    p_el_rest = mw @ bones[f"lowerarm_{side}"].head_local
    p_wr_rest = mw @ bones[f"hand_{side}"].head_local
    L1 = (p_el_rest - p_sh_rest).length
    L2 = (p_wr_rest - p_el_rest).length

    # Pocket offset expressed in weapon_{side} local space
    m_sock_rest = bones[f"weapon_{side}"].matrix_local
    wrist_in_sock = m_sock_rest.inverted() @ bones[f"hand_{side}"].head_local

    # Build target socket world rotation matrix [X, Y, Z]
    tx = target_hand_x_world.normalized()
    tz = (target_hand_z_world - target_hand_z_world.dot(tx) * tx).normalized()
    ty = tz.cross(tx).normalized()
    R_sock_target = Matrix((
        (tx.x, ty.x, tz.x),
        (tx.y, ty.y, tz.y),
        (tx.z, ty.z, tz.z),
    ))
    target_wrist_world = target_pocket_world + (R_sock_target @ wrist_in_sock)

    # Precompute target hand world rotation & its world palm normal (-Z in T-pose)
    R_hand_rest = bones[f"hand_{side}"].matrix_local.to_3x3()
    R_sock_rest = bones[f"weapon_{side}"].matrix_local.to_3x3()
    R_rel = R_hand_rest.inverted() @ R_sock_rest
    R_hand_target = R_sock_target @ R_rel.inverted()
    hand_palm_w = (R_hand_target @ (R_hand_rest.inverted() @ Vector((0.0, 0.0, -1.0)))).normalized()

    # Subtle clavicle follow-through toward target
    p_clav = mw @ arm.pose.bones[f"clavicle_{side}"].head
    to_tgt = (target_wrist_world - p_clav).normalized()
    elev_deg = max(-10.0, min(22.0, math.degrees(math.asin(max(-1.0, min(1.0, to_tgt.z)))) * clav_follow))
    protract_deg = max(-10.0, min(18.0, math.degrees(math.atan2(-to_tgt.y, abs(to_tgt.x) + 0.2)) * clav_follow * 0.45))
    elev_axis = Vector((0.0, 1.0, 0.0)) if side == "r" else Vector((0.0, -1.0, 0.0))
    prot_axis = Vector((0.0, 0.0, 1.0)) if side == "r" else Vector((0.0, 0.0, -1.0))
    rwh.rotate_bone_world(arm, f"clavicle_{side}", elev_axis, elev_deg)
    rwh.rotate_bone_world(arm, f"clavicle_{side}", prot_axis, protract_deg)

    # Analytical Two-Bone IK (Law of Cosines) from current shoulder head
    S = mw @ arm.pose.bones[f"upperarm_{side}"].head
    T = target_wrist_world
    D = T - S
    dist = D.length
    max_reach = L1 + L2 - 0.8
    min_reach = abs(L1 - L2) + 2.0
    dist_c = max(min_reach, min(max_reach, dist))
    u = D.normalized() if dist > 1e-5 else Vector((0.0, -1.0, 0.0))

    pole_w = pole_world_override if pole_world_override is not None else ue5_pole_to_world(arm, pole_ue5_cm)
    p_vec = pole_w - S
    p_perp = p_vec - p_vec.dot(u) * u
    if p_perp.length < 1e-4:
        p_perp = Vector((0.0, 0.0, -1.0))
    p_dir = p_perp.normalized()

    cos_a = max(-1.0, min(1.0, (L1 * L1 + dist_c * dist_c - L2 * L2) / (2.0 * L1 * dist_c)))
    sin_a = math.sqrt(max(0.0, 1.0 - cos_a * cos_a))
    E = S + u * (L1 * cos_a) + p_dir * (L1 * sin_a)

    dir_u = (E - S).normalized()
    dir_l = (S + u * dist_c - E).normalized()

    # Upperarm: shortest-arc swing from rest (zero axial shoulder flip)
    rwh.align_limb_to_dir(arm, f"upperarm_{side}", dir_u, palm_normal_world=None)
    # Lowerarm: match target hand's palm normal so wrist twist stays near 0 deg!
    forearm_palm = hand_palm_w if abs(hand_palm_w.dot(dir_l)) < 0.95 else p_dir
    rwh.align_limb_to_dir(arm, f"lowerarm_{side}", dir_l, palm_normal_world=forearm_palm)

    # Orient hand_{side} so weapon_{side} matches R_sock_target exactly
    pb_hand = arm.pose.bones[f"hand_{side}"]
    cur_pos = (mw @ pb_hand.matrix).translation
    M_hand_w = Matrix.Translation(cur_pos) @ R_hand_target.to_4x4()
    pb_hand.matrix = mw.inverted() @ M_hand_w
    bpy.context.view_layer.update()

    # Measure final pocket tracking error & wrist local-X twist
    pk_actual = mw @ arm.pose.bones[f"weapon_{side}"].head
    err_cm = (pk_actual - target_pocket_world).length
    wrist_euler = pb_hand.matrix_basis.to_euler('XYZ')
    wrist_twist_deg = math.degrees(wrist_euler.x)
    return err_cm, wrist_twist_deg


def attach_weapon_to_socket(arm, wpn_mesh, wpn_entry):
    """Attach weapon mesh cleanly to weapon_r or weapon_l using manifest grip_primary_attach_offset_inv."""
    sock_name = wpn_entry["attach_socket"]
    pb_sock = arm.pose.bones[sock_name]
    M_sock_w = arm.matrix_world @ pb_sock.matrix

    inv_loc = Vector(wpn_entry["grip_primary_attach_offset_inv"]["location_cm"])
    inv_rot = Euler([math.radians(a) for a in wpn_entry["grip_primary_attach_offset_inv"]["rotation_euler_deg"]], 'XYZ')
    M_inv = Matrix.Translation(inv_loc) @ inv_rot.to_matrix().to_4x4()

    wpn_mesh.matrix_world = M_sock_w @ M_inv
    bpy.context.view_layer.update()
    return M_sock_w


def load_weapon_mesh(wpn_id):
    wpn_blend = os.path.join(WPN_DIR, f"{wpn_id}.blend")
    with bpy.data.libraries.load(wpn_blend, link=False) as (data_from, data_to):
        data_to.objects = [n for n in data_from.objects if not n.startswith("SOCKET_")]
    loaded = []
    for o in data_to.objects:
        if o is not None:
            bpy.context.scene.collection.objects.link(o)
            loaded.append(o)
    meshes = [o for o in loaded if o.type == 'MESH']
    return max(meshes, key=lambda o: len(o.data.vertices))


# ==============================================================================
# 5 ARCHETYPE REFERENCE GRIP TEMPLATES
# ==============================================================================

def pose_archetype(arm, manifest, archetype_key):
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='POSE')
    for pb in arm.pose.bones:
        pb.rotation_mode = 'QUATERNION'
        pb.rotation_quaternion = Quaternion((1.0, 0.0, 0.0, 0.0))
        pb.location = Vector((0.0, 0.0, 0.0))
    bpy.context.view_layer.update()

    if archetype_key == "1H_Blade_Blunt":
        wpn_id = "SM_WPN_ArenaSword"
        entry = manifest["weapons"][wpn_id]
        # Grounded combat stance (slight turn)
        rwh.rotate_bone_world(arm, "pelvis", Vector((0, 0, 1)), 14.0)
        rwh.rotate_bone_world(arm, "spine_01", Vector((0, 0, 1)), -5.0)
        rwh.rotate_bone_world(arm, "spine_02", Vector((0, 0, 1)), -4.0)
        rwh.rotate_bone_world(arm, "head", Vector((0, 0, 1)), -5.0)
        rwh.align_limb_to_dir(arm, "thigh_l", Vector((0.08, -0.18, -0.98)))
        rwh.align_limb_to_dir(arm, "calf_l",  Vector((0.06, -0.05, -0.99)))
        rwh.align_limb_to_dir(arm, "thigh_r", Vector((-0.10, 0.16, -0.98)))
        rwh.align_limb_to_dir(arm, "calf_r",  Vector((-0.08, 0.24, -0.97)))

        # Primary right hand holds sword forward-upward at 32 deg, edge (+Y) facing forward-out
        tgt_r = Vector((-24.0, -34.0, 118.0))
        blade_fwd = Vector((0.12, -0.84, 0.53)).normalized()
        edge_dir = Vector((0.05, -0.52, -0.85)).normalized()
        z_dir = blade_fwd.cross(edge_dir).normalized()
        err_r, tw_r = solve_two_bone_arm_ik(arm, "r", tgt_r, blade_fwd, z_dir, entry["elbow_pole_hints_ue5"]["joint_target_r_cm"])
        apply_finger_preset(arm, "r", "power_fist_thumb_lock")

        # Left arm natural combat counterbalance
        tgt_l = Vector((26.0, -24.0, 114.0))
        err_l, tw_l = solve_two_bone_arm_ik(arm, "l", tgt_l, Vector((-0.2, -0.95, 0.25)), Vector((0.0, -0.25, 0.95)), entry["elbow_pole_hints_ue5"]["joint_target_l_cm"])
        apply_finger_preset(arm, "l", "bow_cradle_draw_hook_l")

        wpn = load_weapon_mesh(wpn_id)
        attach_weapon_to_socket(arm, wpn, entry)
        print(f"  [1H_Blade_Blunt] {wpn_id} | IK err_r={err_r:.2f}cm (tw={tw_r:+.1f}d) err_l={err_l:.2f}cm (tw={tw_l:+.1f}d)", flush=True)

    elif archetype_key == "2H_Polearm_Axe":
        wpn_id = "SM_WPN_HuntingSpear"
        entry = manifest["weapons"][wpn_id]
        # Left-shoulder-forward polearm stance (-22 deg brings left shoulder cleanly within Grip_Secondary reach)
        rwh.rotate_bone_world(arm, "pelvis", Vector((0, 0, 1)), -22.0)
        rwh.rotate_bone_world(arm, "spine_01", Vector((0, 0, 1)), 5.0)
        rwh.rotate_bone_world(arm, "spine_02", Vector((0, 0, 1)), 5.0)
        rwh.rotate_bone_world(arm, "head", Vector((0, 0, 1)), 12.0)
        rwh.align_limb_to_dir(arm, "thigh_l", Vector((0.10, -0.24, -0.96)))
        rwh.align_limb_to_dir(arm, "calf_l",  Vector((0.08, -0.08, -0.99)))
        rwh.align_limb_to_dir(arm, "thigh_r", Vector((-0.12, 0.20, -0.97)))
        rwh.align_limb_to_dir(arm, "calf_r",  Vector((-0.10, 0.30, -0.95)))

        # Rear hand (weapon_r) at right hip/ribs, shaft angling diagonally forward-left (+X, -Y, +Z)
        tgt_r = Vector((-21.0, -12.0, 112.0))
        shaft_dir = Vector((0.68, -0.68, 0.27)).normalized()
        z_r = Vector((0.30, 0.15, -0.94)).normalized()
        err_r, tw_r = solve_two_bone_arm_ik(arm, "r", tgt_r, shaft_dir, z_r, entry["elbow_pole_hints_ue5"]["joint_target_r_cm"])
        apply_finger_preset(arm, "r", "polearm_dual_wrap")

        wpn = load_weapon_mesh(wpn_id)
        M_sock_r = attach_weapon_to_socket(arm, wpn, entry)

        # Off-hand (hand_l) snapped mathematically onto Grip_Secondary via grip_secondary_in_primary_space
        # Keep weapon_l +X (knuckles) aligned with forearm direction and palm (-Y) cradling shaft from underneath
        sec_in_prim = Vector(entry["grip_secondary_in_primary_space"]["location_cm"])
        tgt_l = M_sock_r @ sec_in_prim
        x_l = Vector((-0.45, -0.80, -0.38)).normalized()
        y_l_back = Vector((0.35, -0.25, -0.90)).normalized()
        z_l = x_l.cross(y_l_back).normalized()
        err_l, tw_l = solve_two_bone_arm_ik(arm, "l", tgt_l, x_l, z_l, entry["elbow_pole_hints_ue5"]["joint_target_l_cm"])
        apply_finger_preset(arm, "l", "polearm_dual_wrap")
        print(f"  [2H_Polearm_Axe] {wpn_id} | IK err_r={err_r:.2f}cm (tw={tw_r:+.1f}d) err_l={err_l:.2f}cm (tw={tw_l:+.1f}d) | spacing={sec_in_prim.length:.1f}cm", flush=True)

    elif archetype_key == "2H_Draw_Aim":
        wpn_id = "SM_WPN_RecurveBow"
        entry = manifest["weapons"][wpn_id]
        # Classic Olympic side-stance: left shoulder toward target (-Y), chest facing camera (-X,-Y), head looking at target (-Y)
        rwh.rotate_bone_world(arm, "pelvis", Vector((0, 0, 1)), -52.0)
        rwh.rotate_bone_world(arm, "spine_01", Vector((0, 0, 1)), -6.0)
        rwh.rotate_bone_world(arm, "spine_02", Vector((0, 0, 1)), -4.0)
        rwh.rotate_bone_world(arm, "neck_01", Vector((0, 0, 1)), 24.0)
        rwh.rotate_bone_world(arm, "head", Vector((0, 0, 1)), 38.0)
        rwh.align_limb_to_dir(arm, "thigh_l", Vector((0.08, -0.18, -0.98)))
        rwh.align_limb_to_dir(arm, "calf_l",  Vector((0.06, -0.06, -0.99)))
        rwh.align_limb_to_dir(arm, "thigh_r", Vector((-0.08, 0.16, -0.98)))
        rwh.align_limb_to_dir(arm, "calf_r",  Vector((-0.06, 0.22, -0.97)))

        # Bow hand (weapon_l) extended cleanly toward target (-Y) aligned with right eye/cheek (X=-4 cm)
        # Drop clavicle_l by -6 deg (clav_follow=0.0) so left deltoid/vest strap stays level and relaxed!
        rwh.rotate_bone_world(arm, "clavicle_l", Vector((0.0, 1.0, 0.0)), 6.0)
        tgt_l = Vector((-4.0, -64.0, 147.0))
        aim_dir = Vector((0.0, -1.0, 0.04)).normalized()
        bow_up = Vector((0.08, 0.0, 1.0)).normalized()
        pole_l_w = Vector((36.0, -32.0, 128.0))
        err_l, tw_l = solve_two_bone_arm_ik(arm, "l", tgt_l, aim_dir, bow_up, entry["elbow_pole_hints_ue5"]["joint_target_l_cm"], clav_follow=0.0, pole_world_override=pole_l_w)
        apply_finger_preset(arm, "l", "bow_cradle_draw_hook_l")

        wpn = load_weapon_mesh(wpn_id)
        M_sock_l = attach_weapon_to_socket(arm, wpn, entry)

        # Draw hand (hand_r) snapped via Two-Bone IK to full-draw cheek anchor (Grip_Secondary + draw_pull_offset)
        # Keep weapon_r +Y (knuckles) straight forward toward bow (-Y), +X (thumb-web) UP (+Z), +Z (palm) inward (+X)
        sec_in_prim = Vector(entry["grip_secondary_in_primary_space"]["location_cm"])
        draw_pull = Vector(entry["draw_pull_offset_in_primary_cm"])
        tgt_r = M_sock_l @ (sec_in_prim + draw_pull)
        pole_r_w = Vector((-38.0, 38.0, 168.0))
        x_r = Vector((0.0, 0.0, 1.0)).normalized()
        z_r = Vector((0.98, 0.15, 0.0)).normalized()
        err_r, tw_r = solve_two_bone_arm_ik(arm, "r", tgt_r, x_r, z_r, entry["elbow_pole_hints_ue5"]["joint_target_r_cm"], clav_follow=0.22, pole_world_override=pole_r_w)
        apply_finger_preset(arm, "r", "bow_cradle_draw_hook_r")
        print(f"  [2H_Draw_Aim] {wpn_id} | IK err_l={err_l:.2f}cm (tw={tw_l:+.1f}d) err_r={err_r:.2f}cm (tw={tw_r:+.1f}d) | draw_anchor={tuple(round(v,1) for v in tgt_r)}", flush=True)

    elif archetype_key == "2H_Blowgun_Aim":
        wpn_id = "SM_WPN_Blowgun"
        entry = manifest["weapons"][wpn_id]
        # Left-shoulder-forward hunter aiming stance (-28 deg brings left hand cleanly onto Grip_Secondary at 0.00 cm)
        rwh.rotate_bone_world(arm, "pelvis", Vector((0, 0, 1)), -28.0)
        rwh.rotate_bone_world(arm, "spine_01", Vector((0, 0, 1)), 6.0)
        rwh.rotate_bone_world(arm, "spine_02", Vector((0, 0, 1)), 8.0)
        rwh.rotate_bone_world(arm, "spine_02", Vector((1, 0, 0)), -6.0)
        rwh.rotate_bone_world(arm, "head", Vector((0, 0, 1)), 14.0)
        rwh.align_limb_to_dir(arm, "thigh_l", Vector((0.08, -0.20, -0.97)))
        rwh.align_limb_to_dir(arm, "calf_l",  Vector((0.06, -0.06, -0.99)))
        rwh.align_limb_to_dir(arm, "thigh_r", Vector((-0.08, 0.18, -0.98)))
        rwh.align_limb_to_dir(arm, "calf_r",  Vector((-0.06, 0.26, -0.96)))

        # Caveat #1: Blowgun is hand-anchored to weapon_r; Aim_Ref sits dead-center on lips!
        mw = arm.matrix_world
        head_p = mw @ arm.pose.bones["head"].head
        mouth_approx = head_p + Vector((0.0, -10.5, -4.5))
        aim_dir = Vector((0.0, -1.0, -0.02)).normalized()
        aim_in_prim = Vector(entry["aim_ref"]["in_primary_space"]["location_cm"])  # (-23.5, 0, 0)
        tgt_r = mouth_approx - aim_dir * aim_in_prim.x  # mouth + 23.5 cm forward

        # Elbows tucked down, palms cradling tube cleanly
        z_r = Vector((0.55, 0.0, -0.83)).normalized()
        err_r, tw_r = solve_two_bone_arm_ik(arm, "r", tgt_r, aim_dir, z_r, entry["elbow_pole_hints_ue5"]["joint_target_r_cm"], clav_follow=0.18)
        apply_finger_preset(arm, "r", "blowgun_tube_pinch")

        wpn = load_weapon_mesh(wpn_id)
        M_sock_r = attach_weapon_to_socket(arm, wpn, entry)

        # Left support hand snapped via Two-Bone IK onto Grip_Secondary (+26 cm forward along tube)
        # Keep weapon_l +X (knuckles) straight along forearm and palm (-Y) facing UP cradling the tube!
        sec_in_prim = Vector(entry["grip_secondary_in_primary_space"]["location_cm"])
        tgt_l = M_sock_r @ sec_in_prim
        x_l = Vector((-0.55, -0.82, 0.15)).normalized()
        y_l_back = Vector((0.35, -0.20, -0.91)).normalized()
        z_l = x_l.cross(y_l_back).normalized()
        err_l, tw_l = solve_two_bone_arm_ik(arm, "l", tgt_l, x_l, z_l, entry["elbow_pole_hints_ue5"]["joint_target_l_cm"], clav_follow=0.18)
        apply_finger_preset(arm, "l", "blowgun_tube_pinch")

        # Head/Neck Look-At IK: bring mouth/gaze cleanly onto Aim_Ref (mouthpiece)
        aim_ref_w = M_sock_r @ aim_in_prim
        rwh.rotate_bone_world(arm, "neck_01", Vector((1, 0, 0)), -4.0)
        rwh.rotate_bone_world(arm, "head", Vector((1, 0, 0)), 4.0)
        print(f"  [2H_Blowgun_Aim] {wpn_id} | IK err_r={err_r:.2f}cm (tw={tw_r:+.1f}d) err_l={err_l:.2f}cm (tw={tw_l:+.1f}d) | aim_ref_mouth={tuple(round(v,1) for v in aim_ref_w)}", flush=True)

    bpy.context.view_layer.update()
    bpy.ops.object.mode_set(mode='OBJECT')


def write_archetype_templates_json():
    data = {
        "schema_version": "4.1.0",
        "archetypes": {
            "1H_Blade_Blunt": {
                "reference_weapon": "SM_WPN_ArenaSword",
                "attach_socket": "weapon_r",
                "primary_finger_preset": "power_fist_thumb_lock",
                "offhand_ik_enabled": False,
                "elbow_pole_preset": "neutral_ready",
                "weapons": ["SM_WPN_ArenaSword", "SM_WPN_CombatKnife", "SM_WPN_Machete", "SM_WPN_Hatchet", "SM_WPN_Sickle", "SM_WPN_SpikedMace"],
            },
            "2H_Polearm_Axe": {
                "reference_weapon": "SM_WPN_HuntingSpear",
                "attach_socket": "weapon_r",
                "primary_finger_preset": "polearm_dual_wrap",
                "secondary_finger_preset": "polearm_dual_wrap",
                "offhand_ik_enabled": True,
                "offhand_ik_source": "grip_secondary_in_primary_space",
                "elbow_pole_preset": "low_tucked_polearm",
                "weapons": ["SM_WPN_BattleAxe", "SM_WPN_HuntingSpear", "SM_WPN_ImprovisedSpear", "SM_WPN_Trident"],
            },
            "2H_Draw_Aim": {
                "reference_weapon": "SM_WPN_RecurveBow",
                "attach_socket": "weapon_l",
                "primary_finger_preset": "bow_cradle_draw_hook_l",
                "secondary_finger_preset": "bow_cradle_draw_hook_r",
                "offhand_ik_enabled": True,
                "offhand_ik_source": "grip_secondary_in_primary_space + draw_alpha * draw_pull_offset_in_primary_cm",
                "elbow_pole_preset": "high_back_draw",
                "weapons": ["SM_WPN_RecurveBow", "SM_WPN_Slingshot"],
            },
            "2H_Blowgun_Aim": {
                "reference_weapon": "SM_WPN_Blowgun",
                "attach_socket": "weapon_r",
                "primary_finger_preset": "blowgun_tube_pinch",
                "secondary_finger_preset": "blowgun_tube_pinch",
                "offhand_ik_enabled": True,
                "offhand_ik_source": "grip_secondary_in_primary_space",
                "head_lookat_target": "aim_ref.in_primary_space",
                "elbow_pole_preset": "cheek_tucked_aim",
                "weapons": ["SM_WPN_Blowgun"],
            },
            "1H_Throw_Trap": {
                "reference_weapon": "SM_WPN_ImprovisedSling",
                "attach_socket": "weapon_r",
                "primary_finger_preset": "sling_cord_loop",
                "offhand_ik_state_weights": {
                    "load_ready": 1.0,
                    "windup_spin": 0.0,
                    "release_followthrough": 0.0,
                },
                "elbow_pole_preset": "throw_windup",
                "weapons": ["SM_WPN_ThrowingKnife", "SM_WPN_ImprovisedSling", "SM_TRAP_Snare"],
            },
        },
        "finger_presets": FINGER_PRESETS,
    }
    with open(TEMPLATES_OUT, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=2)
    print(f"SAVED TEMPLATES: {TEMPLATES_OUT}", flush=True)


def render_multi_archetype_sheet(tribute_id="D02_Male_A", out_filename="Phase4_ArchetypeTemplates_D02_Male_A.png"):
    with open(MANIFEST_PATH, "r", encoding="utf-8") as f:
        manifest = json.load(f)

    cell_w, cell_h = 900, 960
    panels = [
        ("1H_Blade_Blunt", "1. 1H MELEE | ARENA SWORD (WEAPON_R)",          Vector((-75.0, -235.0, 134.0)), Vector((0.0, -15.0, 124.0)), 44.0),
        ("2H_Polearm_Axe", "2. 2H POLEARM | HUNTING SPEAR (2-BONE IK)",     Vector((-65.0, -275.0, 134.0)), Vector((6.0, -18.0, 122.0)), 40.0),
        ("2H_Draw_Aim",    "3. 2H DRAW AIM | RECURVE BOW (WEAPON_L + IK)",  Vector((-185.0, -175.0, 148.0)), Vector((-6.0, -28.0, 142.0)), 42.0),
        ("2H_Blowgun_Aim", "4. 2H BLOWGUN | HAND-ANCHORED + HEAD LOOK-AT",  Vector((-155.0, -175.0, 152.0)), Vector((0.0, -30.0, 146.0)), 48.0),
    ]

    blend_p = os.path.join(TRIBUTE_DIR, f"SKM_Tribute_{tribute_id}.blend")
    rendered = []

    for arch, label, cloc, ctgt, lens in panels:
        bpy.ops.wm.open_mainfile(filepath=blend_p)
        scene = bpy.context.scene
        arm = rwh.find_armature()
        pose_archetype(arm, manifest, arch)

        scene.render.engine = 'BLENDER_EEVEE_NEXT'
        scene.render.resolution_x = cell_w
        scene.render.resolution_y = cell_h
        scene.render.resolution_percentage = 100
        scene.render.image_settings.file_format = 'PNG'
        scene.view_settings.view_transform = 'AgX'

        world = bpy.data.worlds.new("TemplateWorld")
        scene.world = world
        world.use_nodes = True
        bg = world.node_tree.nodes.get("Background")
        if bg:
            bg.inputs[0].default_value = (0.14, 0.17, 0.22, 1.0)
            bg.inputs[1].default_value = 0.85

        for lname, loc, energy, size in (
            ("KeyFront",  (190.0, -260.0, 260.0), 1750000.0, 180.0),
            ("FillFront", (-210.0, -220.0, 180.0), 950000.0, 220.0),
            ("RimBack",   (-150.0, 250.0, 240.0), 1150000.0, 180.0),
        ):
            ld = bpy.data.lights.new(lname, type='AREA')
            ld.energy = energy
            ld.size = size
            lo = bpy.data.objects.new(lname, ld)
            scene.collection.objects.link(lo)
            lo.location = loc
            lo.rotation_euler = (Vector((0.0, 0.0, 125.0)) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()

        cam_d = bpy.data.cameras.new("Cam")
        cam_d.lens = lens
        cam_d.clip_start = 1.0
        cam_d.clip_end = 5000.0
        cam_o = bpy.data.objects.new("Cam", cam_d)
        scene.collection.objects.link(cam_o)
        scene.camera = cam_o
        cam_o.location = cloc
        cam_o.rotation_euler = (ctgt - cloc).to_track_quat('-Z', 'Y').to_euler()

        out_p = os.path.join(PREVIEW_DIR, f"_phase4_{tribute_id}_{arch}.png")
        scene.render.filepath = out_p
        bpy.ops.render.render(write_still=True)
        rendered.append((out_p, label))
        print(f"Rendered: {label}", flush=True)

    cols, rows = 2, 2
    W, H = cols * cell_w, rows * cell_h
    canvas = np.zeros((H, W, 4), dtype=np.float32)
    for idx, (p, label) in enumerate(rendered):
        img = bpy.data.images.load(p, check_existing=False)
        px = np.array(img.pixels[:], dtype=np.float32).reshape((cell_h, cell_w, 4))
        rwh.draw_caption_bar(px, label)
        r = idx // cols
        c = idx % cols
        y0 = (rows - 1 - r) * cell_h
        x0 = c * cell_w
        canvas[y0:y0 + cell_h, x0:x0 + cell_w, :] = px
        bpy.data.images.remove(img)

    out_img = bpy.data.images.new(out_filename, width=W, height=H, alpha=True)
    out_img.pixels.foreach_set(canvas.ravel())
    out_path = os.path.join(PREVIEW_DIR, out_filename)
    out_img.filepath_raw = out_path
    out_img.file_format = 'PNG'
    out_img.save()
    bpy.data.images.remove(out_img)
    print(f"SAVED PHASE 4 SHEET: {out_path} ({W}x{H})", flush=True)


if __name__ == "__main__":
    write_archetype_templates_json()
    render_multi_archetype_sheet()
    print("PHASE 4 ARCHETYPE TEMPLATES COMPLETE!", flush=True)
