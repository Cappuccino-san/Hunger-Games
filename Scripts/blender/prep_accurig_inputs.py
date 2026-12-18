import os
import bpy
from mathutils import Vector

PROJECT_ROOT = r"D:\SN850X\Home\Documents\Projects\Hunger-Games"
IN_DIR = os.path.join(PROJECT_ROOT, "Content", "External", "AI3D_Tributes")
OUT_DIR = os.path.join(PROJECT_ROOT, "Content", "External", "AccuRIG_Input")

for folder in [
    OUT_DIR,
    os.path.join(PROJECT_ROOT, "Content", "External", "AccuRIG_Output"),
    os.path.join(PROJECT_ROOT, "Content", "External", "Mixamo"),
    os.path.join(PROJECT_ROOT, "Content", "External", "ActorCore"),
    os.path.join(PROJECT_ROOT, "Content", "External", "Paragon"),
    os.path.join(PROJECT_ROOT, "Content", "External", "GASP"),
]:
    os.makedirs(folder, exist_ok=True)

TARGETS = [
    f"D0{d}_{g}_{v}"
    for d in (1, 2, 3, 4)
    for g in ("Male", "Female")
    for v in ("A", "B")
]

for name in TARGETS:
    glb_path = os.path.join(IN_DIR, f"{name}.glb")
    if not os.path.exists(glb_path):
        print(f"MISSING: {glb_path}")
        continue

    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=glb_path)

    meshes = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    bpy.ops.object.select_all(action="DESELECT")
    for m in meshes:
        m.select_set(True)
    bpy.context.view_layer.objects.active = meshes[0]
    if len(meshes) > 1:
        bpy.ops.object.join()
    obj = bpy.context.view_layer.objects.active
    obj.name = f"SKM_Tribute_{name}"

    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

    # Normalize to clean 180 cm (male) / 172 cm (female) real-world scale in meters (1.80 / 1.72)
    # with feet resting cleanly at Z=0 and centered in X/Y
    coords = [obj.matrix_world @ Vector(b) for b in obj.bound_box]
    min_x = min(c.x for c in coords)
    max_x = max(c.x for c in coords)
    min_y = min(c.y for c in coords)
    max_y = max(c.y for c in coords)
    min_z = min(c.z for c in coords)
    max_z = max(c.z for c in coords)
    h = max_z - min_z
    target_h = 1.80 if "Male" in name else 1.72
    if h > 1e-4:
        s = target_h / h
        obj.scale = (s, s, s)
        bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
        coords = [obj.matrix_world @ Vector(b) for b in obj.bound_box]
        min_x = min(c.x for c in coords)
        max_x = max(c.x for c in coords)
        min_y = min(c.y for c in coords)
        max_y = max(c.y for c in coords)
        min_z = min(c.z for c in coords)
        obj.location = (-(min_x + max_x) * 0.5, -(min_y + max_y) * 0.5, -min_z)
        bpy.ops.object.transform_apply(location=True, rotation=False, scale=False)

    out_fbx = os.path.join(OUT_DIR, f"{name}_Unrigged.fbx")
    bpy.ops.export_scene.fbx(
        filepath=out_fbx,
        use_selection=True,
        path_mode="COPY",
        embed_textures=True,
        axis_forward="-Y",
        axis_up="Z",
        apply_scale_options="FBX_SCALE_ALL",
    )
    print(f"EXPORTED: {out_fbx}")
