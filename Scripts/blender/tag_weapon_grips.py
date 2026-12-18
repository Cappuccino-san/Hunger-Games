"""Phase 2: Embed standardized weapon grip sockets (SOCKET_Grip_Primary, SOCKET_Grip_Secondary,
SOCKET_Aim_Ref) into all 15 SM_WPN_*.blend + SM_TRAP_Snare.blend files, re-export FBXs for UE 5.6,
and generate Content/Data/WeaponGripManifest.json as the single source of truth.

Key architectural conventions:
  1. Units: centimeters (1 Blender Unit = 1 cm, matching UE 5.6 1:1).
  2. Grip_Primary frame convention:
       +X = forward (blade tip / muzzle / arrow target direction)
       +Y = weapon edge / radial up (cutting edge or bow string plane normal)
       +Z = cross(X, Y) (up along bow/slingshot limbs, or blade flat normal)
  3. Blowgun ownership (Caveat #1):
       Attached to weapon_r (hand-anchored). Aim_Ref sits at the mouthpiece (-61.5, 0, 0) so
       UE5 Head/Spine Look-At IK brings the mouth to the mouthpiece without arm jitter.
  4. Mesh-space vs. bone-space separation (Caveat #2):
       Stores BOTH grip_primary (mesh-local + inverse attachment offset for weapon_r/weapon_l)
       AND grip_secondary_in_primary_space (M_primary^-1 * M_secondary) so UE5's ik_hand_gun
       virtual bone drives TwoBoneIK directly with zero runtime inverse-matrix math.
  5. Dynamic elbow pole hints (Caveat #3):
       Each entry specifies elbow_pole_hint_preset + pelvis/ribcage-space offset vectors for
       FTributeAnimIKTargets (JointTargetL / JointTargetR).

Usage:
  blender --background --python Scripts/blender/tag_weapon_grips.py
"""
import os
import json
import math
import bpy
from mathutils import Vector, Matrix, Euler

REPO = r"D:\SN850X\Home\Documents\Projects\Hunger-Games"
WPN_BLEND_DIR = os.path.join(REPO, "Tools", "BlenderSources", "Weapons")
WPN_FBX_DIR = os.path.join(REPO, "Content", "External", "BlenderWeapons")
MANIFEST_PATH = os.path.join(REPO, "Content", "Data", "WeaponGripManifest.json")

os.makedirs(os.path.dirname(MANIFEST_PATH), exist_ok=True)
os.makedirs(WPN_FBX_DIR, exist_ok=True)


# Per-archetype elbow pole hints in character pelvis/ribcage space (cm, UE5/Blender: +X right? Wait:
# in Blender T-pose: -X = character right, +X = character left, -Y = forward, +Z = up;
# in UE5 character space: +X = forward, +Y = right, +Z = up). We store UE5 character-space hints!
ELBOW_POLE_PRESETS_UE5 = {
    "neutral_ready": {
        "joint_target_r_cm": [-12.0,  38.0, -18.0],
        "joint_target_l_cm": [-12.0, -38.0, -18.0],
        "reference_space": "pelvis_ribcage_ue5_fwdX_rightY_upZ",
    },
    "low_tucked_polearm": {
        "joint_target_r_cm": [-18.0,  34.0, -28.0],
        "joint_target_l_cm": [  4.0, -32.0, -24.0],
        "reference_space": "pelvis_ribcage_ue5_fwdX_rightY_upZ",
    },
    "high_back_draw": {
        "joint_target_r_cm": [-32.0,  42.0,  22.0],  # High back draw elbow
        "joint_target_l_cm": [ 14.0, -36.0,  -6.0],  # Slightly dropped bow-arm elbow
        "reference_space": "pelvis_ribcage_ue5_fwdX_rightY_upZ",
    },
    "cheek_tucked_aim": {
        "joint_target_r_cm": [ -6.0,  36.0, -20.0],
        "joint_target_l_cm": [ 12.0, -28.0, -22.0],
        "reference_space": "pelvis_ribcage_ue5_fwdX_rightY_upZ",
    },
    "throw_windup": {
        "joint_target_r_cm": [-26.0,  46.0,  16.0],
        "joint_target_l_cm": [  8.0, -34.0, -14.0],
        "reference_space": "pelvis_ribcage_ue5_fwdX_rightY_upZ",
    },
}


# Curated, geometry-verified weapon specifications (measured directly from SM_WPN_*.blend meshes)
WEAPON_SPECS = {
    "SM_WPN_ArenaSword": {
        "display_name": "Arena Sword",
        "archetype": "1H_Blade_Blunt",
        "attach_socket": "weapon_r",
        "finger_preset": "power_fist_thumb_lock",
        "elbow_pole_preset": "neutral_ready",
        "grip_primary":   {"loc": (-6.0, 0.0, 0.0),  "rot_deg": (0.0, 0.0, 0.0)},
        "grip_secondary": None,
        "aim_ref":        {"loc": (68.43, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0), "role": "blade_tip"},
        "edge_case_note": None,
    },
    "SM_WPN_CombatKnife": {
        "display_name": "Combat Knife",
        "archetype": "1H_Blade_Blunt",
        "attach_socket": "weapon_r",
        "finger_preset": "power_fist_thumb_lock",
        "elbow_pole_preset": "neutral_ready",
        "grip_primary":   {"loc": (-5.5, 0.0, 0.0),  "rot_deg": (0.0, 0.0, 0.0)},
        "grip_secondary": None,
        "aim_ref":        {"loc": (22.71, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0), "role": "blade_tip"},
        "edge_case_note": None,
    },
    "SM_WPN_Machete": {
        "display_name": "Machete",
        "archetype": "1H_Blade_Blunt",
        "attach_socket": "weapon_r",
        "finger_preset": "power_fist_thumb_lock",
        "elbow_pole_preset": "neutral_ready",
        "grip_primary":   {"loc": (-6.5, 0.0, 0.0),  "rot_deg": (0.0, 0.0, 0.0)},
        "grip_secondary": None,
        "aim_ref":        {"loc": (52.95, 4.5, 0.0), "rot_deg": (0.0, 0.0, 0.0), "role": "blade_tip"},
        "edge_case_note": "Asymmetrical +Y curved cutting edge (Y=[-2.3, +7.33] cm); Grip_Primary locked to handle centerline (-6.5, 0, 0) with +Y facing the cutting edge.",
    },
    "SM_WPN_Hatchet": {
        "display_name": "Hatchet",
        "archetype": "1H_Blade_Blunt",
        "attach_socket": "weapon_r",
        "finger_preset": "power_fist_thumb_lock",
        "elbow_pole_preset": "neutral_ready",
        "grip_primary":   {"loc": (-11.0, 0.0, 0.35), "rot_deg": (0.0, 0.0, 0.0)},
        "grip_secondary": None,
        "aim_ref":        {"loc": (22.0, 10.17, 0.0), "rot_deg": (0.0, 0.0, 0.0), "role": "axe_bit_center"},
        "edge_case_note": "Asymmetrical +Y axe head (Y=[-2.6, +10.17] cm) with subtle ergonomic Z handle curve (Z=[-1.39, +2.21] cm); Grip_Primary centered on handle slice at Z=+0.35 cm with +Y facing the cutting bit.",
    },
    "SM_WPN_Sickle": {
        "display_name": "Sickle",
        "archetype": "1H_Blade_Blunt",
        "attach_socket": "weapon_r",
        "finger_preset": "power_fist_thumb_lock",
        "elbow_pole_preset": "neutral_ready",
        "grip_primary":   {"loc": (-11.5, 0.0, 0.0),  "rot_deg": (0.0, 0.0, 0.0)},
        "grip_secondary": None,
        "aim_ref":        {"loc": (24.0, 32.0, 0.0),  "rot_deg": (0.0, 0.0, 0.0), "role": "inner_hook_tip"},
        "edge_case_note": "Severe crescent curve in +X/+Y plane (Y up to +39.30 cm) skews naive bounding-box PCA by ~38 deg; isolated straight wooden handle slice (X=[-22, -2] cm) to lock Grip_Primary at (-11.5, 0, 0) with +Y facing the inner concave cutting edge.",
    },
    "SM_WPN_SpikedMace": {
        "display_name": "Spiked Mace",
        "archetype": "1H_Blade_Blunt",
        "attach_socket": "weapon_r",
        "finger_preset": "power_fist_thumb_lock",
        "elbow_pole_preset": "neutral_ready",
        "grip_primary":   {"loc": (-22.0, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0)},
        "grip_secondary": None,
        "aim_ref":        {"loc": (43.18, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0), "role": "mace_head_tip"},
        "edge_case_note": None,
    },
    "SM_WPN_BattleAxe": {
        "display_name": "Battle Axe",
        "archetype": "2H_Polearm_Axe",
        "attach_socket": "weapon_r",
        "finger_preset": "polearm_dual_wrap",
        "elbow_pole_preset": "low_tucked_polearm",
        "grip_primary":   {"loc": (-32.0, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0)},
        "grip_secondary": {"loc": (  8.0, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0)},
        "aim_ref":        {"loc": ( 59.5, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0), "role": "axe_head_tip"},
        "edge_case_note": None,
    },
    "SM_WPN_HuntingSpear": {
        "display_name": "Hunting Spear",
        "archetype": "2H_Polearm_Axe",
        "attach_socket": "weapon_r",
        "finger_preset": "polearm_dual_wrap",
        "elbow_pole_preset": "low_tucked_polearm",
        "grip_primary":   {"loc": (-35.0, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0)},
        "grip_secondary": {"loc": ( 18.0, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0)},
        "aim_ref":        {"loc": ( 91.92, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0), "role": "spear_tip"},
        "edge_case_note": None,
    },
    "SM_WPN_ImprovisedSpear": {
        "display_name": "Improvised Spear",
        "archetype": "2H_Polearm_Axe",
        "attach_socket": "weapon_r",
        "finger_preset": "polearm_dual_wrap",
        "elbow_pole_preset": "low_tucked_polearm",
        "grip_primary":   {"loc": (-28.0, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0)},
        "grip_secondary": {"loc": ( 20.0, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0)},
        "aim_ref":        {"loc": ( 89.89, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0), "role": "spear_tip"},
        "edge_case_note": None,
    },
    "SM_WPN_Trident": {
        "display_name": "Trident",
        "archetype": "2H_Polearm_Axe",
        "attach_socket": "weapon_r",
        "finger_preset": "polearm_dual_wrap",
        "elbow_pole_preset": "low_tucked_polearm",
        "grip_primary":   {"loc": (-32.0, 0.0, 0.0),  "rot_deg": (0.0, 0.0, 0.0)},
        "grip_secondary": {"loc": ( 18.0, 0.0, 0.0),  "rot_deg": (0.0, 0.0, 0.0)},
        "aim_ref":        {"loc": (100.0, 0.0, 0.0),  "rot_deg": (0.0, 0.0, 0.0), "role": "center_prong_tip"},
        "edge_case_note": "Prongs fan across Y=[-9.75, +9.75] cm; stick-grip alignment keeps palm wrapping the cylindrical shaft cleanly with prongs oriented in the horizontal/vertical plane per pose.",
    },
    "SM_WPN_RecurveBow": {
        "display_name": "Recurve Bow",
        "archetype": "2H_Draw_Aim",
        "attach_socket": "weapon_l",
        "finger_preset": "bow_cradle_draw_hook",
        "elbow_pole_preset": "high_back_draw",
        "grip_primary":   {"loc": ( 1.20, 0.0, -2.0), "rot_deg": (0.0, 0.0, 0.0)},
        "grip_secondary": {"loc": (-4.89, 0.0,  2.0), "rot_deg": (0.0, 0.0, 0.0)},
        "aim_ref":        {"loc": ( 3.60, 0.0,  4.0), "rot_deg": (0.0, 0.0, 0.0), "role": "arrow_rest_sight"},
        "draw_pull_offset_in_primary_cm": [-42.0, 0.0, 0.0],
        "edge_case_note": "Z-vertical mesh (Z=[-64.43, +64.43] cm) with riser belly facing +X and bowstring at X=-4.89 cm; attached to weapon_l (bow hand) with Grip_Secondary at rest string nock (-4.89, 0, 2.0) plus draw_pull_offset_in_primary_cm=[-42, 0, 0] for full draw.",
    },
    "SM_WPN_Slingshot": {
        "display_name": "Slingshot",
        "archetype": "2H_Draw_Aim",
        "attach_socket": "weapon_l",
        "finger_preset": "slingshot_fork_pinch",
        "elbow_pole_preset": "high_back_draw",
        "grip_primary":   {"loc": ( 0.00, 0.0, -4.5), "rot_deg": (0.0, 0.0, 0.0)},
        "grip_secondary": {"loc": (-2.80, 0.0,  9.5), "rot_deg": (0.0, 0.0, 0.0)},
        "aim_ref":        {"loc": ( 1.60, 0.0, 11.0), "rot_deg": (0.0, 0.0, 0.0), "role": "fork_sight_center"},
        "draw_pull_offset_in_primary_cm": [-24.0, 0.0, 0.0],
        "edge_case_note": "Z-vertical Y-fork (Z=[-9.0, +14.06] cm, fork spans Y=[-5.89, +5.89] cm, pouch hangs at X=-2.80 cm); attached to weapon_l with Grip_Primary centered on the vertical handle (Z=-4.5) and draw_pull_offset_in_primary_cm=[-24, 0, 0].",
    },
    "SM_WPN_Blowgun": {
        "display_name": "Blowgun",
        "archetype": "2H_Blowgun_Aim",
        "attach_socket": "weapon_r",
        "finger_preset": "blowgun_tube_pinch",
        "elbow_pole_preset": "cheek_tucked_aim",
        "grip_primary":   {"loc": (-38.0, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0)},
        "grip_secondary": {"loc": (-12.0, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0)},
        "aim_ref":        {"loc": (-61.5, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0), "role": "mouthpiece_lookat_target"},
        "muzzle_ref_cm":  [60.0, 0.0, 0.0],
        "edge_case_note": "Symmetrical 121.5 cm tube with front sight bead at +X (X=+50..+60, Z=+2.0) and mouthpiece at X=-61.5 cm; hand-anchored to weapon_r (never head/mouth) with Aim_Ref at mouthpiece (-61.5, 0, 0) for UE5 Head/Spine Look-At IK.",
    },
    "SM_WPN_ThrowingKnife": {
        "display_name": "Throwing Knife",
        "archetype": "1H_Throw_Trap",
        "attach_socket": "weapon_r",
        "finger_preset": "throw_pinch_grip",
        "elbow_pole_preset": "throw_windup",
        "grip_primary":   {"loc": (-5.0, 0.0, 0.0),  "rot_deg": (0.0, 0.0, 0.0)},
        "grip_secondary": None,
        "aim_ref":        {"loc": (13.44, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0), "role": "blade_tip"},
        "edge_case_note": None,
    },
    "SM_WPN_ImprovisedSling": {
        "display_name": "Improvised Sling",
        "archetype": "1H_Throw_Trap",
        "attach_socket": "weapon_r",
        "finger_preset": "sling_cord_loop",
        "elbow_pole_preset": "throw_windup",
        "grip_primary":   {"loc": (-33.5, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0)},
        "grip_secondary": {"loc": (  0.0, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0)},
        "aim_ref":        {"loc": (  4.9, 0.0, 0.0), "rot_deg": (0.0, 0.0, 0.0), "role": "pouch_release_center"},
        "is_flexible_cord": True,
        "edge_case_note": "Flexible cord + leather pouch mesh is mass-inverted relative to blades (pouch sits at X=[-5.0, +4.9] cm while finger-loop/release cords extend to X=-35.39 cm); Grip_Primary anchors the retention/release knot at (-33.5, 0, 0) and Grip_Secondary marks the load-hand pouch cradle at (0, 0, 0).",
    },
    "SM_TRAP_Snare": {
        "display_name": "Snare Trap",
        "archetype": "1H_Throw_Trap",
        "attach_socket": "weapon_r",
        "finger_preset": "trap_coil_carry",
        "elbow_pole_preset": "neutral_ready",
        "grip_primary":   {"loc": (0.0, -18.0, 4.0), "rot_deg": (0.0, 0.0, 0.0)},
        "grip_secondary": {"loc": (0.0,  18.0, 4.0), "rot_deg": (0.0, 0.0, 0.0)},
        "aim_ref":        {"loc": (0.0,   0.0, 14.0), "rot_deg": (0.0, 0.0, 0.0), "role": "snare_loop_center"},
        "edge_case_note": "Coiled ground trap (46x59x25 cm) rather than a shafted weapon; Grip_Primary/Secondary grip opposite rim edges for two-handed placement.",
    },
}


def make_mat(loc, rot_deg):
    eul = Euler([math.radians(a) for a in rot_deg], 'XYZ')
    return Matrix.Translation(Vector(loc)) @ eul.to_matrix().to_4x4()


def mat_to_dict(m):
    loc, rot_q, _ = m.decompose()
    eul = rot_q.to_euler('XYZ')
    # Blender right-handed (X, Y, Z) -> UE5 left-handed (X, -Y, Z)
    ue_loc = [round(loc.x, 3), round(-loc.y, 3), round(loc.z, 3)]
    ue_eul_deg = [round(-math.degrees(eul.x), 3), round(math.degrees(eul.y), 3), round(-math.degrees(eul.z), 3)]
    return {
        "location_cm": [round(loc.x, 3), round(loc.y, 3), round(loc.z, 3)],
        "rotation_euler_deg": [round(math.degrees(eul.x), 3), round(math.degrees(eul.y), 3), round(math.degrees(eul.z), 3)],
        "rotation_quat_xyzw": [round(rot_q.x, 5), round(rot_q.y, 5), round(rot_q.z, 5), round(rot_q.w, 5)],
        "ue5_location_cm": ue_loc,
        "ue5_rotation_euler_deg": ue_eul_deg,
    }


def add_socket_empty(parent_obj, name, loc, rot_deg, radius=3.5):
    emp = bpy.data.objects.new(name, None)
    emp.empty_display_type = 'ARROWS'
    emp.empty_display_size = radius
    bpy.context.scene.collection.objects.link(emp)
    emp.parent = parent_obj
    emp.location = Vector(loc)
    emp.rotation_mode = 'XYZ'
    emp.rotation_euler = Euler([math.radians(a) for a in rot_deg], 'XYZ')
    return emp


def process_weapon(wpn_id, spec):
    blend_p = os.path.join(WPN_BLEND_DIR, f"{wpn_id}.blend")
    fbx_out = os.path.join(WPN_FBX_DIR, f"{wpn_id}.fbx")
    if not os.path.exists(blend_p):
        print(f"MISSING: {blend_p}", flush=True)
        return None

    bpy.ops.wm.open_mainfile(filepath=blend_p)
    mesh_objs = [o for o in bpy.data.objects if o.type == 'MESH']
    if not mesh_objs:
        print(f"NO MESH: {blend_p}", flush=True)
        return None
    main_mesh = max(mesh_objs, key=lambda o: len(o.data.vertices))

    # Remove any prior SOCKET_* empties so re-runs are 100% idempotent
    for o in list(bpy.data.objects):
        if o.type == 'EMPTY' and o.name.startswith("SOCKET_"):
            bpy.data.objects.remove(o, do_unlink=True)

    # Measure verified bounding box
    vs = [o.matrix_world @ v.co for o in mesh_objs for v in o.data.vertices]
    bbox_min = [round(min(v.x for v in vs), 2), round(min(v.y for v in vs), 2), round(min(v.z for v in vs), 2)]
    bbox_max = [round(max(v.x for v in vs), 2), round(max(v.y for v in vs), 2), round(max(v.z for v in vs), 2)]

    # Build socket transforms
    m_prim = make_mat(spec["grip_primary"]["loc"], spec["grip_primary"]["rot_deg"])
    m_prim_inv = m_prim.inverted()
    m_aim = make_mat(spec["aim_ref"]["loc"], spec["aim_ref"]["rot_deg"])
    m_aim_in_prim = m_prim_inv @ m_aim

    # Embed UE5-compatible SOCKET_* empties parented to main_mesh
    sockets_created = []
    sockets_created.append(add_socket_empty(main_mesh, "SOCKET_Grip_Primary", spec["grip_primary"]["loc"], spec["grip_primary"]["rot_deg"], 4.0))

    sec_mesh_dict = None
    sec_in_prim_dict = None
    if spec["grip_secondary"] is not None:
        m_sec = make_mat(spec["grip_secondary"]["loc"], spec["grip_secondary"]["rot_deg"])
        m_sec_in_prim = m_prim_inv @ m_sec
        sec_mesh_dict = mat_to_dict(m_sec)
        sec_in_prim_dict = mat_to_dict(m_sec_in_prim)
        sockets_created.append(add_socket_empty(main_mesh, "SOCKET_Grip_Secondary", spec["grip_secondary"]["loc"], spec["grip_secondary"]["rot_deg"], 3.5))

    sockets_created.append(add_socket_empty(main_mesh, "SOCKET_Aim_Ref", spec["aim_ref"]["loc"], spec["aim_ref"]["rot_deg"], 3.0))

    # Save updated .blend
    bpy.ops.wm.save_as_mainfile(filepath=blend_p)

    # Export FBX including both MESH and SOCKET_* EMPTY objects (UE5 auto-imports SOCKET_* as StaticMesh Sockets!)
    bpy.ops.object.select_all(action='DESELECT')
    for o in mesh_objs + sockets_created:
        o.select_set(True)
    bpy.context.view_layer.objects.active = main_mesh
    bpy.ops.export_scene.fbx(
        filepath=fbx_out,
        use_selection=True,
        object_types={'MESH', 'EMPTY'},
        path_mode='COPY',
        embed_textures=True,
        mesh_smooth_type='FACE',
    )

    entry = {
        "display_name": spec["display_name"],
        "asset_id": wpn_id,
        "archetype": spec["archetype"],
        "attach_socket": spec["attach_socket"],
        "finger_preset": spec["finger_preset"],
        "elbow_pole_preset": spec["elbow_pole_preset"],
        "elbow_pole_hints_ue5": ELBOW_POLE_PRESETS_UE5[spec["elbow_pole_preset"]],
        "bounds_cm": {"min": bbox_min, "max": bbox_max},
        "grip_primary": mat_to_dict(m_prim),
        "grip_primary_attach_offset_inv": mat_to_dict(m_prim_inv),
        "grip_secondary_mesh_space": sec_mesh_dict,
        "grip_secondary_in_primary_space": sec_in_prim_dict,
        "aim_ref": {
            "role": spec["aim_ref"]["role"],
            "mesh_space": mat_to_dict(m_aim),
            "in_primary_space": mat_to_dict(m_aim_in_prim),
        },
        "sockets_embedded": [s.name for s in sockets_created],
    }
    if "draw_pull_offset_in_primary_cm" in spec:
        entry["draw_pull_offset_in_primary_cm"] = spec["draw_pull_offset_in_primary_cm"]
    if "muzzle_ref_cm" in spec:
        entry["muzzle_ref_cm"] = spec["muzzle_ref_cm"]
    if spec.get("is_flexible_cord"):
        entry["is_flexible_cord"] = True
    if spec.get("edge_case_note"):
        entry["edge_case_note"] = spec["edge_case_note"]

    print(
        f"TAGGED {wpn_id:24s} | arch={spec['archetype']:14s} | sock={spec['attach_socket']:8s} | "
        f"prim={spec['grip_primary']['loc']} | sec_in_prim={sec_in_prim_dict['location_cm'] if sec_in_prim_dict else None}",
        flush=True,
    )
    return entry


def main():
    manifest = {
        "schema_version": "2.0.0",
        "units": "cm",
        "coordinate_conventions": {
            "blender_mesh_space": "Right-handed (+X forward/tip, +Y edge/radial, +Z up/normal)",
            "ue5_socket_space": "Left-handed (+X forward/tip, -Y flipped from Blender +Y, +Z up); UE5 FBX importer converts SOCKET_* empties automatically",
            "ik_hand_gun_contract": "grip_secondary_in_primary_space = inverse(Grip_Primary) * Grip_Secondary; feed directly from UE5 ik_hand_gun virtual bone into TwoBoneIK",
            "twist_bone_contract_ue5": {
                "lowerarm_twist_01": "+0.50 * local-X roll of hand_{l/r}",
                "upperarm_twist_01": "-0.50 * local-X roll of upperarm_{l/r}, clamped +/-40 deg (XZY)",
            },
        },
        "weapons": {},
    }

    ok = 0
    for wpn_id, spec in WEAPON_SPECS.items():
        entry = process_weapon(wpn_id, spec)
        if entry is not None:
            manifest["weapons"][wpn_id] = entry
            ok += 1

    with open(MANIFEST_PATH, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)

    print(f"\nDONE: Tagged {ok}/{len(WEAPON_SPECS)} weapons/traps -> {MANIFEST_PATH}", flush=True)


if __name__ == "__main__":
    main()
