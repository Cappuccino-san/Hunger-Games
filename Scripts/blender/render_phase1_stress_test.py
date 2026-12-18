"""Phase 1 Hard-Stop Gate: 4-Panel High-Res (1800x1920) Deformation Stress Test.

Tests pure Linear Blend Skinning (use_deform_preserve_volume = False, matching UE 5.6 1:1)
driven by the live COPY_ROTATION twist-bone constraints baked into the armature by
fix_d01_d04_rigs.py (no manual twist overrides):
  - upperarm_twist_01_l/r: -50% counter-twist of upperarm local-X roll (XZY, clamped +/-40 deg)
  - lowerarm_twist_01_l/r: +50% of hand local-X pronation/supination roll
"""
import os
import sys
import math
import bpy
import numpy as np
from mathutils import Vector, Matrix, Quaternion

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import render_weapon_holds as rwh

REPO = r"D:\SN850X\Home\Documents\Projects\Hunger-Games"
TRIBUTE_DIR = os.path.join(REPO, "Tools", "BlenderSources", "Tributes")
PREVIEW_DIR = os.path.join(REPO, "Saved", "BlenderPreviews")


def apply_local_x_roll(arm, bone_name, deg):
    """Apply pure local-X axial roll (pronation/supination) to a bone so live twist constraints drive the forearm."""
    pb = arm.pose.bones.get(bone_name)
    if not pb or abs(deg) < 1e-3:
        return
    q_roll = Quaternion(Vector((1.0, 0.0, 0.0)), math.radians(deg))
    pb.rotation_mode = 'QUATERNION'
    pb.rotation_quaternion = pb.rotation_quaternion @ q_roll
    bpy.context.view_layer.update()


def apply_clavicle_follow(arm, side, elev_deg=0.0, protract_deg=0.0):
    """Apply anatomical clavicle follow-through (elevation + forward protraction)."""
    elev_axis = Vector((0.0, 1.0, 0.0)) if side == "r" else Vector((0.0, -1.0, 0.0))
    prot_axis = Vector((0.0, 0.0, 1.0)) if side == "r" else Vector((0.0, 0.0, -1.0))
    rwh.rotate_bone_world(arm, f"clavicle_{side}", elev_axis, elev_deg)
    rwh.rotate_bone_world(arm, f"clavicle_{side}", prot_axis, protract_deg)


def pose_stress_test(arm, mode):
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='POSE')
    for pb in arm.pose.bones:
        pb.rotation_mode = 'QUATERNION'
        pb.rotation_quaternion = Quaternion((1.0, 0.0, 0.0, 0.0))
        pb.location = Vector((0.0, 0.0, 0.0))
    bpy.context.view_layer.update()

    if mode == "tpose":
        pass

    elif mode == "overhead":
        # Arms raised +105 deg overhead with 30% clavicle elevation.
        # upperarm_twist_01_l/r automatically counter-twists via live COPY_ROTATION constraint.
        apply_clavicle_follow(arm, "r", elev_deg=26.0, protract_deg=6.0)
        apply_clavicle_follow(arm, "l", elev_deg=26.0, protract_deg=6.0)
        rwh.align_limb_to_dir(arm, "upperarm_r", Vector((-0.55, -0.18, 0.82)), Vector((0.65, -0.55, 0.52)))
        rwh.align_limb_to_dir(arm, "lowerarm_r", Vector((-0.28, -0.22, 0.93)), Vector((0.85, -0.45, 0.25)))
        rwh.align_limb_to_dir(arm, "hand_r",     Vector((-0.24, -0.22, 0.94)), Vector((0.85, -0.45, 0.25)))
        rwh.align_limb_to_dir(arm, "upperarm_l", Vector((0.55, -0.18, 0.82)),  Vector((-0.65, -0.55, 0.52)))
        rwh.align_limb_to_dir(arm, "lowerarm_l", Vector((0.28, -0.22, 0.93)),  Vector((-0.85, -0.45, 0.25)))
        rwh.align_limb_to_dir(arm, "hand_l",     Vector((0.24, -0.22, 0.94)),  Vector((-0.85, -0.45, 0.25)))
        rwh.curl_hand_fingers(arm, "r", 0.35)
        rwh.curl_hand_fingers(arm, "l", 0.35)

    elif mode == "crossed_pronate":
        # Deep 105 deg elbow fold across chest + 90 deg pure local-X wrist pronation.
        # lowerarm_twist_01_l/r automatically takes +50% (+45 deg) via live COPY_ROTATION constraint!
        apply_clavicle_follow(arm, "r", elev_deg=6.0, protract_deg=14.0)
        apply_clavicle_follow(arm, "l", elev_deg=6.0, protract_deg=14.0)
        rwh.align_limb_to_dir(arm, "upperarm_r", Vector((-0.34, -0.55, -0.76)), Vector((0.70, 0.20, 0.68)))
        rwh.align_limb_to_dir(arm, "lowerarm_r", Vector((0.76, -0.52, 0.38)),   Vector((0.25, 0.65, 0.72)))
        rwh.align_limb_to_dir(arm, "upperarm_l", Vector((0.34, -0.55, -0.76)),  Vector((-0.70, 0.20, 0.68)))
        rwh.align_limb_to_dir(arm, "lowerarm_l", Vector((-0.76, -0.52, 0.38)),  Vector((-0.25, 0.65, 0.72)))
        # Keep hand aligned to lowerarm rest pose, then apply pure +/-90 deg local-X pronation
        apply_local_x_roll(arm, "hand_r", -90.0)
        apply_local_x_roll(arm, "hand_l", 90.0)
        rwh.curl_hand_fingers(arm, "r", 0.95)
        rwh.curl_hand_fingers(arm, "l", 0.95)

    elif mode == "walk_supinate":
        # Mid-walk counter-rotation + arm swing + 90 deg pure local-X forearm supination (palm-up carry test!)
        rwh.rotate_bone_world(arm, "pelvis", Vector((0, 0, 1)), 12.0)
        rwh.rotate_bone_world(arm, "spine_01", Vector((0, 0, 1)), -8.0)
        rwh.rotate_bone_world(arm, "spine_02", Vector((0, 0, 1)), -10.0)
        rwh.rotate_bone_world(arm, "spine_03", Vector((0, 0, 1)), -8.0)
        rwh.rotate_bone_world(arm, "head", Vector((0, 0, 1)), 14.0)
        rwh.align_limb_to_dir(arm, "thigh_l", Vector((0.04, -0.38, -0.92)))
        rwh.align_limb_to_dir(arm, "calf_l",  Vector((0.02, -0.10, -0.99)))
        rwh.align_limb_to_dir(arm, "thigh_r", Vector((-0.04, 0.32, -0.95)))
        rwh.align_limb_to_dir(arm, "calf_r",  Vector((-0.02, 0.52, -0.85)))
        apply_clavicle_follow(arm, "r", elev_deg=4.0, protract_deg=12.0)
        apply_clavicle_follow(arm, "l", elev_deg=-2.0, protract_deg=-8.0)
        rwh.align_limb_to_dir(arm, "upperarm_r", Vector((-0.18, -0.45, -0.87)), Vector((0.92, -0.25, 0.30)))
        rwh.align_limb_to_dir(arm, "lowerarm_r", Vector((0.06, -0.94, 0.33)),   Vector((0.92, -0.15, 0.36)))
        apply_local_x_roll(arm, "hand_r", 90.0)
        rwh.align_limb_to_dir(arm, "upperarm_l", Vector((0.18, 0.42, -0.89)), Vector((-0.95, 0.15, -0.25)))
        rwh.align_limb_to_dir(arm, "lowerarm_l", Vector((0.08, -0.22, -0.97)), Vector((-0.95, 0.15, -0.25)))
        rwh.curl_hand_fingers(arm, "r", 0.90)
        rwh.curl_hand_fingers(arm, "l", 0.40)

    bpy.context.view_layer.update()
    # Log evaluated twist bone local X roll to verify live constraints
    deps = bpy.context.evaluated_depsgraph_get()
    arm_ev = arm.evaluated_get(deps)
    def eval_x_deg(bname):
        pb = arm_ev.pose.bones.get(bname)
        if not pb or not pb.parent:
            return 0.0
        rel = pb.parent.matrix.inverted() @ pb.matrix
        rest_rel = pb.bone.parent.matrix_local.inverted() @ pb.bone.matrix_local
        delta = rest_rel.inverted() @ rel
        return math.degrees(delta.to_euler('XYZ').x)
    print(
        f"  [{mode:15s}] eval local-X deg | "
        f"ua_tw_r={eval_x_deg('upperarm_twist_01_r'):+5.1f} la_tw_r={eval_x_deg('lowerarm_twist_01_r'):+5.1f} hand_r={eval_x_deg('hand_r'):+5.1f} | "
        f"ua_tw_l={eval_x_deg('upperarm_twist_01_l'):+5.1f} la_tw_l={eval_x_deg('lowerarm_twist_01_l'):+5.1f} hand_l={eval_x_deg('hand_l'):+5.1f}",
        flush=True,
    )
    bpy.ops.object.mode_set(mode='OBJECT')


def render_stress_sheet(tribute_id, out_filename):
    cell_w, cell_h = 900, 960
    panels = [
        ("tpose",           f"{tribute_id.replace('_', ' ')} | 1. T-POSE REST (LBS)",            Vector((0.0, -310.0, 128.0)), Vector((0.0, 0.0, 118.0)), 44.0),
        ("overhead",        f"{tribute_id.replace('_', ' ')} | 2. OVERHEAD + CLAVICLE 30%",      Vector((0.0, -250.0, 148.0)), Vector((0.0, 0.0, 148.0)), 42.0),
        ("crossed_pronate", f"{tribute_id.replace('_', ' ')} | 3. ELBOW FOLD + WRIST PRONATE",   Vector((-35.0, -205.0, 138.0)), Vector((0.0, -15.0, 134.0)), 48.0),
        ("walk_supinate",   f"{tribute_id.replace('_', ' ')} | 4. WALK SWING + WRIST SUPINATE",  Vector((-85.0, -270.0, 124.0)), Vector((0.0, -8.0, 114.0)), 44.0),
    ]
    blend_p = os.path.join(TRIBUTE_DIR, f"SKM_Tribute_{tribute_id}.blend")
    rendered = []

    for mode, label, cloc, ctgt, lens in panels:
        bpy.ops.wm.open_mainfile(filepath=blend_p)
        scene = bpy.context.scene
        arm = rwh.find_armature()
        pose_stress_test(arm, mode)

        scene.render.engine = 'BLENDER_EEVEE_NEXT'
        scene.render.resolution_x = cell_w
        scene.render.resolution_y = cell_h
        scene.render.resolution_percentage = 100
        scene.render.image_settings.file_format = 'PNG'
        scene.view_settings.view_transform = 'AgX'

        world = bpy.data.worlds.new("StressWorld")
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
            lo.rotation_euler = (Vector((0.0, 0.0, 120.0)) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()

        cam_d = bpy.data.cameras.new("Cam")
        cam_d.lens = lens
        cam_d.clip_start = 1.0
        cam_d.clip_end = 5000.0
        cam_o = bpy.data.objects.new("Cam", cam_d)
        scene.collection.objects.link(cam_o)
        scene.camera = cam_o
        cam_o.location = cloc
        cam_o.rotation_euler = (ctgt - cloc).to_track_quat('-Z', 'Y').to_euler()

        out_p = os.path.join(PREVIEW_DIR, f"_stress_{tribute_id}_{mode}.png")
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
    print(f"SAVED STRESS SHEET: {out_path} ({W}x{H})", flush=True)


if __name__ == "__main__":
    render_stress_sheet("D02_Male_A",   "Phase1_StressTest_D02_Male_A.png")
    render_stress_sheet("D04_Female_B", "Phase1_StressTest_D04_Female_B.png")
    print("PHASE 1 STRESS TEST COMPLETE!", flush=True)
