"""
UE 5.6 Editor Python Helper — Idempotent PCG Graph & Procedural Biome Asset Builder for [M4.02].

Run inside UE 5.6 Editor via Output Log:
    py Scripts/ue_editor/build_biome_pcg.py
Or headless:
    UnrealEditor-Cmd.exe Cornucopia.uproject -run=pythonscript -script=Scripts/ue_editor/build_biome_pcg.py -unattended -nop4 -nosplash

Creates / updates (all Git LFS tracked, zero textures > 2048 px):
  1. /Game/Cornucopia/PCG/PCG_ArenaBiomeScatter (UPCGGraph)
  2. /Game/Cornucopia/Environment/M_BiomePropMaster (Opaque DefaultLit vertex-color prop shader)
  3. 16 stylized procedural biome StaticMeshes under /Game/Cornucopia/Environment/SM_Biome_*.uasset
     covering all 5 DT_ArenaBiomes archetypes (max 3 variants/biome) + Quarter Quell toxic flora,
     with clean override hooks in AArenaBiomeScatterActor::MeshOverrides for [M0.08] Megascans.
"""

import math
import unreal

PCG_PACKAGE_PATH = "/Game/Cornucopia/PCG"
PCG_GRAPH_NAME = "PCG_ArenaBiomeScatter"
ENV_PACKAGE_PATH = "/Game/Cornucopia/Environment"
PROP_MATERIAL_NAME = "M_BiomePropMaster"


def _ensure_dir(package_path: str) -> None:
    if not unreal.EditorAssetLibrary.does_directory_exist(package_path):
        unreal.EditorAssetLibrary.make_directory(package_path)


def build_prop_master_material() -> unreal.Material:
    _ensure_dir(ENV_PACKAGE_PATH)
    obj_path = f"{ENV_PACKAGE_PATH}/{PROP_MATERIAL_NAME}"
    existing = (
        unreal.EditorAssetLibrary.load_asset(obj_path)
        if unreal.EditorAssetLibrary.does_asset_exist(obj_path)
        else None
    )
    if existing is not None and isinstance(existing, unreal.Material):
        mat = existing
        unreal.MaterialEditingLibrary.delete_all_material_expressions(mat)
    else:
        asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
        mat = asset_tools.create_asset(PROP_MATERIAL_NAME, ENV_PACKAGE_PATH, unreal.Material, unreal.MaterialFactoryNew())

    if mat is None:
        raise RuntimeError(f"Failed to create/load {obj_path}")

    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_SURFACE)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("used_with_instanced_static_meshes", True)

    vc = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -520, -140)
    tint = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -520, 40)
    tint.set_editor_property("parameter_name", "BaseColorTint")
    tint.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))

    mul_col = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionMultiply, -220, -60)
    unreal.MaterialEditingLibrary.connect_material_expressions(vc, "", mul_col, "A")
    unreal.MaterialEditingLibrary.connect_material_expressions(tint, "", mul_col, "B")

    rough = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -260, 140)
    rough.set_editor_property("parameter_name", "RoughnessVal")
    rough.set_editor_property("default_value", 0.78)

    emissive = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -260, 260)
    emissive.set_editor_property("parameter_name", "EmissiveTint")
    emissive.set_editor_property("default_value", unreal.LinearColor(0.0, 0.0, 0.0, 1.0))

    unreal.MaterialEditingLibrary.connect_material_property(mul_col, "", unreal.MaterialProperty.MP_BASE_COLOR)
    unreal.MaterialEditingLibrary.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    unreal.MaterialEditingLibrary.connect_material_property(emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    unreal.log(f"[M4.02] Built {obj_path}")
    return mat


def _make_xform(x=0.0, y=0.0, z=0.0, pitch=0.0, yaw=0.0, roll=0.0, sx=1.0, sy=1.0, sz=1.0) -> unreal.Transform:
    return unreal.Transform(
        location=unreal.Vector(float(x), float(y), float(z)),
        rotation=unreal.Rotator(float(pitch), float(yaw), float(roll)),
        scale=unreal.Vector(float(sx), float(sy), float(sz)),
    )


def _append_colored_part(target_mesh: unreal.DynamicMesh, part_builder, color_rgba) -> None:
    part = unreal.DynamicMesh()
    part_builder(part)
    unreal.GeometryScript_VertexColors.set_mesh_constant_vertex_color(
        part,
        unreal.LinearColor(color_rgba[0], color_rgba[1], color_rgba[2], 1.0),
        unreal.GeometryScriptColorFlags(),
        clear_existing=True,
    )
    unreal.GeometryScript_MeshEdits.append_mesh(
        target_mesh,
        part,
        unreal.Transform(),
        defer_change_notifications=False,
    )


def _append_cylinder(dm: unreal.DynamicMesh, radius: float, height: float, radial_steps: int, xform: unreal.Transform, color):
    opts = unreal.GeometryScriptPrimitiveOptions()
    _append_colored_part(
        dm,
        lambda m: unreal.GeometryScript_Primitives.append_cylinder(
            m, opts, xform, radius=radius, height=height, radial_steps=radial_steps, height_steps=1, capped=True
        ),
        color,
    )


def _append_cone(dm: unreal.DynamicMesh, base_r: float, top_r: float, height: float, radial_steps: int, xform: unreal.Transform, color):
    opts = unreal.GeometryScriptPrimitiveOptions()
    _append_colored_part(
        dm,
        lambda m: unreal.GeometryScript_Primitives.append_cone(
            m, opts, xform, base_radius=base_r, top_radius=top_r, height=height, radial_steps=radial_steps, height_steps=1, capped=True
        ),
        color,
    )


def _append_box(dm: unreal.DynamicMesh, dx: float, dy: float, dz: float, xform: unreal.Transform, color):
    opts = unreal.GeometryScriptPrimitiveOptions()
    _append_colored_part(
        dm,
        lambda m: unreal.GeometryScript_Primitives.append_box(
            m, opts, xform, dimension_x=dx, dimension_y=dy, dimension_z=dz
        ),
        color,
    )


def _append_sphere(dm: unreal.DynamicMesh, radius: float, steps_x: int, steps_y: int, xform: unreal.Transform, color):
    opts = unreal.GeometryScriptPrimitiveOptions()
    _append_colored_part(
        dm,
        lambda m: unreal.GeometryScript_Primitives.append_sphere_lat_long(
            m, opts, xform, radius=radius, steps_phi=steps_y, steps_theta=steps_x
        ),
        color,
    )


def _apply_simple_collision(
    sm: unreal.StaticMesh,
    collision_dm: unreal.DynamicMesh,
    enable_simple_collision: bool,
    collision_method: str = "convex",
) -> int:
    """
    Bakes tight simple blocking collision shapes directly into UStaticMesh::BodySetup::AggGeom
    so HISM instances produce solid Chaos blocking collision (trunk-only capsules for trees,
    snug convex/box hulls for rocks/boulders/ruins/logs, and 0 shapes for ground cover).
    """
    sm_sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    if sm_sub is not None:
        sm_sub.remove_collisions(sm)

    if not enable_simple_collision:
        return 0

    gen_opts = unreal.GeometryScriptCollisionFromMeshOptions()
    if collision_method == "capsule":
        gen_opts.method = unreal.GeometryScriptCollisionGenerationMethod.CAPSULES
        gen_opts.max_shape_count = 1
    elif collision_method == "box":
        gen_opts.method = unreal.GeometryScriptCollisionGenerationMethod.ALIGNED_BOXES
        gen_opts.max_shape_count = 2
    else:
        gen_opts.method = unreal.GeometryScriptCollisionGenerationMethod.CONVEX_HULLS
        gen_opts.max_shape_count = 2

    sm_col_opts = unreal.GeometryScriptSetStaticMeshCollisionOptions()
    sm_col_opts.mark_as_customized = True

    unreal.GeometryScript_Collision.set_static_mesh_collision_from_mesh(
        collision_dm,
        sm,
        gen_opts,
        sm_col_opts,
    )

    body_setup = sm.get_editor_property("body_setup")
    if body_setup is not None:
        body_setup.set_editor_property(
            "collision_trace_flag",
            unreal.CollisionTraceFlag.CTF_USE_DEFAULT,
        )

    shape_count = sm_sub.get_simple_collision_count(sm) if sm_sub is not None else -1
    return int(shape_count)


def _save_dynamic_mesh_as_static_mesh(
    asset_name: str,
    dm: unreal.DynamicMesh,
    mat: unreal.Material,
    enable_simple_collision: bool,
    collision_dm: unreal.DynamicMesh = None,
    collision_method: str = "convex",
) -> unreal.StaticMesh:
    _ensure_dir(ENV_PACKAGE_PATH)
    asset_path = f"{ENV_PACKAGE_PATH}/{asset_name}"

    unreal.GeometryScript_Normals.recompute_normals(dm, unreal.GeometryScriptCalculateNormalsOptions())

    existing = (
        unreal.EditorAssetLibrary.load_asset(asset_path)
        if unreal.EditorAssetLibrary.does_asset_exist(asset_path)
        else None
    )

    if existing is not None and isinstance(existing, unreal.StaticMesh):
        copy_opts = unreal.GeometryScriptCopyMeshToAssetOptions()
        copy_opts.replace_materials = True
        copy_opts.new_materials = [mat]
        lod = unreal.GeometryScriptMeshWriteLOD()
        unreal.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(dm, existing, copy_opts, lod)
        sm = existing
    else:
        create_opts = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
        create_opts.enable_collision = enable_simple_collision
        sm, _ = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, asset_path, create_opts)
        if sm is not None:
            sm.set_material(0, mat)

    if sm is None:
        raise RuntimeError(f"Failed to create/update StaticMesh {asset_path}")

    col_source = collision_dm if collision_dm is not None else dm
    shape_count = _apply_simple_collision(sm, col_source, enable_simple_collision, collision_method)
    if enable_simple_collision and shape_count == 0:
        raise RuntimeError(f"Solid StaticMesh {asset_path} ended up with 0 simple collision shapes!")

    unreal.EditorAssetLibrary.save_loaded_asset(sm, only_if_is_dirty=False)
    unreal.log(f"[M4.02] Saved {asset_path} (SimpleCollisionShapes={shape_count}, Method={collision_method if enable_simple_collision else 'None'})")
    return sm


def build_all_biome_meshes(prop_mat: unreal.Material) -> dict:
    meshes = {}

    # 1. Pine Forest: Fuller 4-Tier Tall Pine Tree (stout trunk + 4 overlapping conical boughs; trunk-only collision)
    dm = unreal.DynamicMesh()
    _append_cylinder(dm, 26.0, 260.0, 8, _make_xform(0, 0, 0), (0.20, 0.13, 0.08))
    _append_cone(dm, 215.0, 42.0, 270.0, 9, _make_xform(0, 0, 145.0), (0.06, 0.21, 0.09))
    _append_cone(dm, 175.0, 32.0, 255.0, 9, _make_xform(0, 0, 285.0, yaw=20.0), (0.08, 0.25, 0.11))
    _append_cone(dm, 132.0, 20.0, 235.0, 8, _make_xform(0, 0, 420.0, yaw=40.0), (0.10, 0.29, 0.13))
    _append_cone(dm, 85.0, 4.0, 195.0, 8, _make_xform(0, 0, 545.0, yaw=60.0), (0.12, 0.33, 0.15))
    trunk_col = unreal.DynamicMesh()
    _append_cylinder(trunk_col, 28.0, 240.0, 8, _make_xform(0, 0, 0), (1.0, 1.0, 1.0))
    meshes["Pine_Tree"] = _save_dynamic_mesh_as_static_mesh(
        "SM_Biome_PineTree", dm, prop_mat, True, collision_dm=trunk_col, collision_method="capsule"
    )

    # 2. Pine Forest: Fallen Log (snug box/convex collision)
    dm = unreal.DynamicMesh()
    _append_cylinder(dm, 24.0, 310.0, 8, _make_xform(-155.0, 0, 18.0, pitch=90.0), (0.24, 0.15, 0.09))
    _append_cylinder(dm, 13.0, 105.0, 6, _make_xform(24.0, 8.0, 26.0, pitch=55.0, yaw=35.0), (0.20, 0.13, 0.08))
    log_col = unreal.DynamicMesh()
    _append_cylinder(log_col, 24.0, 310.0, 8, _make_xform(-155.0, 0, 18.0, pitch=90.0), (1.0, 1.0, 1.0))
    meshes["Pine_FallenLog"] = _save_dynamic_mesh_as_static_mesh(
        "SM_Biome_FallenLog", dm, prop_mat, True, collision_dm=log_col, collision_method="box"
    )

    # 3. Pine Forest: Thick Fern / Understory Brush Cluster (NoCollision)
    dm = unreal.DynamicMesh()
    for i in range(10):
        ang = i * 36.0
        rad = math.radians(ang)
        r = 24.0 + (i % 2) * 14.0
        _append_box(dm, 88.0, 26.0, 7.0, _make_xform(math.cos(rad) * r, math.sin(rad) * r, 26.0 + (i % 2) * 10.0, pitch=-26.0, yaw=ang), (0.11 + (i % 2) * 0.03, 0.34 + (i % 2) * 0.05, 0.10))
    meshes["Pine_FernCluster"] = _save_dynamic_mesh_as_static_mesh("SM_Biome_FernCluster", dm, prop_mat, False)

    # 4. River Gorge / AlpineTundra: Snow-Dusted Sub-Alpine Spruce (trunk-only capsule collision)
    dm = unreal.DynamicMesh()
    _append_cylinder(dm, 22.0, 210.0, 8, _make_xform(0, 0, 0), (0.22, 0.17, 0.13))
    _append_cone(dm, 170.0, 32.0, 240.0, 8, _make_xform(0, 0, 140.0), (0.12, 0.24, 0.22))
    _append_cone(dm, 132.0, 20.0, 215.0, 8, _make_xform(0, 0, 275.0, yaw=25.0), (0.68, 0.78, 0.84))
    _append_cone(dm, 85.0, 4.0, 180.0, 8, _make_xform(0, 0, 405.0, yaw=50.0), (0.86, 0.92, 0.96))
    spruce_trunk_col = unreal.DynamicMesh()
    _append_cylinder(spruce_trunk_col, 24.0, 210.0, 8, _make_xform(0, 0, 0), (1.0, 1.0, 1.0))
    meshes["River_CliffRock"] = _save_dynamic_mesh_as_static_mesh(
        "SM_Biome_CliffRock", dm, prop_mat, True, collision_dm=spruce_trunk_col, collision_method="capsule"
    )

    # 5. River Gorge / AlpineTundra: Frosted Icy Grey Scree Boulder
    dm = unreal.DynamicMesh()
    _append_sphere(dm, 86.0, 8, 6, _make_xform(0, 0, 42.0, sx=1.25, sy=0.95, sz=0.72), (0.42, 0.47, 0.52))
    _append_sphere(dm, 68.0, 8, 6, _make_xform(0, 0, 68.0, sx=1.10, sy=0.88, sz=0.32), (0.82, 0.88, 0.94))
    meshes["River_Boulder"] = _save_dynamic_mesh_as_static_mesh("SM_Biome_RiverBoulder", dm, prop_mat, True)

    # 6. River Gorge / AlpineTundra: Frost-Tipped Mountain Scrub / Reeds
    dm = unreal.DynamicMesh()
    for i in range(7):
        ang = i * 51.4
        rad = math.radians(ang)
        r = 14.0 + (i % 3) * 10.0
        _append_cylinder(dm, 3.4, 110.0 + (i % 3) * 20.0, 5, _make_xform(math.cos(rad) * r, math.sin(rad) * r, 0.0, pitch=(i % 3 - 1) * 7.0, yaw=ang), (0.58, 0.68, 0.72))
    meshes["River_BankReeds"] = _save_dynamic_mesh_as_static_mesh("SM_Biome_BankReeds", dm, prop_mat, False)

    # 7. Highland Ruins: Weathered Stone Monolith / Pillar
    dm = unreal.DynamicMesh()
    _append_box(dm, 118.0, 118.0, 48.0, _make_xform(0, 0, 0), (0.48, 0.46, 0.42))
    _append_box(dm, 86.0, 86.0, 390.0, _make_xform(0, 0, 44.0, pitch=2.5, yaw=6.0), (0.56, 0.54, 0.49))
    _append_box(dm, 70.0, 62.0, 58.0, _make_xform(-10.0, 6.0, 425.0, pitch=-14.0, yaw=18.0), (0.52, 0.50, 0.46))
    meshes["Ruins_Monolith"] = _save_dynamic_mesh_as_static_mesh("SM_Biome_StoneMonolith", dm, prop_mat, True)

    # 8. Highland Ruins: Ruined Wall Fragment
    dm = unreal.DynamicMesh()
    _append_box(dm, 260.0, 54.0, 155.0, _make_xform(0, 0, 0), (0.52, 0.50, 0.45))
    _append_box(dm, 130.0, 54.0, 80.0, _make_xform(-55.0, 0, 150.0), (0.48, 0.46, 0.42))
    meshes["Ruins_WallFragment"] = _save_dynamic_mesh_as_static_mesh("SM_Biome_RuinedWall", dm, prop_mat, True)

    # 9. Highland Ruins: Scree Rocks
    dm = unreal.DynamicMesh()
    for idx, (ox, oy, sr) in enumerate([(0, 0, 26.0), (34, 18, 19.0), (-28, 22, 21.0), (12, -32, 17.0)]):
        _append_sphere(dm, sr, 6, 5, _make_xform(ox, oy, sr * 0.45, yaw=idx * 37.0, sx=1.2, sy=0.9, sz=0.6), (0.46, 0.45, 0.42))
    meshes["Ruins_ScreeRock"] = _save_dynamic_mesh_as_static_mesh("SM_Biome_ScreeRock", dm, prop_mat, False)

    # 10. Scorched Basin: Charred Dead Tree Trunk (trunk-only capsule collision)
    dm = unreal.DynamicMesh()
    _append_cone(dm, 32.0, 14.0, 380.0, 7, _make_xform(0, 0, 0, pitch=4.0), (0.09, 0.08, 0.08))
    _append_cone(dm, 14.0, 4.0, 155.0, 6, _make_xform(6.0, 0, 235.0, pitch=42.0, yaw=30.0), (0.07, 0.06, 0.06))
    _append_cone(dm, 12.0, 3.0, 135.0, 6, _make_xform(-6.0, 4.0, 275.0, pitch=-38.0, yaw=145.0), (0.07, 0.06, 0.06))
    charred_col = unreal.DynamicMesh()
    _append_cylinder(charred_col, 26.0, 260.0, 8, _make_xform(0, 0, 0), (1.0, 1.0, 1.0))
    meshes["Scorched_CharredTrunk"] = _save_dynamic_mesh_as_static_mesh(
        "SM_Biome_CharredTrunk", dm, prop_mat, True, collision_dm=charred_col, collision_method="capsule"
    )

    # 11. Scorched Basin / AridBadlands: Red-Rock Terracotta Canyon Spire
    dm = unreal.DynamicMesh()
    _append_cone(dm, 130.0, 32.0, 310.0, 6, _make_xform(0, 0, 0, pitch=7.0), (0.56, 0.22, 0.09))
    _append_cone(dm, 92.0, 18.0, 220.0, 6, _make_xform(68.0, -32.0, 0, pitch=-10.0, yaw=40.0), (0.44, 0.17, 0.07))
    meshes["Scorched_VolcanicOutcrop"] = _save_dynamic_mesh_as_static_mesh("SM_Biome_VolcanicOutcrop", dm, prop_mat, True)

    # 12. Scorched Basin / AridBadlands: Ochre Sandstone & Dry Scrub Cluster (NoCollision ground cover)
    dm = unreal.DynamicMesh()
    _append_sphere(dm, 68.0, 7, 5, _make_xform(0, 0, 34.0, sx=1.22, sy=0.95, sz=0.68), (0.52, 0.26, 0.12))
    _append_sphere(dm, 46.0, 6, 5, _make_xform(48.0, -24.0, 22.0, sx=1.15, sy=0.90, sz=0.60), (0.42, 0.20, 0.09))
    meshes["Scorched_AshBoulder"] = _save_dynamic_mesh_as_static_mesh("SM_Biome_AshBoulder", dm, prop_mat, False)

    # 13. Misty Marsh: Thick Multi-Tier Twisted Cypress Canopy (trunk-only capsule collision)
    dm = unreal.DynamicMesh()
    _append_cone(dm, 60.0, 26.0, 185.0, 7, _make_xform(0, 0, 0), (0.20, 0.18, 0.14))
    _append_cylinder(dm, 24.0, 290.0, 7, _make_xform(0, 0, 175.0, pitch=7.0, yaw=20.0), (0.18, 0.17, 0.13))
    _append_sphere(dm, 155.0, 8, 6, _make_xform(26.0, 10.0, 445.0, sx=1.45, sy=1.25, sz=0.58), (0.13, 0.24, 0.12))
    _append_sphere(dm, 118.0, 8, 6, _make_xform(-48.0, -28.0, 390.0, sx=1.30, sy=1.15, sz=0.52), (0.15, 0.27, 0.14))
    _append_sphere(dm, 95.0, 7, 5, _make_xform(55.0, -35.0, 365.0, sx=1.20, sy=1.10, sz=0.48), (0.11, 0.21, 0.11))
    cypress_col = unreal.DynamicMesh()
    _append_cylinder(cypress_col, 38.0, 260.0, 8, _make_xform(0, 0, 0), (1.0, 1.0, 1.0))
    meshes["Marsh_Cypress"] = _save_dynamic_mesh_as_static_mesh(
        "SM_Biome_MarshCypress", dm, prop_mat, True, collision_dm=cypress_col, collision_method="capsule"
    )

    # 14. Misty Marsh: Mossy Boulder
    dm = unreal.DynamicMesh()
    _append_sphere(dm, 74.0, 7, 5, _make_xform(0, 0, 36.0, sx=1.24, sy=1.04, sz=0.68), (0.22, 0.25, 0.21))
    _append_sphere(dm, 62.0, 7, 5, _make_xform(0, 0, 56.0, sx=1.14, sy=0.96, sz=0.34), (0.16, 0.34, 0.14))
    meshes["Marsh_MossyBoulder"] = _save_dynamic_mesh_as_static_mesh("SM_Biome_MossyBoulder", dm, prop_mat, True)

    # 15. Misty Marsh: Dense Cattail Reed Thicket (NoCollision)
    dm = unreal.DynamicMesh()
    for i in range(9):
        ang = i * 40.0
        rad = math.radians(ang)
        r = 14.0 + (i % 3) * 12.0
        h = 125.0 + (i % 3) * 24.0
        _append_cylinder(dm, 3.0, h, 5, _make_xform(math.cos(rad) * r, math.sin(rad) * r, 0.0, pitch=6.0, yaw=ang), (0.22, 0.34, 0.15))
        _append_cylinder(dm, 5.8, 24.0, 6, _make_xform(math.cos(rad) * r, math.sin(rad) * r, h - 28.0, pitch=6.0, yaw=ang), (0.24, 0.14, 0.07))
    meshes["Marsh_CattailTuft"] = _save_dynamic_mesh_as_static_mesh("SM_Biome_CattailTuft", dm, prop_mat, False)

    # 16. Quarter Quell 48: Toxic Flora Pod
    dm = unreal.DynamicMesh()
    _append_cone(dm, 28.0, 8.0, 68.0, 7, _make_xform(0, 0, 0), (0.30, 0.42, 0.10))
    _append_sphere(dm, 24.0, 7, 6, _make_xform(0, 0, 70.0), (0.76, 0.96, 0.16))
    for i in range(4):
        ang = i * 90.0
        rad = math.radians(ang)
        _append_cone(dm, 10.0, 2.0, 52.0, 5, _make_xform(math.cos(rad) * 20.0, math.sin(rad) * 20.0, 14.0, pitch=-42.0, yaw=ang), (0.58, 0.84, 0.14))
    meshes["Quell_ToxicFlora"] = _save_dynamic_mesh_as_static_mesh("SM_Biome_ToxicFlora", dm, prop_mat, False)

    unreal.log(f"[M4.02] Built {len(meshes)} procedural biome StaticMeshes under {ENV_PACKAGE_PATH}")
    return meshes


def build_pcg_biome_scatter_graph(meshes: dict) -> unreal.PCGGraph:
    _ensure_dir(PCG_PACKAGE_PATH)
    graph_path = f"{PCG_PACKAGE_PATH}/{PCG_GRAPH_NAME}"

    existing = (
        unreal.EditorAssetLibrary.load_asset(graph_path)
        if unreal.EditorAssetLibrary.does_asset_exist(graph_path)
        else None
    )
    if existing is not None and isinstance(existing, unreal.PCGGraph):
        graph = existing
    else:
        asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
        factory = unreal.PCGGraphFactory()
        graph = asset_tools.create_asset(PCG_GRAPH_NAME, PCG_PACKAGE_PATH, unreal.PCGGraph, factory)

    if graph is None:
        raise RuntimeError(f"Failed to create/load {graph_path}")

    # Populate idempotent core PCG node chain (SurfaceSampler -> StaticMeshSpawner) if empty
    if len(graph.nodes) == 0:
        sampler_node, sampler_settings = graph.add_node_of_type(unreal.PCGSurfaceSamplerSettings)
        if sampler_settings is not None:
            sampler_settings.set_editor_property("points_per_squared_meter", 0.015)
            sampler_settings.set_editor_property("point_extents", unreal.Vector(120.0, 120.0, 120.0))
            sampler_settings.set_editor_property("looseness", 1.2)

        spawner_node, spawner_settings = graph.add_node_of_type(unreal.PCGStaticMeshSpawnerSettings)
        if sampler_node is not None and spawner_node is not None:
            graph.add_edge(graph.get_input_node(), "In", sampler_node, "Surface")
            graph.add_edge(sampler_node, "Out", spawner_node, "In")
            graph.add_edge(spawner_node, "Out", graph.get_output_node(), "Out")

    unreal.EditorAssetLibrary.save_loaded_asset(graph, only_if_is_dirty=False)
    unreal.log(f"[M4.02] Saved PCG graph asset: {graph_path}")
    return graph


def main() -> None:
    prop_mat = build_prop_master_material()
    meshes = build_all_biome_meshes(prop_mat)
    build_pcg_biome_scatter_graph(meshes)
    unreal.log("[M4.02] build_biome_pcg.py completed cleanly.")


if __name__ == "__main__":
    main()
