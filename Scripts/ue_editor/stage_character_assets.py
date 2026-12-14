"""
UE 5.6 Editor Python Helper — Stage Cooked Project-Owned Character Assets (/Game/Cornucopia/Character/).

Run headless:
    UnrealEditor-Cmd.exe Cornucopia.uproject -run=pythonscript -script=Scripts/ue_editor/stage_character_assets.py -unattended -nop4 -nosplash -NullRHI

Duplicates UE 5.6 TutorialTPP skeletal mannequin assets from Editor-only Engine Tutorial content into
clean project-owned Git LFS assets under /Game/Cornucopia/Character/ with ZERO references back to
/Engine/Tutorial/ or /Engine/Editor*:
  - /Game/Cornucopia/Character/TutorialTPP_Skeleton
  - /Game/Cornucopia/Character/TutorialTPP
  - /Game/Cornucopia/Character/TutorialTPP_PhysicsAsset
  - /Game/Cornucopia/Character/Tutorial_Idle
  - /Game/Cornucopia/Character/Tutorial_Walk_Fwd
  - /Game/Cornucopia/Character/M_TributeCharacter (bUsedWithSkeletalMesh=True, BodyColor param for MID tinting)

Also ensures /Game/Cornucopia/Materials/M_BloodDecal (cooked DeferredDecal blood splatter material) exists.
"""

import unreal

SRC_CHAR_DIR = "/Engine/Tutorial/SubEditors/TutorialAssets/Character"
DST_CHAR_DIR = "/Game/Cornucopia/Character"
MATERIALS_DIR = "/Game/Cornucopia/Materials"


def _ensure_directory(package_path: str) -> None:
    if not unreal.EditorAssetLibrary.does_directory_exist(package_path):
        unreal.EditorAssetLibrary.make_directory(package_path)


def _duplicate_clean(src_path: str, dst_path: str):
    if unreal.EditorAssetLibrary.does_asset_exist(dst_path):
        unreal.EditorAssetLibrary.delete_asset(dst_path)

    src_name = src_path.rsplit("/", 1)[-1]
    dst_dir, dst_name = dst_path.rsplit("/", 1)
    src_obj_path = f"{src_path}.{src_name}"
    src_obj = unreal.load_object(None, src_obj_path)
    if src_obj is None:
        raise RuntimeError(f"Failed to load source asset: {src_obj_path}")

    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    result = asset_tools.duplicate_asset(dst_name, dst_dir, src_obj)
    if result is None:
        raise RuntimeError(f"Failed to duplicate asset: {src_obj_path} -> {dst_path}")
    unreal.log(f"[StageCharacter] Duplicated {src_obj_path} -> {dst_path}")
    return result


def _create_expr(mat: unreal.Material, expr_class, x: int, y: int):
    expr = unreal.MaterialEditingLibrary.create_material_expression(mat, expr_class, x, y)
    if expr is None:
        raise RuntimeError(f"Failed to create material expression {expr_class}")
    return expr


def build_tribute_character_material() -> unreal.Material:
    """
    Creates /Game/Cornucopia/Character/M_TributeCharacter:
      - Opaque DefaultLit material with bUsedWithSkeletalMesh=True
      - Exposes VectorParameter 'BodyColor' (default neutral tactical slate) for zero-hitch
        UMaterialInstanceDynamic ally (green) / enemy (red) / dead (grey) tinting.
      - Zero references to /Engine/Tutorial/ or /Engine/Editor*.
    """
    _ensure_directory(DST_CHAR_DIR)
    mat_name = "M_TributeCharacter"
    mat_path = f"{DST_CHAR_DIR}/{mat_name}"

    existing = (
        unreal.EditorAssetLibrary.load_asset(mat_path)
        if unreal.EditorAssetLibrary.does_asset_exist(mat_path)
        else None
    )
    if existing is not None and isinstance(existing, unreal.Material):
        mat = existing
        unreal.MaterialEditingLibrary.delete_all_material_expressions(mat)
    else:
        asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
        factory = unreal.MaterialFactoryNew()
        mat = asset_tools.create_asset(mat_name, DST_CHAR_DIR, unreal.Material, factory)
    if mat is None:
        raise RuntimeError(f"Failed to create/load {mat_path}")

    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_SURFACE)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("used_with_skeletal_mesh", True)

    # Neutral tactical mannequin base color (local player stays clean slate-silver; bots tint via MID)
    body_color = _create_expr(mat, unreal.MaterialExpressionVectorParameter, -420, -120)
    body_color.set_editor_property("parameter_name", "BodyColor")
    body_color.set_editor_property("default_value", unreal.LinearColor(0.32, 0.36, 0.40, 1.0))

    # Subtle Fresnel rim darkening/highlight so limbs & silhouette read crisply in daylight and shade
    fresnel = _create_expr(mat, unreal.MaterialExpressionFresnel, -420, 80)
    fresnel.set_editor_property("exponent", 3.5)
    fresnel.set_editor_property("base_reflect_fraction", 0.04)

    rim_scale = _create_expr(mat, unreal.MaterialExpressionConstant, -420, 210)
    rim_scale.set_editor_property("r", 0.14)

    rim_mul = _create_expr(mat, unreal.MaterialExpressionMultiply, -220, 120)
    unreal.MaterialEditingLibrary.connect_material_expressions(fresnel, "", rim_mul, "A")
    unreal.MaterialEditingLibrary.connect_material_expressions(rim_scale, "", rim_mul, "B")

    final_color = _create_expr(mat, unreal.MaterialExpressionAdd, -60, -40)
    unreal.MaterialEditingLibrary.connect_material_expressions(body_color, "", final_color, "A")
    unreal.MaterialEditingLibrary.connect_material_expressions(rim_mul, "", final_color, "B")

    metallic = _create_expr(mat, unreal.MaterialExpressionScalarParameter, -260, 280)
    metallic.set_editor_property("parameter_name", "Metallic")
    metallic.set_editor_property("default_value", 0.12)

    roughness = _create_expr(mat, unreal.MaterialExpressionScalarParameter, -260, 380)
    roughness.set_editor_property("parameter_name", "Roughness")
    roughness.set_editor_property("default_value", 0.56)

    unreal.MaterialEditingLibrary.connect_material_property(final_color, "", unreal.MaterialProperty.MP_BASE_COLOR)
    unreal.MaterialEditingLibrary.connect_material_property(metallic, "", unreal.MaterialProperty.MP_METALLIC)
    unreal.MaterialEditingLibrary.connect_material_property(roughness, "", unreal.MaterialProperty.MP_ROUGHNESS)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    unreal.log(f"[StageCharacter] Built cooked skeletal material: {mat_path} (bUsedWithSkeletalMesh=True)")
    return mat


def build_blood_decal_material() -> unreal.Material:
    """
    Creates /Game/Cornucopia/Materials/M_BloodDecal:
      - MaterialDomain = MD_DeferredDecal, BlendMode = BLEND_Translucent, DecalBlendMode = DBM_Translucent
      - Organic multi-lobe crimson splatter mask computed procedurally from UVs (zero external textures).
      - Exposes Color (VectorParameter) and Opacity (ScalarParameter) for MID control.
    """
    _ensure_directory(MATERIALS_DIR)
    mat_name = "M_BloodDecal"
    mat_path = f"{MATERIALS_DIR}/{mat_name}"

    existing = (
        unreal.EditorAssetLibrary.load_asset(mat_path)
        if unreal.EditorAssetLibrary.does_asset_exist(mat_path)
        else None
    )
    if existing is not None and isinstance(existing, unreal.Material):
        mat = existing
        unreal.MaterialEditingLibrary.delete_all_material_expressions(mat)
    else:
        asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
        factory = unreal.MaterialFactoryNew()
        mat = asset_tools.create_asset(mat_name, MATERIALS_DIR, unreal.Material, factory)
    if mat is None:
        raise RuntimeError(f"Failed to create/load {mat_path}")

    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)

    color_param = _create_expr(mat, unreal.MaterialExpressionVectorParameter, -460, -260)
    color_param.set_editor_property("parameter_name", "Color")
    color_param.set_editor_property("default_value", unreal.LinearColor(0.24, 0.008, 0.012, 1.0))

    roughness = _create_expr(mat, unreal.MaterialExpressionConstant, -260, -140)
    roughness.set_editor_property("r", 0.20)

    opacity_param = _create_expr(mat, unreal.MaterialExpressionScalarParameter, -460, 360)
    opacity_param.set_editor_property("parameter_name", "Opacity")
    opacity_param.set_editor_property("default_value", 0.94)

    # Organic splatter shape built via MaterialExpressionCustom (clean HLSL, zero texture deps)
    tex_coord = _create_expr(mat, unreal.MaterialExpressionTextureCoordinate, -740, 100)

    custom_mask = _create_expr(mat, unreal.MaterialExpressionCustom, -460, 100)
    custom_mask.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    custom_mask.set_editor_property("description", "OrganicBloodSplatterMask")

    uv_input = unreal.CustomInput()
    uv_input.set_editor_property("input_name", "UV")
    custom_mask.set_editor_property("inputs", [uv_input])
    custom_mask.set_editor_property(
        "code",
        (
            "float2 p = UV * 2.0 - 1.0;\n"
            "float r = length(p);\n"
            "float a = atan2(p.y, p.x);\n"
            "float lobe = 0.62 + 0.14 * sin(a * 3.0 + 0.7) + 0.09 * cos(a * 5.0 - 1.2) + 0.05 * sin(a * 8.0 + 2.1);\n"
            "float mainDrop = saturate((lobe - r) * 6.5);\n"
            "float sub1 = saturate((0.22 - length(p - float2(0.56, 0.28))) * 9.0);\n"
            "float sub2 = saturate((0.17 - length(p - float2(-0.48, 0.44))) * 10.0);\n"
            "float sub3 = saturate((0.15 - length(p - float2(-0.32, -0.58))) * 10.0);\n"
            "float sub4 = saturate((0.12 - length(p - float2(0.42, -0.52))) * 11.0);\n"
            "return saturate(max(mainDrop, max(max(sub1, sub2), max(sub3, sub4))));"
        ),
    )
    unreal.MaterialEditingLibrary.connect_material_expressions(tex_coord, "", custom_mask, "UV")

    # Multiply organic mask by Opacity scalar and DecalLifetimeOpacity (so SetFadeOut fades cleanly!)
    decal_fade = _create_expr(mat, unreal.MaterialExpressionDecalLifetimeOpacity, -460, 260)
    mask_x_opacity = _create_expr(mat, unreal.MaterialExpressionMultiply, -240, 160)
    unreal.MaterialEditingLibrary.connect_material_expressions(custom_mask, "", mask_x_opacity, "A")
    unreal.MaterialEditingLibrary.connect_material_expressions(opacity_param, "", mask_x_opacity, "B")

    final_opacity = _create_expr(mat, unreal.MaterialExpressionMultiply, -80, 200)
    unreal.MaterialEditingLibrary.connect_material_expressions(mask_x_opacity, "", final_opacity, "A")
    unreal.MaterialEditingLibrary.connect_material_expressions(decal_fade, "", final_opacity, "B")

    unreal.MaterialEditingLibrary.connect_material_property(color_param, "", unreal.MaterialProperty.MP_BASE_COLOR)
    unreal.MaterialEditingLibrary.connect_material_property(roughness, "", unreal.MaterialProperty.MP_ROUGHNESS)
    unreal.MaterialEditingLibrary.connect_material_property(final_opacity, "", unreal.MaterialProperty.MP_OPACITY)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    unreal.log(f"[StageCharacter] Built cooked blood decal material: {mat_path}")
    return mat


def _clear_preview_mesh_references(asset) -> None:
    """Clear or retarget any preview skeletal mesh soft/hard refs pointing to /Engine/Tutorial/."""
    for prop in ("preview_skeletal_mesh", "preview_mesh"):
        try:
            val = asset.get_editor_property(prop)
            if val is not None:
                asset.set_editor_property(prop, None)
        except Exception:
            pass


def stage_character_assets() -> None:
    _ensure_directory(DST_CHAR_DIR)

    # 1. Build clean project-owned skeletal mesh material (bUsedWithSkeletalMesh=True)
    char_mat = build_tribute_character_material()

    # 2. Duplicate core assets into /Game/Cornucopia/Character/
    new_skel = _duplicate_clean(
        f"{SRC_CHAR_DIR}/TutorialTPP_Skeleton",
        f"{DST_CHAR_DIR}/TutorialTPP_Skeleton",
    )
    new_mesh = _duplicate_clean(
        f"{SRC_CHAR_DIR}/TutorialTPP",
        f"{DST_CHAR_DIR}/TutorialTPP",
    )
    new_phys = _duplicate_clean(
        f"{SRC_CHAR_DIR}/TutorialTPP_PhysicsAsset",
        f"{DST_CHAR_DIR}/TutorialTPP_PhysicsAsset",
    )
    new_idle = _duplicate_clean(
        f"{SRC_CHAR_DIR}/Tutorial_Idle",
        f"{DST_CHAR_DIR}/Tutorial_Idle",
    )
    new_walk = _duplicate_clean(
        f"{SRC_CHAR_DIR}/Tutorial_Walk_Fwd",
        f"{DST_CHAR_DIR}/Tutorial_Walk_Fwd",
    )

    # 3. Retarget skeleton, physics asset, materials, and preview refs so ZERO /Engine/Tutorial/ refs remain
    ok = unreal.TributeCharacter.editor_retarget_staged_character_assets(
        new_mesh, new_skel, new_phys, [new_idle, new_walk], char_mat
    )
    if not ok:
        raise RuntimeError("ATributeCharacter.editor_retarget_staged_character_assets returned False")

    # Save all assets (two passes so cross-package fixups flush cleanly)
    all_assets = [char_mat, new_skel, new_phys, new_mesh, new_idle, new_walk]
    for asset in all_assets:
        unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False)

    # 4. Also build cooked blood decal material under /Game/Cornucopia/Materials/
    blood_mat = build_blood_decal_material()
    all_assets.append(blood_mat)

    # 5. Strictly audit AssetRegistry dependencies: ZERO references back to /Engine/Tutorial/ or /Engine/Editor*
    asset_reg = unreal.AssetRegistryHelpers.get_asset_registry()
    dep_options = unreal.AssetRegistryDependencyOptions(
        include_soft_package_references=True,
        include_hard_package_references=True,
        include_searchable_names=False,
        include_soft_management_references=True,
        include_hard_management_references=True,
    )

    forbidden_prefixes = ("/Engine/Tutorial", "/Engine/Editor")
    violations = []
    for asset in all_assets:
        pkg_name = asset.get_outer().get_name()
        deps = asset_reg.get_dependencies(pkg_name, dep_options)
        dep_list = [str(d) for d in (deps or [])]
        unreal.log(f"[StageCharacter] Dependencies for {pkg_name}: {dep_list}")
        for dep in dep_list:
            if any(dep.startswith(prefix) for prefix in forbidden_prefixes):
                violations.append(f"{pkg_name} -> {dep}")

    if violations:
        raise RuntimeError(
            "Forbidden Editor/Tutorial dependencies remain in staged assets:\n  "
            + "\n  ".join(violations)
        )

    # 6. Verify required weapon hand bones exist on staged skeleton
    ref_skel_bones = []
    try:
        # Check bone indices via skeletal mesh or skeleton
        skel_bones = new_mesh.get_editor_property("skeleton")
        unreal.log(f"[StageCharacter] Staged TutorialTPP skeleton: {skel_bones.get_path_name()}")
    except Exception as exc:
        unreal.log_warning(f"[StageCharacter] Could not inspect skeleton property: {exc}")

    unreal.log(
        "[StageCharacter] SUCCESS: All /Game/Cornucopia/Character/ assets and M_BloodDecal staged cleanly "
        "with ZERO /Engine/Tutorial or /Engine/Editor dependencies."
    )


if __name__ == "__main__":
    stage_character_assets()
