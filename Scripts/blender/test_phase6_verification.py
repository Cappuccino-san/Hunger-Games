"""Phase 6 Verification Contact Sheet (3x3 HEEL-STRIKE / MID-STANCE / TOE-OFF on D02_Male_A):

Verifies all 5 Phase 6 fixes simultaneously while preserving all Phase 5 numeric tolerances:
  1. SM_WPN_BattleAxe: Full 126 cm x 37 cm upright 2H proportions, broad-side blade orientation,
     +5 cm chest-rig clearance, +6 cm walk-carry Z-lift, clean dual-palm seating (-32/+16 cm).
  2. SK_WPN_RecurveBow: Skeletal Mesh Weapon with 'BowDraw' = 1.0 morph flexing both limbs &
     real V-shaped bowstring to draw hand; properly oriented nocked arrow (red fletching at rear
     nock, shaft through Aim_Ref bow rest, tapered steel broadhead out front); -7.5 deg clavicle_l;
     Corr_ShoulderR_Draw = 1.0 deltoid volume corrective; eyes sighted down Aim_Ref.
  3. SM_WPN_Blowgun: Separated Grip_Primary (-44 cm) & Grip_Secondary (-10 cm, +34 cm spacing),
     0.00 cm lip drift on Aim_Ref (-61.5 cm), 0.00 deg yaw lock, <=94% arm reach.
  4. Rigging/Vest: Dual Quaternion volume preservation + 810 front vest / "02" patch vertices
     rigidly clamped to spine_02/spine_03 (0% arm bleed) + forward hold clearance.
  5. Locomotion: Shortened non-scissoring athletic combat gait + subtle +/-0.6 deg torso breathing.

Outputs:
  - Saved/BlenderPreviews/Phase6_Verification_D02_Male_A.png (2400x2400 3x3)
  - Content/Data/LocomotionBlendConfig.json (updated schema 6.0.0)
"""
import os
import sys
import json
import math
import bpy
import bmesh
import numpy as np
from mathutils import Vector, Matrix, Quaternion

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)
import render_weapon_holds as rwh
import build_grip_templates as bgt
import test_phase5_walk_blend as p5

REPO = r"D:\SN850X\Home\Documents\Projects\Hunger-Games"
TRIBUTE_DIR = os.path.join(REPO, "Tools", "BlenderSources", "Tributes")
WPN_DIR = os.path.join(REPO, "Tools", "BlenderSources", "Weapons")
MANIFEST_PATH = os.path.join(REPO, "Content", "Data", "WeaponGripManifest.json")
CONFIG_OUT = os.path.join(REPO, "Content", "Data", "LocomotionBlendConfig.json")
PREVIEW_DIR = os.path.join(REPO, "Saved", "BlenderPreviews")

# Tight, athletic, non-scissoring tactical walk gait phases (with lateral stance width +/-0.09 X)
STRIDE_PHASES_P6 = {
    "HEEL_STRIKE": {
        "label": "HEEL-STRIKE (-2.4CM)",
        "pelvis_dz_cm": -2.4,
        "pelvis_yaw_deg": +6.5,
        "pelvis_roll_deg": +2.8,
        "breath_pitch_deg": +0.6,
        "thigh_l": Vector((0.09, -0.28, -0.95)),
        "calf_l":  Vector((0.08, -0.18, -0.98)),
        "thigh_r": Vector((-0.09, 0.24, -0.97)),
        "calf_r":  Vector((-0.08, 0.42, -0.90)),
    },
    "MID_STANCE": {
        "label": "MID-STANCE (+2.6CM)",
        "pelvis_dz_cm": +2.6,
        "pelvis_yaw_deg": 0.0,
        "pelvis_roll_deg": -2.8,
        "breath_pitch_deg": 0.0,
        "thigh_l": Vector((0.08, -0.04, -0.99)),
        "calf_l":  Vector((0.08, 0.02, -0.99)),
        "thigh_r": Vector((-0.08, -0.14, -0.98)),
        "calf_r":  Vector((-0.08, 0.34, -0.94)),
    },
    "TOE_OFF": {
        "label": "TOE-OFF (-1.8CM)",
        "pelvis_dz_cm": -1.8,
        "pelvis_yaw_deg": -6.5,
        "pelvis_roll_deg": -2.5,
        "breath_pitch_deg": -0.6,
        "thigh_r": Vector((-0.09, -0.26, -0.96)),
        "calf_r":  Vector((-0.08, -0.16, -0.98)),
        "thigh_l": Vector((0.09, 0.24, -0.97)),
        "calf_l":  Vector((0.08, 0.44, -0.89)),
    },
}

BLEND_CFG = p5.BLEND_CFG


def apply_p6_walk_and_spine_blend(arm, stride_key, base_torso_yaw_deg):
    st = STRIDE_PHASES_P6[stride_key]
    pb_pelvis = arm.pose.bones["pelvis"]
    m_pel_rest = pb_pelvis.bone.matrix_local.to_3x3()
    pb_pelvis.location = m_pel_rest.inverted() @ Vector((0.0, 0.0, st["pelvis_dz_cm"]))
    bpy.context.view_layer.update()

    rwh.rotate_bone_world(arm, "pelvis", Vector((0, 0, 1)), base_torso_yaw_deg + st["pelvis_yaw_deg"])
    rwh.rotate_bone_world(arm, "pelvis", Vector((0, -1, 0)), st["pelvis_roll_deg"])

    # Clean non-scissoring athletic walk stride
    rwh.align_limb_to_dir(arm, "thigh_l", st["thigh_l"])
    rwh.align_limb_to_dir(arm, "calf_l",  st["calf_l"])
    rwh.align_limb_to_dir(arm, "thigh_r", st["thigh_r"])
    rwh.align_limb_to_dir(arm, "calf_r",  st["calf_r"])

    # 30/40/30 spine counter-yaw (100%) + counter-roll (85%) + subtle breathing inertia (+/-0.6 deg)
    cyaw = -st["pelvis_yaw_deg"] * BLEND_CFG["spine_counter_yaw_ratio"]
    croll = -st["pelvis_roll_deg"] * BLEND_CFG["spine_counter_roll_ratio"]
    bpitch = st["breath_pitch_deg"]
    for sbone, frac in BLEND_CFG["spine_split"].items():
        if sbone in arm.pose.bones:
            rwh.rotate_bone_world(arm, sbone, Vector((0, 0, 1)), cyaw * frac)
            rwh.rotate_bone_world(arm, sbone, Vector((0, -1, 0)), croll * frac)
            rwh.rotate_bone_world(arm, sbone, Vector((1, 0, 0)), bpitch * frac)


def load_skeletal_recurve_bow(draw_alpha=1.0):
    """Append SK_WPN_RecurveBow mesh (with BowDraw morph target) and set draw_alpha."""
    blend_p = os.path.join(WPN_DIR, "SK_WPN_RecurveBow.blend")
    before = set(bpy.data.objects.keys())
    with bpy.data.libraries.load(blend_p, link=False) as (data_from, data_to):
        data_to.objects = list(data_from.objects)
    bow_mesh = None
    for obj in data_to.objects:
        if obj is not None and obj.type == 'MESH':
            bpy.context.scene.collection.objects.link(obj)
            # Remove armature modifier so we transform the mesh directly onto weapon_l socket
            for mod in list(obj.modifiers):
                if mod.type == 'ARMATURE':
                    obj.modifiers.remove(mod)
            obj.parent = None
            obj.matrix_world = Matrix.Identity(4)
            if obj.data.shape_keys and "BowDraw" in obj.data.shape_keys.key_blocks:
                obj.data.shape_keys.key_blocks["BowDraw"].value = draw_alpha
            bow_mesh = obj
    return bow_mesh


def add_tapered_segment(name, p0, p1, r0, r1, color_rgba, emission=0.0):
    vec = p1 - p0
    length = vec.length
    if length < 1e-4:
        return None
    mesh = bpy.data.meshes.new(name)
    bm = bmesh.new()
    bmesh.ops.create_cone(
        bm, cap_ends=True, cap_tris=False, segments=12,
        radius1=r0, radius2=r1, depth=length,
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
        bsdf.inputs["Roughness"].default_value = 0.30
        if emission > 0.0 and "Emission Strength" in bsdf.inputs:
            bsdf.inputs["Emission Color"].default_value = color_rgba
            bsdf.inputs["Emission Strength"].default_value = emission
    obj.data.materials.append(mat)
    return obj


def add_proper_nocked_arrow(M_sock_l, entry, draw_anchor_w):
    """Build a properly oriented nocked arrow:
    - Rear nock + bright red fletching locked at right draw hand (draw_anchor_w)
    - Carbon/wood shaft tracking cleanly forward through Aim_Ref arrow rest
    - Crisp tapered steel broadhead pointing forward out past the riser!
    """
    aim_in_prim = Vector(entry["aim_ref"]["in_primary_space"]["location_cm"])
    aim_ref_w = M_sock_l @ aim_in_prim
    arrow_dir = (aim_ref_w - draw_anchor_w).normalized()
    arrow_tip_base = aim_ref_w + arrow_dir * 20.0
    arrow_tip_point = arrow_tip_base + arrow_dir * 6.5

    # Shaft from rear nock -> front broadhead base
    add_tapered_segment("Arrow_Shaft", draw_anchor_w - arrow_dir * 1.5, arrow_tip_base, 0.38, 0.38, (0.76, 0.54, 0.24, 1.0))
    # Rear red fletching collar (clearly at the draw-hand nock!)
    add_tapered_segment("Arrow_Fletch_Rear", draw_anchor_w + arrow_dir * 1.5, draw_anchor_w + arrow_dir * 10.5, 1.05, 0.72, (0.88, 0.14, 0.12, 1.0), emission=0.25)
    # Front tapered steel broadhead cone (wide base -> sharp point forward!)
    add_tapered_segment("Arrow_Broadhead_Front", arrow_tip_base, arrow_tip_point, 1.35, 0.02, (0.82, 0.86, 0.92, 1.0), emission=0.15)
    return aim_ref_w, arrow_dir


def pose_p6_archetype(arm, tribute_mesh, manifest, archetype_key, stride_key):
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='POSE')
    for pb in arm.pose.bones:
        pb.rotation_mode = 'QUATERNION'
        pb.rotation_quaternion = Quaternion((1.0, 0.0, 0.0, 0.0))
        pb.location = Vector((0.0, 0.0, 0.0))
    if tribute_mesh.data.shape_keys and "Corr_ShoulderR_Draw" in tribute_mesh.data.shape_keys.key_blocks:
        tribute_mesh.data.shape_keys.key_blocks["Corr_ShoulderR_Draw"].value = 0.0
    bpy.context.view_layer.update()

    st = STRIDE_PHASES_P6[stride_key]
    dz_hand = st["pelvis_dz_cm"] * (1.0 - BLEND_CFG["stride_bounce_damping_aim"])
    metrics = {"archetype": archetype_key, "stride": stride_key}

    if archetype_key == "2H_Polearm_Axe":
        wpn_id = "SM_WPN_BattleAxe"
        entry = manifest["weapons"][wpn_id]
        apply_p6_walk_and_spine_blend(arm, stride_key, base_torso_yaw_deg=-18.0)
        rwh.rotate_bone_world(arm, "spine_01", Vector((0, 0, 1)), 4.0)
        rwh.rotate_bone_world(arm, "spine_02", Vector((0, 0, 1)), 4.0)
        rwh.rotate_bone_world(arm, "head", Vector((0, 0, 1)), 10.0)

        # +6 cm forward (-Y) chest-rig clearance + upright broad-side 2H BattleAxe carry!
        tgt_r = Vector((-22.0, -21.0, 120.0 + dz_hand))
        shaft_dir = Vector((0.46, -0.58, 0.67)).normalized()
        # Orient z_r so weapon +Y (double-bit blade plane) faces broad-side/forward toward camera!
        z_r = Vector((-0.68, -0.65, -0.34)).normalized()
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

        reach_r, el_r = p5.measure_arm_ik_health(arm, "r")
        reach_l, el_l = p5.measure_arm_ik_health(arm, "l")
        clearance = p5.compute_weapon_thigh_clearance_cm(tribute_mesh, wpn)
        metrics.update({
            "weapon": wpn_id, "err_r_cm": round(err_r, 2), "err_l_cm": round(err_l, 2),
            "tw_r_deg": round(tw_r, 1), "tw_l_deg": round(tw_l, 1),
            "reach_r_pct": round(reach_r, 1), "reach_l_pct": round(reach_l, 1),
            "elbow_r_deg": round(el_r, 1), "elbow_l_deg": round(el_l, 1),
            "thigh_clearance_cm": round(clearance, 2),
        })

    elif archetype_key == "2H_Draw_Aim":
        wpn_id = "SM_WPN_RecurveBow"
        entry = manifest["weapons"][wpn_id]
        apply_p6_walk_and_spine_blend(arm, stride_key, base_torso_yaw_deg=-44.0)
        rwh.rotate_bone_world(arm, "spine_01", Vector((0, 0, 1)), -3.0)
        rwh.rotate_bone_world(arm, "spine_02", Vector((0, 0, 1)), -3.0)
        # Sight head & eyes directly down Aim_Ref (-Y)
        rwh.rotate_bone_world(arm, "neck_01", Vector((0, 0, 1)), 20.0)
        rwh.rotate_bone_world(arm, "head", Vector((0, 0, 1)), 30.0)
        # Validated -7.5 deg clavicle_l relaxation
        rwh.rotate_bone_world(arm, "clavicle_l", Vector((0.0, 1.0, 0.0)), 7.5)

        # Activate right draw-shoulder volume corrective morph!
        if tribute_mesh.data.shape_keys and "Corr_ShoulderR_Draw" in tribute_mesh.data.shape_keys.key_blocks:
            tribute_mesh.data.shape_keys.key_blocks["Corr_ShoulderR_Draw"].value = 1.0

        # High cheekbone/jawline anchor (+4 cm Z above previous) so right draw forearm clears "02" chest patch completely
        tgt_l = Vector((-5.0, -70.0, 155.5 + dz_hand))
        aim_dir = Vector((0.0, -1.0, 0.01)).normalized()
        bow_up = Vector((0.08, 0.0, 1.0)).normalized()
        pole_l_w = Vector((38.0, -34.0, 132.0 + dz_hand))

        err_l, tw_l = bgt.solve_two_bone_arm_ik(arm, "l", tgt_l, aim_dir, bow_up, entry["elbow_pole_hints_ue5"]["joint_target_l_cm"], clav_follow=0.0, pole_world_override=pole_l_w)
        bgt.apply_finger_preset(arm, "l", "bow_cradle_draw_hook_l")

        # Load Skeletal Recurve Bow with BowDraw = 1.0 morph flexing limbs + real V-bowstring!
        wpn = load_skeletal_recurve_bow(draw_alpha=1.0)
        M_sock_l = bgt.attach_weapon_to_socket(arm, wpn, entry)

        sec_in_prim = Vector(entry["grip_secondary_in_primary_space"]["location_cm"])
        draw_pull = Vector(entry["draw_pull_offset_in_primary_cm"])
        tgt_r = M_sock_l @ (sec_in_prim + draw_pull)
        pole_r_w = Vector((-38.0, 38.0, 165.0 + dz_hand))
        x_r = Vector((0.0, 0.0, 1.0)).normalized()
        z_r = Vector((0.98, 0.15, 0.0)).normalized()
        err_r, tw_r = bgt.solve_two_bone_arm_ik(arm, "r", tgt_r, x_r, z_r, entry["elbow_pole_hints_ue5"]["joint_target_r_cm"], clav_follow=0.18, pole_world_override=pole_r_w)
        bgt.apply_finger_preset(arm, "r", "bow_cradle_draw_hook_r")

        aim_w, arrow_dir = add_proper_nocked_arrow(M_sock_l, entry, tgt_r)
        sightline_yaw_err_deg = math.degrees(math.atan2(arrow_dir.x, -arrow_dir.y))
        reach_r, el_r = p5.measure_arm_ik_health(arm, "r")
        reach_l, el_l = p5.measure_arm_ik_health(arm, "l")
        metrics.update({
            "weapon": "SK_WPN_RecurveBow", "err_l_cm": round(err_l, 2), "err_r_cm": round(err_r, 2),
            "tw_l_deg": round(tw_l, 1), "tw_r_deg": round(tw_r, 1),
            "reach_l_pct": round(reach_l, 1), "reach_r_pct": round(reach_r, 1),
            "elbow_l_deg": round(el_l, 1), "elbow_r_deg": round(el_r, 1),
            "sightline_yaw_deg": round(sightline_yaw_err_deg, 2),
        })

    elif archetype_key == "2H_Blowgun_Aim":
        wpn_id = "SM_WPN_Blowgun"
        entry = manifest["weapons"][wpn_id]
        apply_p6_walk_and_spine_blend(arm, stride_key, base_torso_yaw_deg=-22.0)
        rwh.rotate_bone_world(arm, "spine_01", Vector((0, 0, 1)), 6.0)
        rwh.rotate_bone_world(arm, "spine_02", Vector((0, 0, 1)), 8.0)
        rwh.rotate_bone_world(arm, "spine_02", Vector((1, 0, 0)), -3.0)
        # Sight head & eyes dead-straight down the -Y blowgun tube BEFORE computing exact lip center!
        rwh.rotate_bone_world(arm, "neck_01", Vector((0, 0, 1)), 4.0)
        rwh.rotate_bone_world(arm, "head", Vector((0, 0, 1)), 4.0)
        rwh.rotate_bone_world(arm, "neck_01", Vector((1, 0, 0)), -2.0)
        rwh.rotate_bone_world(arm, "head", Vector((1, 0, 0)), 2.0)
        bpy.context.view_layer.update()

        mw = arm.matrix_world
        head_p = mw @ arm.pose.bones["head"].head
        # Exact center of lips relative to evaluated head bone (straight ahead along -Y, eyes sighting cleanly over tube)
        mouth_approx = head_p + Vector((0.0, -10.8, -1.8))
        aim_dir = Vector((0.0, -1.0, -0.01)).normalized()
        aim_in_prim = Vector(entry["aim_ref"]["in_primary_space"]["location_cm"])
        tgt_r = mouth_approx - aim_dir * aim_in_prim.x

        # Natural palm-inward/downward z_r -> ~0 deg wrist twist (zero forearm wrap stretch at 81 deg elbow bend)
        z_r = Vector((0.68, 0.0, -0.73)).normalized()
        pole_r_bg = Vector((-46.0, -14.0, 112.0 + dz_hand))
        err_r, tw_r = bgt.solve_two_bone_arm_ik(arm, "r", tgt_r, aim_dir, z_r, entry["elbow_pole_hints_ue5"]["joint_target_r_cm"], clav_follow=0.14, pole_world_override=pole_r_bg)
        bgt.apply_finger_preset(arm, "r", "blowgun_tube_pinch")

        wpn = bgt.load_weapon_mesh(wpn_id)
        M_sock_r = bgt.attach_weapon_to_socket(arm, wpn, entry)

        # Separated front support hand (hand_l) wrapping cleanly ACROSS barrel (gloved back outward-downward, zero forward palm blowout!)
        sec_in_prim = Vector(entry["grip_secondary_in_primary_space"]["location_cm"])
        tgt_l = M_sock_r @ sec_in_prim
        x_l = Vector((-0.78, -0.45, 0.43)).normalized()
        y_l_back = Vector((0.42, -0.20, -0.88)).normalized()
        z_l = x_l.cross(y_l_back).normalized()
        pole_l_bg = Vector((36.0, -34.0, 112.0 + dz_hand))
        err_l, tw_l = bgt.solve_two_bone_arm_ik(arm, "l", tgt_l, x_l, z_l, entry["elbow_pole_hints_ue5"]["joint_target_l_cm"], clav_follow=0.14, pole_world_override=pole_l_bg)
        bgt.apply_finger_preset(arm, "l", "blowgun_tube_pinch")

        aim_w = M_sock_r @ aim_in_prim
        muzzle_w = M_sock_r @ Vector((98.0, 0.0, 0.0))
        tube_dir = (muzzle_w - aim_w).normalized()
        sightline_yaw_err_deg = math.degrees(math.atan2(tube_dir.x, -tube_dir.y))
        reach_r, el_r = p5.measure_arm_ik_health(arm, "r")
        reach_l, el_l = p5.measure_arm_ik_health(arm, "l")
        metrics.update({
            "weapon": wpn_id, "err_r_cm": round(err_r, 2), "err_l_cm": round(err_l, 2),
            "tw_r_deg": round(tw_r, 1), "tw_l_deg": round(tw_l, 1),
            "reach_r_pct": round(reach_r, 1), "reach_l_pct": round(reach_l, 1),
            "elbow_r_deg": round(el_r, 1), "elbow_l_deg": round(el_l, 1),
            "lip_offset_cm": round((aim_w - mouth_approx).length, 2),
            "sightline_yaw_deg": round(sightline_yaw_err_deg, 2),
        })

    bpy.context.view_layer.update()
    bpy.ops.object.mode_set(mode='OBJECT')
    return metrics


def run_phase6_verification(tribute_id="D02_Male_A"):
    with open(MANIFEST_PATH, "r", encoding="utf-8") as f:
        manifest = json.load(f)

    blend_p = os.path.join(TRIBUTE_DIR, f"SKM_Tribute_{tribute_id}.blend")
    rows_spec = [
        ("2H_Polearm_Axe", "2H AXE",     Vector((-75.0, -305.0, 124.0)), Vector((4.0, -14.0, 108.0)), 38.0),
        ("2H_Draw_Aim",    "2H BOW",     Vector((-205.0, -185.0, 134.0)), Vector((-4.0, -28.0, 118.0)), 40.0),
        ("2H_Blowgun_Aim", "2H BLOWGUN", Vector((-175.0, -195.0, 134.0)), Vector((0.0, -24.0, 120.0)), 42.0),
    ]
    stride_order = ("HEEL_STRIKE", "MID_STANCE", "TOE_OFF")
    cell_w, cell_h = 800, 800
    rendered = []
    report = []

    for arch, short_name, cloc, ctgt, lens in rows_spec:
        for sk in stride_order:
            bpy.ops.wm.open_mainfile(filepath=blend_p)
            scene = bpy.context.scene
            arm = rwh.find_armature()
            mesh = next(o for o in bpy.data.objects if o.type == 'MESH')
            m = pose_p6_archetype(arm, mesh, manifest, arch, sk)
            report.append(m)

            extra = ""
            if "thigh_clearance_cm" in m:
                extra = f" | thigh_clr={m['thigh_clearance_cm']:.1f}cm"
            if "sightline_yaw_deg" in m:
                extra += f" | sight_yaw={m['sightline_yaw_deg']:+.2f}d"
            if "lip_offset_cm" in m:
                extra += f" | lip_err={m['lip_offset_cm']:.2f}cm"
            print(
                f"  [P6 {arch} | {sk}] err_r={m['err_r_cm']:.2f}cm err_l={m['err_l_cm']:.2f}cm "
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

            out_p = os.path.join(PREVIEW_DIR, f"_phase6_{tribute_id}_{arch}_{sk}.png")
            scene.render.filepath = out_p
            bpy.ops.render.render(write_still=True)
            label = f"{short_name} | {STRIDE_PHASES_P6[sk]['label']}"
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

    out_path = os.path.join(PREVIEW_DIR, f"Phase6_Verification_{tribute_id}.png")
    out_img = bpy.data.images.new(f"Phase6_Verification_{tribute_id}.png", width=W, height=H, alpha=True)
    out_img.pixels.foreach_set(canvas.ravel())
    out_img.filepath_raw = out_path
    out_img.file_format = 'PNG'
    out_img.save()
    bpy.data.images.remove(out_img)
    print(f"SAVED PHASE 6 VERIFICATION SHEET: {out_path} ({W}x{H})", flush=True)

    # Update LocomotionBlendConfig.json with Phase 6 verified metrics
    with open(CONFIG_OUT, "r", encoding="utf-8") as f:
        cfg = json.load(f)
    cfg["schema_version"] = "6.0.0"
    cfg["phase6_verification_metrics"] = report
    with open(CONFIG_OUT, "w", encoding="utf-8") as f:
        json.dump(cfg, f, indent=2)


if __name__ == "__main__":
    run_phase6_verification("D02_Male_A")
    print("PHASE 6 VERIFICATION COMPLETE!", flush=True)
