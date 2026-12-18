"""Bake sculpted AI-3D (Hunyuan3D) GLBs with dual-side 2K orthographic texture projection,
UE 5.6 skeleton rigging, FBX export, and 2x4 Blender contact sheet renders.

Usage:
  blender --background --python Scripts/blender/bake_ai3d_tributes.py -- --ids D01_Male_A,D01_Female_A,...
"""
import os
import sys
import math
import bpy
import bmesh
from mathutils import Vector, Euler

REPO = r"D:\SN850X\Home\Documents\Projects\Hunger-Games"
SRC_DIR = os.path.join(REPO, "Content", "External", "AI3D_Tributes")
OUT_FBX_DIR = os.path.join(REPO, "Content", "External", "BlenderCharacters")
OUT_TEX_DIR = os.path.join(OUT_FBX_DIR, "Textures")
OUT_BLEND_DIR = os.path.join(REPO, "Tools", "BlenderSources", "Tributes")
PREVIEW_DIR = os.path.join(REPO, "Saved", "BlenderPreviews")

os.makedirs(OUT_TEX_DIR, exist_ok=True)
os.makedirs(OUT_BLEND_DIR, exist_ok=True)
os.makedirs(PREVIEW_DIR, exist_ok=True)

DEFAULT_IDS = [
    "D01_Male_A", "D01_Female_A", "D02_Male_A", "D02_Female_A",
    "D03_Male_A", "D03_Female_A", "D04_Male_A", "D04_Female_A",
]


def parse_args():
    ids = DEFAULT_IDS
    prefix = "D01_D04_AI3D"
    if "--" in sys.argv:
        args = sys.argv[sys.argv.index("--") + 1:]
        if "--ids" in args:
            val = args[args.index("--ids") + 1]
            ids = [x.strip() for x in val.split(",") if x.strip()]
        if "--prefix" in args:
            prefix = args[args.index("--prefix") + 1].strip()
    return ids, prefix


def clear_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def detect_front_is_pos_y(mesh_obj):
    """Detect whether the character faces +Y or -Y using feet (toes extend forward of ankles)."""
    verts = [mesh_obj.matrix_world @ v.co for v in mesh_obj.data.vertices]
    zs = [v.z for v in verts]
    zmin, zmax = min(zs), max(zs)
    h = zmax - zmin
    foot_ys = [v.y for v in verts if v.z < zmin + 0.055 * h]
    ankle_ys = [v.y for v in verts if zmin + 0.08 * h < v.z < zmin + 0.14 * h]
    if foot_ys and ankle_ys:
        foot_mean = sum(foot_ys) / len(foot_ys)
        ankle_mean = sum(ankle_ys) / len(ankle_ys)
        return foot_mean > ankle_mean
    return False


def normalize_mesh(obj, target_height):
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.parent_clear(type='CLEAR_KEEP_TRANSFORM')
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

    # Remove floating stray disconnected mesh islands (keep only main character body)
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bm.verts.ensure_lookup_table()
    visited = set()
    components = []
    for v in bm.verts:
        if v.index in visited:
            continue
        comp = []
        stack = [v]
        visited.add(v.index)
        while stack:
            cur = stack.pop()
            comp.append(cur)
            for e in cur.link_edges:
                nb = e.other_vert(cur)
                if nb.index not in visited:
                    visited.add(nb.index)
                    stack.append(nb)
        components.append(comp)
    if len(components) > 1:
        components.sort(key=len, reverse=True)
        to_del = [v for comp in components[1:] for v in comp]
        bmesh.ops.delete(bm, geom=to_del, context='VERTS')
        bm.to_mesh(obj.data)
        obj.data.update()
        print(f"  [Clean] Removed {len(components)-1} stray island(s) ({len(to_del)} verts)")
    bm.free()

    # Ensure character faces -Y (standard Blender Front view)
    if detect_front_is_pos_y(obj):
        obj.rotation_euler = Euler((0.0, 0.0, math.pi), 'XYZ')
        bpy.ops.object.transform_apply(location=False, rotation=True, scale=False)
        print(f"  [Orient] Rotated 180 deg around Z so Front faces -Y")
    else:
        print(f"  [Orient] Already facing -Y")

    # Compute world bounds
    verts = [v.co for v in obj.data.vertices]
    xs = [v.x for v in verts]
    ys = [v.y for v in verts]
    zs = [v.z for v in verts]
    xmin, xmax = min(xs), max(xs)
    ymin, ymax = min(ys), max(ys)
    zmin, zmax = min(zs), max(zs)
    h = max(zmax - zmin, 1e-4)
    scale = target_height / h

    # Center X/Y and put feet at Z=0
    cx = 0.5 * (xmin + xmax)
    cy = 0.5 * (ymin + ymax)
    for v in obj.data.vertices:
        v.co.x = (v.co.x - cx) * scale
        v.co.y = (v.co.y - cy) * scale
        v.co.z = (v.co.z - zmin) * scale
    obj.data.update()

    # Decimate cleanly to ~40k faces for fast UV baking & UE5 performance
    n_polys = len(obj.data.polygons)
    if n_polys > 45000:
        mod = obj.modifiers.new("Decimate", 'DECIMATE')
        mod.ratio = 40000.0 / float(n_polys)
        bpy.ops.object.modifier_apply(modifier=mod.name)
        print(f"  [Decimate] {n_polys} -> {len(obj.data.polygons)} faces")

    # Sculpt-refine the 3D face & nose (slim blocky AI-3D nose width + smooth voxel lumps)
    bm_f = bmesh.new()
    bm_f.from_mesh(obj.data)
    bm_f.verts.ensure_lookup_table()
    z_top = max(v.co.z for v in bm_f.verts)
    head_verts = [v for v in bm_f.verts if v.co.z > z_top - 0.25 and abs(v.co.x) < 0.095 and v.co.y < -0.01]
    if head_verts:
        y_front = min(v.co.y for v in head_verts)
        nose_z_c = z_top - 0.132
        for v in head_verts:
            dz_n = abs(v.co.z - nose_z_c) / 0.036
            dx_n = abs(v.co.x) / 0.032
            if dz_n < 1.0 and dx_n < 1.0 and v.co.y < y_front + 0.045:
                w = (0.5 * (1.0 + math.cos(math.pi * dz_n))) * (0.5 * (1.0 + math.cos(math.pi * dx_n)))
                v.co.x *= (1.0 - 0.18 * w)
                v.co.y += 0.0045 * w
        face_smooth_verts = [v for v in head_verts if z_top - 0.22 < v.co.z < z_top - 0.05 and abs(v.co.x) < 0.078]
        if face_smooth_verts:
            bmesh.ops.smooth_vert(bm_f, verts=face_smooth_verts, factor=0.32, use_axis_x=True, use_axis_y=True, use_axis_z=True)
            bmesh.ops.smooth_vert(bm_f, verts=face_smooth_verts, factor=0.22, use_axis_x=True, use_axis_y=True, use_axis_z=True)
        bm_f.to_mesh(obj.data)
        print(f"  [FaceSculpt] Refined nose & smoothed {len(face_smooth_verts)} face verts")
    bm_f.free()

    obj.data.polygons.foreach_set("use_smooth", [True] * len(obj.data.polygons))
    obj.data.update()


def _clean_white_rim_in_image(img):
    import numpy as np
    w, h = img.size[0], img.size[1]
    px = np.array(img.pixels[:], dtype=np.float32).reshape((h, w, 4))
    rgb = px[:, :, :3]
    maxc = rgb.max(axis=2)
    minc = rgb.min(axis=2)
    sat = maxc - minc
    ys = np.linspace(0.0, 1.0, h)[:, None]
    xs = np.linspace(0.0, 1.0, w)[None, :]
    in_number_zone = (ys > 0.62) & (ys < 0.80) & (xs > 0.34) & (xs < 0.66)
    is_fringe = (minc > 0.78) & (sat < 0.14) & (~in_number_zone)
    valid = ~is_fringe
    out_rgb = rgb.copy()
    for _ in range(10):
        if valid.all():
            break
        acc = np.zeros_like(out_rgb)
        cnt = np.zeros((h, w, 1), dtype=np.float32)
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
            sy = slice(max(0, -dy), h - max(0, dy))
            sx = slice(max(0, -dx), w - max(0, dx))
            ty = slice(max(0, dy), h - max(0, -dy))
            tx = slice(max(0, dx), w - max(0, -dx))
            v_nb = valid[sy, sx][:, :, None]
            acc[ty, tx] += out_rgb[sy, sx] * v_nb
            cnt[ty, tx] += v_nb
        fill = (~valid) & (cnt[:, :, 0] > 0)
        out_rgb[fill] = acc[fill] / cnt[fill]
        valid[fill] = True
    px[:, :, :3] = out_rgb
    img.pixels.foreach_set(px.ravel())
    img.pack()


def build_projected_material_and_bake(obj, tid):
    front_path = os.path.join(SRC_DIR, f"{tid}_front.jpg")
    back_path = os.path.join(SRC_DIR, f"{tid}_back.jpg")
    tex_out = os.path.join(OUT_TEX_DIR, f"T_Tribute_{tid}_BaseColor.png")

    mesh = obj.data
    verts = [v.co for v in mesh.vertices]
    xmin = min(v.x for v in verts)
    xmax = max(v.x for v in verts)
    zmin = min(v.z for v in verts)
    zmax = max(v.z for v in verts)
    dx = max(xmax - xmin, 1e-4)
    dz = max(zmax - zmin, 1e-4)

    # Clear old UV layers
    while len(mesh.uv_layers) > 0:
        mesh.uv_layers.remove(mesh.uv_layers[0])

    uv_main = mesh.uv_layers.new(name="UVMap")
    uv_front = mesh.uv_layers.new(name="UV_Front")
    uv_back = mesh.uv_layers.new(name="UV_Back")

    # Pure undistorted orthographic projection on face & front/back (ZERO nose widening!)
    for poly in mesh.polygons:
        for li in poly.loop_indices:
            mv = mesh.vertices[mesh.loops[li].vertex_index]
            v = mv.co
            n = mv.normal
            is_face = (v.z > zmax - 0.26) and (abs(v.x) < 0.085)
            if (not is_face) and abs(n.y) < 0.25:
                rim_w = 1.0 - abs(n.y) / 0.25
                vx = v.x - 0.005 * rim_w * n.x
                vz = v.z - 0.003 * rim_w * n.z
            else:
                vx, vz = v.x, v.z
            uf = max(0.0, min(1.0, (vx - xmin) / dx))
            ub = 1.0 - uf
            vv = max(0.0, min(1.0, (vz - zmin) / dz))
            uv_front.data[li].uv = (uf, vv)
            uv_back.data[li].uv = (ub, vv)

    # Smart UV Project onto UVMap for clean 2K atlas baking
    mesh.uv_layers.active = uv_main
    mesh.uv_layers.active_index = 0
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.smart_project(angle_limit=1.15, island_margin=0.008, area_weight=0.0, correct_aspect=True, scale_to_bounds=True)
    bpy.ops.object.mode_set(mode='OBJECT')

    # Setup temporary projection material for Cycles Emit bake
    mat = bpy.data.materials.new(name=f"MI_Tribute_{tid}")
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()

    out_node = nt.nodes.new("ShaderNodeOutputMaterial")
    emit_node = nt.nodes.new("ShaderNodeEmission")
    mix_node = nt.nodes.new("ShaderNodeMix")
    mix_node.data_type = 'RGBA'

    geom = nt.nodes.new("ShaderNodeNewGeometry")
    sep = nt.nodes.new("ShaderNodeSeparateXYZ")
    mrange = nt.nodes.new("ShaderNodeMapRange")
    mrange.clamp = True
    mrange.inputs["From Min"].default_value = -0.20
    mrange.inputs["From Max"].default_value = 0.20
    mrange.inputs["To Min"].default_value = 0.0
    mrange.inputs["To Max"].default_value = 1.0

    uvf_node = nt.nodes.new("ShaderNodeUVMap")
    uvf_node.uv_map = "UV_Front"
    uvb_node = nt.nodes.new("ShaderNodeUVMap")
    uvb_node.uv_map = "UV_Back"

    img_f = bpy.data.images.load(front_path, check_existing=False)
    img_b = bpy.data.images.load(back_path, check_existing=False)
    _clean_white_rim_in_image(img_f)
    _clean_white_rim_in_image(img_b)
    tex_f = nt.nodes.new("ShaderNodeTexImage")
    tex_f.image = img_f
    tex_f.extension = 'EXTEND'
    tex_b = nt.nodes.new("ShaderNodeTexImage")
    tex_b.image = img_b
    tex_b.extension = 'EXTEND'

    nt.links.new(geom.outputs["Normal"], sep.inputs["Vector"])
    nt.links.new(sep.outputs["Y"], mrange.inputs["Value"])
    nt.links.new(uvf_node.outputs["UV"], tex_f.inputs["Vector"])
    nt.links.new(uvb_node.outputs["UV"], tex_b.inputs["Vector"])
    nt.links.new(mrange.outputs["Result"], mix_node.inputs["Factor"])
    nt.links.new(tex_f.outputs["Color"], mix_node.inputs["A"])
    nt.links.new(tex_b.outputs["Color"], mix_node.inputs["B"])
    nt.links.new(mix_node.outputs["Result"], emit_node.inputs["Color"])
    nt.links.new(emit_node.outputs["Emission"], out_node.inputs["Surface"])

    # Bake target image node (must be active & selected in material)
    bake_img = bpy.data.images.new(name=f"T_Tribute_{tid}_BaseColor", width=2048, height=2048, alpha=False)
    bake_node = nt.nodes.new("ShaderNodeTexImage")
    bake_node.image = bake_img
    bake_node.select = True
    nt.nodes.active = bake_node

    mesh.materials.clear()
    mesh.materials.append(mat)

    # Bake via Cycles CPU (EMIT pass, 1 sample -> super fast & noise-free)
    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.device = 'CPU'
    scene.cycles.samples = 1
    scene.cycles.use_denoising = False
    scene.render.bake.margin = 8
    scene.render.bake.use_clear = True

    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.bake(type='EMIT')

    bake_img.filepath_raw = tex_out
    bake_img.file_format = 'PNG'
    bake_img.save()
    print(f"  [Bake] Saved 2048x2048 texture: {tex_out}")

    # Replace shader with clean Principled BSDF using baked 2K BaseColor
    nt.nodes.clear()
    out_n = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.inputs["Roughness"].default_value = 0.56
    if "Specular IOR Level" in bsdf.inputs:
        bsdf.inputs["Specular IOR Level"].default_value = 0.35
    tex_baked = nt.nodes.new("ShaderNodeTexImage")
    tex_baked.image = bake_img
    nt.links.new(tex_baked.outputs["Color"], bsdf.inputs["Base Color"])
    nt.links.new(bsdf.outputs["BSDF"], out_n.inputs["Surface"])

    # Remove temporary projection UV layers
    mesh.uv_layers.remove(mesh.uv_layers["UV_Front"])
    mesh.uv_layers.remove(mesh.uv_layers["UV_Back"])
    mesh.uv_layers.active_index = 0
    return tex_out


def rig_to_ue_skeleton(mesh_obj, tid):
    """Import existing UE5 tribute skeleton, pose arms to match A-pose, and bind cleanly."""
    ref_fbx = os.path.join(OUT_FBX_DIR, f"SKM_Tribute_{tid}.fbx")
    if not os.path.exists(ref_fbx):
        print(f"  [Rig] WARNING: No reference FBX {ref_fbx}; exporting static mesh.")
        return None

    before = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=ref_fbx)
    imported = [o for o in bpy.data.objects if o not in before]
    arm = next((o for o in imported if o.type == 'ARMATURE'), None)
    old_meshes = [o for o in imported if o.type == 'MESH']
    for om in old_meshes:
        bpy.data.objects.remove(om, do_unlink=True)

    if not arm:
        return None

    # Pose upperarm_l/r downward to match the ~42 deg A-pose of the sculpted mesh
    bpy.ops.object.select_all(action='DESELECT')
    arm.select_set(True)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='POSE')
    for bname, sign in (("upperarm_l", 1.0), ("upperarm_r", -1.0)):
        pb = arm.pose.bones.get(bname)
        if pb:
            # Rotate arm down in world Y/X depending on bone roll; align bone tail downward ~42 deg
            pb.rotation_mode = 'XYZ'
            pb.rotation_euler = Euler((0.0, 0.0, sign * math.radians(42.0)), 'XYZ')
    bpy.ops.object.mode_set(mode='OBJECT')

    # Parent with Automatic Weights (or fallback to nearest bone)
    bpy.ops.object.select_all(action='DESELECT')
    mesh_obj.select_set(True)
    arm.select_set(True)
    bpy.context.view_layer.objects.active = arm
    try:
        bpy.ops.object.parent_set(type='ARMATURE_AUTO')
        print(f"  [Rig] Bound to {arm.name} via ARMATURE_AUTO")
    except Exception as e:
        print(f"  [Rig] ARMATURE_AUTO fallback ({e}), using ARMATURE_ENVELOPE")
        bpy.ops.object.parent_set(type='ARMATURE_ENVELOPE')

    # Ensure every vertex has non-zero weight (assign any zero-weight vert to nearest bone)
    bone_centers = []
    for b in arm.data.bones:
        if b.use_deform:
            mid = arm.matrix_world @ (0.5 * (b.head_local + b.tail_local))
            vg = mesh_obj.vertex_groups.get(b.name)
            if vg is None:
                vg = mesh_obj.vertex_groups.new(name=b.name)
            bone_centers.append((mid, vg))
    fixed = 0
    for v in mesh_obj.data.vertices:
        if not v.groups:
            wco = mesh_obj.matrix_world @ v.co
            best_vg = min(bone_centers, key=lambda x: (x[0] - wco).length_squared)[1]
            best_vg.add([v.index], 1.0, 'REPLACE')
            fixed += 1
    if fixed:
        print(f"  [Rig] Assigned {fixed} stray verts to nearest deform bone")

    # Reset pose to neutral so rest pose matches
    bpy.ops.object.select_all(action='DESELECT')
    arm.select_set(True)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='POSE')
    bpy.ops.pose.select_all(action='SELECT')
    bpy.ops.pose.transforms_clear()
    bpy.ops.object.mode_set(mode='OBJECT')

    # Apply Phase 1 pure UE5 LBS, anatomical shoulder/vest/armpit/elbow/twist weights & twist constraints
    script_dir = os.path.dirname(os.path.abspath(__file__))
    if script_dir not in sys.path:
        sys.path.insert(0, script_dir)
    import fix_d01_d04_rigs as fdr
    c_r, c_l = fdr.apply_phase1_upperbody_and_twist(arm, mesh_obj)
    print(
        f"  [Phase1] Pure LBS + twist constraints applied | "
        f"R(ua_tw={c_r['upperarm_twist_01_r']},la_tw={c_r['lowerarm_twist_01_r']}) "
        f"L(ua_tw={c_l['upperarm_twist_01_l']},la_tw={c_l['lowerarm_twist_01_l']})"
    )
    return arm


def process_tribute(tid):
    print(f"\n=== Processing {tid} ===", flush=True)
    glb_path = os.path.join(SRC_DIR, f"{tid}.glb")
    if not os.path.exists(glb_path):
        print(f"  MISSING: {glb_path}")
        return False

    clear_scene()
    bpy.ops.import_scene.gltf(filepath=glb_path)
    meshes = [o for o in bpy.data.objects if o.type == 'MESH']
    if not meshes:
        print(f"  ERROR: No mesh in {glb_path}")
        return False
    obj = max(meshes, key=lambda o: len(o.data.vertices))
    obj.name = f"SKM_Tribute_{tid}"
    for o in list(bpy.data.objects):
        if o != obj:
            bpy.data.objects.remove(o, do_unlink=True)

    target_h = 1.72 if "Female" in tid else 1.80
    normalize_mesh(obj, target_h)
    build_projected_material_and_bake(obj, tid)

    # Save standalone textured .blend (clean, pre-rig pose for crisp studio preview + backup)
    blend_path = os.path.join(OUT_BLEND_DIR, f"SKM_Tribute_{tid}_AI3D.blend")
    bpy.ops.file.pack_all()
    bpy.ops.wm.save_as_mainfile(filepath=blend_path)
    print(f"  [Save] {blend_path}")

    # Rig & export FBX for Unreal Engine 5.6
    arm = rig_to_ue_skeleton(obj, tid)
    fbx_out = os.path.join(OUT_FBX_DIR, f"SKM_Tribute_{tid}_AI3D.fbx")
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    if arm:
        arm.select_set(True)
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
    print(f"  [FBX] Exported {fbx_out}")
    return True


def render_contact_sheets(ids, prefix="D01_D04_AI3D"):
    """Render Front Full-Body, Back Full-Body, and Face/Bust Close-Up 2x4 contact sheets."""
    import numpy as np

    cell_w, cell_h = 420, 580
    views = [
        ("front", (0.0, -3.15, 0.92), (0.0, 0.0, 0.90), 52.0),
        ("back",  (0.0,  3.15, 0.92), (0.0, 0.0, 0.90), 52.0),
        ("face",  (0.18, -1.05, 1.56), (0.0, 0.0, 1.52), 78.0),
    ]
    tmp_imgs = {v[0]: [] for v in views}

    for tid in ids:
        blend_path = os.path.join(OUT_BLEND_DIR, f"SKM_Tribute_{tid}_AI3D.blend")
        if not os.path.exists(blend_path):
            continue
        bpy.ops.wm.open_mainfile(filepath=blend_path)
        scene = bpy.context.scene
        scene.render.engine = 'BLENDER_EEVEE_NEXT'
        scene.render.resolution_x = cell_w
        scene.render.resolution_y = cell_h
        scene.render.resolution_percentage = 100
        scene.render.image_settings.file_format = 'PNG'
        scene.view_settings.view_transform = 'AgX'

        # Neutral studio grey background
        world = bpy.data.worlds.new("StudioWorld")
        scene.world = world
        world.use_nodes = True
        bg = world.node_tree.nodes.get("Background")
        if bg:
            bg.inputs[0].default_value = (0.18, 0.21, 0.26, 1.0)
            bg.inputs[1].default_value = 0.85

        # 3-point studio lighting (both front & back fill)
        for lname, loc, energy, size in (
            ("KeyFront", (1.6, -2.5, 2.4), 140.0, 1.8),
            ("FillFront", (-1.8, -2.0, 1.6), 75.0, 2.2),
            ("KeyBack", (-1.5, 2.6, 2.3), 130.0, 1.8),
            ("FillBack", (1.8, 2.0, 1.5), 70.0, 2.2),
        ):
            ld = bpy.data.lights.new(lname, type='AREA')
            ld.energy = energy
            ld.size = size
            lo = bpy.data.objects.new(lname, ld)
            scene.collection.objects.link(lo)
            lo.location = loc
            direction = Vector((0.0, 0.0, 1.0)) - Vector(loc)
            lo.rotation_euler = direction.to_track_quat('-Z', 'Y').to_euler()

        cam_d = bpy.data.cameras.new("Cam")
        cam_o = bpy.data.objects.new("Cam", cam_d)
        scene.collection.objects.link(cam_o)
        scene.camera = cam_o

        z_shift = -0.06 if "Female" in tid else 0.0
        for vname, loc, target, lens in views:
            cam_d.lens = lens
            cloc = Vector((loc[0], loc[1], loc[2] + (z_shift if vname == "face" else 0.0)))
            ctgt = Vector((target[0], target[1], target[2] + (z_shift if vname == "face" else 0.0)))
            cam_o.location = cloc
            cam_o.rotation_euler = (ctgt - cloc).to_track_quat('-Z', 'Y').to_euler()
            out_p = os.path.join(PREVIEW_DIR, f"_ai3d_{tid}_{vname}.png")
            scene.render.filepath = out_p
            bpy.ops.render.render(write_still=True)
            tmp_imgs[vname].append(out_p)

    # Assemble 4x2 contact sheets using Blender image API
    sheet_names = {
        "front": f"{prefix}_Front.png",
        "back":  f"{prefix}_Back.png",
        "face":  f"{prefix}_FaceBust.png",
    }
    cols, rows = 4, 2
    W, H = cols * cell_w, rows * cell_h
    for vname, paths in tmp_imgs.items():
        if len(paths) < 8:
            continue
        canvas = np.zeros((H, W, 4), dtype=np.float32)
        for idx, p in enumerate(paths[:8]):
            img = bpy.data.images.load(p, check_existing=False)
            px = np.array(img.pixels[:], dtype=np.float32).reshape((cell_h, cell_w, 4))
            r = idx // cols
            c = idx % cols
            # Blender images are bottom-up: row 0 goes at top (y = cell_h..2*cell_h)
            y0 = (rows - 1 - r) * cell_h
            x0 = c * cell_w
            canvas[y0:y0 + cell_h, x0:x0 + cell_w, :] = px
            bpy.data.images.remove(img)
        out_img = bpy.data.images.new(sheet_names[vname], width=W, height=H, alpha=True)
        out_img.pixels.foreach_set(canvas.ravel())
        out_path = os.path.join(PREVIEW_DIR, sheet_names[vname])
        out_img.filepath_raw = out_path
        out_img.file_format = 'PNG'
        out_img.save()
        bpy.data.images.remove(out_img)
        print(f"Saved contact sheet: {out_path} ({W}x{H})", flush=True)


if __name__ == "__main__":
    ids, prefix = parse_args()
    for tid in ids:
        process_tribute(tid)
    render_contact_sheets(ids, prefix=prefix)
    print("ALL AI3D TRIBUTES BAKED & RENDERED!", flush=True)
