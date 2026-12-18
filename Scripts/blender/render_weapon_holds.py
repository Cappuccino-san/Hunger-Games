"""Render 2x4 Blender EEVEE Next contact sheets of real-world accurate weapon holds on D01-D04 tributes.

Built from real-world & AAA reference form:
- Explicit roll-controlled limb/wrist orientation (eliminates forearm/wrist twist & flat-paddle hands)
- Anatomically verified UE5 finger curl around every grip
- Natural relaxed off-hand & shoulder-width athletic stances (no stiff cloned fists or wide squats)
- Real-life form per weapon:
  * RecurveBow: perpendicular upright Olympic draw, jaw anchor, taut string + nocked arrow on shelf
  * BattleAxe 2H: right hand high near head, left hand low near pommel, upright double-bit blade forward
  * Polearms (Trident / Spears): right hand at hip (palm up/in), left hand forward at chest (palm in/down)
  * 1H Melee (Sword, Machete, Hatchet, Mace, Knife, Sickle): relaxed natural carry/guard, +Y edge forward
  * Blowgun 2H: elbows DOWN, palms UP cradling tube, mouthpiece cleanly at lips, clear sightline over barrel
  * Slingshot 2H: perpendicular upright draw, jaw anchor, taut elastic bands from fork tips to pinch hand
  * ImprovisedSling: relaxed right hand at hip, braided cords & leather stone pouch hanging straight down

Usage:
  blender --background --python Scripts/blender/render_weapon_holds.py
"""
import os
import math
import bpy
import numpy as np
from mathutils import Vector, Matrix, Quaternion, Euler

REPO = r"D:\SN850X\Home\Documents\Projects\Hunger-Games"
TRIBUTE_DIR = os.path.join(REPO, "Tools", "BlenderSources", "Tributes")
WEAPON_DIR = os.path.join(REPO, "Tools", "BlenderSources", "Weapons")
PREVIEW_DIR = os.path.join(REPO, "Saved", "BlenderPreviews")
os.makedirs(PREVIEW_DIR, exist_ok=True)

SHEET_FIXES_CLOSEUP = [
    ("D04_Female_B", "SM_WPN_Trident",         "trident_2h",   "D04 FEMALE B  |  TRIDENT STICK GRIP", True),
    ("D01_Female_B", "SM_WPN_RecurveBow",      "bow_2h",       "D01 FEMALE B  |  RECURVE BOW DRAW",   True),
    ("D03_Male_B",   "SM_WPN_Blowgun",         "blowgun_2h",   "D03 MALE B  |  BLOWGUN AT LIPS",      True),
    ("D03_Female_B", "SM_WPN_Slingshot",       "slingshot_2h", "D03 FEMALE B  |  SLINGSHOT DRAW",     True),
]

SHEET_MELEE_A = [
    ("D01_Male_A",   "SM_WPN_ArenaSword",      "sword_1h",     "D01 MALE A  |  ARENA SWORD",          False),
    ("D01_Female_A", "SM_WPN_CombatKnife",     "knife_1h",     "D01 FEMALE A  |  COMBAT KNIFE",       False),
    ("D02_Male_A",   "SM_WPN_BattleAxe",       "axe_2h",       "D02 MALE A  |  BATTLE AXE 2H",        False),
    ("D02_Female_A", "SM_WPN_SpikedMace",      "mace_1h",      "D02 FEMALE A  |  SPIKED MACE",        False),
]

SHEET_MELEE_B = [
    ("D03_Male_A",   "SM_WPN_Machete",         "machete_1h",   "D03 MALE A  |  MACHETE",              False),
    ("D03_Female_A", "SM_WPN_Hatchet",         "hatchet_1h",   "D03 FEMALE A  |  HATCHET",              False),
    ("D04_Male_A",   "SM_WPN_Trident",         "trident_2h",   "D04 MALE A  |  TRIDENT 2H",           False),
    ("D04_Female_A", "SM_WPN_HuntingSpear",    "polearm_2h",   "D04 FEMALE A  |  HUNTING SPEAR",      False),
]

SHEET_RANGED_B = [
    ("D01_Male_B",   "SM_WPN_Sickle",          "sickle_1h",    "D01 MALE B  |  SICKLE",               False),
    ("D02_Male_B",   "SM_WPN_ThrowingKnife",   "throw_1h",     "D02 MALE B  |  THROWING KNIFE",       False),
    ("D02_Female_B", "SM_WPN_ImprovisedSpear", "polearm_2h",   "D02 FEMALE B  |  IMP. SPEAR 2H",      False),
    ("D04_Male_B",   "SM_WPN_ImprovisedSling", "sling_1h",     "D04 MALE B  |  IMP. SLING",           False),
]

CHILD_MAP = {
    "upperarm_r": "lowerarm_r",
    "lowerarm_r": "hand_r",
    "hand_r": "middle_01_r",
    "upperarm_l": "lowerarm_l",
    "lowerarm_l": "hand_l",
    "hand_l": "middle_01_l",
    "thigh_r": "calf_r",
    "calf_r": "foot_r",
    "thigh_l": "calf_l",
    "calf_l": "foot_l",
}

FONT_5X7 = {
    'A': ["01110","10001","10001","11111","10001","10001","10001"],
    'B': ["11110","10001","10001","11110","10001","10001","11110"],
    'C': ["01111","10000","10000","10000","10000","10000","01111"],
    'D': ["11110","10001","10001","10001","10001","10001","11110"],
    'E': ["11111","10000","10000","11110","10000","10000","11111"],
    'F': ["11111","10000","10000","11110","10000","10000","10000"],
    'G': ["01111","10000","10000","10111","10001","10001","01110"],
    'H': ["10001","10001","10001","11111","10001","10001","10001"],
    'I': ["01110","00100","00100","00100","00100","00100","01110"],
    'J': ["00111","00010","00010","00010","10010","10010","01100"],
    'K': ["10001","10010","10100","11000","10100","10010","10001"],
    'L': ["10000","10000","10000","10000","10000","10000","11111"],
    'M': ["10001","11011","10101","10101","10001","10001","10001"],
    'N': ["10001","11001","10101","10011","10001","10001","10001"],
    'O': ["01110","10001","10001","10001","10001","10001","01110"],
    'P': ["11110","10001","10001","11110","10000","10000","10000"],
    'Q': ["01110","10001","10001","10001","10101","10010","01101"],
    'R': ["11110","10001","10001","11110","10100","10010","10001"],
    'S': ["01111","10000","10000","01110","00001","00001","11110"],
    'T': ["11111","00100","00100","00100","00100","00100","00100"],
    'U': ["10001","10001","10001","10001","10001","10001","01110"],
    'V': ["10001","10001","10001","10001","10001","01010","00100"],
    'W': ["10001","10001","10001","10101","10101","11011","10001"],
    'X': ["10001","10001","01010","00100","01010","10001","10001"],
    'Y': ["10001","10001","01010","00100","00100","00100","00100"],
    'Z': ["11111","00001","00010","00100","01000","10000","11111"],
    '0': ["01110","10011","10101","10101","11001","10001","01110"],
    '1': ["00100","01100","00100","00100","00100","00100","01110"],
    '2': ["01110","10001","00001","00110","01000","10000","11111"],
    '3': ["11110","00001","00001","01110","00001","00001","11110"],
    '4': ["00010","00110","01010","10010","11111","00010","00010"],
    '5': ["11111","10000","11110","00001","00001","10001","01110"],
    '6': ["01110","10000","11110","10001","10001","10001","01110"],
    '7': ["11111","00001","00010","00100","01000","01000","01000"],
    '8': ["01110","10001","10001","01110","10001","10001","01110"],
    '9': ["01110","10001","10001","01111","00001","00001","01110"],
    '|': ["00100","00100","00100","00100","00100","00100","00100"],
    '.': ["00000","00000","00000","00000","00000","01100","01100"],
    '-': ["00000","00000","00000","11111","00000","00000","00000"],
    ' ': ["00000","00000","00000","00000","00000","00000","00000"],
}


def draw_caption_bar(cell_px, text):
    h, w, _ = cell_px.shape
    bar_h = 34
    cell_px[:bar_h, :, :3] = cell_px[:bar_h, :, :3] * 0.18 + np.array([0.05, 0.06, 0.08], dtype=np.float32) * 0.82
    cell_px[bar_h:bar_h + 2, :, :3] = np.array([0.32, 0.37, 0.45], dtype=np.float32)
    scale = 2
    char_w = 6 * scale
    total_w = len(text) * char_w
    x0 = max(6, (w - total_w) // 2)
    y_top = bar_h - 9
    for ci, ch in enumerate(text.upper()):
        glyph = FONT_5X7.get(ch, FONT_5X7[' '])
        gx = x0 + ci * char_w
        for r, row in enumerate(glyph):
            for c, bit in enumerate(row):
                if bit == '1':
                    px_x = gx + c * scale
                    px_y = y_top - r * scale
                    if 0 <= px_y - scale + 1 and px_y < h and px_x + scale <= w:
                        cell_px[px_y - scale + 1:px_y + 1, px_x:px_x + scale, :3] = 0.94
                        cell_px[px_y - scale + 1:px_y + 1, px_x:px_x + scale, 3] = 1.0


def find_armature():
    for o in bpy.data.objects:
        if o.type == 'ARMATURE':
            return o
    return None


def rotate_bone_world(arm, bone_name, axis_world, deg):
    pb = arm.pose.bones.get(bone_name)
    if not pb or abs(deg) < 1e-4:
        return
    bpy.context.view_layer.update()
    mw = arm.matrix_world
    q = Quaternion(axis_world.normalized(), math.radians(deg))
    cur_mat_w = mw @ pb.matrix
    new_rot_w = q.to_matrix().to_4x4() @ cur_mat_w.to_3x3().to_4x4()
    pb.matrix = mw.inverted() @ (Matrix.Translation(cur_mat_w.translation) @ new_rot_w)
    bpy.context.view_layer.update()


def align_limb_to_dir(arm, bone_name, target_world_dir, palm_normal_world=None):
    """Align bone limb vector (head -> child.head) to target_world_dir with optional explicit palm-normal roll!

    Verified UE5 Root rest axes:
      - Right arm (`*_r`): limb runs along -local_X; palm faces -local_Y (hand_r) / +local_Z (lowerarm_r)
      - Left  arm (`*_l`): limb runs along +local_X; palm faces +local_Y (hand_l) / -local_Z (lowerarm_l)
    Controlling both limb direction AND palm_normal_world eliminates forearm/wrist twist & flat-paddle hands!
    """
    pb = arm.pose.bones.get(bone_name)
    child_name = CHILD_MAP.get(bone_name)
    cb = arm.pose.bones.get(child_name) if child_name else None
    if not pb:
        return
    bpy.context.view_layer.update()
    mw = arm.matrix_world
    head_w = mw @ pb.head
    end_w = (mw @ cb.head) if cb else (mw @ pb.tail)
    cur_dir = (end_w - head_w).normalized()
    tgt_dir = target_world_dir.normalized()
    if cur_dir.length < 1e-6 or tgt_dir.length < 1e-6:
        return

    q_swing = cur_dir.rotation_difference(tgt_dir)
    cur_mat_w = mw @ pb.matrix
    new_rot_3 = q_swing.to_matrix() @ cur_mat_w.to_3x3()

    if palm_normal_world is not None:
        # Determine which local axis of this bone represents the palm normal in rest T-pose:
        if bone_name == "hand_r":
            cur_palm = -(new_rot_3.col[1]).normalized()  # hand_r Y = +Z (back of hand), so palm = -Y
        elif bone_name == "hand_l":
            cur_palm = (new_rot_3.col[1]).normalized()   # hand_l Y = -Z (palm), so palm = +Y
        elif bone_name in ("lowerarm_r", "upperarm_r"):
            cur_palm = (new_rot_3.col[2]).normalized()   # lowerarm_r Z = -Z (palm down in T-pose)
        elif bone_name in ("lowerarm_l", "upperarm_l"):
            cur_palm = -(new_rot_3.col[2]).normalized()  # lowerarm_l Z = +Z (back up in T-pose), so palm = -Z
        else:
            cur_palm = None

        if cur_palm is not None:
            # Project both current and desired palm normals onto plane perpendicular to tgt_dir
            p_cur = cur_palm - tgt_dir * cur_palm.dot(tgt_dir)
            p_tgt = palm_normal_world.normalized()
            p_tgt = p_tgt - tgt_dir * p_tgt.dot(tgt_dir)
            if p_cur.length > 1e-4 and p_tgt.length > 1e-4:
                p_cur.normalize()
                p_tgt.normalize()
                q_twist = p_cur.rotation_difference(p_tgt)
                new_rot_3 = q_twist.to_matrix() @ new_rot_3

    pb.matrix = mw.inverted() @ (Matrix.Translation(cur_mat_w.translation) @ new_rot_3.to_4x4())
    bpy.context.view_layer.update()


def solve_two_bone_ik(arm, upper_name, lower_name, hand_name, target_world, pole_world, palm_normal=None):
    """Analytic two-bone IK with explicit palm-normal roll control so wrists never pinch or flatten."""
    pb_u = arm.pose.bones.get(upper_name)
    pb_l = arm.pose.bones.get(lower_name)
    pb_h = arm.pose.bones.get(hand_name)
    if not (pb_u and pb_l and pb_h):
        return
    bpy.context.view_layer.update()
    mw = arm.matrix_world
    S = mw @ pb_u.head
    E = mw @ pb_l.head
    H = mw @ pb_h.head
    L1 = (E - S).length
    L2 = (H - E).length
    if L1 < 1e-3 or L2 < 1e-3:
        return

    to_t = target_world - S
    d = max(abs(L1 - L2) + 1.0, min(L1 + L2 - 0.5, to_t.length))
    dir_t = to_t.normalized()
    cos_a = max(-1.0, min(1.0, (L1 * L1 + d * d - L2 * L2) / (2.0 * L1 * d)))
    sin_a = math.sqrt(max(0.0, 1.0 - cos_a * cos_a))

    pole_vec = pole_world - S
    perp = pole_vec - dir_t * pole_vec.dot(dir_t)
    if perp.length < 1e-5:
        perp = Vector((0.0, 1.0, 0.0))
    else:
        perp.normalize()

    elbow_pos = S + dir_t * (L1 * cos_a) + perp * (L1 * sin_a)
    forearm_dir = (target_world - elbow_pos).normalized()
    align_limb_to_dir(arm, upper_name, elbow_pos - S, palm_normal)
    align_limb_to_dir(arm, lower_name, forearm_dir, palm_normal)
    # Keep hand cleanly aligned with forearm roll (zero wrist pinch!)
    align_limb_to_dir(arm, hand_name, forearm_dir, palm_normal)


def get_hand_palm_normal(arm, hand_name):
    mw = arm.matrix_world
    pb_h = arm.pose.bones[hand_name]
    rot_w = (mw @ pb_h.matrix).to_3x3()
    # Verified UE5 rest axes: hand_r palm = -local_Y; hand_l palm = +local_Y
    return (-rot_w.col[1] if hand_name == "hand_r" else rot_w.col[1]).normalized()


def curl_hand_fingers(arm, side, strength=1.0):
    """True geometric world-space finger curl & opposing thumb wrap around the cupped palm pocket."""
    if strength <= 1e-4:
        return
    bpy.context.view_layer.update()
    mw = arm.matrix_world
    hand_name = f"hand_{side}"
    pb_h = arm.pose.bones.get(hand_name)
    pb_m = arm.pose.bones.get(f"middle_01_{side}")
    if not (pb_h and pb_m):
        return

    palm_n = get_hand_palm_normal(arm, hand_name)
    hand_fwd = ((mw @ pb_m.head) - (mw @ pb_h.head)).normalized()
    # Right-hand rule: rotating hand_fwd around (hand_fwd x palm_n) by +deg curls DIRECTLY into palm!
    hinge_w = hand_fwd.cross(palm_n)
    if hinge_w.length < 1e-5:
        return
    hinge_w.normalize()

    for fname, scale_f in (("index", 0.94), ("middle", 1.00), ("ring", 1.04), ("pinky", 1.08)):
        for seg, deg in (("01", 72.0), ("02", 86.0), ("03", 58.0)):
            rotate_bone_world(arm, f"{fname}_{seg}_{side}", hinge_w, deg * strength * scale_f)

    # Opposing thumb: swing thumb_01 inward across the cupped palm toward middle_02, then curl tip
    pb_t1 = arm.pose.bones.get(f"thumb_01_{side}")
    pb_t2 = arm.pose.bones.get(f"thumb_02_{side}")
    pb_m2 = arm.pose.bones.get(f"middle_02_{side}")
    if pb_t1 and pb_t2 and pb_m2:
        bpy.context.view_layer.update()
        t1_pos = mw @ pb_t1.head
        t2_pos = mw @ pb_t2.head
        cur_tdir = (t2_pos - t1_pos).normalized()
        target_pt = (mw @ pb_m2.head) + palm_n * 2.2
        tgt_tdir = (target_pt - t1_pos).normalized()
        q_opp = cur_tdir.rotation_difference(tgt_tdir)
        axis_opp, ang_opp = q_opp.to_axis_angle()
        if axis_opp.length > 1e-4 and abs(ang_opp) > 1e-4:
            rotate_bone_world(arm, f"thumb_01_{side}", axis_opp, math.degrees(ang_opp) * 0.72 * strength)
        bpy.context.view_layer.update()
        # Curl thumb_02 & thumb_03 inward toward palm center
        t2_pos = mw @ pb_t2.head
        pb_t3 = arm.pose.bones.get(f"thumb_03_{side}")
        if pb_t3:
            t3_pos = mw @ pb_t3.head
            t2_dir = (t3_pos - t2_pos).normalized()
            to_palm = ((mw @ pb_m.head) + palm_n * 2.0 - t2_pos).normalized()
            t_hinge = t2_dir.cross(to_palm)
            if t_hinge.length > 1e-4:
                t_hinge.normalize()
                rotate_bone_world(arm, f"thumb_02_{side}", t_hinge, 38.0 * strength)
                rotate_bone_world(arm, f"thumb_03_{side}", t_hinge, 48.0 * strength)
    bpy.context.view_layer.update()


def pose_relaxed_left_arm(arm, mode="relaxed_side"):
    """Natural, non-cloned off-hand arm poses matching real AAA character idles."""
    if mode == "relaxed_side":
        # Natural relaxed left arm hanging down by left hip with subtle bend & palm facing inward toward thigh
        align_limb_to_dir(arm, "upperarm_l", Vector((0.18, 0.04, -0.98)), Vector((-1.0, 0.0, 0.0)))
        align_limb_to_dir(arm, "lowerarm_l", Vector((0.06, -0.34, -0.94)), Vector((-1.0, 0.0, 0.0)))
        align_limb_to_dir(arm, "hand_l",     Vector((0.02, -0.30, -0.95)), Vector((-1.0, 0.0, 0.0)))
        curl_hand_fingers(arm, "l", 0.35)
    elif mode == "balance_low":
        # Athletic combat counter-balance near left waist/rib (palm inward)
        align_limb_to_dir(arm, "upperarm_l", Vector((0.26, -0.10, -0.96)), Vector((-1.0, 0.0, 0.0)))
        align_limb_to_dir(arm, "lowerarm_l", Vector((-0.05, -0.78, -0.62)), Vector((-0.9, 0.2, 0.3)))
        align_limb_to_dir(arm, "hand_l",     Vector((-0.08, -0.82, -0.56)), Vector((-0.9, 0.2, 0.3)))
        curl_hand_fingers(arm, "l", 0.45)
    elif mode == "cqb_guard":
        # Close-quarters knife guard: left hand forward at chest height, palm inward
        align_limb_to_dir(arm, "upperarm_l", Vector((0.26, -0.38, -0.89)), Vector((-1.0, 0.0, 0.0)))
        align_limb_to_dir(arm, "lowerarm_l", Vector((-0.24, -0.90, 0.36)), Vector((-0.95, 0.1, 0.25)))
        align_limb_to_dir(arm, "hand_l",     Vector((-0.22, -0.92, 0.32)), Vector((-0.95, 0.1, 0.25)))
        curl_hand_fingers(arm, "l", 0.40)


def apply_natural_stance(arm, yaw_deg=0.0, head_yaw_deg=0.0, stance="neutral"):
    """Grounded, natural shoulder-width stances matching real-life form (zero bow-legged frog squats)."""
    if abs(yaw_deg) > 0.1:
        rotate_bone_world(arm, "pelvis", Vector((0, 0, 1)), yaw_deg * 0.55)
        rotate_bone_world(arm, "spine_01", Vector((0, 0, 1)), yaw_deg * 0.20)
        rotate_bone_world(arm, "spine_02", Vector((0, 0, 1)), yaw_deg * 0.15)
        rotate_bone_world(arm, "spine_03", Vector((0, 0, 1)), yaw_deg * 0.10)
    if abs(head_yaw_deg) > 0.1:
        rotate_bone_world(arm, "neck_01", Vector((0, 0, 1)), head_yaw_deg * 0.35)
        rotate_bone_world(arm, "head", Vector((0, 0, 1)), head_yaw_deg * 0.65)

    if stance == "archery":
        # Olympic archery stance: feet straight, shoulder-width, completely upright
        align_limb_to_dir(arm, "thigh_l", Vector((0.03, -0.02, -1.00)))
        align_limb_to_dir(arm, "calf_l",  Vector((0.02,  0.00, -1.00)))
        align_limb_to_dir(arm, "thigh_r", Vector((-0.03, 0.02, -1.00)))
        align_limb_to_dir(arm, "calf_r",  Vector((-0.02, 0.00, -1.00)))
    elif stance == "combat":
        # Natural forward/back athletic stagger (left foot slightly forward, right slightly back)
        align_limb_to_dir(arm, "thigh_l", Vector((0.05, -0.14, -0.99)))
        align_limb_to_dir(arm, "calf_l",  Vector((0.03, -0.02, -1.00)))
        align_limb_to_dir(arm, "thigh_r", Vector((-0.06, 0.12, -0.99)))
        align_limb_to_dir(arm, "calf_r",  Vector((-0.04, 0.16, -0.99)))
    else:
        # Relaxed grounded standing stance
        align_limb_to_dir(arm, "thigh_l", Vector((0.04, -0.07, -0.99)))
        align_limb_to_dir(arm, "calf_l",  Vector((0.02, -0.01, -1.00)))
        align_limb_to_dir(arm, "thigh_r", Vector((-0.05, 0.06, -0.99)))
        align_limb_to_dir(arm, "calf_r",  Vector((-0.03, 0.08, -0.99)))


def make_basis_from_xy(x_dir, y_hint):
    x = x_dir.normalized()
    y = (y_hint - x * y_hint.dot(x)).normalized()
    z = x.cross(y).normalized()
    return Matrix((
        (x.x, y.x, z.x, 0.0),
        (x.y, y.y, z.y, 0.0),
        (x.z, y.z, z.z, 0.0),
        (0.0, 0.0, 0.0, 1.0),
    ))


def make_basis_from_xz(x_dir, z_hint):
    x = x_dir.normalized()
    z = (z_hint - x * z_hint.dot(x)).normalized()
    y = z.cross(x).normalized()
    return Matrix((
        (x.x, y.x, z.x, 0.0),
        (x.y, y.y, z.y, 0.0),
        (x.z, y.z, z.z, 0.0),
        (0.0, 0.0, 0.0, 1.0),
    ))


def get_palm_world(arm, hand_name):
    mw = arm.matrix_world
    pb_h = arm.pose.bones[hand_name]
    mid_name = "middle_01_l" if hand_name == "hand_l" else "middle_01_r"
    pb_m = arm.pose.bones.get(mid_name)
    palm_n = get_hand_palm_normal(arm, hand_name)
    if pb_m:
        # Place weapon handle directly inside the cupped fist pocket (offset +2.4 cm along palm normal)
        base = mw @ (pb_h.head * 0.35 + pb_m.head * 0.65)
        return base + palm_n * 2.4
    return (mw @ pb_h.head) + palm_n * 2.4


def add_cord_visual(name, pts_world, radius=0.20, color=(0.82, 0.76, 0.64, 1.0)):
    curve_data = bpy.data.curves.new(name + "Curve", type='CURVE')
    curve_data.dimensions = '3D'
    curve_data.bevel_depth = radius
    curve_data.bevel_resolution = 2
    spline = curve_data.splines.new('POLY')
    spline.points.add(len(pts_world) - 1)
    for idx, pt in enumerate(pts_world):
        spline.points[idx].co = (pt.x, pt.y, pt.z, 1.0)
    obj = bpy.data.objects.new(name, curve_data)
    bpy.context.scene.collection.objects.link(obj)
    mat = bpy.data.materials.new("Mat_" + name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get("Principled BSDF")
    if bsdf:
        bsdf.inputs["Base Color"].default_value = color
        bsdf.inputs["Roughness"].default_value = 0.55
    obj.data.materials.append(mat)


def add_nocked_arrow_visual(nock_w, shelf_w):
    """Add a clean wooden broadhead arrow from draw hand nock resting across the bow arrow shelf."""
    d = (shelf_w - nock_w).normalized()
    tip_w = shelf_w + d * 14.0
    add_cord_visual("ArrowShaft", [nock_w, tip_w], radius=0.38, color=(0.38, 0.24, 0.14, 1.0))
    # Steel broadhead tip
    add_cord_visual("ArrowHead", [tip_w, tip_w + d * 5.0], radius=0.65, color=(0.68, 0.72, 0.76, 1.0))


def load_weapon_objects(weapon_name):
    blend_p = os.path.join(WEAPON_DIR, f"{weapon_name}.blend")
    with bpy.data.libraries.load(blend_p, link=False) as (data_from, data_to):
        data_to.objects = [n for n in data_from.objects]
    objs = []
    for o in data_to.objects:
        if o is not None and o.type == 'MESH':
            bpy.context.scene.collection.objects.link(o)
            objs.append(o)
    root = bpy.data.objects.new(f"WeaponRoot_{weapon_name}", None)
    bpy.context.scene.collection.objects.link(root)
    for o in objs:
        o.parent = root
    return root, objs


def pose_and_attach(arm, weapon_root, stance):
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='POSE')
    for pb in arm.pose.bones:
        pb.rotation_mode = 'QUATERNION'
        pb.rotation_quaternion = Quaternion((1.0, 0.0, 0.0, 0.0))
        pb.location = Vector((0.0, 0.0, 0.0))
    bpy.context.view_layer.update()
    mw = arm.matrix_world

    # Character faces -Y; Right = -X, Left = +X, Up = +Z
    if stance == "sword_1h":
        # Real-world / AAA swordsman ready stance (Witcher / Ghost of Tsushima):
        # Relaxed right arm out slightly to right hip, sword angled outward-forward-down so full blade silhouette reads cleanly!
        apply_natural_stance(arm, yaw_deg=-22.0, head_yaw_deg=18.0, stance="combat")
        pose_relaxed_left_arm(arm, "balance_low")
        palm_in = Vector((0.85, -0.48, 0.20))
        align_limb_to_dir(arm, "upperarm_r", Vector((-0.34, -0.08, -0.94)), palm_in)
        align_limb_to_dir(arm, "lowerarm_r", Vector((-0.36, -0.74, -0.56)), palm_in)
        align_limb_to_dir(arm, "hand_r",     Vector((-0.38, -0.76, -0.53)), palm_in)
        curl_hand_fingers(arm, "r", 1.0)
        palm_r = get_palm_world(arm, "hand_r")
        # Blade extends outward-forward-down at ~30 deg (natural heavy carry / ready guard, zero foreshortening!)
        rot_m = make_basis_from_xy(Vector((-0.68, -0.62, -0.39)), Vector((-0.30, -0.25, -0.92)))
        weapon_root.matrix_world = Matrix.Translation(palm_r) @ rot_m

    elif stance == "knife_1h":
        # Real-world CQB survival knife stance (The Last of Us): right hand at rib/waist, blade angled outward-forward
        apply_natural_stance(arm, yaw_deg=-24.0, head_yaw_deg=20.0, stance="combat")
        pose_relaxed_left_arm(arm, "cqb_guard")
        palm_in = Vector((0.88, -0.42, 0.20))
        align_limb_to_dir(arm, "upperarm_r", Vector((-0.38, -0.10, -0.92)), palm_in)
        align_limb_to_dir(arm, "lowerarm_r", Vector((-0.34, -0.88, -0.33)), palm_in)
        align_limb_to_dir(arm, "hand_r",     Vector((-0.36, -0.90, -0.24)), palm_in)
        curl_hand_fingers(arm, "r", 1.0)
        palm_r = get_palm_world(arm, "hand_r")
        rot_m = make_basis_from_xy(Vector((-0.72, -0.54, 0.44)), Vector((-0.25, -0.45, -0.86)))
        weapon_root.matrix_world = Matrix.Translation(palm_r) @ rot_m

    elif stance == "machete_1h":
        # Real-world survival machete carry/ready stance: relaxed right arm, full broad machete angled outward-forward-down
        apply_natural_stance(arm, yaw_deg=-20.0, head_yaw_deg=16.0, stance="neutral")
        pose_relaxed_left_arm(arm, "relaxed_side")
        palm_in = Vector((0.86, -0.46, 0.20))
        align_limb_to_dir(arm, "upperarm_r", Vector((-0.34, -0.06, -0.94)), palm_in)
        align_limb_to_dir(arm, "lowerarm_r", Vector((-0.38, -0.70, -0.60)), palm_in)
        align_limb_to_dir(arm, "hand_r",     Vector((-0.40, -0.72, -0.57)), palm_in)
        curl_hand_fingers(arm, "r", 1.0)
        palm_r = get_palm_world(arm, "hand_r")
        rot_m = make_basis_from_xy(Vector((-0.72, -0.58, -0.38)), Vector((-0.25, -0.30, -0.92)))
        weapon_root.matrix_world = Matrix.Translation(palm_r) @ rot_m

    elif stance == "hatchet_1h":
        # Real-world survival hatchet stance (Tomb Raider): relaxed right arm out slightly, +Y axe blade strictly FORWARD!
        apply_natural_stance(arm, yaw_deg=-20.0, head_yaw_deg=16.0, stance="neutral")
        pose_relaxed_left_arm(arm, "relaxed_side")
        palm_in = Vector((0.88, -0.42, 0.20))
        align_limb_to_dir(arm, "upperarm_r", Vector((-0.36, -0.08, -0.93)), palm_in)
        align_limb_to_dir(arm, "lowerarm_r", Vector((-0.34, -0.82, -0.46)), palm_in)
        align_limb_to_dir(arm, "hand_r",     Vector((-0.34, -0.84, -0.42)), palm_in)
        curl_hand_fingers(arm, "r", 1.0)
        palm_r = get_palm_world(arm, "hand_r")
        rot_m = make_basis_from_xy(Vector((-0.56, -0.42, 0.71)), Vector((-0.62, -0.64, -0.45)))
        weapon_root.matrix_world = Matrix.Translation(palm_r) @ rot_m

    elif stance == "mace_1h":
        # Real-world 1H heavy mace stance: relaxed low right arm, palm inward, heavy head forward-outward-up
        apply_natural_stance(arm, yaw_deg=-18.0, head_yaw_deg=15.0, stance="combat")
        pose_relaxed_left_arm(arm, "balance_low")
        palm_in = Vector((0.90, -0.40, 0.18))
        align_limb_to_dir(arm, "upperarm_r", Vector((-0.34, -0.06, -0.94)), palm_in)
        align_limb_to_dir(arm, "lowerarm_r", Vector((-0.30, -0.80, -0.52)), palm_in)
        align_limb_to_dir(arm, "hand_r",     Vector((-0.30, -0.82, -0.48)), palm_in)
        curl_hand_fingers(arm, "r", 1.0)
        palm_r = get_palm_world(arm, "hand_r")
        rot_m = make_basis_from_xy(Vector((-0.52, -0.58, 0.63)), Vector((-0.25, -0.60, -0.76)))
        weapon_root.matrix_world = Matrix.Translation(palm_r) @ rot_m

    elif stance == "sickle_1h":
        # Real-world sickle stance: right arm angled out-forward, full crescent hook (+Y) sweeping clearly outward-forward!
        apply_natural_stance(arm, yaw_deg=-18.0, head_yaw_deg=15.0, stance="neutral")
        pose_relaxed_left_arm(arm, "relaxed_side")
        palm_in = Vector((0.82, -0.52, 0.22))
        align_limb_to_dir(arm, "upperarm_r", Vector((-0.44, -0.14, -0.89)), palm_in)
        align_limb_to_dir(arm, "lowerarm_r", Vector((-0.58, -0.72, -0.38)), palm_in)
        align_limb_to_dir(arm, "hand_r",     Vector((-0.56, -0.74, -0.37)), palm_in)
        curl_hand_fingers(arm, "r", 1.0)
        palm_r = get_palm_world(arm, "hand_r")
        rot_m = make_basis_from_xy(Vector((-0.48, -0.28, 0.83)), Vector((-0.86, -0.22, -0.46)))
        weapon_root.matrix_world = Matrix.Translation(palm_r) @ rot_m

    elif stance == "axe_2h":
        # Real-world / ESO 2H Battle Axe stance: RIGHT HAND HIGH right of shoulder (face clear!), LEFT HAND LOW at waist,
        # broad double-bit crescent blades clearly silhouetted!
        apply_natural_stance(arm, yaw_deg=-22.0, head_yaw_deg=18.0, stance="combat")
        palm_r_in = Vector((0.88, 0.38, -0.28))
        align_limb_to_dir(arm, "upperarm_r", Vector((-0.44, -0.42, -0.79)), palm_r_in)
        align_limb_to_dir(arm, "lowerarm_r", Vector((0.08, -0.92, 0.38)), palm_r_in)
        align_limb_to_dir(arm, "hand_r",     Vector((0.08, -0.92, 0.38)), palm_r_in)
        curl_hand_fingers(arm, "r", 1.0)
        palm_r = get_palm_world(arm, "hand_r")

        axis_x = Vector((-0.30, -0.22, 0.93)).normalized()
        rot_m = make_basis_from_xy(axis_x, Vector((-0.88, -0.42, -0.22)))
        weapon_root.matrix_world = Matrix.Translation(palm_r - axis_x * 12.0) @ rot_m
        low_grip = palm_r - axis_x * 36.0
        shldr_l = mw @ arm.pose.bones["upperarm_l"].head
        pole_l = shldr_l + Vector((35.0, 15.0, -35.0))
        solve_two_bone_ik(arm, "upperarm_l", "lowerarm_l", "hand_l", low_grip, pole_l, palm_normal=Vector((-0.90, 0.35, 0.25)))
        curl_hand_fingers(arm, "l", 1.0)

    elif stance in ("polearm_2h", "trident_2h"):
        # True stick/staff grip: fist tunnel (hand_fwd x palm_n) aligned EXACTLY along shaft_dir for BOTH hands!
        apply_natural_stance(arm, yaw_deg=-22.0, head_yaw_deg=18.0, stance="combat")
        bpy.context.view_layer.update()
        shldr_r = mw @ arm.pose.bones["upperarm_r"].head
        shldr_l = mw @ arm.pose.bones["upperarm_l"].head
        grip_r_tgt = shldr_r + Vector((10.0, -28.0, -34.0))
        grip_l_tgt = shldr_l + Vector((12.0, -34.0, -10.0))
        shaft_dir = (grip_l_tgt - grip_r_tgt).normalized()

        pole_r = shldr_r + Vector((-24.0, 18.0, -40.0))
        est_forearm_r = (grip_r_tgt - (shldr_r + Vector((-10.0, 8.0, -26.0)))).normalized()
        palm_r_stick = shaft_dir.cross(est_forearm_r).normalized()
        solve_two_bone_ik(arm, "upperarm_r", "lowerarm_r", "hand_r", grip_r_tgt, pole_r, palm_normal=palm_r_stick)
        curl_hand_fingers(arm, "r", 1.0)

        pole_l = shldr_l + Vector((24.0, 18.0, -36.0))
        est_forearm_l = (grip_l_tgt - (shldr_l + Vector((14.0, 8.0, -22.0)))).normalized()
        palm_l_stick = (-shaft_dir).cross(est_forearm_l).normalized()
        solve_two_bone_ik(arm, "upperarm_l", "lowerarm_l", "hand_l", grip_l_tgt, pole_l, palm_normal=palm_l_stick)
        curl_hand_fingers(arm, "l", 1.0)

        palm_r = get_palm_world(arm, "hand_r")
        palm_l = get_palm_world(arm, "hand_l")
        axis_x = (palm_l - palm_r).normalized()
        y_hint = Vector((-0.25, -0.35, 0.90)) if stance == "trident_2h" else Vector((0.0, 0.30, 0.95))
        rot_m = make_basis_from_xy(axis_x, y_hint)
        weapon_root.matrix_world = Matrix.Translation((palm_r + palm_l) * 0.5) @ rot_m

    elif stance == "bow_2h":
        # True Olympic Recurve Bow full draw: chest open to camera, head turned +62 deg looking down arrow,
        # right draw hand anchored LOW AT CHIN/JAWLINE so eyes & face stay 100% clear!
        apply_natural_stance(arm, yaw_deg=14.0, head_yaw_deg=62.0, stance="archery")
        aim_dir = Vector((0.94, -0.34, 0.02)).normalized()
        palm_bow = Vector((-0.34, -0.94, 0.0)).normalized()
        align_limb_to_dir(arm, "upperarm_l", aim_dir, palm_bow)
        align_limb_to_dir(arm, "lowerarm_l", aim_dir, palm_bow)
        align_limb_to_dir(arm, "hand_l",     aim_dir, palm_bow)
        curl_hand_fingers(arm, "l", 0.95)

        bpy.context.view_layer.update()
        head_w = mw @ arm.pose.bones["head"].head
        draw_anchor = head_w + Vector((3.0, -10.0, -5.5))
        shldr_r = mw @ arm.pose.bones["upperarm_r"].head
        pole_r = shldr_r - aim_dir * 45.0 + Vector((0.0, -8.0, -8.0))
        solve_two_bone_ik(arm, "upperarm_r", "lowerarm_r", "hand_r", draw_anchor, pole_r, palm_normal=Vector((0.34, 0.94, 0.0)))
        curl_hand_fingers(arm, "r", 0.85)

        palm_l = get_palm_world(arm, "hand_l")
        rot_m = make_basis_from_xz(aim_dir, Vector((0.0, 0.0, 1.0)))
        weapon_root.matrix_world = Matrix.Translation(palm_l) @ rot_m
        bpy.context.view_layer.update()

        wm = weapon_root.matrix_world
        top_nock_w = wm @ Vector((1.0, 0.0, 62.5))
        bot_nock_w = wm @ Vector((1.0, 0.0, -62.5))
        shelf_w = wm @ Vector((2.2, 0.6, 7.5))
        palm_r = get_palm_world(arm, "hand_r")
        add_cord_visual("Bowstring", [top_nock_w, palm_r, bot_nock_w], radius=0.22)
        add_nocked_arrow_visual(palm_r, shelf_w)

    elif stance == "slingshot_2h":
        # True upright slingshot aim: chest open to camera, head turned looking through Y-fork,
        # right draw hand anchored LOW AT CHEEK/JAW so eyes & face stay 100% clear!
        apply_natural_stance(arm, yaw_deg=12.0, head_yaw_deg=56.0, stance="archery")
        aim_dir = Vector((0.90, -0.44, 0.04)).normalized()
        palm_fork = Vector((-0.44, -0.90, 0.0)).normalized()
        align_limb_to_dir(arm, "upperarm_l", aim_dir, palm_fork)
        align_limb_to_dir(arm, "lowerarm_l", aim_dir, palm_fork)
        align_limb_to_dir(arm, "hand_l",     aim_dir, palm_fork)
        curl_hand_fingers(arm, "l", 0.95)

        bpy.context.view_layer.update()
        head_w = mw @ arm.pose.bones["head"].head
        draw_anchor = head_w + Vector((2.5, -10.5, -5.0))
        shldr_r = mw @ arm.pose.bones["upperarm_r"].head
        pole_r = shldr_r - aim_dir * 42.0 + Vector((0.0, -8.0, -8.0))
        solve_two_bone_ik(arm, "upperarm_r", "lowerarm_r", "hand_r", draw_anchor, pole_r, palm_normal=Vector((0.44, 0.90, 0.0)))
        curl_hand_fingers(arm, "r", 0.90)

        palm_l = get_palm_world(arm, "hand_l")
        rot_m = make_basis_from_xz(aim_dir, Vector((0.0, 0.0, 1.0)))
        weapon_root.matrix_world = Matrix.Translation(palm_l + Vector((0.0, 0.0, 4.5))) @ rot_m
        bpy.context.view_layer.update()

        wm = weapon_root.matrix_world
        fork_l = wm @ Vector((0.0, 5.1, 13.4))
        fork_r = wm @ Vector((0.0, -5.1, 13.4))
        palm_r = get_palm_world(arm, "hand_r")
        add_cord_visual("SlingshotBand", [fork_l, palm_r, fork_r], radius=0.28, color=(0.55, 0.36, 0.20, 1.0))

    elif stance == "blowgun_2h":
        # True blowgun aim: 3/4 profile facing right-front, mouthpiece pressed DIRECTLY against LIPS,
        # both closed fists using true stick-grip around the bamboo barrel!
        apply_natural_stance(arm, yaw_deg=42.0, head_yaw_deg=6.0, stance="combat")
        bpy.context.view_layer.update()
        head_w = mw @ arm.pose.bones["head"].head
        aim_dir = Vector((0.74, -0.67, -0.04)).normalized()
        mouth_w = head_w + aim_dir * 9.5 + Vector((0.0, 0.0, 2.8))

        grip_r = mouth_w + aim_dir * 14.0 + Vector((0.0, 0.0, -1.5))
        grip_l = mouth_w + aim_dir * 38.0 + Vector((0.0, 0.0, -1.5))
        shldr_r = mw @ arm.pose.bones["upperarm_r"].head
        shldr_l = mw @ arm.pose.bones["upperarm_l"].head
        pole_r = shldr_r + Vector((-16.0, -14.0, -48.0))
        pole_l = shldr_l + Vector((18.0, 8.0, -48.0))
        est_fr = (grip_r - (shldr_r + Vector((-8.0, -8.0, -24.0)))).normalized()
        est_fl = (grip_l - (shldr_l + Vector((8.0, 4.0, -24.0)))).normalized()
        palm_r_stick = aim_dir.cross(est_fr).normalized()
        palm_l_stick = (-aim_dir).cross(est_fl).normalized()
        solve_two_bone_ik(arm, "upperarm_r", "lowerarm_r", "hand_r", grip_r, pole_r, palm_normal=palm_r_stick)
        solve_two_bone_ik(arm, "upperarm_l", "lowerarm_l", "hand_l", grip_l, pole_l, palm_normal=palm_l_stick)
        curl_hand_fingers(arm, "r", 1.0)
        curl_hand_fingers(arm, "l", 1.0)

        palm_l = get_palm_world(arm, "hand_l")
        tube_dir = (palm_l - mouth_w).normalized()
        rot_m = make_basis_from_xz(tube_dir, Vector((0.0, 0.0, 1.0)))
        weapon_root.matrix_world = Matrix.Translation(mouth_w + tube_dir * 61.5) @ rot_m

    elif stance == "throw_1h":
        # Real-world overhand throwing knife stance: left arm pointing at target, right arm cocked at shoulder height,
        # knife blade tip (+X) clearly silhouetted pointing forward-left toward target!
        apply_natural_stance(arm, yaw_deg=-42.0, head_yaw_deg=36.0, stance="combat")
        aim_dir = Vector((0.55, -0.83, 0.05)).normalized()
        align_limb_to_dir(arm, "upperarm_l", aim_dir, Vector((-0.6, -0.6, -0.5)))
        align_limb_to_dir(arm, "lowerarm_l", aim_dir, Vector((-0.6, -0.6, -0.5)))
        align_limb_to_dir(arm, "hand_l",     aim_dir, Vector((-0.6, -0.6, -0.5)))
        curl_hand_fingers(arm, "l", 0.35)

        palm_throw = Vector((0.65, -0.75, 0.10))
        align_limb_to_dir(arm, "upperarm_r", Vector((-0.86, 0.25, 0.44)), palm_throw)
        align_limb_to_dir(arm, "lowerarm_r", Vector((-0.18, -0.25, 0.95)), palm_throw)
        align_limb_to_dir(arm, "hand_r",     Vector((0.25, -0.65, 0.72)), palm_throw)
        curl_hand_fingers(arm, "r", 0.95)
        palm_r = get_palm_world(arm, "hand_r")
        # Blade tip (+X) clearly sticking forward-left toward target past the fist
        rot_m = make_basis_from_xy(Vector((0.68, -0.65, 0.34)), Vector((0.0, 0.45, 0.89)))
        weapon_root.matrix_world = Matrix.Translation(palm_r + Vector((4.0, -3.0, 2.0))) @ rot_m

    elif stance == "sling_1h":
        # Real-world slinger ready stance: right arm relaxed at right hip/side, palm inward,
        # braided cords & leather stone pouch hanging cleanly straight down beside right thigh!
        apply_natural_stance(arm, yaw_deg=-18.0, head_yaw_deg=15.0, stance="neutral")
        pose_relaxed_left_arm(arm, "relaxed_side")
        palm_in = Vector((0.92, -0.35, 0.15))
        align_limb_to_dir(arm, "upperarm_r", Vector((-0.32, -0.05, -0.95)), palm_in)
        align_limb_to_dir(arm, "lowerarm_r", Vector((-0.28, -0.60, -0.75)), palm_in)
        align_limb_to_dir(arm, "hand_r",     Vector((-0.25, -0.64, -0.72)), palm_in)
        curl_hand_fingers(arm, "r", 1.0)
        palm_r = get_palm_world(arm, "hand_r")
        # +X = retention loop UP in closed fist; -X (35cm cords + stone pouch) hangs straight DOWN beside right thigh!
        rot_m = make_basis_from_xy(Vector((0.08, 0.05, 0.99)), Vector((0.0, -1.0, 0.05)))
        weapon_root.matrix_world = Matrix.Translation(palm_r) @ rot_m

    bpy.context.view_layer.update()
    bpy.ops.object.mode_set(mode='OBJECT')


def render_sheet(entries, out_filename):
    # High-res 2x2 grid: 900x960 per tribute (1800x1920 total) for crystal-clear hand & weapon inspection!
    cell_w, cell_h = 900, 960
    rendered_paths = []

    for tid, wpn_name, stance, label, is_closeup in entries:
        blend_p = os.path.join(TRIBUTE_DIR, f"SKM_Tribute_{tid}.blend")
        if not os.path.exists(blend_p):
            print(f"MISSING {blend_p}", flush=True)
            continue
        bpy.ops.wm.open_mainfile(filepath=blend_p)
        scene = bpy.context.scene
        arm = find_armature()
        if arm:
            wpn_root, _ = load_weapon_objects(wpn_name)
            pose_and_attach(arm, wpn_root, stance)
        else:
            print(f"WARNING: NO ARMATURE in {blend_p}", flush=True)

        scene.render.engine = 'BLENDER_EEVEE_NEXT'
        scene.render.resolution_x = cell_w
        scene.render.resolution_y = cell_h
        scene.render.resolution_percentage = 100
        scene.render.image_settings.file_format = 'PNG'
        scene.view_settings.view_transform = 'AgX'

        world = bpy.data.worlds.new("WeaponStudioWorld")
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
            lo.rotation_euler = (Vector((0.0, 0.0, 110.0)) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()

        cam_d = bpy.data.cameras.new("Cam")
        cam_d.clip_start = 1.0
        cam_d.clip_end = 5000.0
        cam_o = bpy.data.objects.new("Cam", cam_d)
        scene.collection.objects.link(cam_o)
        scene.camera = cam_o

        if is_closeup:
            if stance == "bow_2h":
                cam_d.lens = 42.0
                cloc = Vector((15.0, -215.0, 142.0))
                ctgt = Vector((28.0, -18.0, 134.0))
            elif stance == "slingshot_2h":
                cam_d.lens = 42.0
                cloc = Vector((24.0, -230.0, 140.0))
                ctgt = Vector((30.0, -18.0, 132.0))
            elif stance == "blowgun_2h":
                cam_d.lens = 46.0
                cloc = Vector((10.0, -195.0, 148.0))
                ctgt = Vector((28.0, -24.0, 144.0))
            else:
                cam_d.lens = 50.0
                cloc = Vector((-55.0, -180.0, 136.0))
                ctgt = Vector((8.0, -24.0, 128.0))
        elif stance in ("polearm_2h", "trident_2h"):
            cam_d.lens = 42.0
            cloc = Vector((-90.0, -290.0, 128.0))
            ctgt = Vector((8.0, -20.0, 114.0))
        else:
            cam_d.lens = 46.0
            cloc = Vector((-85.0, -275.0, 126.0))
            ctgt = Vector((-2.0, -14.0, 112.0))

        cam_o.location = cloc
        cam_o.rotation_euler = (ctgt - cloc).to_track_quat('-Z', 'Y').to_euler()
        out_p = os.path.join(PREVIEW_DIR, f"_wpnhold_{tid}_{wpn_name}.png")
        scene.render.filepath = out_p
        bpy.ops.render.render(write_still=True)
        rendered_paths.append((out_p, label))
        print(f"Rendered: {label}", flush=True)

    cols, rows = 2, 2
    W, H = cols * cell_w, rows * cell_h
    canvas = np.zeros((H, W, 4), dtype=np.float32)
    for idx, (p, label) in enumerate(rendered_paths[:4]):
        img = bpy.data.images.load(p, check_existing=False)
        px = np.array(img.pixels[:], dtype=np.float32).reshape((cell_h, cell_w, 4))
        draw_caption_bar(px, label)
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
    print(f"SAVED CONTACT SHEET: {out_path} ({W}x{H})", flush=True)


if __name__ == "__main__":
    render_sheet(SHEET_FIXES_CLOSEUP, "D01_D04_Fixes_Closeup.png")
    render_sheet(SHEET_MELEE_A,       "D01_D02_Melee_HD.png")
    render_sheet(SHEET_MELEE_B,       "D03_D04_Melee_HD.png")
    render_sheet(SHEET_RANGED_B,      "D01_D04_Ranged_HD.png")
    print("ALL HIGH-RES 2x2 WEAPON HOLD PREVIEWS COMPLETE!", flush=True)
