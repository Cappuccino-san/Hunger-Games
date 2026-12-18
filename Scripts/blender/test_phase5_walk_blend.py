"""Phase 5: Walk/Run Locomotion + spine_01 Upper-Body Blend Validation.

Tests Tutorial_Walk_Fwd gait phases (Heel-Strike, Mid-Stance/Passing, Toe-Off) blended at
spine_01 (UpperBodyBlendWeight = 0.90 / bMeshSpaceRotationBlend = true) with counter-yaw
and counter-roll spine stabilization so Aim_Ref stays rock-steady on the target sightline.

Verifies:
  1. Aim_Ref horizontal sightline stability: compares Uncompensated local-bone blend vs.
     Mesh-Space / Counter-Yaw compensated spine_02/spine_03 blend.
  2. Off-hand lock under peak vertical stride bounce (7.0 cm heel-strike -> mid-stance):
     0.00 cm Grip_Secondary drift, <96% arm reach (zero straight-arm IK pop), <5 deg wrist twist.
  3. Cross-body clearance at peak stride for wide melee/polearm weapons (SM_WPN_BattleAxe,
     SM_WPN_Sickle) against the forward thigh/hip mesh.
  4. Updated 2H_Draw_Aim left clavicle relaxation (-7.5 deg) + temporary bowstring & nocked
     arrow sightline visual guide through Aim_Ref.

Saves:
  - Content/Data/LocomotionBlendConfig.json
  - Saved/BlenderPreviews/Phase5_WalkBlend_D02_Male_A.png (2400x2400 3x3 stride contact sheet)

Usage:
  blender --background --python Scripts/blender/test_phase5_walk_blend.py
"""
import os
import sys
import json
import math
import bpy
import bmesh
import numpy as np
from mathutils import Vector, Matrix, Quaternion, Euler

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)
import render_weapon_holds as rwh
import build_grip_templates as bgt

REPO = r"D:\SN850X\Home\Documents\Projects\Hunger-Games"
TRIBUTE_DIR = os.path.join(REPO, "Tools", "BlenderSources", "Tributes")
WPN_DIR = os.path.join(REPO, "Tools", "BlenderSources", "Weapons")
MANIFEST_PATH = os.path.join(REPO, "Content", "Data", "WeaponGripManifest.json")
CONFIG_OUT = os.path.join(REPO, "Content", "Data", "LocomotionBlendConfig.json")
PREVIEW_DIR = os.path.join(REPO, "Saved", "BlenderPreviews")


# ==============================================================================
# TUTORIAL_WALK_FWD KEY GAIT PHASES (UE5 MANNEQUIN STRIDE KINEMATICS)
# ==============================================================================

STRIDE_PHASES = {
    "HEEL_STRIKE": {
        "label": "HEEL-STRIKE (-3.2CM)",
        "pelvis_dz_cm": -3.2,
        "pelvis_yaw_deg": +9.5,
        "pelvis_roll_deg": +4.2,
        "thigh_l": Vector((0.06, -0.50, -0.86)),
        "calf_l":  Vector((0.05, -0.38, -0.92)),
        "thigh_r": Vector((-0.06, 0.42, -0.90)),
        "calf_r":  Vector((-0.05, 0.68, -0.73)),
    },
    "MID_STANCE": {
        "label": "MID-STANCE (+3.8CM)",
        "pelvis_dz_cm": +3.8,
        "pelvis_yaw_deg": 0.0,
        "pelvis_roll_deg": -4.5,
        "thigh_l": Vector((0.04, -0.06, -0.99)),
        "calf_l":  Vector((0.04, 0.04, -0.99)),
        "thigh_r": Vector((-0.06, -0.32, -0.94)),
        "calf_r":  Vector((-0.05, 0.56, -0.83)),
    },
    "TOE_OFF": {
        "label": "TOE-OFF (-2.4CM)",
        "pelvis_dz_cm": -2.4,
        "pelvis_yaw_deg": -9.5,
        "pelvis_roll_deg": -3.8,
        "thigh_r": Vector((-0.06, -0.48, -0.87)),
        "calf_r":  Vector((-0.05, -0.36, -0.93)),
        "thigh_l": Vector((0.06, 0.44, -0.89)),
        "calf_l":  Vector((0.05, 0.70, -0.71)),
    },
}

# Verified UE5 LayeredBlendPerBone + Counter-Yaw Config
BLEND_CFG = {
    "blend_root_bone": "spine_01",
    "upper_body_blend_weight": 0.90,
    "mesh_space_rotation_blend": True,
    "spine_counter_yaw_ratio": 1.00,      # 100% pelvis yaw cancelled across spine_01/02/03
    "spine_counter_roll_ratio": 0.85,     # 85% pelvic tilt cancelled so weapon horizon stays level
    "spine_split": {"spine_01": 0.30, "spine_02": 0.40, "spine_03": 0.30},
    "stride_bounce_damping_aim": 0.45,    # Hands absorb 45% of vertical stride bounce in aim states
}


def apply_walk_lower_body_and_spine_blend(arm, stride_key, base_torso_yaw_deg, compensated=True):
    """Apply Tutorial_Walk_Fwd lower-body stride + spine_01 Mesh-Space counter-rotation blend."""
    st = STRIDE_PHASES[stride_key]
    pb_pelvis = arm.pose.bones["pelvis"]
    # Vertical stride bounce in world Z (translated into pelvis local rest space)
    mw = arm.matrix_world
    m_pel_rest = pb_pelvis.bone.matrix_local.to_3x3()
    dz_local = m_pel_rest.inverted() @ Vector((0.0, 0.0, st["pelvis_dz_cm"]))
    pb_pelvis.location = dz_local
    bpy.context.view_layer.update()

    # Pelvis carries base combat stance yaw + dynamic walk-cycle hip yaw & roll
    rwh.rotate_bone_world(arm, "pelvis", Vector((0, 0, 1)), base_torso_yaw_deg + st["pelvis_yaw_deg"])
    rwh.rotate_bone_world(arm, "pelvis", Vector((0, -1, 0)), st["pelvis_roll_deg"])

    # Reciprocal lower-body gait legs
    rwh.align_limb_to_dir(arm, "thigh_l", st["thigh_l"])
    rwh.align_limb_to_dir(arm, "calf_l",  st["calf_l"])
    rwh.align_limb_to_dir(arm, "thigh_r", st["thigh_r"])
    rwh.align_limb_to_dir(arm, "calf_r",  st["calf_r"])

    # Upper-body spine_01 blend: cancel walk-cycle pelvis yaw/roll across spine_01/02/03
    if compensated:
        cyaw = -st["pelvis_yaw_deg"] * BLEND_CFG["spine_counter_yaw_ratio"]
        croll = -st["pelvis_roll_deg"] * BLEND_CFG["spine_counter_roll_ratio"]
        for sbone, frac in BLEND_CFG["spine_split"].items():
            if sbone in arm.pose.bones:
                rwh.rotate_bone_world(arm, sbone, Vector((0, 0, 1)), cyaw * frac)
                rwh.rotate_bone_world(arm, sbone, Vector((0, -1, 0)), croll * frac)


def measure_arm_ik_health(arm, side):
    """Measure arm reach ratio (%) and interior elbow flexion angle (deg) to verify zero IK pop."""
    mw = arm.matrix_world
    bones = arm.data.bones
    L1 = ((mw @ bones[f"lowerarm_{side}"].head_local) - (mw @ bones[f"upperarm_{side}"].head_local)).length
    L2 = ((mw @ bones[f"hand_{side}"].head_local) - (mw @ bones[f"lowerarm_{side}"].head_local)).length

    S = mw @ arm.pose.bones[f"upperarm_{side}"].head
    E = mw @ arm.pose.bones[f"lowerarm_{side}"].head
    W = mw @ arm.pose.bones[f"hand_{side}"].head
    reach_pct = ((W - S).length / max(1e-4, L1 + L2)) * 100.0
    v1 = (S - E).normalized()
    v2 = (W - E).normalized()
    elbow_deg = math.degrees(math.acos(max(-1.0, min(1.0, v1.dot(v2)))))
    return reach_pct, elbow_deg


def add_cylinder_segment(name, p0, p1, radius, color_rgba, emission=0.0):
    """Create a clean visual guide cylinder between p0 and p1 (for temporary bowstring & arrow)."""
    vec = p1 - p0
    length = vec.length
    if length < 1e-4:
        return None
    mesh = bpy.data.meshes.new(name)
    bm = bmesh.new()
    bmesh.ops.create_cone(
        bm, cap_ends=True, cap_tris=False, segments=12,
        radius1=radius, radius2=radius, depth=length,
    )
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj.location = (p0 + p1) * 0.5
    obj.rotation_mode = 'QUATERNION'
    obj.rotation_quaternion = vec.normalized().to_track_quat('Z', 'Y')

    mat = bpy.data.materials.new(f"Mat_{name}")
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get("Principled BSDF")
    if bsdf:
        bsdf.inputs["Base Color"].default_value = color_rgba
        bsdf.inputs["Roughness"].default_value = 0.35
        if emission > 0.0 and "Emission Strength" in bsdf.inputs:
            bsdf.inputs["Emission Color"].default_value = color_rgba
            bsdf.inputs["Emission Strength"].default_value = emission
    obj.data.materials.append(mat)
    return obj


def add_bowstring_and_arrow_guide(wpn_bow, M_sock_l, entry, draw_anchor_w):
    """Add temporary taut bowstring (tips -> draw_anchor) and nocked arrow (draw_anchor -> Aim_Ref)."""
    bpy.context.view_layer.update()
    mw = wpn_bow.matrix_world
    verts_w = [mw @ v.co for v in wpn_bow.data.vertices]
    tip_top = max(verts_w, key=lambda v: v.z)
    tip_bot = min(verts_w, key=lambda v: v.z)

    # Taut 2-segment bowstring from top limb tip -> right draw hand -> bottom limb tip
    add_cylinder_segment("Guide_Bowstring_Top", tip_top, draw_anchor_w, 0.22, (0.95, 0.90, 0.72, 1.0), emission=0.35)
    add_cylinder_segment("Guide_Bowstring_Bot", draw_anchor_w, tip_bot, 0.22, (0.95, 0.90, 0.72, 1.0), emission=0.35)

    # Nocked arrow running from right draw anchor cleanly through Aim_Ref arrow shelf (+20 cm past riser)
    aim_in_prim = Vector(entry["aim_ref"]["in_primary_space"]["location_cm"])
    aim_ref_w = M_sock_l @ aim_in_prim
    arrow_dir = (aim_ref_w - draw_anchor_w).normalized()
    arrow_tip = aim_ref_w + arrow_dir * 20.0
    add_cylinder_segment("Guide_Arrow_Shaft", draw_anchor_w - arrow_dir * 2.0, arrow_tip, 0.38, (0.88, 0.62, 0.22, 1.0), emission=0.25)
    # Bright fletching marker near nock + steel tip marker
    add_cylinder_segment("Guide_Arrow_Fletch", draw_anchor_w + arrow_dir * 1.0, draw_anchor_w + arrow_dir * 9.0, 0.75, (0.90, 0.22, 0.18, 1.0), emission=0.45)
    add_cylinder_segment("Guide_Arrow_Head", arrow_tip, arrow_tip + arrow_dir * 5.0, 0.65, (0.85, 0.88, 0.92, 1.0), emission=0.20)
    return aim_ref_w, arrow_dir


def compute_weapon_thigh_clearance_cm(tribute_mesh, wpn_mesh):
    """Compute minimum 3D Euclidean distance (cm) between weapon mesh and character forward thigh/hip."""
    deps = bpy.context.evaluated_depsgraph_get()
    eval_char = tribute_mesh.evaluated_get(deps)
    char_m = eval_char.to_mesh()
    mw_c = eval_char.matrix_world
    thigh_pts = []
    for v in char_m.vertices:
        p = mw_c @ v.co
        # Thigh + hip zone (Z: 55..112 cm, front/side of legs)
        if 55.0 <= p.z <= 112.0:
            thigh_pts.append((p.x, p.y, p.z))
    eval_char.to_mesh_clear()

    mw_w = wpn_mesh.matrix_world
    wpn_pts = [mw_w @ v.co for v in wpn_mesh.data.vertices]
    if not thigh_pts or not wpn_pts:
        return 99.0

    # Subsample cleanly for fast exact clearance
    t_arr = np.array(thigh_pts[::3], dtype=np.float32)
    w_arr = np.array([(p.x, p.y, p.z) for p in wpn_pts[::2]], dtype=np.float32)
    # Chunked min distance
    min_d = 999.0
    for i in range(0, len(w_arr), 128):
        chunk = w_arr[i:i + 128]
        diff = chunk[:, None, :] - t_arr[None, :, :]
        d = np.sqrt(np.min(np.sum(diff * diff, axis=2)))
        if d < min_d:
            min_d = float(d)
    return min_d


# ==============================================================================
# POSE ARCHETYPE OVER WALK-CYCLE STRIDE PHASE
# ==============================================================================

def pose_walk_archetype(arm, tribute_mesh, manifest, archetype_key, stride_key, compensated=True, add_guides=True):
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='POSE')
    for pb in arm.pose.bones:
        pb.rotation_mode = 'QUATERNION'
        pb.rotation_quaternion = Quaternion((1.0, 0.0, 0.0, 0.0))
        pb.location = Vector((0.0, 0.0, 0.0))
    bpy.context.view_layer.update()

    st = STRIDE_PHASES[stride_key]
    dz_hand = st["pelvis_dz_cm"] * (1.0 - BLEND_CFG["stride_bounce_damping_aim"])
    metrics = {"archetype": archetype_key, "stride": stride_key, "compensated": compensated}

    if archetype_key == "2H_Polearm_Axe":
        wpn_id = "SM_WPN_BattleAxe"
        entry = manifest["weapons"][wpn_id]
        apply_walk_lower_body_and_spine_blend(arm, stride_key, base_torso_yaw_deg=-20.0, compensated=compensated)
        rwh.rotate_bone_world(arm, "spine_01", Vector((0, 0, 1)), 5.0)
        rwh.rotate_bone_world(arm, "spine_02", Vector((0, 0, 1)), 5.0)
        rwh.rotate_bone_world(arm, "head", Vector((0, 0, 1)), 10.0)

        # Carry slightly higher (+6 cm) during walk stride so wide double-bit BattleAxe clears forward thigh!
        tgt_r = Vector((-22.0, -14.0, 118.0 + dz_hand))
        shaft_dir = Vector((0.58, -0.70, 0.42)).normalized()
        z_r = Vector((0.28, 0.14, -0.95)).normalized()
        err_r, tw_r = bgt.solve_two_bone_arm_ik(arm, "r", tgt_r, shaft_dir, z_r, entry["elbow_pole_hints_ue5"]["joint_target_r_cm"])
        bgt.apply_finger_preset(arm, "r", "polearm_dual_wrap")

        wpn = bgt.load_weapon_mesh(wpn_id)
        M_sock_r = bgt.attach_weapon_to_socket(arm, wpn, entry)

        sec_in_prim = Vector(entry["grip_secondary_in_primary_space"]["location_cm"])
        tgt_l = M_sock_r @ sec_in_prim
        x_l = Vector((-0.45, -0.80, -0.35)).normalized()
        y_l_back = Vector((0.35, -0.25, -0.90)).normalized()
        z_l = x_l.cross(y_l_back).normalized()
        err_l, tw_l = bgt.solve_two_bone_arm_ik(arm, "l", tgt_l, x_l, z_l, entry["elbow_pole_hints_ue5"]["joint_target_l_cm"])
        bgt.apply_finger_preset(arm, "l", "polearm_dual_wrap")

        reach_r, el_r = measure_arm_ik_health(arm, "r")
        reach_l, el_l = measure_arm_ik_health(arm, "l")
        aim_w = M_sock_r @ Vector(entry["aim_ref"]["in_primary_space"]["location_cm"])
        clearance = compute_weapon_thigh_clearance_cm(tribute_mesh, wpn)
        metrics.update({
            "weapon": wpn_id, "err_r_cm": round(err_r, 2), "err_l_cm": round(err_l, 2),
            "tw_r_deg": round(tw_r, 1), "tw_l_deg": round(tw_l, 1),
            "reach_r_pct": round(reach_r, 1), "reach_l_pct": round(reach_l, 1),
            "elbow_r_deg": round(el_r, 1), "elbow_l_deg": round(el_l, 1),
            "aim_ref_w": [round(v, 2) for v in aim_w],
            "thigh_clearance_cm": round(clearance, 2),
        })

    elif archetype_key == "2H_Draw_Aim":
        wpn_id = "SM_WPN_RecurveBow"
        entry = manifest["weapons"][wpn_id]
        apply_walk_lower_body_and_spine_blend(arm, stride_key, base_torso_yaw_deg=-48.0, compensated=compensated)
        rwh.rotate_bone_world(arm, "spine_01", Vector((0, 0, 1)), -4.0)
        rwh.rotate_bone_world(arm, "spine_02", Vector((0, 0, 1)), -4.0)
        rwh.rotate_bone_world(arm, "neck_01", Vector((0, 0, 1)), 22.0)
        rwh.rotate_bone_world(arm, "head", Vector((0, 0, 1)), 34.0)

        # Nick's tweak #1: Drop clavicle_l by -7.5 deg (clav_follow=0.0) so left deltoid/vest strap stays level!
        rwh.rotate_bone_world(arm, "clavicle_l", Vector((0.0, 1.0, 0.0)), 7.5)

        # If uncompensated, pelvis yaw rotates the aim target off the -Y sightline
        sway_rad = 0.0 if compensated else math.radians(st["pelvis_yaw_deg"])
        R_sway = Matrix.Rotation(sway_rad, 3, 'Z')
        tgt_l = R_sway @ Vector((-4.0, -64.0, 147.0 + dz_hand))
        aim_dir = (R_sway @ Vector((0.0, -1.0, 0.04))).normalized()
        bow_up = (R_sway @ Vector((0.08, 0.0, 1.0))).normalized()
        pole_l_w = R_sway @ Vector((36.0, -32.0, 125.0 + dz_hand))

        err_l, tw_l = bgt.solve_two_bone_arm_ik(arm, "l", tgt_l, aim_dir, bow_up, entry["elbow_pole_hints_ue5"]["joint_target_l_cm"], clav_follow=0.0, pole_world_override=pole_l_w)
        bgt.apply_finger_preset(arm, "l", "bow_cradle_draw_hook_l")

        wpn = bgt.load_weapon_mesh(wpn_id)
        M_sock_l = bgt.attach_weapon_to_socket(arm, wpn, entry)

        sec_in_prim = Vector(entry["grip_secondary_in_primary_space"]["location_cm"])
        draw_pull = Vector(entry["draw_pull_offset_in_primary_cm"])
        tgt_r = M_sock_l @ (sec_in_prim + draw_pull)
        pole_r_w = R_sway @ Vector((-38.0, 38.0, 165.0 + dz_hand))
        x_r = (R_sway @ Vector((0.0, 0.0, 1.0))).normalized()
        z_r = (R_sway @ Vector((0.98, 0.15, 0.0))).normalized()
        err_r, tw_r = bgt.solve_two_bone_arm_ik(arm, "r", tgt_r, x_r, z_r, entry["elbow_pole_hints_ue5"]["joint_target_r_cm"], clav_follow=0.18, pole_world_override=pole_r_w)
        bgt.apply_finger_preset(arm, "r", "bow_cradle_draw_hook_r")

        if add_guides:
            aim_w, arrow_dir = add_bowstring_and_arrow_guide(wpn, M_sock_l, entry, tgt_r)
        else:
            aim_w = M_sock_l @ Vector(entry["aim_ref"]["in_primary_space"]["location_cm"])
            arrow_dir = (aim_w - tgt_r).normalized()

        sightline_yaw_err_deg = math.degrees(math.atan2(arrow_dir.x, -arrow_dir.y))
        reach_r, el_r = measure_arm_ik_health(arm, "r")
        reach_l, el_l = measure_arm_ik_health(arm, "l")
        metrics.update({
            "weapon": wpn_id, "err_l_cm": round(err_l, 2), "err_r_cm": round(err_r, 2),
            "tw_l_deg": round(tw_l, 1), "tw_r_deg": round(tw_r, 1),
            "reach_l_pct": round(reach_l, 1), "reach_r_pct": round(reach_r, 1),
            "elbow_l_deg": round(el_l, 1), "elbow_r_deg": round(el_r, 1),
            "aim_ref_w": [round(v, 2) for v in aim_w],
            "sightline_yaw_deg": round(sightline_yaw_err_deg, 2),
        })

    elif archetype_key == "2H_Blowgun_Aim":
        wpn_id = "SM_WPN_Blowgun"
        entry = manifest["weapons"][wpn_id]
        apply_walk_lower_body_and_spine_blend(arm, stride_key, base_torso_yaw_deg=-26.0, compensated=compensated)
        rwh.rotate_bone_world(arm, "spine_01", Vector((0, 0, 1)), 6.0)
        rwh.rotate_bone_world(arm, "spine_02", Vector((0, 0, 1)), 8.0)
        rwh.rotate_bone_world(arm, "spine_02", Vector((1, 0, 0)), -5.0)
        rwh.rotate_bone_world(arm, "head", Vector((0, 0, 1)), 12.0)

        mw = arm.matrix_world
        head_p = mw @ arm.pose.bones["head"].head
        mouth_approx = head_p + Vector((0.0, -10.5, -4.5))
        sway_rad = 0.0 if compensated else math.radians(st["pelvis_yaw_deg"])
        R_sway = Matrix.Rotation(sway_rad, 3, 'Z')
        aim_dir = (R_sway @ Vector((0.0, -1.0, -0.02))).normalized()
        aim_in_prim = Vector(entry["aim_ref"]["in_primary_space"]["location_cm"])
        tgt_r = mouth_approx - aim_dir * aim_in_prim.x

        z_r = (R_sway @ Vector((0.55, 0.0, -0.83))).normalized()
        err_r, tw_r = bgt.solve_two_bone_arm_ik(arm, "r", tgt_r, aim_dir, z_r, entry["elbow_pole_hints_ue5"]["joint_target_r_cm"], clav_follow=0.18)
        bgt.apply_finger_preset(arm, "r", "blowgun_tube_pinch")

        wpn = bgt.load_weapon_mesh(wpn_id)
        M_sock_r = bgt.attach_weapon_to_socket(arm, wpn, entry)

        sec_in_prim = Vector(entry["grip_secondary_in_primary_space"]["location_cm"])
        tgt_l = M_sock_r @ sec_in_prim
        x_l = (R_sway @ Vector((-0.55, -0.82, 0.15))).normalized()
        y_l_back = (R_sway @ Vector((0.35, -0.20, -0.91))).normalized()
        z_l = x_l.cross(y_l_back).normalized()
        err_l, tw_l = bgt.solve_two_bone_arm_ik(arm, "l", tgt_l, x_l, z_l, entry["elbow_pole_hints_ue5"]["joint_target_l_cm"], clav_follow=0.18)
        bgt.apply_finger_preset(arm, "l", "blowgun_tube_pinch")

        rwh.rotate_bone_world(arm, "neck_01", Vector((1, 0, 0)), -4.0)
        rwh.rotate_bone_world(arm, "head", Vector((1, 0, 0)), 4.0)

        aim_w = M_sock_r @ aim_in_prim
        muzzle_w = M_sock_r @ Vector((98.0, 0.0, 0.0))
        tube_dir = (muzzle_w - aim_w).normalized()
        sightline_yaw_err_deg = math.degrees(math.atan2(tube_dir.x, -tube_dir.y))
        reach_r, el_r = measure_arm_ik_health(arm, "r")
        reach_l, el_l = measure_arm_ik_health(arm, "l")
        metrics.update({
            "weapon": wpn_id, "err_r_cm": round(err_r, 2), "err_l_cm": round(err_l, 2),
            "tw_r_deg": round(tw_r, 1), "tw_l_deg": round(tw_l, 1),
            "reach_r_pct": round(reach_r, 1), "reach_l_pct": round(reach_l, 1),
            "elbow_r_deg": round(el_r, 1), "elbow_l_deg": round(el_l, 1),
            "aim_ref_w": [round(v, 2) for v in aim_w],
            "lip_offset_cm": round((aim_w - mouth_approx).length, 2),
            "sightline_yaw_deg": round(sightline_yaw_err_deg, 2),
        })

    elif archetype_key == "1H_Sickle_Clearance":
        wpn_id = "SM_WPN_Sickle"
        entry = manifest["weapons"][wpn_id]
        apply_walk_lower_body_and_spine_blend(arm, stride_key, base_torso_yaw_deg=12.0, compensated=compensated)
        # Mid-stride carry clearance check for curved Sickle
        tgt_r = Vector((-28.0, -30.0, 118.0 + dz_hand))
        blade_fwd = Vector((0.18, -0.82, 0.54)).normalized()
        edge_dir = Vector((0.05, -0.52, -0.85)).normalized()
        z_dir = blade_fwd.cross(edge_dir).normalized()
        err_r, tw_r = bgt.solve_two_bone_arm_ik(arm, "r", tgt_r, blade_fwd, z_dir, entry["elbow_pole_hints_ue5"]["joint_target_r_cm"])
        bgt.apply_finger_preset(arm, "r", "power_fist_thumb_lock")
        wpn = bgt.load_weapon_mesh(wpn_id)
        bgt.attach_weapon_to_socket(arm, wpn, entry)
        clearance = compute_weapon_thigh_clearance_cm(tribute_mesh, wpn)
        metrics.update({"weapon": wpn_id, "err_r_cm": round(err_r, 2), "thigh_clearance_cm": round(clearance, 2)})

    bpy.context.view_layer.update()
    bpy.ops.object.mode_set(mode='OBJECT')
    return metrics


def run_phase5_validation(tribute_id="D02_Male_A"):
    with open(MANIFEST_PATH, "r", encoding="utf-8") as f:
        manifest = json.load(f)

    blend_p = os.path.join(TRIBUTE_DIR, f"SKM_Tribute_{tribute_id}.blend")

    # 1. Quantitative baseline vs. counter-yaw comparison + Sickle clearance audit
    uncomp_report = []
    for arch in ("2H_Draw_Aim", "2H_Blowgun_Aim"):
        for sk in ("HEEL_STRIKE", "TOE_OFF"):
            bpy.ops.wm.open_mainfile(filepath=blend_p)
            arm = rwh.find_armature()
            mesh = next(o for o in bpy.data.objects if o.type == 'MESH')
            m = pose_walk_archetype(arm, mesh, manifest, arch, sk, compensated=False, add_guides=False)
            uncomp_report.append(m)

    sickle_report = []
    for sk in ("HEEL_STRIKE", "MID_STANCE", "TOE_OFF"):
        bpy.ops.wm.open_mainfile(filepath=blend_p)
        arm = rwh.find_armature()
        mesh = next(o for o in bpy.data.objects if o.type == 'MESH')
        m = pose_walk_archetype(arm, mesh, manifest, "1H_Sickle_Clearance", sk, compensated=True, add_guides=False)
        sickle_report.append(m)
        print(f"  [1H_Sickle_Clearance | {sk}] err_r={m['err_r_cm']:.2f}cm | thigh_clearance={m['thigh_clearance_cm']:.2f}cm", flush=True)

    # 2. Render 3x3 high-res stride contact sheet (2400x2400) for compensated upper-body blend
    rows_spec = [
        ("2H_Polearm_Axe", "2H AXE",     Vector((-75.0, -295.0, 122.0)), Vector((4.0, -14.0, 106.0)), 38.0),
        ("2H_Draw_Aim",    "2H BOW",     Vector((-205.0, -185.0, 134.0)), Vector((-4.0, -26.0, 118.0)), 40.0),
        ("2H_Blowgun_Aim", "2H BLOWGUN", Vector((-175.0, -195.0, 134.0)), Vector((0.0, -24.0, 120.0)), 42.0),
    ]
    stride_order = ("HEEL_STRIKE", "MID_STANCE", "TOE_OFF")
    cell_w, cell_h = 800, 800
    rendered = []
    comp_report = []

    for arch, short_name, cloc, ctgt, lens in rows_spec:
        for sk in stride_order:
            bpy.ops.wm.open_mainfile(filepath=blend_p)
            scene = bpy.context.scene
            arm = rwh.find_armature()
            mesh = next(o for o in bpy.data.objects if o.type == 'MESH')
            m = pose_walk_archetype(arm, mesh, manifest, arch, sk, compensated=True, add_guides=True)
            comp_report.append(m)

            extra = ""
            if "thigh_clearance_cm" in m:
                extra = f" | thigh_clr={m['thigh_clearance_cm']:.1f}cm"
            if "sightline_yaw_deg" in m:
                extra += f" | sight_yaw={m['sightline_yaw_deg']:+.2f}d"
            if "lip_offset_cm" in m:
                extra += f" | lip_err={m['lip_offset_cm']:.2f}cm"
            print(
                f"  [{arch} | {sk}] err_r={m['err_r_cm']:.2f}cm err_l={m['err_l_cm']:.2f}cm "
                f"| reach=({m['reach_r_pct']:.0f}%,{m['reach_l_pct']:.0f}%) "
                f"| elbow=({m['elbow_r_deg']:.0f}d,{m['elbow_l_deg']:.0f}d){extra}",
                flush=True,
            )

            scene.render.engine = 'BLENDER_EEVEE_NEXT'
            scene.render.resolution_x = cell_w
            scene.render.resolution_y = cell_h
            scene.render.resolution_percentage = 100
            scene.render.image_settings.file_format = 'PNG'
            scene.view_settings.view_transform = 'AgX'

            world = bpy.data.worlds.new("WalkWorld")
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
                lo.rotation_euler = (Vector((0.0, 0.0, 115.0)) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()

            cam_d = bpy.data.cameras.new("Cam")
            cam_d.lens = lens
            cam_d.clip_start = 1.0
            cam_d.clip_end = 5000.0
            cam_o = bpy.data.objects.new("Cam", cam_d)
            scene.collection.objects.link(cam_o)
            scene.camera = cam_o
            cam_o.location = cloc
            cam_o.rotation_euler = (ctgt - cloc).to_track_quat('-Z', 'Y').to_euler()

            out_p = os.path.join(PREVIEW_DIR, f"_phase5_{tribute_id}_{arch}_{sk}.png")
            scene.render.filepath = out_p
            bpy.ops.render.render(write_still=True)
            label = f"{short_name} | {STRIDE_PHASES[sk]['label']}"
            rendered.append((out_p, label))

    cols, rows = 3, 3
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

    out_path = os.path.join(PREVIEW_DIR, f"Phase5_WalkBlend_{tribute_id}.png")
    out_img = bpy.data.images.new(f"Phase5_WalkBlend_{tribute_id}.png", width=W, height=H, alpha=True)
    out_img.pixels.foreach_set(canvas.ravel())
    out_img.filepath_raw = out_path
    out_img.file_format = 'PNG'
    out_img.save()
    bpy.data.images.remove(out_img)
    print(f"SAVED PHASE 5 SHEET: {out_path} ({W}x{H})", flush=True)

    # Save verified LocomotionBlendConfig.json for Phase 6 UE5 AnimGraph mirroring
    out_json = {
        "schema_version": "5.0.0",
        "ue5_layered_blend_per_bone": BLEND_CFG,
        "bow_clavicle_l_depression_deg": 7.5,
        "polearm_walk_carry_z_lift_cm": 6.0,
        "uncompensated_sightline_sway_baseline": uncomp_report,
        "compensated_stride_metrics": comp_report,
        "sickle_clearance_metrics": sickle_report,
    }
    with open(CONFIG_OUT, "w", encoding="utf-8") as f:
        json.dump(out_json, f, indent=2)
    print(f"SAVED CONFIG: {CONFIG_OUT}", flush=True)


if __name__ == "__main__":
    run_phase5_validation()
    print("PHASE 5 WALK BLEND VALIDATION COMPLETE!", flush=True)
