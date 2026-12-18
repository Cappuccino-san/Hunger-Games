import math
import os
import sys
import addon_utils
import bpy
import bmesh
from mathutils import Matrix, Quaternion, Vector

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
TEMPLATE_FBX = os.path.join(REPO_ROOT, "Tools", "BlenderTemplate", "TutorialTPP_RigTemplate.fbx")
OUT_FBX_DIR = os.path.join(REPO_ROOT, "Content", "External", "BlenderCharacters")
OUT_BLEND_DIR = os.path.join(REPO_ROOT, "Tools", "BlenderSources", "Tributes")

os.makedirs(OUT_FBX_DIR, exist_ok=True)
os.makedirs(OUT_BLEND_DIR, exist_ok=True)

MAT_NAMES = ("Mat_Skin", "Mat_Hair", "Mat_Shirt", "Mat_PantsBoots", "Mat_Trim", "Mat_EyeWhite", "Mat_EyeIris")
IDX_SKIN, IDX_HAIR, IDX_SHIRT, IDX_PANTS, IDX_TRIM, IDX_EYE_WHITE, IDX_EYE_IRIS = range(7)

MAT_PREVIEW = {
    "Mat_Skin": ((0.76, 0.56, 0.44, 1.0), 0.0, 0.58),
    "Mat_Hair": ((0.12, 0.09, 0.07, 1.0), 0.0, 0.65),
    "Mat_Shirt": ((0.22, 0.25, 0.22, 1.0), 0.0, 0.78),
    "Mat_PantsBoots": ((0.11, 0.11, 0.12, 1.0), 0.0, 0.72),
    "Mat_Trim": ((0.55, 0.44, 0.20, 1.0), 0.55, 0.38),
    "Mat_EyeWhite": ((0.92, 0.90, 0.87, 1.0), 0.0, 0.14),
    "Mat_EyeIris": ((0.18, 0.44, 0.28, 1.0), 0.05, 0.12),
}

VARIANTS = ("Male_A", "Male_B", "Female_A", "Female_B")


def _enable_mpfb2():
    for mod in addon_utils.modules():
        if "mpfb" in mod.__name__.lower():
            addon_utils.enable(mod.__name__, default_set=True)
    from bl_ext.user_default.mpfb.services.humanservice import HumanService
    return HumanService


def _ensure_materials(mesh_obj):
    mesh_obj.data.materials.clear()
    for name in MAT_NAMES:
        mat = bpy.data.materials.get(name) or bpy.data.materials.new(name)
        mat.use_nodes = True
        bsdf = mat.node_tree.nodes.get("Principled BSDF")
        if bsdf:
            rgba, met, rgh = MAT_PREVIEW[name]
            bsdf.inputs["Base Color"].default_value = rgba
            bsdf.inputs["Metallic"].default_value = met
            bsdf.inputs["Roughness"].default_value = rgh
            mat.diffuse_color = rgba
        mesh_obj.data.materials.append(mat)


def _basis_from_armature(arm_obj, mesh_obj):
    inv_mesh = mesh_obj.matrix_world.inverted()
    arm_mw = arm_obj.matrix_world

    def bpos(name):
        b = arm_obj.data.bones.get(name)
        if b is None:
            return Vector((0.0, 0.0, 0.0))
        return inv_mesh @ (arm_mw @ b.head_local)

    pelvis = bpos("pelvis")
    head = bpos("head")
    u_l = bpos("upperarm_l")
    u_r = bpos("upperarm_r")
    foot_l = bpos("foot_l")
    ball_l = bpos("ball_l")

    up = (head - pelvis).normalized()
    right = (u_r - u_l)
    right = (right - up * right.dot(up)).normalized()

    toes = (ball_l - foot_l)
    toes = toes - up * toes.dot(up)
    if toes.length > 1e-4:
        fwd = toes.normalized()
    else:
        fwd = right.cross(up).normalized()
    right = fwd.cross(up).normalized()
    if (u_r - u_l).dot(right) < 0:
        right = -right

    zs = [v.co.dot(up) for v in mesh_obj.data.vertices]
    z_min, z_max = min(zs), max(zs)
    height = max(z_max - z_min, 1e-4)
    cm = height / 192.0

    bones = {b.name: inv_mesh @ (arm_mw @ b.head_local) for b in arm_obj.data.bones}
    return {
        "up": up,
        "right": right,
        "fwd": fwd,
        "cm": cm,
        "z_min": z_min,
        "z_max": z_max,
        "height": height,
        "bones": bones,
    }


def _align_pose_bone_dir(rig, bone_name, child_bone_name, target_dir_world, blend=1.0):
    """Rotate a pose bone in world space so (head -> child.head) aligns with target_dir_world."""
    pb = rig.pose.bones.get(bone_name)
    pb_child = rig.pose.bones.get(child_bone_name) if child_bone_name else None
    if pb is None:
        return

    bpy.context.view_layer.update()
    p0 = rig.matrix_world @ pb.head
    p1 = (rig.matrix_world @ pb_child.head) if pb_child is not None else (rig.matrix_world @ pb.tail)
    cur_vec = p1 - p0
    if cur_vec.length < 1e-5 or target_dir_world.length < 1e-5:
        return

    q_delta = cur_vec.normalized().rotation_difference(target_dir_world.normalized())
    if blend < 1.0:
        q_delta = Quaternion((1.0, 0.0, 0.0, 0.0)).slerp(q_delta, blend)

    m_world = rig.matrix_world @ pb.matrix
    loc, rot, sca = m_world.decompose()
    new_m_world = Matrix.Translation(loc) @ (q_delta @ rot).to_matrix().to_4x4() @ Matrix.Diagonal(sca.to_4d())
    pb.matrix = rig.matrix_world.inverted() @ new_m_world
    bpy.context.view_layer.update()


def _pose_mpfb_to_template_tpose(ge_rig, tpp_arm):
    """Pose MPFB2 game_engine rig from A-pose into TutorialTPP's exact horizontal T-pose & vertical leg stance."""
    def tpp_dir(b0_name, b1_name):
        b0 = tpp_arm.data.bones.get(b0_name)
        b1 = tpp_arm.data.bones.get(b1_name)
        if b0 is None or b1 is None:
            return Vector((0.0, 0.0, 0.0))
        vec = (tpp_arm.matrix_world @ b1.head_local) - (tpp_arm.matrix_world @ b0.head_local)
        return vec.normalized() if vec.length > 1e-5 else Vector((0.0, 0.0, 0.0))

    bpy.ops.object.select_all(action="DESELECT")
    ge_rig.select_set(True)
    bpy.context.view_layer.objects.active = ge_rig
    bpy.ops.object.mode_set(mode="POSE")

    for side in ("l", "r"):
        _align_pose_bone_dir(ge_rig, f"upperarm_{side}", f"lowerarm_{side}", tpp_dir(f"upperarm_{side}", f"lowerarm_{side}"))
        _align_pose_bone_dir(ge_rig, f"lowerarm_{side}", f"hand_{side}", tpp_dir(f"lowerarm_{side}", f"hand_{side}"))
        _align_pose_bone_dir(ge_rig, f"hand_{side}", f"middle_01_{side}", tpp_dir(f"hand_{side}", f"middle_01_{side}"))
        # Closed-grip curl on fingers before baking so weapons seat naturally inside closed palms
        for finger in ("index", "middle", "ring", "pinky"):
            for seg, deg in (("01", 34.0), ("02", 48.0), ("03", 36.0)):
                pb = ge_rig.pose.bones.get(f"{finger}_{seg}_{side}")
                if pb is not None:
                    pb.rotation_mode = "XYZ"
                    pb.rotation_euler.x = math.radians(deg)
        for seg, deg in (("01", 16.0), ("02", 22.0)):
            pb = ge_rig.pose.bones.get(f"thumb_{seg}_{side}")
            if pb is not None:
                pb.rotation_mode = "XYZ"
                pb.rotation_euler.x = math.radians(deg)

    for side in ("l", "r"):
        _align_pose_bone_dir(ge_rig, f"thigh_{side}", f"calf_{side}", tpp_dir(f"thigh_{side}", f"calf_{side}"))
        _align_pose_bone_dir(ge_rig, f"calf_{side}", f"foot_{side}", tpp_dir(f"calf_{side}", f"foot_{side}"))
        _align_pose_bone_dir(ge_rig, f"foot_{side}", f"ball_{side}", tpp_dir(f"foot_{side}", f"ball_{side}"), blend=0.85)

    bpy.ops.object.mode_set(mode="OBJECT")
    bpy.context.view_layer.update()


def _create_tposed_mpfb_human(human_service, tpp_arm, template_mesh, district, variant):
    """Create MPFB2 human with game_engine weights, pose cleanly to TutorialTPP T-pose, and bake mesh."""
    is_female = variant.startswith("Female")
    is_b = variant.endswith("_B")
    # In MPFB2 macro_detail_dict, gender=1.0 is male and gender=0.0 is female.
    # Keep athletic proportions & matched height on females so arms/neck/pelvis align cleanly to TutorialTPP.
    macro = {
        "gender": 0.0 if is_female else 1.0,
        "age": 0.38 if is_b else 0.28,
        "muscle": 0.68 if (not is_female and is_b) else (0.58 if not is_female else (0.56 if is_b else 0.50)),
        "weight": 0.54 if is_b else 0.50,
        "height": 0.56 if not is_female else 0.54,
        "proportions": 0.52,
        "race": {
            "caucasian": 0.65 if district in (1, 2, 7, 12) else 0.30,
            "asian": 0.65 if district in (3, 4, 8) else 0.25,
            "african": 0.65 if district in (5, 6, 9, 10, 11) else 0.25,
        },
    }
    mpfb_human = human_service.create_human(
        mask_helpers=True,
        detailed_helpers=True,
        extra_vertex_groups=True,
        feet_on_ground=True,
        scale=0.1,
        macro_detail_dict=macro,
    )

    ge_rig = human_service.add_builtin_rig(mpfb_human, "game_engine", import_weights=True)

    for m in mpfb_human.modifiers:
        if m.type == "ARMATURE":
            m.use_deform_preserve_volume = True

    _pose_mpfb_to_template_tpose(ge_rig, tpp_arm)

    bpy.context.view_layer.update()
    ge_shoulder_y = 0.5 * (
        (ge_rig.matrix_world @ ge_rig.pose.bones["upperarm_l"].head).y
        + (ge_rig.matrix_world @ ge_rig.pose.bones["upperarm_r"].head).y
    )

    # Capture exact MPFB2 eye-socket eyeball centers from joint-l-eye / joint-r-eye BEFORE Mask modifier strips helpers
    raw_eye_centers = []
    mask_states = [(m, m.show_viewport) for m in mpfb_human.modifiers if m.type == "MASK"]
    for m, _ in mask_states:
        m.show_viewport = False
    bpy.context.view_layer.update()
    depsgraph = bpy.context.evaluated_depsgraph_get()
    eval_obj = mpfb_human.evaluated_get(depsgraph)
    eval_mesh = eval_obj.to_mesh()
    for vg_name in ("joint-r-eye", "joint-l-eye"):
        vg = mpfb_human.vertex_groups.get(vg_name)
        if vg is not None:
            g_idx = vg.index
            pts = [
                eval_obj.matrix_world @ v.co
                for v in eval_mesh.vertices
                if any(g.group == g_idx and g.weight > 0.5 for g in v.groups)
            ]
            if pts:
                raw_eye_centers.append(sum(pts, Vector((0.0, 0.0, 0.0))) / len(pts))
    eval_obj.to_mesh_clear()
    for m, was_shown in mask_states:
        m.show_viewport = was_shown
    bpy.context.view_layer.update()

    bpy.ops.object.select_all(action="DESELECT")
    mpfb_human.select_set(True)
    bpy.context.view_layer.objects.active = mpfb_human
    bpy.ops.object.convert(target="MESH")
    converted = bpy.context.active_object

    mw = converted.matrix_world.copy()
    converted.parent = None
    converted.matrix_world = mw

    tpp_arm.parent = None
    tpp_arm.location = (0.0, 0.0, 0.0)
    tpp_arm.rotation_euler = (0.0, 0.0, 0.0)
    tpp_arm.scale = (1.0, 1.0, 1.0)
    bpy.context.view_layer.update()

    src_zs = [v.co.z for v in template_mesh.data.vertices]
    src_h = max(max(src_zs) - min(src_zs), 1e-4)
    src_min_z = min(src_zs)
    tpp_ul = tpp_arm.matrix_world @ tpp_arm.data.bones["upperarm_l"].head_local
    tpp_ur = tpp_arm.matrix_world @ tpp_arm.data.bones["upperarm_r"].head_local
    tpp_shoulder_y = 0.5 * (tpp_ul.y + tpp_ur.y)

    for obj in list(bpy.data.objects):
        if obj != converted and obj != tpp_arm:
            bpy.data.objects.remove(obj, do_unlink=True)

    # Keep female target height closely matched to TutorialTPP (0.990) so mouth/chin never drop into neck_01
    # and upperarm/lowerarm/pelvis bones stay aligned with zero arm-collapse or waist gap.
    target_h = src_h * (0.995 if not is_female else 0.990)
    dst_zs = [v.co.z for v in converted.data.vertices]
    dst_h = max(max(dst_zs) - min(dst_zs), 1e-4)
    scale_f = target_h / dst_h

    bpy.ops.object.select_all(action="DESELECT")
    converted.select_set(True)
    bpy.context.view_layer.objects.active = converted
    bpy.ops.transform.resize(value=(scale_f, scale_f, scale_f))
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)

    dst_min_z = min(v.co.z for v in converted.data.vertices)
    dst_cx = 0.5 * (min(v.co.x for v in converted.data.vertices) + max(v.co.x for v in converted.data.vertices))
    dst_shoulder_y = ge_shoulder_y * scale_f
    delta = Vector((-dst_cx, tpp_shoulder_y - dst_shoulder_y, src_min_z - dst_min_z))
    bpy.ops.transform.translate(value=tuple(delta))
    bpy.ops.object.transform_apply(location=True, rotation=False, scale=False)

    # Transform recorded MPFB2 eye-socket centers through the exact same scale & translation into mesh local space
    if len(raw_eye_centers) == 2:
        inv_m = converted.matrix_world.inverted()
        xformed_eyes = [inv_m @ (p * scale_f + delta) for p in raw_eye_centers]
        converted["mpfb_eye_centers"] = [c for p in xformed_eyes for c in (p.x, p.y, p.z)]

    return converted


def _clean_and_bind_weights(mesh_obj, arm_obj):
    """Strip all non-bone MPFB2 vertex groups, enforce 67-bone table, limit to 4 influences, normalize, and bind."""
    valid_bones = {b.name for b in arm_obj.data.bones}

    scalp_verts = set()
    scalp_vg = mesh_obj.vertex_groups.get("scalp")
    if scalp_vg is not None:
        s_idx = scalp_vg.index
        for v in mesh_obj.data.vertices:
            for g in v.groups:
                if g.group == s_idx and g.weight > 0.5:
                    scalp_verts.add(v.index)
                    break

    for vg in list(mesh_obj.vertex_groups):
        if vg.name not in valid_bones:
            mesh_obj.vertex_groups.remove(vg)

    existing = {vg.name for vg in mesh_obj.vertex_groups}
    for bone in arm_obj.data.bones:
        if bone.name not in existing:
            mesh_obj.vertex_groups.new(name=bone.name)

    # Collapse finger bone weights into hand_l / hand_r so TutorialTPP finger rest-roll differences never twist/break hands
    finger_prefixes = ("index_", "middle_", "ring_", "pinky_", "thumb_")
    idx_to_vg = {vg.index: vg.name for vg in mesh_obj.vertex_groups}
    hand_l_vg = mesh_obj.vertex_groups["hand_l"]
    hand_r_vg = mesh_obj.vertex_groups["hand_r"]
    for v in mesh_obj.data.vertices:
        add_l = 0.0
        add_r = 0.0
        to_zero = []
        for g in v.groups:
            gname = idx_to_vg.get(g.group, "")
            if gname.startswith(finger_prefixes) and g.weight > 1e-5:
                if gname.endswith("_l"):
                    add_l += g.weight
                elif gname.endswith("_r"):
                    add_r += g.weight
                to_zero.append(g.group)
        for gidx in to_zero:
            mesh_obj.vertex_groups[gidx].remove([v.index])
        if add_l > 1e-5:
            hand_l_vg.add([v.index], add_l, "ADD")
        if add_r > 1e-5:
            hand_r_vg.add([v.index], add_r, "ADD")

    bpy.ops.object.select_all(action="DESELECT")
    mesh_obj.select_set(True)
    bpy.context.view_layer.objects.active = mesh_obj

    bpy.ops.object.mode_set(mode="WEIGHT_PAINT")
    for bname in ("clavicle_l", "clavicle_r", "upperarm_l", "upperarm_r", "lowerarm_l", "lowerarm_r", "thigh_l", "thigh_r"):
        vg = mesh_obj.vertex_groups.get(bname)
        if vg is not None:
            mesh_obj.vertex_groups.active = vg
            try:
                bpy.ops.object.vertex_group_smooth(factor=0.25, repeat=1)
            except RuntimeError:
                pass
    bpy.ops.object.mode_set(mode="OBJECT")

    bpy.ops.object.vertex_group_limit_total(group_select_mode="ALL", limit=4)
    bpy.ops.object.vertex_group_clean(group_select_mode="ALL", limit=0.005, keep_single=True)
    bpy.ops.object.vertex_group_normalize_all(group_select_mode="ALL", lock_active=False)

    pelvis_vg = mesh_obj.vertex_groups["pelvis"]
    for v in mesh_obj.data.vertices:
        total = sum(g.weight for g in v.groups)
        if total < 1e-4:
            pelvis_vg.add([v.index], 1.0, "REPLACE")
        elif abs(total - 1.0) > 1e-4:
            for g in v.groups:
                g.weight /= total

    mesh_obj.parent = arm_obj
    arm_mod = next((m for m in mesh_obj.modifiers if m.type == "ARMATURE"), None)
    if arm_mod is None:
        arm_mod = mesh_obj.modifiers.new(name="Armature", type="ARMATURE")
    arm_mod.object = arm_obj
    arm_mod.use_vertex_groups = True

    return scalp_verts


def _face_dominant_bone(face, deform, idx_to_name):
    totals = {}
    for v in face.verts:
        for idx, w in v[deform].items():
            totals[idx] = totals.get(idx, 0.0) + w
    if not totals:
        return ""
    best_idx = max(totals.items(), key=lambda kv: kv[1])[0]
    return idx_to_name.get(best_idx, "")


def _assign_base_materials(bm, deform, basis, idx_to_name, scalp_verts, district):
    up, right, fwd, cm = basis["up"], basis["right"], basis["fwd"], basis["cm"]
    b = basis["bones"]
    pelvis_z = b["pelvis"].dot(up)
    s2_z = b["spine_02"].dot(up)
    s3_z = b["spine_03"].dot(up)
    neck_z = b["neck_01"].dot(up)
    head_pos = b["head"]
    head_z = head_pos.dot(up)
    ul_x = abs(b["upperarm_l"].dot(right))
    ll_x = abs(b["lowerarm_l"].dot(right))
    hl_x = abs(b["hand_l"].dot(right))

    sleeveless = district in (4, 8, 11)
    short_sleeve = district in (1, 2, 7, 10)

    belt_center_z = pelvis_z + 5.5 * cm
    belt_half_h = 2.6 * cm

    for f in bm.faces:
        c = f.calc_center_median()
        z = c.dot(up)
        ax = abs(c.dot(right))
        gname = _face_dominant_bone(f, deform, idx_to_name)

        # Hard-lock all head/face/mouth/chin polygons above neck_z + 0.5 cm to Skin (or Scalp Hair only).
        # Prevents any neck_01/trim/shirt bleed onto female or male jaw/mouth ('beard/goatee' artifact).
        if gname == "head" or z > neck_z + 0.5 * cm:
            scalp_hits = sum(1 for v in f.verts if v.index in scalp_verts)
            dz = z - head_z
            df = (c - head_pos).dot(fwd)
            if (scalp_hits >= 2 and dz > 2.0 * cm) or dz > 7.5 * cm or (dz > 1.0 * cm and df < -3.5 * cm):
                f.material_index = IDX_HAIR
            else:
                f.material_index = IDX_SKIN
            continue

        if gname == "neck_01":
            if z < neck_z - 1.2 * cm:
                f.material_index = IDX_SHIRT
            else:
                f.material_index = IDX_SKIN
            continue

        if any(k in gname for k in ("hand", "index", "middle", "pinky", "ring", "thumb")):
            f.material_index = IDX_SKIN
            continue

        if "upperarm" in gname:
            if sleeveless and ax > ul_x + 2.0 * cm:
                f.material_index = IDX_SKIN
            elif short_sleeve and ax > (ul_x + ll_x) * 0.52:
                f.material_index = IDX_SKIN
            elif short_sleeve and abs(ax - (ul_x + ll_x) * 0.52) < 1.8 * cm:
                f.material_index = IDX_TRIM
            else:
                f.material_index = IDX_SHIRT
            continue

        if "lowerarm" in gname:
            if sleeveless or short_sleeve:
                f.material_index = IDX_SKIN
            elif ax > hl_x - 4.0 * cm:
                f.material_index = IDX_TRIM
            else:
                f.material_index = IDX_SHIRT
            continue

        if any(k in gname for k in ("foot", "ball", "calf", "thigh")) or z < pelvis_z + 6.5 * cm:
            # Unconditionally cover pelvis/hips/legs with pants (zero exposed pelvis skin under the belt)
            f.material_index = IDX_PANTS
            continue

        if gname == "pelvis":
            f.material_index = IDX_SHIRT if z > belt_center_z + belt_half_h else IDX_PANTS
            continue

        if abs(z - belt_center_z) <= belt_half_h:
            f.material_index = IDX_TRIM
        elif district in (1, 2, 5, 12) and z > s3_z + 5.0 * cm and ax < 14.0 * cm:
            f.material_index = IDX_TRIM
        elif district in (3, 6, 9) and abs(z - s2_z) < 2.2 * cm:
            f.material_index = IDX_TRIM
        else:
            f.material_index = IDX_SHIRT


def _add_fitted_shell(bm, deform, uv_layer, basis, src_faces, thickness_cm, mat_idx, rim_mat_idx=None, smooth_iters=1, feather_boundary=False):
    """Duplicate a region of body faces into a watertight, body-conforming shell inheriting exact multi-bone weights."""
    if not src_faces:
        return []

    cm = basis["cm"]
    thickness = thickness_cm * cm
    r, f_dir, u = basis["right"], basis["fwd"], basis["up"]
    inv_scale = 1.0 / max(basis["height"] * 0.25, 1e-4)

    patch_set = set(src_faces)
    patch_verts = list({v for f in src_faces for v in f.verts})
    boundary_verts = set()
    boundary_edges = []
    for f in src_faces:
        for e in f.edges:
            linked_in_patch = sum(1 for lf in e.link_faces if lf in patch_set)
            if linked_in_patch == 1:
                boundary_edges.append((e, f))
                boundary_verts.add(e.verts[0])
                boundary_verts.add(e.verts[1])

    inner_map = {}
    outer_map = {}
    for v in patch_verts:
        n = v.normal.normalized() if v.normal.length > 1e-5 else Vector((0.0, 0.0, 1.0))
        is_bnd = v in boundary_verts
        out_dist = (thickness * 0.28) if (feather_boundary and is_bnd) else thickness
        in_dist = -0.18 * cm if is_bnd else 0.0

        v_out = bm.verts.new(v.co + n * out_dist)
        for g_idx, w in v[deform].items():
            v_out[deform][g_idx] = w
        outer_map[v] = v_out

        if is_bnd:
            v_in = bm.verts.new(v.co + n * in_dist)
            for g_idx, w in v[deform].items():
                v_in[deform][g_idx] = w
            inner_map[v] = v_in

    new_faces = []
    for f in src_faces:
        try:
            nf = bm.faces.new([outer_map[v] for v in f.verts])
            nf.material_index = mat_idx
            nf.smooth = True
            new_faces.append(nf)
        except ValueError:
            pass

    r_mat = rim_mat_idx if rim_mat_idx is not None else mat_idx
    for e, parent_f in boundary_edges:
        v0, v1 = e.verts[0], e.verts[1]
        loops = list(parent_f.loops)
        for idx_l, lp in enumerate(loops):
            if lp.vert == v0 and loops[(idx_l + 1) % len(loops)].vert == v1:
                a, b_v = v0, v1
                break
        else:
            a, b_v = v1, v0
        try:
            rf = bm.faces.new([outer_map[b_v], outer_map[a], inner_map[a], inner_map[b_v]])
            rf.material_index = r_mat
            rf.smooth = True
            new_faces.append(rf)
        except ValueError:
            pass

    if smooth_iters > 0:
        interior_outer = [outer_map[v] for v in patch_verts if v not in boundary_verts]
        outer_set = set(outer_map.values())
        for _ in range(smooth_iters):
            deltas = {}
            for v_outer in interior_outer:
                nbrs = [e.other_vert(v_outer) for e in v_outer.link_edges if e.other_vert(v_outer) in outer_set]
                if nbrs:
                    avg = sum((v_nbr.co for v_nbr in nbrs), Vector((0.0, 0.0, 0.0))) / len(nbrs)
                    deltas[v_outer] = v_outer.co.lerp(avg, 0.35)
            for v_outer, pos in deltas.items():
                v_outer.co = pos

    for nf in new_faces:
        for lp in nf.loops:
            v_lp = lp.vert
            coord = v_lp.co
            lp[uv_layer].uv = (
                (coord.dot(r) + coord.dot(f_dir) * 0.5) * inv_scale,
                coord.dot(u) * inv_scale,
            )

    if new_faces:
        bmesh.ops.recalc_face_normals(bm, faces=new_faces)

    return new_faces


def _add_tapered_tube(bm, deform, uv_layer, basis, points, radii_cm, mat_idx, vg_weights, segs=12):
    """Build a smooth, organic tapered lofted tube (e.g., sleek ponytail) with clean UVs and smooth normals."""
    cm = basis["cm"]
    r_b, f_b, u_b = basis["right"], basis["fwd"], basis["up"]
    inv_scale = 1.0 / max(basis["height"] * 0.25, 1e-4)

    rings = []
    n_pts = len(points)
    for i, (pt, rad_cm) in enumerate(zip(points, radii_cm)):
        if i == 0:
            tang = (points[1] - points[0]).normalized()
        elif i == n_pts - 1:
            tang = (points[-1] - points[-2]).normalized()
        else:
            tang = (points[i + 1] - points[i - 1]).normalized()

        ref = r_b if abs(tang.dot(r_b)) < 0.9 else u_b
        side_a = tang.cross(ref).normalized()
        side_b = tang.cross(side_a).normalized()

        t = i / max(n_pts - 1, 1)
        w_dict = vg_weights(t) if callable(vg_weights) else vg_weights

        ring = []
        rad = max(rad_cm * cm, 0.15 * cm)
        for s in range(segs):
            ang = (2.0 * math.pi * s) / segs
            pos = pt + (side_a * math.cos(ang) + side_b * math.sin(ang)) * rad
            v = bm.verts.new(pos)
            for g_idx, w in w_dict.items():
                if w > 1e-4:
                    v[deform][g_idx] = w
            ring.append(v)
        rings.append(ring)

    faces = []
    for i in range(n_pts - 1):
        r0, r1 = rings[i], rings[i + 1]
        for s in range(segs):
            sn = (s + 1) % segs
            try:
                f = bm.faces.new([r0[s], r0[sn], r1[sn], r1[s]])
                f.material_index = mat_idx
                f.smooth = True
                faces.append(f)
            except ValueError:
                pass

    tip_center = bm.verts.new(points[-1] + (points[-1] - points[-2]).normalized() * (0.4 * cm))
    w_tip = vg_weights(1.0) if callable(vg_weights) else vg_weights
    for g_idx, w in w_tip.items():
        if w > 1e-4:
            tip_center[deform][g_idx] = w
    for s in range(segs):
        sn = (s + 1) % segs
        try:
            f = bm.faces.new([rings[-1][s], rings[-1][sn], tip_center])
            f.material_index = mat_idx
            f.smooth = True
            faces.append(f)
        except ValueError:
            pass

    for f in faces:
        for lp in f.loops:
            v_lp = lp.vert
            coord = v_lp.co
            lp[uv_layer].uv = (
                (coord.dot(r_b) + coord.dot(f_b) * 0.5) * inv_scale,
                coord.dot(u_b) * inv_scale,
            )

    if faces:
        bmesh.ops.recalc_face_normals(bm, faces=faces)
    return faces


def _add_hairstyle(bm, deform, uv_layer, basis, vg_map, scalp_verts, base_faces, variant):
    """Build scalp-conforming hairstyles directly from MPFB2's anatomical scalp topology."""
    up, right, fwd, cm = basis["up"], basis["right"], basis["fwd"], basis["cm"]
    head = basis["bones"]["head"]
    head_z = head.dot(up)
    vg_head = vg_map["head"]
    vg_neck = vg_map["neck_01"]

    scalp_faces = [
        f for f in base_faces
        if sum(1 for v in f.verts if v.index in scalp_verts) >= 3
        and f.calc_center_median().dot(up) > head_z - 1.5 * cm
    ]
    if not scalp_faces:
        scalp_faces = [f for f in base_faces if f.material_index == IDX_HAIR]

    if variant == "Male_A":
        _add_fitted_shell(bm, deform, uv_layer, basis, scalp_faces, thickness_cm=1.35, mat_idx=IDX_HAIR, smooth_iters=5, feather_boundary=True)
        # Sculpted swept-back top hair volume so the hairline looks styled instead of a tight cap
        for side_x in (-3.2, -1.2, 1.2, 3.2):
            sweep_pts = [
                head + up * (12.8 * cm) + fwd * (6.2 * cm) + right * (side_x * cm),
                head + up * (14.4 * cm) + fwd * (2.0 * cm) + right * (side_x * 1.08 * cm),
                head + up * (14.0 * cm) - fwd * (3.5 * cm) + right * (side_x * 1.05 * cm),
                head + up * (11.2 * cm) - fwd * (8.2 * cm) + right * (side_x * 0.85 * cm),
            ]
            _add_tapered_tube(bm, deform, uv_layer, basis, sweep_pts, [1.5, 2.1, 2.0, 1.3], IDX_HAIR, {vg_head: 1.0}, segs=10)

    elif variant == "Male_B":
        _add_fitted_shell(bm, deform, uv_layer, basis, scalp_faces, thickness_cm=1.55, mat_idx=IDX_HAIR, smooth_iters=5, feather_boundary=True)
        crown_faces = [
            f for f in scalp_faces
            if (f.calc_center_median().dot(up) - head_z) > 7.0 * cm
            and (f.calc_center_median() - head).dot(fwd) > -2.0 * cm
        ]
        if crown_faces:
            _add_fitted_shell(bm, deform, uv_layer, basis, crown_faces, thickness_cm=2.1, mat_idx=IDX_HAIR, smooth_iters=5, feather_boundary=True)

    elif variant == "Female_A":
        _add_fitted_shell(bm, deform, uv_layer, basis, scalp_faces, thickness_cm=1.40, mat_idx=IDX_HAIR, smooth_iters=5, feather_boundary=True)
        # Smooth side-swept crown & temple framing locks (hides any forehead quad stair-stepping)
        for side_s in (-1.0, 1.0):
            lock_pts = [
                head + up * (13.4 * cm) + fwd * (5.2 * cm) + right * (side_s * 1.6 * cm),
                head + up * (12.2 * cm) + fwd * (4.6 * cm) + right * (side_s * 5.2 * cm),
                head + up * (8.5 * cm) + fwd * (1.8 * cm) + right * (side_s * 7.6 * cm),
                head + up * (4.2 * cm) - fwd * (3.2 * cm) + right * (side_s * 6.8 * cm),
            ]
            _add_tapered_tube(bm, deform, uv_layer, basis, lock_pts, [1.4, 2.0, 1.9, 1.3], IDX_HAIR, {vg_head: 1.0}, segs=10)

        back_verts = [v for f in scalp_faces for v in f.verts if abs(v.co.dot(right)) < 3.0 * cm]
        if back_verts:
            anchor = min(back_verts, key=lambda v: (v.co - head).dot(fwd)).co.copy()
            anchor = anchor + up * (1.8 * cm) + fwd * (0.6 * cm)
        else:
            anchor = head + up * (6.8 * cm) - fwd * (10.5 * cm)

        tie_pts = [anchor + fwd * (0.6 * cm), anchor - fwd * (1.2 * cm)]
        _add_tapered_tube(bm, deform, uv_layer, basis, tie_pts, [2.2, 2.3], IDX_TRIM, {vg_head: 1.0}, segs=12)

        pony_pts = [
            anchor - fwd * (0.8 * cm),
            anchor - fwd * (3.6 * cm) - up * (1.0 * cm),
            anchor - fwd * (5.8 * cm) - up * (5.0 * cm),
            anchor - fwd * (6.4 * cm) - up * (11.0 * cm),
            anchor - fwd * (5.8 * cm) - up * (17.0 * cm),
            anchor - fwd * (4.8 * cm) - up * (21.5 * cm),
        ]
        pony_radii = [2.0, 3.1, 3.3, 2.7, 1.7, 0.6]
        _add_tapered_tube(
            bm, deform, uv_layer, basis, pony_pts, pony_radii, IDX_HAIR,
            lambda t: {vg_head: 1.0 - 0.35 * max(0.0, (t - 0.4) / 0.6), vg_neck: 0.35 * max(0.0, (t - 0.4) / 0.6)},
            segs=14,
        )

    else:
        _add_fitted_shell(bm, deform, uv_layer, basis, scalp_faces, thickness_cm=1.55, mat_idx=IDX_HAIR, smooth_iters=2, feather_boundary=True)

        for angle_deg in (-65, -40, -18, 0, 18, 40, 65):
            ang = math.radians(angle_deg)
            radial = (-fwd * math.cos(ang) + right * math.sin(ang)).normalized()
            base_pt = head + up * (4.0 * cm) + radial * (9.2 * cm)
            mid_pt = head - up * (2.5 * cm) + radial * (10.4 * cm)
            low_pt = head - up * (9.0 * cm) + radial * (9.6 * cm) - fwd * (0.8 * cm)
            tip_pt = head - up * (13.0 * cm) + radial * (8.4 * cm) - fwd * (1.2 * cm)
            rad_scale = 1.0 if abs(angle_deg) <= 40 else 0.78
            _add_tapered_tube(
                bm, deform, uv_layer, basis,
                [base_pt, mid_pt, low_pt, tip_pt],
                [2.2 * rad_scale, 2.7 * rad_scale, 2.3 * rad_scale, 0.9 * rad_scale],
                IDX_HAIR,
                lambda t: {vg_head: 1.0 - 0.4 * max(0.0, (t - 0.5) / 0.5), vg_neck: 0.4 * max(0.0, (t - 0.5) / 0.5)},
                segs=10,
            )


def _compute_head_landmarks(src_bm, basis):
    """Compute scale-invariant anatomical head landmarks (chin, eyes, brow, forehead, crown) from src_bm."""
    up, right, fwd, cm = basis["up"], basis["right"], basis["fwd"], basis["cm"]
    head = basis["bones"]["head"]
    neck_z = basis["bones"]["neck_01"].dot(up)
    head_f = head.dot(fwd)

    head_verts = [v for v in src_bm.verts if v.co.dot(up) > neck_z + 2.0 * cm]
    if not head_verts:
        hz = head.dot(up)
        return {
            "chin_z": hz - 4.0 * cm,
            "head_top_z": hz + 18.0 * cm,
            "eye_z": hz + 6.8 * cm,
            "brow_z": hz + 9.0 * cm,
            "forehead_z": hz + 11.8 * cm,
            "eye_centers": [
                head - right * (3.15 * cm) + up * (6.8 * cm) + fwd * (9.2 * cm),
                head + right * (3.15 * cm) + up * (6.8 * cm) + fwd * (9.2 * cm),
            ],
        }

    head_top_z = max(v.co.dot(up) for v in head_verts)
    # Chin is the lowest forward-facing vertex above neck_z
    front_head = [v for v in head_verts if (v.co - head).dot(fwd) > 2.5 * cm and abs((v.co - head).dot(right)) < 4.5 * cm]
    chin_z = min((v.co.dot(up) for v in front_head), default=head_top_z - 22.0 * cm)
    head_h = max(head_top_z - chin_z, 18.0 * cm)

    # Primary: use exact MPFB2 joint-r-eye / joint-l-eye centers recorded before helper masking.
    # Secondary: query recessed MPFB2 closed inner eye-socket pocket vertices directly.
    eye_centers = []
    eye_zs = []
    recorded = basis.get("mpfb_eye_centers")
    if recorded and len(recorded) == 2:
        eye_centers = list(recorded)
        eye_zs = [c.dot(up) for c in eye_centers]
    else:
        for side_sign in (-1.0, 1.0):
            # MPFB2 eye sockets are closed inner pockets recessed behind the brow/cheek at ~46..56% head height
            pocket_candidates = [
                v.co for v in head_verts
                if 1.6 * cm < (v.co - head).dot(right) * side_sign < 4.8 * cm
                and 0.44 < (v.co.dot(up) - chin_z) / head_h < 0.58
                and (v.co - head).dot(fwd) > 5.0 * cm
            ]
            if len(pocket_candidates) >= 8:
                # Inner pocket vertices sit behind the eyelid rim (lowest 25% forward depth in the eye patch)
                pocket_candidates.sort(key=lambda p: (p - head).dot(fwd))
                inner = pocket_candidates[: max(6, len(pocket_candidates) // 4)]
                c = sum(inner, Vector((0.0, 0.0, 0.0))) / len(inner) + fwd * (0.45 * cm)
            else:
                est_z = chin_z + 0.50 * head_h
                c = head + right * (side_sign * 3.15 * cm) + up * (est_z - head.dot(up)) + fwd * (7.6 * cm)
            eye_centers.append(c)
            eye_zs.append(c.dot(up))

    eye_z = sum(eye_zs) / len(eye_zs)
    brow_z = eye_z + 0.095 * head_h
    forehead_z = eye_z + 0.21 * head_h
    return {
        "chin_z": chin_z,
        "head_top_z": head_top_z,
        "head_h": head_h,
        "eye_z": eye_z,
        "brow_z": brow_z,
        "forehead_z": forehead_z,
        "eye_centers": eye_centers,
    }


def _add_eyeballs(bm, src_bm, deform, uv_layer, basis, vg_map):
    """Build anatomically seated 1.18 cm eyeballs (sclera + iris + pupil) cleanly inside MPFB2 eye sockets."""
    up, right, fwd, cm = basis["up"], basis["right"], basis["fwd"], basis["cm"]
    vg_head = vg_map["head"]
    landmarks = _compute_head_landmarks(src_bm, basis)
    basis["head_landmarks"] = landmarks

    # Build orthonormal frame: local +X=right, +Y=up, +Z=fwd
    rot_m = Matrix((
        (right.x, up.x, fwd.x, 0.0),
        (right.y, up.y, fwd.y, 0.0),
        (right.z, up.z, fwd.z, 0.0),
        (0.0,     0.0,  0.0,   1.0),
    ))

    def _add_ellipsoid(center, rx_cm, ry_cm, rz_cm, mat_idx, u_seg=14, v_seg=10):
        scale_m = Matrix.Diagonal((rx_cm * cm, ry_cm * cm, rz_cm * cm, 1.0))
        xform = Matrix.Translation(center) @ rot_m @ scale_m
        ret = bmesh.ops.create_uvsphere(bm, u_segments=u_seg, v_segments=v_seg, radius=1.0, matrix=xform)
        verts = ret["verts"]
        vset = set(verts)
        for v in verts:
            v[deform][vg_head] = 1.0
        faces = [f for f in bm.faces if all(v in vset for v in f.verts)]
        for f in faces:
            f.material_index = mat_idx
            f.smooth = True
            for lp in f.loops:
                lp[uv_layer].uv = (0.5, 0.5)
        if faces:
            bmesh.ops.recalc_face_normals(bm, faces=faces)

    for ec in landmarks["eye_centers"]:
        # Shift eyeball +0.75 cm forward so cornea/iris sit flush at the eyelid aperture (never sunken/recessed)
        ec_f = ec + fwd * (0.75 * cm)
        _add_ellipsoid(ec_f, 1.22, 1.22, 1.22, IDX_EYE_WHITE, u_seg=18, v_seg=12)
        # Colored iris dome seated cleanly on the anterior sclera pole
        _add_ellipsoid(ec_f + fwd * (1.12 * cm), 0.58, 0.58, 0.18, IDX_EYE_IRIS, u_seg=16, v_seg=8)
        # Crisp dark pupil centered on the iris
        _add_ellipsoid(ec_f + fwd * (1.22 * cm), 0.26, 0.26, 0.10, IDX_PANTS, u_seg=12, v_seg=6)


def _copy_bmesh_into(dst_bm, src_bm):
    """Merge all verts, faces, deform weights, and UVs from src_bm into dst_bm."""
    dst_deform = dst_bm.verts.layers.deform.verify()
    dst_uv = dst_bm.loops.layers.uv.verify()
    src_deform = src_bm.verts.layers.deform.verify()
    src_uv = src_bm.loops.layers.uv.verify()

    v_map = {}
    for v in src_bm.verts:
        nv = dst_bm.verts.new(v.co)
        for g_idx, w in v[src_deform].items():
            nv[dst_deform][g_idx] = w
        v_map[v] = nv

    new_faces = []
    for f in src_bm.faces:
        try:
            nf = dst_bm.faces.new([v_map[v] for v in f.verts])
            nf.material_index = f.material_index
            nf.smooth = f.smooth
            for lp_src, lp_dst in zip(f.loops, nf.loops):
                lp_dst[dst_uv].uv = lp_src[src_uv].uv
            new_faces.append(nf)
        except ValueError:
            pass
    return new_faces


def _extract_bisected_garment(
    src_bm,
    basis,
    planes,
    keep_fn,
    offset_cm,
    mat_idx,
    rim_mat_idx=None,
    smooth_iters=2,
    cuff_flare_cm=0.0,
    boot_mode=False,
    drape_torso=False,
):
    """Extract a razor-sharp bisected garment shell from src_bm with clean hems, draped torso, and inherited weights."""
    cm = basis["cm"]
    up, right, fwd = basis["up"], basis["right"], basis["fwd"]
    inv_scale = 1.0 / max(basis["height"] * 0.25, 1e-4)

    g_bm = src_bm.copy()
    g_bm.verts.ensure_lookup_table()
    g_bm.edges.ensure_lookup_table()
    g_bm.faces.ensure_lookup_table()

    for p_co, p_no in planes:
        geom = list(g_bm.verts) + list(g_bm.edges) + list(g_bm.faces)
        bmesh.ops.bisect_plane(
            g_bm,
            geom=geom,
            dist=1e-4 * cm,
            plane_co=p_co,
            plane_no=p_no,
            clear_inner=False,
            clear_outer=False,
        )

    g_bm.faces.ensure_lookup_table()
    drop_faces = [f for f in g_bm.faces if not keep_fn(f.calc_center_median())]
    if drop_faces:
        bmesh.ops.delete(g_bm, geom=drop_faces, context="FACES")

    loose_verts = [v for v in g_bm.verts if not v.link_faces]
    if loose_verts:
        bmesh.ops.delete(g_bm, geom=loose_verts, context="VERTS")

    if not g_bm.faces:
        g_bm.free()
        return None

    bmesh.ops.recalc_face_normals(g_bm, faces=list(g_bm.faces))
    g_bm.normal_update()

    deform_g = g_bm.verts.layers.deform.verify()
    uv_g = g_bm.loops.layers.uv.verify()

    if boot_mode:
        # Build a clean rounded boot toe-box via convex hull of the lower foot so zero toes ever show
        zs = [v.co.dot(up) for v in g_bm.verts]
        min_z = min(zs)
        split_z = min_z + 6.5 * cm
        foot_verts = [v for v in g_bm.verts if v.co.dot(up) <= split_z]
        if len(foot_verts) >= 8:
            # Split into left and right foot hulls
            for side_sign in (-1.0, 1.0):
                side_fv = [v for v in foot_verts if v.co.dot(right) * side_sign > 0.0]
                if len(side_fv) >= 6:
                    # Record nearest original vertex weights before hulling
                    orig_samples = [(v.co.copy(), dict(v[deform_g].items())) for v in side_fv]
                    hull_res = bmesh.ops.convex_hull(g_bm, input=side_fv, use_existing_faces=False)
                    # Keep outer hull faces, delete interior foot faces
                    interior_f = [f for f in hull_res.get("geom_interior", []) if isinstance(f, bmesh.types.BMFace)]
                    if interior_f:
                        bmesh.ops.delete(g_bm, geom=interior_f, context="FACES")
                    # Re-assign weights to any hull verts
                    for g_item in hull_res.get("geom", []):
                        if isinstance(g_item, bmesh.types.BMVert) and not g_item[deform_g]:
                            best_w = min(orig_samples, key=lambda s: (s[0] - g_item.co).length_squared)[1]
                            for g_idx, w in best_w.items():
                                g_item[deform_g][g_idx] = w
            g_bm.verts.ensure_lookup_table()
            g_bm.faces.ensure_lookup_table()
            bmesh.ops.recalc_face_normals(g_bm, faces=list(g_bm.faces))
            g_bm.normal_update()

    boundary_verts = {v for e in g_bm.edges if len(e.link_faces) == 1 for v in e.verts}
    boundary_edges = [(e, e.link_faces[0]) for e in g_bm.edges if len(e.link_faces) == 1]

    inner_map = {}
    zs_all = [v.co.dot(up) for v in g_bm.verts]
    min_z_all = min(zs_all) if zs_all else 0.0

    for v in g_bm.verts:
        n = v.normal.normalized() if v.normal.length > 1e-5 else Vector((0.0, 0.0, 1.0))
        is_bnd = v in boundary_verts
        orig_co = v.co.copy()
        extra = cuff_flare_cm * cm if is_bnd else 0.0
        v.co = orig_co + n * (offset_cm * cm + extra)

        if boot_mode and orig_co.dot(up) < min_z_all + 1.8 * cm:
            z_cur = v.co.dot(up)
            target_sole_z = min_z_all - 0.50 * cm
            v.co = v.co + up * (target_sole_z - z_cur) + n * (0.35 * cm)

        if is_bnd:
            v_in = g_bm.verts.new(orig_co - n * (0.25 * cm))
            for g_idx, w in v[deform_g].items():
                v_in[deform_g][g_idx] = w
            inner_map[v] = v_in

    # Smooth boundary hems/armholes along their boundary neighbors so sleeveless cuts are crisp curves
    inner_vals = set(inner_map.values())
    for _ in range(2):
        bnd_deltas = {}
        for v in boundary_verts:
            bnd_nbrs = [e.other_vert(v) for e in v.link_edges if e.other_vert(v) in boundary_verts]
            if len(bnd_nbrs) == 2:
                mid = (bnd_nbrs[0].co + bnd_nbrs[1].co) * 0.5
                bnd_deltas[v] = v.co.lerp(mid, 0.35)
        for v, pos in bnd_deltas.items():
            v.co = pos

    # Bridge concave chest/sternum and belly/navel depressions relative to spine_02 so fabric drapes naturally
    if drape_torso:
        pelvis_z = basis["bones"]["pelvis"].dot(up)
        s2_pos = basis["bones"]["spine_02"]
        s2_z = s2_pos.dot(up)
        s3_z = basis["bones"]["spine_03"].dot(up)
        torso_front = [
            v for v in g_bm.verts
            if v not in boundary_verts and v not in inner_vals
            and (pelvis_z - 1.5 * cm) < v.co.dot(up) < (s3_z + 3.5 * cm)
            and abs((v.co - s2_pos).dot(right)) < 15.5 * cm
            and (v.co - s2_pos).dot(fwd) > 2.0 * cm
        ]
        # Vertical drape envelope per lateral strip: bridge under-chest & navel concavity smoothly between chest peak and waist
        strip_w = 2.0 * cm
        strips = {}
        for v in torso_front:
            b_key = int(round((v.co - s2_pos).dot(right) / strip_w))
            strips.setdefault(b_key, []).append(v)
        for verts_col in strips.values():
            chest_vs = [v for v in verts_col if s2_z - 1.0 * cm <= v.co.dot(up) <= s3_z + 2.5 * cm]
            waist_vs = [v for v in verts_col if pelvis_z - 1.0 * cm <= v.co.dot(up) <= s2_z - 7.0 * cm]
            if chest_vs and waist_vs:
                peak_v = max(chest_vs, key=lambda v: (v.co - s2_pos).dot(fwd))
                low_v = max(waist_vs, key=lambda v: (v.co - s2_pos).dot(fwd))
                z_hi, f_hi = peak_v.co.dot(up), (peak_v.co - s2_pos).dot(fwd)
                z_lo, f_lo = low_v.co.dot(up), (low_v.co - s2_pos).dot(fwd)
                if z_hi - z_lo > 2.0 * cm:
                    for v in verts_col:
                        vz = v.co.dot(up)
                        if z_lo <= vz <= z_hi:
                            t = (vz - z_lo) / (z_hi - z_lo)
                            env_f = f_lo + t * (f_hi - f_lo)
                            cur_f = (v.co - s2_pos).dot(fwd)
                            if env_f > cur_f:
                                v.co = v.co + fwd * ((env_f - cur_f) * 0.78)
        # Lateral + vertical forward-only Laplacian relaxation to bridge sternum cleavage and smooth creases
        for _ in range(14):
            drape_deltas = {}
            for v in torso_front:
                nbrs = [e.other_vert(v) for e in v.link_edges if e.other_vert(v) not in inner_vals]
                if nbrs:
                    avg_f = sum((n_v.co - s2_pos).dot(fwd) for n_v in nbrs) / len(nbrs)
                    cur_f = (v.co - s2_pos).dot(fwd)
                    if avg_f > cur_f:
                        drape_deltas[v] = v.co + fwd * ((avg_f - cur_f) * 0.82)
            for v, pos in drape_deltas.items():
                v.co = pos

    if smooth_iters > 0:
        for _ in range(smooth_iters):
            deltas = {}
            for v in g_bm.verts:
                if v in boundary_verts or v in inner_vals:
                    continue
                nbrs = [e.other_vert(v) for e in v.link_edges if e.other_vert(v) not in inner_vals]
                if nbrs:
                    avg = sum((n_v.co for n_v in nbrs), Vector((0.0, 0.0, 0.0))) / len(nbrs)
                    deltas[v] = v.co.lerp(avg, 0.32)
            for v, pos in deltas.items():
                v.co = pos

    for f in g_bm.faces:
        f.material_index = mat_idx
        f.smooth = True

    r_mat = rim_mat_idx if rim_mat_idx is not None else mat_idx
    for e, parent_f in boundary_edges:
        v0, v1 = e.verts[0], e.verts[1]
        loops = list(parent_f.loops)
        for idx_l, lp in enumerate(loops):
            if lp.vert == v0 and loops[(idx_l + 1) % len(loops)].vert == v1:
                a, b_v = v0, v1
                break
        else:
            a, b_v = v1, v0
        try:
            rf = g_bm.faces.new([b_v, a, inner_map[a], inner_map[b_v]])
            rf.material_index = r_mat
            rf.smooth = True
        except (ValueError, KeyError):
            pass

    for f in g_bm.faces:
        for lp in f.loops:
            v_lp = lp.vert
            coord = v_lp.co
            lp[uv_g].uv = (
                (coord.dot(right) + coord.dot(fwd) * 0.5) * inv_scale,
                coord.dot(up) * inv_scale,
            )

    bmesh.ops.recalc_face_normals(g_bm, faces=list(g_bm.faces))
    return g_bm


def _sample_contour_ring(src_bm, basis, z_cm, n_segs=28):
    """Sample body surface contour at height z_cm above min_z (or world Z) for clean belts/collars."""
    up, right, fwd, cm = basis["up"], basis["right"], basis["fwd"], basis["cm"]
    band = [v.co for v in src_bm.verts if abs(v.co.dot(up) - z_cm) < 2.5 * cm]
    if not band:
        return []
    cx = sum(p.dot(right) for p in band) / len(band)
    cy = sum(p.dot(fwd) for p in band) / len(band)
    center = right * cx + fwd * cy + up * z_cm
    pts = []
    for i in range(n_segs):
        ang = (2.0 * math.pi * i) / n_segs
        d = right * math.cos(ang) + fwd * math.sin(ang)
        best_r = 0.0
        for p in band:
            rel = p - center
            proj = rel.dot(d)
            perp = abs(rel.dot(right * (-math.sin(ang)) + fwd * math.cos(ang)))
            if proj > 0 and perp < 3.5 * cm and proj > best_r:
                best_r = proj
        if best_r < 3.0 * cm:
            best_r = 12.0 * cm
        pts.append((center, d, best_r))
    return pts


def _add_contour_band(bm, deform, uv_layer, basis, src_bm, z_center, half_h_cm, thick_cm, mat_idx, weights_dict, n_segs=28):
    """Build a smooth closed 3D band (belt, collar, headband) hugging the body contour."""
    cm = basis["cm"]
    up, right, fwd = basis["up"], basis["right"], basis["fwd"]
    inv_scale = 1.0 / max(basis["height"] * 0.25, 1e-4)
    samples = _sample_contour_ring(src_bm, basis, z_center, n_segs=n_segs)
    if not samples:
        return []

    hh = half_h_cm * cm
    th = thick_cm * cm
    rings = []
    for dz, dr in ((-hh, -0.15 * cm), (-hh, th), (hh, th), (hh, -0.15 * cm)):
        ring = []
        for center, d, rad in samples:
            pos = center + up * dz + d * (rad + dr)
            v = bm.verts.new(pos)
            for g_idx, w in weights_dict.items():
                if w > 1e-4:
                    v[deform][g_idx] = w
            ring.append(v)
        rings.append(ring)

    faces = []
    for r_idx in range(4):
        r0 = rings[r_idx]
        r1 = rings[(r_idx + 1) % 4]
        for s in range(n_segs):
            sn = (s + 1) % n_segs
            try:
                f = bm.faces.new([r0[s], r0[sn], r1[sn], r1[s]])
                f.material_index = mat_idx
                f.smooth = True
                faces.append(f)
            except ValueError:
                pass

    for f in faces:
        for lp in f.loops:
            v_lp = lp.vert
            coord = v_lp.co
            lp[uv_layer].uv = (
                (coord.dot(right) + coord.dot(fwd) * 0.5) * inv_scale,
                coord.dot(up) * inv_scale,
            )
    if faces:
        bmesh.ops.recalc_face_normals(bm, faces=faces)
    return faces


def _add_tailored_outfit_and_gear(bm, src_bm, deform, uv_layer, basis, vg_map, idx_to_name, district, variant):
    """Build clean, bisected tailored garments, boots, belts, collars, and district gear."""
    up, right, fwd, cm = basis["up"], basis["right"], basis["fwd"], basis["cm"]
    b = basis["bones"]
    pelvis_z = b["pelvis"].dot(up)
    s1_z = b["spine_01"].dot(up)
    s2_z = b["spine_02"].dot(up)
    s3_z = b["spine_03"].dot(up)
    neck_z = b["neck_01"].dot(up)
    head_pos = b["head"]
    head_z = head_pos.dot(up)
    ul_x = abs(b["upperarm_l"].dot(right))
    ll_x = abs(b["lowerarm_l"].dot(right))
    hl_x = abs(b["hand_l"].dot(right))
    calf_z = b["calf_l"].dot(up)
    foot_z = b["foot_l"].dot(up)

    sleeveless = district in (4, 8, 11) and not (district == 11 and variant.endswith("_A"))
    short_sleeve = district in (1, 2, 7, 10) and not (district == 1 and variant.endswith("_A"))

    # 1. 3D Boots (all districts: smooth toe-box, flat sole, clean mid-calf cuff)
    boot_top_z = foot_z + (15.5 if district in (1, 2, 6, 7, 10, 12) else 12.0) * cm
    boots_bm = _extract_bisected_garment(
        src_bm, basis,
        planes=[(up * boot_top_z, up)],
        keep_fn=lambda c: c.dot(up) < boot_top_z,
        offset_cm=0.95,
        mat_idx=IDX_PANTS,
        rim_mat_idx=IDX_TRIM if district in (1, 5, 10) else IDX_PANTS,
        smooth_iters=1,
        cuff_flare_cm=0.25,
        boot_mode=True,
    )
    if boots_bm:
        _copy_bmesh_into(bm, boots_bm)
        boots_bm.free()

    # Helper: add a crisp beveled 3D tactical gear box (buckle, pouch, plate, visor lens) weighted to a bone
    rot_m = Matrix((
        (right.x, up.x, fwd.x, 0.0),
        (right.y, up.y, fwd.y, 0.0),
        (right.z, up.z, fwd.z, 0.0),
        (0.0,     0.0,  0.0,   1.0),
    ))
    def _add_gear_box(center, sx_cm, sy_cm, sz_cm, mat_idx, weights_dict):
        scale_m = Matrix.Diagonal((sx_cm * cm, sy_cm * cm, sz_cm * cm, 1.0))
        xform = Matrix.Translation(center) @ rot_m @ scale_m
        ret = bmesh.ops.create_cube(bm, size=1.0, matrix=xform)
        verts = ret["verts"]
        vset = set(verts)
        for v in verts:
            for g_i, w in weights_dict.items():
                v[deform][g_i] = w
        faces = [f for f in bm.faces if all(v in vset for v in f.verts)]
        for f in faces:
            f.material_index = mat_idx
            f.smooth = False
            for lp in f.loops:
                lp[uv_layer].uv = (0.5, 0.5)
        if faces:
            bmesh.ops.recalc_face_normals(bm, faces=faces)

    # 2. Tailored Pants / Cargo Trousers (paint underlying pelvis/legs IDX_PANTS + fuller 1.75 cm shell)
    waist_z = pelvis_z + 9.5 * cm
    thigh_z = b["thigh_l"].dot(up)
    pant_bottom_z = (thigh_z - 18.0 * cm) if (district == 4 and variant == "Female_A") else (boot_top_z - 2.5 * cm)
    for f in bm.faces:
        c = f.calc_center_median()
        cz = c.dot(up)
        if pant_bottom_z < cz < waist_z and abs(c.dot(right)) < ul_x + 2.0 * cm:
            f.material_index = IDX_PANTS
        elif district == 4 and variant == "Female_A" and boot_top_z - 1.0 * cm < cz <= pant_bottom_z and f.material_index == IDX_PANTS:
            f.material_index = IDX_SKIN
    pants_bm = _extract_bisected_garment(
        src_bm, basis,
        planes=[(up * waist_z, up), (up * pant_bottom_z, up)],
        keep_fn=lambda c: pant_bottom_z < c.dot(up) < waist_z and abs(c.dot(right)) < ul_x + 2.0 * cm,
        offset_cm=1.75,
        mat_idx=IDX_PANTS,
        smooth_iters=2,
        cuff_flare_cm=0.25,
    )
    if pants_bm:
        _copy_bmesh_into(bm, pants_bm)
        pants_bm.free()

    # 3. Tailored Shirt / Jacket / Tunic with generous 14.5 cm waist overlap (zero waist gap)
    shirt_bot_z = pelvis_z - 5.5 * cm
    shirt_top_z = neck_z - 2.4 * cm
    if sleeveless:
        sleeve_cut_x = ul_x - 2.2 * cm
    elif short_sleeve:
        sleeve_cut_x = (ul_x + ll_x) * 0.52
    else:
        sleeve_cut_x = hl_x - 3.5 * cm

    shirt_planes = [
        (up * shirt_top_z, up),
        (up * shirt_bot_z, up),
        (right * sleeve_cut_x, right),
        (-right * sleeve_cut_x, right),
    ]
    shirt_bm = _extract_bisected_garment(
        src_bm, basis,
        planes=shirt_planes,
        keep_fn=lambda c: shirt_bot_z < c.dot(up) < shirt_top_z and abs(c.dot(right)) < sleeve_cut_x and (c.dot(up) > s2_z - 10.0 * cm or abs(c.dot(right)) < ul_x + 2.0 * cm),
        offset_cm=1.35 if district in (1, 5, 6, 7, 10, 11, 12) else 1.10,
        mat_idx=IDX_SHIRT,
        rim_mat_idx=IDX_TRIM if district in (1, 3, 5, 6) else IDX_SHIRT,
        smooth_iters=4,
        cuff_flare_cm=0.18,
        drape_torso=True,
    )
    if shirt_bm:
        _copy_bmesh_into(bm, shirt_bm)
        shirt_bm.free()

    # 4. Pure Elliptical Stand Collar at the BASE of the neck (smooth circle, zero clover bulge or neck flaps)
    if district in (1, 3, 5, 6, 7, 8, 9, 10, 11, 12):
        neck_c = b["neck_01"] - up * (2.6 * cm) + fwd * (0.4 * cm)
        rx, ry = 6.7 * cm, 7.1 * cm
        hh, th = 1.35 * cm, 0.80 * cm
        n_c = 32
        c_mat = IDX_TRIM if district in (1, 3, 5, 6, 8) else IDX_SHIRT
        c_w = {vg_map["neck_01"]: 0.55, vg_map["spine_03"]: 0.45}
        ob, ot, ib, it = [], [], [], []
        for i in range(n_c):
            ang = (math.tau * i) / n_c
            dx, dy = math.cos(ang), math.sin(ang)
            p_out = neck_c + right * (dx * (rx + th)) + fwd * (dy * (ry + th))
            p_in  = neck_c + right * (dx * rx) + fwd * (dy * ry)
            for lst, p in ((ob, p_out - up * hh), (ot, p_out + up * hh), (ib, p_in - up * hh), (it, p_in + up * hh)):
                v = bm.verts.new(p)
                for g_i, w in c_w.items():
                    v[deform][g_i] = w
                lst.append(v)
        c_faces = []
        for i in range(n_c):
            j = (i + 1) % n_c
            for quad in ((ob[i], ob[j], ot[j], ot[i]), (ot[i], ot[j], it[j], it[i]), (it[i], it[j], ib[j], ib[i]), (ib[i], ib[j], ob[j], ob[i])):
                try:
                    f = bm.faces.new(quad)
                    f.material_index = c_mat
                    f.smooth = True
                    for lp in f.loops:
                        lp[uv_layer].uv = (0.5, 0.5)
                    c_faces.append(f)
                except ValueError:
                    pass
        if c_faces:
            bmesh.ops.recalc_face_normals(bm, faces=c_faces)

    # 5. Proud 3D Tactical Waist Belt + Center Buckle sampled OUTSIDE the finished jacket/shirt
    belt_z = pelvis_z + 4.5 * cm
    _add_contour_band(
        bm, deform, uv_layer, basis, bm,
        z_center=belt_z,
        half_h_cm=2.05,
        thick_cm=0.85,
        mat_idx=IDX_TRIM,
        weights_dict={vg_map["pelvis"]: 0.70, vg_map["spine_01"]: 0.30},
        n_segs=32,
    )
    belt_samples = _sample_contour_ring(bm, basis, belt_z, n_segs=32)
    if belt_samples:
        front_s = max(belt_samples, key=lambda s: s[1].dot(fwd))
        buckle_pos = front_s[0] + front_s[1] * (front_s[2] + 0.65 * cm)
        _add_gear_box(buckle_pos, 5.4, 4.4, 1.3, IDX_TRIM, {vg_map["pelvis"]: 0.70, vg_map["spine_01"]: 0.30})

    # 6. District-Specific Tailored Gear (cleanly bisected shells with clear offset over shirt)
    landmarks = basis.get("head_landmarks") or _compute_head_landmarks(src_bm, basis)
    eye_z = landmarks["eye_z"]
    brow_z = landmarks["brow_z"]

    if district == 1:
        # District 1 Luxury: flush gold epaulette shoulder bars
        for side_s in (-1.0, 1.0):
            ep_pos = b["upperarm_l" if side_s > 0 else "upperarm_r"] + up * (2.6 * cm) - right * (side_s * 5.2 * cm)
            _add_gear_box(ep_pos, 7.2, 1.3, 4.0, IDX_TRIM, {vg_map["clavicle_l" if side_s > 0 else "clavicle_r"]: 0.7, vg_map["spine_03"]: 0.3})

    elif district == 2:
        # District 2 Masonry: Tactical Armored Vest + 3D chest pouches + Knee Guards
        v_top, v_bot = s3_z + 5.5 * cm, pelvis_z + 4.5 * cm
        v_w = ul_x - 2.6 * cm
        vest_bm = _extract_bisected_garment(
            src_bm, basis,
            planes=[(up * v_top, up), (up * v_bot, up), (right * v_w, right), (-right * v_w, right)],
            keep_fn=lambda c: v_bot < c.dot(up) < v_top and abs(c.dot(right)) < v_w,
            offset_cm=2.05,
            mat_idx=IDX_TRIM,
            smooth_iters=4,
            cuff_flare_cm=0.15,
            drape_torso=True,
        )
        if vest_bm:
            _copy_bmesh_into(bm, vest_bm)
            vest_bm.free()

        chest_samples = _sample_contour_ring(bm, basis, s2_z - 1.5 * cm, n_segs=32)
        if chest_samples:
            front_c = max(chest_samples, key=lambda s: s[1].dot(fwd))
            for px in (-5.8, 0.0, 5.8):
                p_pos = front_c[0] + front_c[1] * (front_c[2] + 1.1 * cm) + right * (px * cm)
                _add_gear_box(p_pos, 4.4, 6.8, 2.4, IDX_TRIM, {vg_map["spine_02"]: 0.7, vg_map["spine_03"]: 0.3})

        knee_top, knee_bot = calf_z + 5.0 * cm, calf_z - 6.0 * cm
        knee_bm = _extract_bisected_garment(
            src_bm, basis,
            planes=[(up * knee_top, up), (up * knee_bot, up)],
            keep_fn=lambda c: knee_bot < c.dot(up) < knee_top and c.dot(fwd) > -1.0 * cm,
            offset_cm=1.55,
            mat_idx=IDX_TRIM,
            smooth_iters=1,
        )
        if knee_bm:
            _copy_bmesh_into(bm, knee_bm)
            knee_bm.free()

    elif district == 3:
        # District 3 Technology: clean face + cyan forearm bracers
        br_in, br_out = hl_x - 11.0 * cm, hl_x - 3.5 * cm
        br_bm = _extract_bisected_garment(
            src_bm, basis,
            planes=[(right * br_in, right), (-right * br_in, right), (right * br_out, right), (-right * br_out, right)],
            keep_fn=lambda c: br_in < abs(c.dot(right)) < br_out and c.dot(up) > s2_z,
            offset_cm=1.55,
            mat_idx=IDX_TRIM,
            smooth_iters=1,
        )
        if br_bm:
            _copy_bmesh_into(bm, br_bm)
            br_bm.free()

    elif district == 4:
        # District 4 Fishing: smooth teal headband above brow + twin front chest utility pockets
        _add_contour_band(
            bm, deform, uv_layer, basis, src_bm,
            z_center=brow_z + 2.6 * cm,
            half_h_cm=1.45,
            thick_cm=0.65,
            mat_idx=IDX_TRIM,
            weights_dict={vg_map["head"]: 1.0},
            n_segs=32,
        )
        chest_samples = _sample_contour_ring(bm, basis, s2_z - 1.5 * cm, n_segs=32)
        if chest_samples:
            front_c = max(chest_samples, key=lambda s: s[1].dot(fwd))
            for px in (-5.6, 5.6):
                p_pos = front_c[0] + front_c[1] * (front_c[2] + 1.0 * cm) + right * (px * cm)
                _add_gear_box(p_pos, 4.8, 6.2, 2.0, IDX_TRIM, {vg_map["spine_02"]: 0.7, vg_map["spine_03"]: 0.3})

    elif district in (5, 6, 7, 8, 9, 10, 11, 12):
        # Tailored District Vest / Field Jacket Overlay (cleanly below collarbone, extending down to belt)
        v_top, v_bot = s3_z + 5.0 * cm, pelvis_z + 2.5 * cm
        v_w = ul_x - 2.8 * cm
        vest_bm = _extract_bisected_garment(
            src_bm, basis,
            planes=[(up * v_top, up), (up * v_bot, up), (right * v_w, right), (-right * v_w, right)],
            keep_fn=lambda c: v_bot < c.dot(up) < v_top and abs(c.dot(right)) < v_w,
            offset_cm=2.05,
            mat_idx=IDX_TRIM if district in (5, 6, 10, 12) else IDX_SHIRT,
            rim_mat_idx=IDX_TRIM,
            smooth_iters=4,
            drape_torso=True,
        )
        if vest_bm:
            _copy_bmesh_into(bm, vest_bm)
            vest_bm.free()

        if district == 12 and variant.endswith("_A"):
            # Miner helmet dome anchored cleanly above brow_z
            hm_bot = brow_z + 1.6 * cm
            hm_bm = _extract_bisected_garment(
                src_bm, basis,
                planes=[(up * hm_bot, up)],
                keep_fn=lambda c: c.dot(up) > hm_bot,
                offset_cm=1.85,
                mat_idx=IDX_TRIM,
                smooth_iters=2,
                cuff_flare_cm=0.55,
            )
            if hm_bm:
                _copy_bmesh_into(bm, hm_bm)
                hm_bm.free()

    # 7. Delete deeply-covered base-body skin faces (preserving waist band z in [pelvis_z-4..pelvis_z+12] so zero waist gap can ever appear)
    covered = []
    for f in bm.faces:
        if f.material_index != IDX_SKIN:
            continue
        c = f.calc_center_median()
        z = c.dot(up)
        ax = abs(c.dot(right))
        gname = _face_dominant_bone(f, deform, idx_to_name)
        if any(k in gname for k in ("foot", "ball")) or (gname.startswith("calf") and z < boot_top_z - 2.5 * cm):
            covered.append(f)
        elif any(k in gname for k in ("thigh", "calf")) and pant_bottom_z + 2.5 * cm < z < pelvis_z - 4.0 * cm:
            covered.append(f)
        elif gname in ("spine_02", "spine_03") and pelvis_z + 12.0 * cm < z < shirt_top_z - 2.5 * cm and ax < ul_x - 1.5 * cm:
            covered.append(f)
        elif ("upperarm" in gname or "lowerarm" in gname) and ax < sleeve_cut_x - 3.0 * cm:
            covered.append(f)
    if covered:
        bmesh.ops.delete(bm, geom=covered, context="FACES")


def _audit_tribute_mesh(mesh_obj, arm_obj, asset_name):
    """Fail-fast quality gate ensuring clean skinning, zero non-bone groups, proper T-pose arm weighting, and 5 material slots."""
    valid_bones = {b.name for b in arm_obj.data.bones}
    idx_to_name = {vg.index: vg.name for vg in mesh_obj.vertex_groups}

    non_bone = [vg.name for vg in mesh_obj.vertex_groups if vg.name not in valid_bones]
    if non_bone:
        raise RuntimeError(f"{asset_name} has non-bone vertex groups: {non_bone[:10]}")

    unweighted = 0
    over_four = 0
    for v in mesh_obj.data.vertices:
        active = [g for g in v.groups if g.weight > 1e-4]
        if not active or abs(sum(g.weight for g in active) - 1.0) > 0.02:
            unweighted += 1
        if len(active) > 4:
            over_four += 1
    if unweighted > 0:
        raise RuntimeError(f"{asset_name} has {unweighted} unweighted/unnormalized vertices")
    if over_four > 0:
        raise RuntimeError(f"{asset_name} has {over_four} vertices with >4 bone influences")

    max_x_v = max(mesh_obj.data.vertices, key=lambda v: v.co.x)
    min_x_v = min(mesh_obj.data.vertices, key=lambda v: v.co.x)
    for label, v in (("left_hand_tip", max_x_v), ("right_hand_tip", min_x_v)):
        dom = idx_to_name[max(v.groups, key=lambda g: g.weight).group]
        if not any(k in dom for k in ("hand", "index", "middle", "ring", "pinky", "thumb", "lowerarm")):
            raise RuntimeError(f"{asset_name} {label} mis-weighted to '{dom}' at co={tuple(round(x, 1) for x in v.co)}")

    used_slots = {p.material_index for p in mesh_obj.data.polygons}
    if len(used_slots) < 7:
        raise RuntimeError(f"{asset_name} missing material slots: used={sorted(used_slots)}")


def build_tribute(human_service, district, variant):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.fbx(filepath=TEMPLATE_FBX)

    arm_objs = [o for o in bpy.data.objects if o.type == "ARMATURE"]
    mesh_objs = [o for o in bpy.data.objects if o.type == "MESH"]
    if not arm_objs or not mesh_objs:
        raise RuntimeError(f"Template FBX missing armature/mesh: {TEMPLATE_FBX}")

    arm_obj = arm_objs[0]
    template_mesh = max(mesh_objs, key=lambda o: len(o.data.vertices))
    for extra in mesh_objs:
        if extra != template_mesh:
            bpy.data.objects.remove(extra, do_unlink=True)

    bone_names = {b.name for b in arm_obj.data.bones}
    if "Root" in bone_names:
        arm_obj.name = "Armature"
    elif len(bone_names) == 67:
        arm_obj.name = "Root"

    human_mesh = _create_tposed_mpfb_human(human_service, arm_obj, template_mesh, district, variant)
    scalp_verts = _clean_and_bind_weights(human_mesh, arm_obj)

    asset_name = f"SKM_Tribute_D{district:02d}_{variant}"
    human_mesh.name = asset_name
    human_mesh.data.name = asset_name

    vg_map = {vg.name: vg.index for vg in human_mesh.vertex_groups}
    idx_to_name = {vg.index: vg.name for vg in human_mesh.vertex_groups}

    _ensure_materials(human_mesh)
    basis = _basis_from_armature(arm_obj, human_mesh)
    if "mpfb_eye_centers" in human_mesh and len(human_mesh["mpfb_eye_centers"]) == 6:
        ec = list(human_mesh["mpfb_eye_centers"])
        basis["mpfb_eye_centers"] = [Vector((ec[0], ec[1], ec[2])), Vector((ec[3], ec[4], ec[5]))]

    bm = bmesh.new()
    bm.from_mesh(human_mesh.data)
    bm.verts.ensure_lookup_table()
    bm.faces.ensure_lookup_table()
    deform = bm.verts.layers.deform.verify()
    uv_layer = bm.loops.layers.uv.verify()

    bmesh.ops.recalc_face_normals(bm, faces=list(bm.faces))
    for f in bm.faces:
        f.smooth = True

    src_bm = bm.copy()
    base_faces = list(bm.faces)
    head_z = basis["bones"]["head"].dot(basis["up"])
    cm = basis["cm"]
    for f in base_faces:
        if sum(1 for v in f.verts if v.index in scalp_verts) >= 2 and f.calc_center_median().dot(basis["up"]) > head_z - 1.0 * cm:
            f.material_index = IDX_HAIR
        else:
            f.material_index = IDX_SKIN

    _add_hairstyle(bm, deform, uv_layer, basis, vg_map, scalp_verts, base_faces, variant)
    _add_eyeballs(bm, src_bm, deform, uv_layer, basis, vg_map)
    _add_tailored_outfit_and_gear(bm, src_bm, deform, uv_layer, basis, vg_map, idx_to_name, district, variant)
    src_bm.free()

    bm.to_mesh(human_mesh.data)
    bm.free()

    if hasattr(human_mesh.data, "has_custom_normals") and human_mesh.data.has_custom_normals:
        bpy.ops.object.select_all(action="DESELECT")
        human_mesh.select_set(True)
        bpy.context.view_layer.objects.active = human_mesh
        bpy.ops.mesh.customdata_custom_splitnormals_clear()

    bpy.ops.object.select_all(action="DESELECT")
    human_mesh.select_set(True)
    bpy.context.view_layer.objects.active = human_mesh
    bpy.ops.object.vertex_group_limit_total(group_select_mode="ALL", limit=4)
    bpy.ops.object.vertex_group_normalize_all(group_select_mode="ALL", lock_active=False)
    human_mesh.data.update()

    _audit_tribute_mesh(human_mesh, arm_obj, asset_name)

    blend_path = os.path.join(OUT_BLEND_DIR, f"{asset_name}.blend")
    bpy.ops.wm.save_as_mainfile(filepath=blend_path)

    bpy.ops.object.select_all(action="DESELECT")
    arm_obj.select_set(True)
    human_mesh.select_set(True)
    bpy.context.view_layer.objects.active = arm_obj

    fbx_path = os.path.join(OUT_FBX_DIR, f"{asset_name}.fbx")
    bpy.ops.export_scene.fbx(
        filepath=fbx_path,
        use_selection=True,
        object_types={"ARMATURE", "MESH"},
        use_mesh_modifiers=True,
        mesh_smooth_type="FACE",
        add_leaf_bones=False,
        bake_anim=False,
        path_mode="AUTO",
    )

    zs = [v.co.dot(basis["up"]) for v in human_mesh.data.vertices]
    h_cm = (max(zs) - min(zs)) / basis["cm"]
    used_slots = {p.material_index for p in human_mesh.data.polygons}
    print(f"[{asset_name}] MPFB2 T-pose | bones={len(arm_obj.data.bones)} arm='{arm_obj.name}' verts={len(human_mesh.data.vertices)} height_cm={h_cm:.1f} slots={len(used_slots)} OK")


def _parse_filter():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    for i, a in enumerate(args):
        if a == "--pilot":
            return {"D01_Male_A", "D02_Male_B", "D04_Female_A", "D12_Female_B"}
        if a == "--filter" and i + 1 < len(args):
            return {tok.strip() for tok in args[i + 1].split(",") if tok.strip()}
    return None


def main():
    if not os.path.isfile(TEMPLATE_FBX):
        raise FileNotFoundError(f"Missing rig template: {TEMPLATE_FBX}")
    human_service = _enable_mpfb2()
    only = _parse_filter()
    count = 0
    for district in range(1, 13):
        for variant in VARIANTS:
            key = f"D{district:02d}_{variant}"
            if only is not None and key not in only:
                continue
            build_tribute(human_service, district, variant)
            count += 1
    expected = len(only) if only is not None else 48
    print(f"Generated {count}/{expected} MPFB2 tribute skeletal meshes cleanly.")


if __name__ == "__main__":
    main()
