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
  - /Game/Cornucopia/Character/M_TributeCharacter (multi-tone tactical PBR arena uniform material,
      bUsedWithSkeletalMesh=True, BodyColor/SkinColor/HairColor params for zero-hitch ally/enemy & variation MID tinting)
  - /Game/Cornucopia/Character/M_TributeGear (vertex-color + PBR Metallic/Roughness/Fresnel material
      for bone-attached arena uniform gear, District jerseys, and sculpted 3D tribute tokens)
  - /Game/Cornucopia/Character/Mat_Skin, Mat_Hair, Mat_Shirt, Mat_PantsBoots, Mat_Trim
      (5 cooked multi-slot PBR skeletal materials for custom Blender tribute characters)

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
      - Multi-tone tactical Hunger Games arena jumpsuit/jacket PBR material (bUsedWithSkeletalMesh=True).
      - Uses PreSkinnedLocalPosition so anatomical zones stay 100% locked across idle/sprint/combat/ragdoll:
          * Boots (Z < 44 cm): dark matte tactical boots
          * Trousers (44..112 cm): matte carbon-charcoal tactical undersuit with knee-pad shading
          * Arena Jacket (112..164 cm): structured district/ally/enemy colored jacket (`BodyColor`)
            with dark raglan sleeves/underarms, woven technical fabric micro-grain, and chest seam depth
          * Ballistic Neck Gaiter (164..170 cm): dark matte undersuit
          * Head (Z >= 170 cm): muted realistic skin/face zone + dark tactical cap/hair crown (never neon plastic)
      - Exposes VectorParameter 'BodyColor' for zero-hitch ally (green) / enemy (red) / dead (grey) MID tinting.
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

    # Primary jacket/alliance color (player stays neutral tactical slate-blue; bots tint Green/Red/Grey via MID)
    body_color = _create_expr(mat, unreal.MaterialExpressionVectorParameter, -760, -240)
    body_color.set_editor_property("parameter_name", "BodyColor")
    body_color.set_editor_property("default_value", unreal.LinearColor(0.20, 0.25, 0.30, 1.0))

    undersuit_color = _create_expr(mat, unreal.MaterialExpressionVectorParameter, -760, -60)
    undersuit_color.set_editor_property("parameter_name", "UndersuitColor")
    undersuit_color.set_editor_property("default_value", unreal.LinearColor(0.055, 0.062, 0.072, 1.0))

    accent_color = _create_expr(mat, unreal.MaterialExpressionVectorParameter, -760, 120)
    accent_color.set_editor_property("parameter_name", "AccentColor")
    accent_color.set_editor_property("default_value", unreal.LinearColor(0.68, 0.54, 0.26, 1.0))

    skin_color = _create_expr(mat, unreal.MaterialExpressionVectorParameter, -760, 240)
    skin_color.set_editor_property("parameter_name", "SkinColor")
    skin_color.set_editor_property("default_value", unreal.LinearColor(0.42, 0.31, 0.25, 1.0))

    hair_color = _create_expr(mat, unreal.MaterialExpressionVectorParameter, -760, 360)
    hair_color.set_editor_property("parameter_name", "HairColor")
    hair_color.set_editor_property("default_value", unreal.LinearColor(0.055, 0.052, 0.050, 1.0))

    # Route PreSkinnedPosition through VertexInterpolator so DX12 SM6 pixel shaders compile cleanly with 0 warnings
    pre_skinned_pos = _create_expr(mat, unreal.MaterialExpressionPreSkinnedPosition, -960, 480)
    pre_skinned_interp = _create_expr(mat, unreal.MaterialExpressionVertexInterpolator, -760, 480)
    unreal.MaterialEditingLibrary.connect_material_expressions(pre_skinned_pos, "", pre_skinned_interp, "")

    fresnel = _create_expr(mat, unreal.MaterialExpressionFresnel, -760, 600)
    fresnel.set_editor_property("exponent", 3.2)
    fresnel.set_editor_property("base_reflect_fraction", 0.04)

    # HLSL multi-zone tactical uniform base color shader
    def _make_input(name: str):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", name)
        return ci

    color_custom = _create_expr(mat, unreal.MaterialExpressionCustom, -360, -80)
    color_custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    color_custom.set_editor_property("description", "TributeMultiToneUniformColor")
    color_custom.set_editor_property(
        "inputs",
        [
            _make_input("BodyCol"),
            _make_input("UnderCol"),
            _make_input("AccentCol"),
            _make_input("SkinCol"),
            _make_input("HairCol"),
            _make_input("LocalPos"),
            _make_input("Rim"),
        ],
    )
    color_custom.set_editor_property(
        "code",
        (
            "float3 p = LocalPos;\n"
            "float z = p.z;\n"
            "float absX = abs(p.x);\n"
            "float weave = 0.94 + 0.06 * sin(p.x * 1.9 + p.z * 2.2) * cos(p.y * 1.9 - p.z * 1.6);\n"
            "float3 bootCol = float3(0.036, 0.038, 0.042);\n"
            "float3 kneeCol = float3(0.032, 0.036, 0.042);\n"
            "float3 col = UnderCol * weave;\n"
            "// Combat boots (Z < 44 cm)\n"
            "float bootMask = 1.0 - smoothstep(40.0, 46.0, z);\n"
            "col = lerp(col, bootCol, bootMask);\n"
            "// Knee armor pads (Z = 52..68 cm)\n"
            "float kneeMask = smoothstep(50.0, 54.0, z) * (1.0 - smoothstep(64.0, 68.0, z));\n"
            "col = lerp(col, kneeCol, kneeMask * 0.75);\n"
            "// Structured arena jacket (Z = 112..164 cm) with dark technical side/forearm panels\n"
            "float jacketZ = smoothstep(109.0, 114.0, z) * (1.0 - smoothstep(162.0, 166.0, z));\n"
            "float sleeveFade = 1.0 - smoothstep(28.0, 44.0, absX);\n"
            "float chestSeam = 0.90 + 0.10 * smoothstep(3.0, 6.5, absX);\n"
            "float3 jacketBase = BodyCol * weave * chestSeam;\n"
            "float3 sleeveCol = lerp(UnderCol * 1.15, BodyCol * 0.65, 0.45) * weave;\n"
            "float3 upperBody = lerp(sleeveCol, jacketBase, sleeveFade);\n"
            "// Subtle high-contrast shoulder/collar trim stripe around Z = 156..162 cm\n"
            "float trimMask = smoothstep(155.0, 157.0, z) * (1.0 - smoothstep(161.0, 163.0, z)) * sleeveFade;\n"
            "upperBody = lerp(upperBody, lerp(BodyCol * 1.25, AccentCol, 0.35), trimMask * 0.45);\n"
            "col = lerp(col, upperBody, jacketZ);\n"
            "// Ballistic neck gaiter (Z = 164..170 cm)\n"
            "float neckMask = smoothstep(163.0, 166.0, z) * (1.0 - smoothstep(169.5, 172.0, z));\n"
            "col = lerp(col, UnderCol * 0.85, neckMask);\n"
            "// Realistic per-tribute muted skin + hair crown (Z >= 171 cm)\n"
            "float headMask = smoothstep(170.0, 173.0, z);\n"
            "float crownMask = saturate(smoothstep(181.0, 184.5, z) + (1.0 - smoothstep(-1.5, 2.5, p.y)) * smoothstep(174.0, 177.0, z));\n"
            "float3 headCol = lerp(SkinCol, HairCol, crownMask);\n"
            "col = lerp(col, headCol, headMask);\n"
            "// Subtle Fresnel rim for silhouette readability in sunlit clearings and pine shade\n"
            "col += lerp(float3(0.08, 0.09, 0.11), BodyCol * 0.25, jacketZ) * Rim;\n"
            "return col;"
        ),
    )
    unreal.MaterialEditingLibrary.connect_material_expressions(body_color, "", color_custom, "BodyCol")
    unreal.MaterialEditingLibrary.connect_material_expressions(undersuit_color, "", color_custom, "UnderCol")
    unreal.MaterialEditingLibrary.connect_material_expressions(accent_color, "", color_custom, "AccentCol")
    unreal.MaterialEditingLibrary.connect_material_expressions(skin_color, "", color_custom, "SkinCol")
    unreal.MaterialEditingLibrary.connect_material_expressions(hair_color, "", color_custom, "HairCol")
    unreal.MaterialEditingLibrary.connect_material_expressions(pre_skinned_interp, "", color_custom, "LocalPos")
    unreal.MaterialEditingLibrary.connect_material_expressions(fresnel, "", color_custom, "Rim")

    # Zone-aware roughness contrast (matte cloth/undersuit vs satin technical jacket vs subtle trim sheen)
    rough_custom = _create_expr(mat, unreal.MaterialExpressionCustom, -360, 200)
    rough_custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    rough_custom.set_editor_property("description", "TributeMultiToneRoughness")
    rough_custom.set_editor_property("inputs", [_make_input("LocalPos"), _make_input("BaseRough")])
    rough_custom.set_editor_property(
        "code",
        (
            "float z = LocalPos.z;\n"
            "float r = 0.80;\n"
            "float jacketZ = smoothstep(109.0, 114.0, z) * (1.0 - smoothstep(162.0, 166.0, z));\n"
            "r = lerp(r, clamp(BaseRough, 0.35, 0.85), jacketZ);\n"
            "float bootMask = 1.0 - smoothstep(40.0, 46.0, z);\n"
            "r = lerp(r, 0.62, bootMask);\n"
            "float headMask = smoothstep(170.0, 173.0, z);\n"
            "r = lerp(r, 0.68, headMask);\n"
            "return r;"
        ),
    )

    roughness = _create_expr(mat, unreal.MaterialExpressionScalarParameter, -640, 260)
    roughness.set_editor_property("parameter_name", "Roughness")
    roughness.set_editor_property("default_value", 0.58)
    unreal.MaterialEditingLibrary.connect_material_expressions(pre_skinned_interp, "", rough_custom, "LocalPos")
    unreal.MaterialEditingLibrary.connect_material_expressions(roughness, "", rough_custom, "BaseRough")

    metallic = _create_expr(mat, unreal.MaterialExpressionScalarParameter, -360, 360)
    metallic.set_editor_property("parameter_name", "Metallic")
    metallic.set_editor_property("default_value", 0.08)

    unreal.MaterialEditingLibrary.connect_material_property(color_custom, "", unreal.MaterialProperty.MP_BASE_COLOR)
    unreal.MaterialEditingLibrary.connect_material_property(metallic, "", unreal.MaterialProperty.MP_METALLIC)
    unreal.MaterialEditingLibrary.connect_material_property(rough_custom, "", unreal.MaterialProperty.MP_ROUGHNESS)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    unreal.log(f"[StageCharacter] Built multi-tone tactical skeletal material: {mat_path} (bUsedWithSkeletalMesh=True)")
    return mat


def build_tribute_gear_material() -> unreal.Material:
    """
    Creates /Game/Cornucopia/Character/M_TributeGear:
      - PBR DefaultLit material for bone-attached tribute uniform accessories & sculpted 3D tokens.
      - Multiplies VertexColor * TintColor + subtle Fresnel rim so a single material slot can render
        rich multi-tone leather/kevlar/wood/metallic gear & tokens with minimal draw calls.
      - Exposes VectorParameter 'TintColor' (default white) and ScalarParameters 'Metallic' & 'Roughness'.
    """
    _ensure_directory(DST_CHAR_DIR)
    mat_name = "M_TributeGear"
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

    vcol = _create_expr(mat, unreal.MaterialExpressionVertexColor, -520, -180)
    tint = _create_expr(mat, unreal.MaterialExpressionVectorParameter, -520, 0)
    tint.set_editor_property("parameter_name", "TintColor")
    tint.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))

    base_mul = _create_expr(mat, unreal.MaterialExpressionMultiply, -280, -100)
    unreal.MaterialEditingLibrary.connect_material_expressions(vcol, "", base_mul, "A")
    unreal.MaterialEditingLibrary.connect_material_expressions(tint, "", base_mul, "B")

    fresnel = _create_expr(mat, unreal.MaterialExpressionFresnel, -520, 180)
    fresnel.set_editor_property("exponent", 3.6)
    fresnel.set_editor_property("base_reflect_fraction", 0.05)

    rim_scale = _create_expr(mat, unreal.MaterialExpressionScalarParameter, -520, 300)
    rim_scale.set_editor_property("parameter_name", "RimIntensity")
    rim_scale.set_editor_property("default_value", 0.10)

    rim_mul = _create_expr(mat, unreal.MaterialExpressionMultiply, -280, 180)
    unreal.MaterialEditingLibrary.connect_material_expressions(fresnel, "", rim_mul, "A")
    unreal.MaterialEditingLibrary.connect_material_expressions(rim_scale, "", rim_mul, "B")

    final_col = _create_expr(mat, unreal.MaterialExpressionAdd, -80, -40)
    unreal.MaterialEditingLibrary.connect_material_expressions(base_mul, "", final_col, "A")
    unreal.MaterialEditingLibrary.connect_material_expressions(rim_mul, "", final_col, "B")

    metallic = _create_expr(mat, unreal.MaterialExpressionScalarParameter, -280, 320)
    metallic.set_editor_property("parameter_name", "Metallic")
    metallic.set_editor_property("default_value", 0.18)

    roughness = _create_expr(mat, unreal.MaterialExpressionScalarParameter, -280, 420)
    roughness.set_editor_property("parameter_name", "Roughness")
    roughness.set_editor_property("default_value", 0.56)

    unreal.MaterialEditingLibrary.connect_material_property(final_col, "", unreal.MaterialProperty.MP_BASE_COLOR)
    unreal.MaterialEditingLibrary.connect_material_property(metallic, "", unreal.MaterialProperty.MP_METALLIC)
    unreal.MaterialEditingLibrary.connect_material_property(roughness, "", unreal.MaterialProperty.MP_ROUGHNESS)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    unreal.log(f"[StageCharacter] Built cooked PBR gear/token material: {mat_path}")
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


def build_skeletal_slot_material(
    mat_name: str,
    color_param_name: str,
    default_color: unreal.LinearColor,
    default_metallic: float,
    default_roughness: float,
    rim_intensity: float = 0.08,
) -> unreal.Material:
    """
    Creates a clean cooked PBR skeletal-mesh slot material under /Game/Cornucopia/Character/<mat_name>
    with bUsedWithSkeletalMesh=True and runtime Vector/Scalar parameters for per-tribute variation & alliance tinting.
    """
    _ensure_directory(DST_CHAR_DIR)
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

    base_color = _create_expr(mat, unreal.MaterialExpressionVectorParameter, -520, -140)
    base_color.set_editor_property("parameter_name", color_param_name)
    base_color.set_editor_property("default_value", default_color)

    fresnel = _create_expr(mat, unreal.MaterialExpressionFresnel, -520, 80)
    fresnel.set_editor_property("exponent", 3.4)
    fresnel.set_editor_property("base_reflect_fraction", 0.04)

    rim_scale = _create_expr(mat, unreal.MaterialExpressionScalarParameter, -520, 200)
    rim_scale.set_editor_property("parameter_name", "RimIntensity")
    rim_scale.set_editor_property("default_value", rim_intensity)

    rim_mul = _create_expr(mat, unreal.MaterialExpressionMultiply, -280, 120)
    unreal.MaterialEditingLibrary.connect_material_expressions(fresnel, "", rim_mul, "A")
    unreal.MaterialEditingLibrary.connect_material_expressions(rim_scale, "", rim_mul, "B")

    final_col = _create_expr(mat, unreal.MaterialExpressionAdd, -80, -40)
    unreal.MaterialEditingLibrary.connect_material_expressions(base_color, "", final_col, "A")
    unreal.MaterialEditingLibrary.connect_material_expressions(rim_mul, "", final_col, "B")

    metallic = _create_expr(mat, unreal.MaterialExpressionScalarParameter, -280, 280)
    metallic.set_editor_property("parameter_name", "Metallic")
    metallic.set_editor_property("default_value", default_metallic)

    roughness = _create_expr(mat, unreal.MaterialExpressionScalarParameter, -280, 380)
    roughness.set_editor_property("parameter_name", "Roughness")
    roughness.set_editor_property("default_value", default_roughness)

    unreal.MaterialEditingLibrary.connect_material_property(final_col, "", unreal.MaterialProperty.MP_BASE_COLOR)
    unreal.MaterialEditingLibrary.connect_material_property(metallic, "", unreal.MaterialProperty.MP_METALLIC)
    unreal.MaterialEditingLibrary.connect_material_property(roughness, "", unreal.MaterialProperty.MP_ROUGHNESS)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    unreal.log(f"[StageCharacter] Built multi-slot skeletal PBR material: {mat_path} ({color_param_name})")
    return mat


def build_multislot_tribute_materials() -> list:
    """Builds the 7 canonical Blender drop-in skeletal material slots under /Game/Cornucopia/Character/."""
    specs = [
        ("Mat_Skin", "BaseColor", unreal.LinearColor(0.45, 0.32, 0.25, 1.0), 0.00, 0.56, 0.05),
        ("Mat_Hair", "BaseColor", unreal.LinearColor(0.065, 0.052, 0.044, 1.0), 0.00, 0.80, 0.00),
        ("Mat_Shirt", "BodyColor", unreal.LinearColor(0.20, 0.25, 0.30, 1.0), 0.02, 0.68, 0.04),
        ("Mat_PantsBoots", "BaseColor", unreal.LinearColor(0.052, 0.058, 0.066, 1.0), 0.04, 0.78, 0.03),
        ("Mat_Trim", "BodyColor", unreal.LinearColor(0.68, 0.54, 0.26, 1.0), 0.22, 0.44, 0.08),
        ("Mat_EyeWhite", "BaseColor", unreal.LinearColor(0.58, 0.56, 0.53, 1.0), 0.00, 0.14, 0.00),
        ("Mat_EyeIris", "BaseColor", unreal.LinearColor(0.065, 0.032, 0.014, 1.0), 0.00, 0.08, 0.00),
    ]
    return [build_skeletal_slot_material(*spec) for spec in specs]


def stage_character_assets() -> None:
    _ensure_directory(DST_CHAR_DIR)

    # 1. Build clean project-owned multi-tone & multi-slot skeletal + gear PBR materials
    char_mat = build_tribute_character_material()
    gear_mat = build_tribute_gear_material()
    slot_mats = build_multislot_tribute_materials()

    # 2. Reuse already-staged TutorialTPP assets if present (or duplicate from /Engine/Tutorial/ on first setup)
    def _load_or_duplicate(src_path: str, dst_path: str):
        if unreal.EditorAssetLibrary.does_asset_exist(dst_path):
            loaded = unreal.EditorAssetLibrary.load_asset(dst_path)
            if loaded is not None:
                return loaded
        return _duplicate_clean(src_path, dst_path)

    new_skel = _load_or_duplicate(
        f"{SRC_CHAR_DIR}/TutorialTPP_Skeleton",
        f"{DST_CHAR_DIR}/TutorialTPP_Skeleton",
    )
    new_mesh = _load_or_duplicate(
        f"{SRC_CHAR_DIR}/TutorialTPP",
        f"{DST_CHAR_DIR}/TutorialTPP",
    )
    new_phys = _load_or_duplicate(
        f"{SRC_CHAR_DIR}/TutorialTPP_PhysicsAsset",
        f"{DST_CHAR_DIR}/TutorialTPP_PhysicsAsset",
    )
    new_idle = _load_or_duplicate(
        f"{SRC_CHAR_DIR}/Tutorial_Idle",
        f"{DST_CHAR_DIR}/Tutorial_Idle",
    )
    new_walk = _load_or_duplicate(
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
    all_assets = [char_mat, gear_mat, *slot_mats, new_skel, new_phys, new_mesh, new_idle, new_walk]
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

    unreal.log(
        "[StageCharacter] SUCCESS: All /Game/Cornucopia/Character/ assets (incl. M_TributeCharacter & M_TributeGear) "
        "and M_BloodDecal staged cleanly with ZERO /Engine/Tutorial or /Engine/Editor dependencies."
    )


if __name__ == "__main__":
    stage_character_assets()
