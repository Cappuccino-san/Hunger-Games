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
        # Natural relaxed curl on fingers before baking (keep thumb in its natural MPFB2 rest pose)
        for finger in ("index", "middle", "ring", "pinky"):
            for seg, deg in (("01", 12.0), ("02", 18.0), ("03", 14.0)):
                pb = ge_rig.pose.bones.get(f"{finger}_{seg}_{side}")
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
    macro = {
        "gender": 0.0 if is_female else 1.0,
        "age": 0.40 if is_b else 0.30,
        "muscle": 0.68 if (not is_female and is_b) else (0.58 if not is_female else (0.48 if is_b else 0.40)),
        "weight": 0.52 if is_b else 0.45,
        "height": 0.56 if not is_female else 0.46,
        "proportions": 0.50,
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

    target_h = src_h * (0.995 if not is_female else 0.965)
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
    bpy.ops.transform.translate(value=(-dst_cx, tpp_shoulder_y - dst_shoulder_y, src_min_z - dst_min_z))
    bpy.ops.object.transform_apply(location=True, rotation=False, scale=False)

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

        if gname == "head":
            scalp_hits = sum(1 for v in f.verts if v.index in scalp_verts)
            dz = z - head_z
            df = (c - head_pos).dot(fwd)
            if scalp_hits >= 2 or dz > 7.5 * cm or (dz > 0.5 * cm and df < -3.0 * cm):
                f.material_index = IDX_HAIR
            else:
                f.material_index = IDX_SKIN
            continue

        if gname == "neck_01":
            if z < neck_z - 0.5 * cm:
                f.material_index = IDX_TRIM
            elif z < neck_z + 1.0 * cm:
                f.material_index = IDX_SHIRT if district in (4, 8, 11) else IDX_TRIM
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

        if any(k in gname for k in ("foot", "ball", "calf", "thigh")):
            f.material_index = IDX_PANTS
            continue

        if gname == "pelvis":
            if abs(z - belt_center_z) <= belt_half_h:
                f.material_index = IDX_TRIM
            elif z > belt_center_z + belt_half_h:
                f.material_index = IDX_SHIRT
            else:
                f.material_index = IDX_PANTS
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
        _add_fitted_shell(bm, deform, uv_layer, basis, scalp_faces, thickness_cm=0.95, mat_idx=IDX_HAIR, smooth_iters=2, feather_boundary=True)

    elif variant == "Male_B":
        _add_fitted_shell(bm, deform, uv_layer, basis, scalp_faces, thickness_cm=1.45, mat_idx=IDX_HAIR, smooth_iters=2, feather_boundary=True)
        crown_faces = [
            f for f in scalp_faces
            if (f.calc_center_median().dot(up) - head_z) > 7.0 * cm
            and (f.calc_center_median() - head).dot(fwd) > -2.0 * cm
        ]
        if crown_faces:
            _add_fitted_shell(bm, deform, uv_layer, basis, crown_faces, thickness_cm=2.0, mat_idx=IDX_HAIR, smooth_iters=2, feather_boundary=True)

    elif variant == "Female_A":
        _add_fitted_shell(bm, deform, uv_layer, basis, scalp_faces, thickness_cm=1.15, mat_idx=IDX_HAIR, smooth_iters=2, feather_boundary=True)

        back_verts = [v for f in scalp_faces for v in f.verts if abs(v.co.dot(right)) < 3.0 * cm]
        if back_verts:
            anchor = min(back_verts, key=lambda v: (v.co - head).dot(fwd)).co.copy()
            anchor = anchor + up * (1.5 * cm) + fwd * (0.8 * cm)
        else:
            anchor = head + up * (6.5 * cm) - fwd * (10.5 * cm)

        tie_pts = [anchor + fwd * (0.6 * cm), anchor - fwd * (1.2 * cm)]
        _add_tapered_tube(bm, deform, uv_layer, basis, tie_pts, [2.1, 2.2], IDX_TRIM, {vg_head: 1.0}, segs=12)

        pony_pts = [
            anchor - fwd * (0.8 * cm),
            anchor - fwd * (3.6 * cm) - up * (1.2 * cm),
            anchor - fwd * (5.8 * cm) - up * (5.2 * cm),
            anchor - fwd * (6.4 * cm) - up * (11.0 * cm),
            anchor - fwd * (5.8 * cm) - up * (16.5 * cm),
            anchor - fwd * (4.8 * cm) - up * (20.5 * cm),
        ]
        pony_radii = [1.8, 2.8, 3.0, 2.4, 1.5, 0.5]
        _add_tapered_tube(
            bm, deform, uv_layer, basis, pony_pts, pony_radii, IDX_HAIR,
            lambda t: {vg_head: 1.0 - 0.35 * max(0.0, (t - 0.4) / 0.6), vg_neck: 0.35 * max(0.0, (t - 0.4) / 0.6)},
            segs=12,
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


def _add_eyeballs(bm, src_bm, deform, uv_layer, basis, vg_map):
    """Build anatomically seated 3D eyeballs (white sclera + colored iris + dark pupil) inside MPFB2 eye sockets."""
    up, right, fwd, cm = basis["up"], basis["right"], basis["fwd"], basis["cm"]
    head = basis["bones"]["head"]
    head_z = head.dot(up)
    head_f = head.dot(fwd)
    vg_head = vg_map["head"]

    # Build orthonormal frame: local +X=right, +Y=up, +Z=fwd
    rot_m = Matrix((
        (right.x, up.x, fwd.x, 0.0),
        (right.y, up.y, fwd.y, 0.0),
        (right.z, up.z, fwd.z, 0.0),
        (0.0,     0.0,  0.0,   1.0),
    ))

    # Locate exact left & right eye-socket opening centroids from dense eyelid pocket vertices in src_bm
    eye_centers = []
    for side_sign in (-1.0, 1.0):
        cand = []
        for v in src_bm.verts:
            pos = v.co
            rx = (pos - head).dot(right) * side_sign
            rz = pos.dot(up) - head_z
            rf = pos.dot(fwd) - head_f
            if 2.2 * cm < rx < 4.8 * cm and 2.5 * cm < rz < 6.0 * cm and rf > 9.0 * cm:
                cand.append((rx, rz, rf))
        if cand:
            cand_x = sorted(p[0] for p in cand)
            cand_z = sorted(p[1] for p in cand)
            cand_f = sorted(p[2] for p in cand)
            mx = cand_x[len(cand_x) // 2]
            mz = cand_z[len(cand_z) // 2]
            # 80th percentile forward depth aligns right with the eyelid rim opening
            mf = cand_f[int(len(cand_f) * 0.80)]
            c = head + right * (side_sign * mx) + up * mz + fwd * mf
        else:
            c = head + right * (side_sign * 3.4 * cm) + up * (4.3 * cm) + fwd * (11.5 * cm)
        eye_centers.append(c)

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

    for ec in eye_centers:
        # Center slightly outward into the socket and seat cleanly behind the eyelid opening
        ec_adj = ec + right * ((0.35 if (ec - head).dot(right) > 0 else -0.35) * cm)
        # 1. White sclera sphere seated cleanly behind the eyelids (fills inner/outer corners)
        _add_ellipsoid(ec_adj - fwd * (1.72 * cm), 1.52, 1.52, 1.52, IDX_EYE_WHITE, u_seg=16, v_seg=12)
        # 2. Colored iris dome flush on the front of the sclera behind the eyelids
        _add_ellipsoid(ec_adj - fwd * (0.34 * cm), 0.58, 0.58, 0.22, IDX_EYE_IRIS, u_seg=14, v_seg=8)
        # 3. Crisp dark pupil centered on the iris
        _add_ellipsoid(ec_adj - fwd * (0.20 * cm), 0.25, 0.25, 0.12, IDX_PANTS, u_seg=12, v_seg=6)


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
):
    """Extract a razor-sharp bisected garment shell from src_bm with clean hems and inherited weights."""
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

    if smooth_iters > 0:
        for _ in range(smooth_iters):
            deltas = {}
            for v in g_bm.verts:
                if v in boundary_verts or v in inner_map.values():
                    continue
                nbrs = [e.other_vert(v) for e in v.link_edges if e.other_vert(v) not in inner_map.values()]
                if nbrs:
                    avg = sum((n_v.co for n_v in nbrs), Vector((0.0, 0.0, 0.0))) / len(nbrs)
                    deltas[v] = v.co.lerp(avg, 0.30)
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

    # 2. Tailored Pants / Cargo Trousers (or mid-thigh shorts for D04 Female)
    waist_z = pelvis_z + 6.0 * cm
    thigh_z = b["thigh_l"].dot(up)
    pant_bottom_z = (thigh_z - 18.0 * cm) if (district == 4 and variant.startswith("Female")) else (boot_top_z - 2.5 * cm)
    pants_bm = _extract_bisected_garment(
        src_bm, basis,
        planes=[(up * waist_z, up), (up * pant_bottom_z, up)],
        keep_fn=lambda c: pant_bottom_z < c.dot(up) < waist_z and abs(c.dot(right)) < ul_x + 2.0 * cm,
        offset_cm=0.90,
        mat_idx=IDX_PANTS,
        smooth_iters=3,
        cuff_flare_cm=0.20,
    )
    if pants_bm:
        _copy_bmesh_into(bm, pants_bm)
        pants_bm.free()

    # 3. Tailored Shirt / Jacket / Tunic with clean bisected neckline, hem, and sleeve cuffs
    shirt_bot_z = pelvis_z - (2.5 if district in (1, 5, 6, 8, 11, 12) else 1.0) * cm
    shirt_top_z = s3_z + 7.5 * cm
    if sleeveless:
        sleeve_cut_x = ul_x + 1.5 * cm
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
        offset_cm=1.15 if district in (1, 5, 6, 11, 12) else 0.90,
        mat_idx=IDX_SHIRT,
        rim_mat_idx=IDX_TRIM if district in (1, 3, 5) else IDX_SHIRT,
        smooth_iters=4,
        cuff_flare_cm=0.22,
    )
    if shirt_bm:
        _copy_bmesh_into(bm, shirt_bm)
        shirt_bm.free()

    # 4. Clean Fitted Waist Belt (bisected along exact waist contour, clear of jacket)
    belt_bot_z, belt_top_z = pelvis_z + 3.2 * cm, pelvis_z + 7.2 * cm
    belt_bm = _extract_bisected_garment(
        src_bm, basis,
        planes=[(up * belt_bot_z, up), (up * belt_top_z, up)],
        keep_fn=lambda c: belt_bot_z < c.dot(up) < belt_top_z and abs(c.dot(right)) < ul_x,
        offset_cm=1.75,
        mat_idx=IDX_TRIM,
        smooth_iters=2,
        cuff_flare_cm=0.10,
    )
    if belt_bm:
        _copy_bmesh_into(bm, belt_bm)
        belt_bm.free()

    # 5. Clean Neck Collar (at base of neck / clavicles, never on chin)
    if district in (1, 3, 5, 6, 7, 9, 10, 11, 12):
        col_bot_z, col_top_z = s3_z + 5.0 * cm, s3_z + 8.8 * cm
        col_bm = _extract_bisected_garment(
            src_bm, basis,
            planes=[(up * col_bot_z, up), (up * col_top_z, up)],
            keep_fn=lambda c: col_bot_z < c.dot(up) < col_top_z and abs(c.dot(right)) < 10.5 * cm,
            offset_cm=1.45,
            mat_idx=IDX_TRIM if district in (1, 3, 5) else IDX_SHIRT,
            smooth_iters=2,
            cuff_flare_cm=0.22,
        )
        if col_bm:
            _copy_bmesh_into(bm, col_bm)
            col_bm.free()

    # 6. District-Specific Tailored Gear (cleanly bisected shells with clear offset over shirt)
    if district == 2:
        # Tactical Armored Vest + Knee Guards
        v_top, v_bot = s3_z + 7.0 * cm, s1_z + 1.0 * cm
        v_w = ul_x - 2.0 * cm
        vest_bm = _extract_bisected_garment(
            src_bm, basis,
            planes=[(up * v_top, up), (up * v_bot, up), (right * v_w, right), (-right * v_w, right)],
            keep_fn=lambda c: v_bot < c.dot(up) < v_top and abs(c.dot(right)) < v_w,
            offset_cm=1.95,
            mat_idx=IDX_TRIM,
            smooth_iters=4,
            cuff_flare_cm=0.15,
        )
        if vest_bm:
            _copy_bmesh_into(bm, vest_bm)
            vest_bm.free()

        knee_top, knee_bot = calf_z + 5.0 * cm, calf_z - 6.0 * cm
        knee_bm = _extract_bisected_garment(
            src_bm, basis,
            planes=[(up * knee_top, up), (up * knee_bot, up)],
            keep_fn=lambda c: knee_bot < c.dot(up) < knee_top and c.dot(fwd) > -1.0 * cm,
            offset_cm=1.40,
            mat_idx=IDX_TRIM,
            smooth_iters=1,
        )
        if knee_bm:
            _copy_bmesh_into(bm, knee_bm)
            knee_bm.free()

    elif district == 3:
        # Tech Visor (A variants) + Forearm Bracers
        if variant.endswith("_A"):
            vis_bot, vis_top = head_z + 1.8 * cm, head_z + 4.4 * cm
            vis_bm = _extract_bisected_garment(
                src_bm, basis,
                planes=[(up * vis_bot, up), (up * vis_top, up)],
                keep_fn=lambda c: vis_bot < c.dot(up) < vis_top and (c - head_pos).dot(fwd) > 1.5 * cm,
                offset_cm=1.25,
                mat_idx=IDX_TRIM,
                smooth_iters=1,
            )
            if vis_bm:
                _copy_bmesh_into(bm, vis_bm)
                vis_bm.free()
        br_in, br_out = hl_x - 11.0 * cm, hl_x - 3.5 * cm
        br_bm = _extract_bisected_garment(
            src_bm, basis,
            planes=[(right * br_in, right), (-right * br_in, right), (right * br_out, right), (-right * br_out, right)],
            keep_fn=lambda c: br_in < abs(c.dot(right)) < br_out and c.dot(up) > s2_z,
            offset_cm=1.50,
            mat_idx=IDX_TRIM,
            smooth_iters=1,
        )
        if br_bm:
            _copy_bmesh_into(bm, br_bm)
            br_bm.free()

    elif district == 4:
        # Fishing Headband (bisected along forehead)
        hb_bot, hb_top = head_z + 5.2 * cm, head_z + 8.2 * cm
        hb_bm = _extract_bisected_garment(
            src_bm, basis,
            planes=[(up * hb_bot, up), (up * hb_top, up)],
            keep_fn=lambda c: hb_bot < c.dot(up) < hb_top,
            offset_cm=0.95,
            mat_idx=IDX_TRIM,
            smooth_iters=1,
        )
        if hb_bm:
            _copy_bmesh_into(bm, hb_bm)
            hb_bm.free()

    elif district in (5, 7, 9, 10, 11, 12):
        # Utility Vest / Field Vest / Miner's Gear
        v_top, v_bot = s3_z + 7.0 * cm, s1_z + 2.0 * cm
        v_w = ul_x - 2.5 * cm
        vest_bm = _extract_bisected_garment(
            src_bm, basis,
            planes=[(up * v_top, up), (up * v_bot, up), (right * v_w, right), (-right * v_w, right)],
            keep_fn=lambda c: v_bot < c.dot(up) < v_top and abs(c.dot(right)) < v_w,
            offset_cm=1.95,
            mat_idx=IDX_TRIM if district in (5, 10, 12) else IDX_SHIRT,
            rim_mat_idx=IDX_TRIM,
            smooth_iters=4,
        )
        if vest_bm:
            _copy_bmesh_into(bm, vest_bm)
            vest_bm.free()

        if district == 12 and variant.endswith("_A"):
            # Miner helmet dome
            hm_bot = head_z + 5.8 * cm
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

    # 7. Delete covered base-body skin faces (inside boots, pants, and shirt) so skin never pokes through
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
        elif (any(k in gname for k in ("thigh", "calf")) or gname == "pelvis") and pant_bottom_z + 2.5 * cm < z < waist_z - 2.5 * cm:
            covered.append(f)
        elif gname in ("spine_01", "spine_02", "spine_03") and shirt_bot_z + 2.5 * cm < z < shirt_top_z - 2.0 * cm and ax < ul_x:
            covered.append(f)
        elif ("upperarm" in gname or "lowerarm" in gname) and ax < sleeve_cut_x - 2.5 * cm:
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
