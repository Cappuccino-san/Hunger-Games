"""
UE 5.6 Editor Python Helper — Idempotent Material Authoring for [M4.01] & Storm/Gamemaker Visuals.

Run inside UE 5.6 Editor via Output Log:
    py Scripts/ue_editor/build_terrain_material.py
Or headless:
    UnrealEditor-Cmd.exe Cornucopia.uproject -run=pythonscript -script=Scripts/ue_editor/build_terrain_material.py -unattended -nop4 -nosplash

Creates / updates (Git LFS tracked):
  1. /Game/Cornucopia/Materials/M_HazardEmissive
       - Two-sided, Unlit, Translucent master material for Storm Wall, Firestorm, Acid Squall,
         Toxic Fog, Sponsor Parachute Beacon, and Muttation emissive accents.
       - Exposes TintColor (Vector), EmissiveStrength (Scalar), Opacity (Scalar).
  2. /Game/Cornucopia/Materials/M_ArenaTerrainMaster
       - Opaque DefaultLit single-draw-call-per-chunk master terrain material reading 4-channel
         RGBA vertex-color splat weights (R=Pine Forest, G=Rocky Highland Ruins, B=Scorched Basin,
         A=River Gorge / Misty Marsh), slope-based rocky cliff blending, world-Z riverbed wetness,
         seamless world-space macro/micro procedural noise breakup, and 2K Megascans texture
         parameters ready for [M0.08] hydration.
"""

import unreal

MATERIALS_PACKAGE_PATH = "/Game/Cornucopia/Materials"
HAZARD_MATERIAL_NAME = "M_HazardEmissive"
TERRAIN_MATERIAL_NAME = "M_ArenaTerrainMaster"


def _ensure_directory(package_path: str) -> None:
    if not unreal.EditorAssetLibrary.does_directory_exist(package_path):
        unreal.EditorAssetLibrary.make_directory(package_path)


def _load_or_create_material(asset_name: str) -> unreal.Material:
    _ensure_directory(MATERIALS_PACKAGE_PATH)
    object_path = f"{MATERIALS_PACKAGE_PATH}/{asset_name}"
    existing = (
        unreal.EditorAssetLibrary.load_asset(object_path)
        if unreal.EditorAssetLibrary.does_asset_exist(object_path)
        else None
    )
    if existing is not None and isinstance(existing, unreal.Material):
        mat = existing
        unreal.MaterialEditingLibrary.delete_all_material_expressions(mat)
    else:
        asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
        factory = unreal.MaterialFactoryNew()
        mat = asset_tools.create_asset(asset_name, MATERIALS_PACKAGE_PATH, unreal.Material, factory)
    if mat is None:
        raise RuntimeError(f"Failed to create or load Material: {object_path}")
    return mat


def _create_expr(mat: unreal.Material, expr_class, x: int, y: int):
    expr = unreal.MaterialEditingLibrary.create_material_expression(mat, expr_class, x, y)
    if expr is None:
        raise RuntimeError(f"Failed to create material expression {expr_class}")
    return expr


def _scalar_param(mat: unreal.Material, name: str, default_value: float, x: int, y: int, group: str = "Parameters"):
    expr = _create_expr(mat, unreal.MaterialExpressionScalarParameter, x, y)
    expr.set_editor_property("parameter_name", name)
    expr.set_editor_property("default_value", float(default_value))
    expr.set_editor_property("group", group)
    return expr


def _vector_param(
    mat: unreal.Material,
    name: str,
    r: float,
    g: float,
    b: float,
    a: float,
    x: int,
    y: int,
    group: str = "Parameters",
):
    expr = _create_expr(mat, unreal.MaterialExpressionVectorParameter, x, y)
    expr.set_editor_property("parameter_name", name)
    expr.set_editor_property("default_value", unreal.LinearColor(r, g, b, a))
    expr.set_editor_property("group", group)
    return expr


def _const(mat: unreal.Material, value: float, x: int, y: int):
    expr = _create_expr(mat, unreal.MaterialExpressionConstant, x, y)
    expr.set_editor_property("r", float(value))
    return expr


def _const3(mat: unreal.Material, r: float, g: float, b: float, x: int, y: int):
    expr = _create_expr(mat, unreal.MaterialExpressionConstant3Vector, x, y)
    expr.set_editor_property("constant", unreal.LinearColor(r, g, b, 1.0))
    return expr


def _mul(mat: unreal.Material, a, b, x: int, y: int, a_out: str = "", b_out: str = ""):
    expr = _create_expr(mat, unreal.MaterialExpressionMultiply, x, y)
    unreal.MaterialEditingLibrary.connect_material_expressions(a, a_out, expr, "A")
    unreal.MaterialEditingLibrary.connect_material_expressions(b, b_out, expr, "B")
    return expr


def _add(mat: unreal.Material, a, b, x: int, y: int, a_out: str = "", b_out: str = ""):
    expr = _create_expr(mat, unreal.MaterialExpressionAdd, x, y)
    unreal.MaterialEditingLibrary.connect_material_expressions(a, a_out, expr, "A")
    unreal.MaterialEditingLibrary.connect_material_expressions(b, b_out, expr, "B")
    return expr


def _sub(mat: unreal.Material, a, b, x: int, y: int, a_out: str = "", b_out: str = ""):
    expr = _create_expr(mat, unreal.MaterialExpressionSubtract, x, y)
    unreal.MaterialEditingLibrary.connect_material_expressions(a, a_out, expr, "A")
    unreal.MaterialEditingLibrary.connect_material_expressions(b, b_out, expr, "B")
    return expr


def _div(mat: unreal.Material, a, b, x: int, y: int, a_out: str = "", b_out: str = ""):
    expr = _create_expr(mat, unreal.MaterialExpressionDivide, x, y)
    unreal.MaterialEditingLibrary.connect_material_expressions(a, a_out, expr, "A")
    unreal.MaterialEditingLibrary.connect_material_expressions(b, b_out, expr, "B")
    return expr


def _lerp(mat: unreal.Material, a, b, alpha, x: int, y: int, a_out: str = "", b_out: str = "", alpha_out: str = ""):
    expr = _create_expr(mat, unreal.MaterialExpressionLinearInterpolate, x, y)
    unreal.MaterialEditingLibrary.connect_material_expressions(a, a_out, expr, "A")
    unreal.MaterialEditingLibrary.connect_material_expressions(b, b_out, expr, "B")
    unreal.MaterialEditingLibrary.connect_material_expressions(alpha, alpha_out, expr, "Alpha")
    return expr


def _saturate(mat: unreal.Material, src, x: int, y: int, src_out: str = ""):
    expr = _create_expr(mat, unreal.MaterialExpressionSaturate, x, y)
    unreal.MaterialEditingLibrary.connect_material_expressions(src, src_out, expr, "")
    return expr


def _one_minus(mat: unreal.Material, src, x: int, y: int, src_out: str = ""):
    expr = _create_expr(mat, unreal.MaterialExpressionOneMinus, x, y)
    unreal.MaterialEditingLibrary.connect_material_expressions(src, src_out, expr, "")
    return expr


def build_hazard_emissive_material() -> unreal.Material:
    mat = _load_or_create_material(HAZARD_MATERIAL_NAME)

    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_SURFACE)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)

    tint = _vector_param(mat, "TintColor", 0.95, 0.14, 0.42, 1.0, -520, -140, "Hazard")
    emissive_strength = _scalar_param(mat, "EmissiveStrength", 4.5, -520, 60, "Hazard")
    opacity_param = _scalar_param(mat, "Opacity", 0.45, -520, 220, "Hazard")

    emissive = _mul(mat, tint, emissive_strength, -220, -60)
    clamped_opacity = _saturate(mat, opacity_param, -220, 220)

    unreal.MaterialEditingLibrary.connect_material_property(emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    unreal.MaterialEditingLibrary.connect_material_property(clamped_opacity, "", unreal.MaterialProperty.MP_OPACITY)

    unreal.MaterialEditingLibrary.layout_material_expressions(mat)
    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    unreal.log(f"[Cornucopia] Authored {MATERIALS_PACKAGE_PATH}/{HAZARD_MATERIAL_NAME}")
    return mat


def _build_noise_01(mat: unreal.Material, world_pos, scale: float, levels: int, x: int, y: int):
    noise = _create_expr(mat, unreal.MaterialExpressionNoise, x, y)
    noise.set_editor_property("scale", float(scale))
    noise.set_editor_property("quality", 1)
    noise.set_editor_property("noise_function", unreal.NoiseFunction.NOISEFUNCTION_SIMPLEX_TEX)
    noise.set_editor_property("turbulence", False)
    noise.set_editor_property("levels", int(levels))
    noise.set_editor_property("output_min", 0.0)
    noise.set_editor_property("output_max", 1.0)
    unreal.MaterialEditingLibrary.connect_material_expressions(world_pos, "", noise, "Position")
    return noise


def _tex_param(mat: unreal.Material, name: str, default_tex, uv_expr, x: int, y: int, group: str = "Megascans2K"):
    tex = _create_expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    tex.set_editor_property("parameter_name", name)
    tex.set_editor_property("group", group)
    if default_tex is not None:
        tex.set_editor_property("texture", default_tex)
    unreal.MaterialEditingLibrary.connect_material_expressions(uv_expr, "", tex, "UVs")
    return tex


def build_arena_terrain_master_material() -> unreal.Material:
    mat = _load_or_create_material(TERRAIN_MATERIAL_NAME)

    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_SURFACE)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("two_sided", False)

    default_white = unreal.EditorAssetLibrary.load_asset("/Engine/EngineResources/WhiteSquareTexture")

    # -------------------------------------------------------------------------
    # 1. Seamless World-Space Coordinates & Procedural Macro / Micro Noise
    # -------------------------------------------------------------------------
    world_pos = _create_expr(mat, unreal.MaterialExpressionWorldPosition, -2600, -400)
    uv_scale = _scalar_param(mat, "WorldUVTileScale", 0.00125, -2600, -160, "Terrain")

    xy_mask = _create_expr(mat, unreal.MaterialExpressionComponentMask, -2360, -400)
    xy_mask.set_editor_property("r", True)
    xy_mask.set_editor_property("g", True)
    xy_mask.set_editor_property("b", False)
    xy_mask.set_editor_property("a", False)
    unreal.MaterialEditingLibrary.connect_material_expressions(world_pos, "", xy_mask, "")

    world_uv = _mul(mat, xy_mask, uv_scale, -2140, -340)

    macro_noise = _build_noise_01(mat, world_pos, scale=0.00065, levels=3, x=-2320, y=-120)
    micro_noise = _build_noise_01(mat, world_pos, scale=0.0085, levels=2, x=-2320, y=100)

    # Combine macro (65%) + micro (35%) into a smooth [0..1] variation mask
    macro_w = _mul(mat, macro_noise, _const(mat, 0.65, -2120, -180), -1940, -120)
    micro_w = _mul(mat, micro_noise, _const(mat, 0.35, -2120, 140), -1940, 100)
    detail_mask = _saturate(mat, _add(mat, macro_w, micro_w, -1740, -20), -1560, -20)

    # -------------------------------------------------------------------------
    # 2. Exact 5-Biome RGBA Vertex Splat Weights (Zero Extra Draw Calls):
    #    R = DensePineForest (TemperateForest)
    #    G = RockyHighlandRuins (RuinedUrban)
    #    B = ScorchedBasin (AridBadlands)
    #    A = RiverGorge (AlpineTundra)
    #    1 - (R + G + B + A) = MistyMarsh (SwampMarsh)
    # -------------------------------------------------------------------------
    vcol = _create_expr(mat, unreal.MaterialExpressionVertexColor, -2200, 480)
    w_r = _saturate(mat, vcol, -1600, 300, "R")
    w_g = _saturate(mat, vcol, -1600, 420, "G")
    w_b = _saturate(mat, vcol, -1600, 540, "B")
    w_a = _saturate(mat, vcol, -1600, 660, "A")

    sum_rg = _add(mat, w_r, w_g, -1400, 360)
    sum_ba = _add(mat, w_b, w_a, -1400, 600)
    sum_rgba = _add(mat, sum_rg, sum_ba, -1220, 480)
    w_marsh = _saturate(mat, _sub(mat, _const(mat, 1.0, -1220, 620), sum_rgba, -1060, 540), -900, 540)

    # -------------------------------------------------------------------------
    # 3. High-Contrast 5-Biome Procedural Palettes + 2K Megascans Texture Hooks
    # -------------------------------------------------------------------------
    use_ext_tex = _scalar_param(mat, "UseExternalTextures", 0.0, -1800, -760, "Megascans2K")

    def build_biome_layer(
        prefix: str,
        dark_rgb: tuple[float, float, float],
        light_rgb: tuple[float, float, float],
        base_rough: float,
        row_y: int,
    ):
        c_dark = _vector_param(mat, f"{prefix}_ColorDark", dark_rgb[0], dark_rgb[1], dark_rgb[2], 1.0, -1560, row_y, "BiomeColors")
        c_light = _vector_param(mat, f"{prefix}_ColorLight", light_rgb[0], light_rgb[1], light_rgb[2], 1.0, -1560, row_y + 140, "BiomeColors")
        proc_col = _lerp(mat, c_dark, c_light, detail_mask, -1240, row_y + 60)

        tex_albedo = _tex_param(mat, f"{prefix}_Albedo2K", default_white, world_uv, -1560, row_y + 280, "Megascans2K")
        tex_orm = _tex_param(mat, f"{prefix}_ORM2K", default_white, world_uv, -1560, row_y + 460, "Megascans2K")

        tex_tinted = _mul(mat, tex_albedo, c_light, -1240, row_y + 280)
        final_col = _lerp(mat, proc_col, tex_tinted, use_ext_tex, -980, row_y + 120)

        # Procedural roughness variation around base_rough, overridden by ORM.G when external textures enabled
        r_param = _scalar_param(mat, f"{prefix}_Roughness", base_rough, -1240, row_y + 420, "BiomeRoughness")
        r_noise_delta = _mul(
            mat,
            _sub(mat, micro_noise, _const(mat, 0.5, -1380, row_y + 520), -1220, row_y + 500),
            _const(mat, 0.18, -1220, row_y + 580),
            -1060,
            row_y + 500,
        )
        proc_rough = _saturate(mat, _add(mat, r_param, r_noise_delta, -920, row_y + 440), -780, row_y + 440)
        final_rough = _lerp(mat, proc_rough, tex_orm, use_ext_tex, -620, row_y + 440, "", "G", "")
        return final_col, final_rough

    # R: TemperateForest (rich deep woodland moss & pine-needle forest floor)
    col_r, rough_r = build_biome_layer("BiomeR_Forest", (0.04, 0.14, 0.03), (0.14, 0.27, 0.07), 0.88, -1800)
    # G: RuinedUrban / Highland Ruins (weathered ash-grey cobblestone & rubble concrete)
    col_g, rough_g = build_biome_layer("BiomeG_Highland", (0.24, 0.24, 0.25), (0.48, 0.47, 0.46), 0.84, -1120)
    # B: AridBadlands / Scorched Basin (warm terracotta / rust-ochre sandstone earth)
    col_b, rough_b = build_biome_layer("BiomeB_Scorched", (0.36, 0.14, 0.05), (0.68, 0.34, 0.14), 0.90, -440)
    # A: AlpineTundra / River Gorge (crisp pale snowfields & frost-dusted slate ridges)
    col_a, rough_a = build_biome_layer("BiomeA_Alpine", (0.58, 0.68, 0.76), (0.90, 0.94, 0.98), 0.62, 240)
    # 5th (1-RGBA): SwampMarsh / Misty Marsh (dark muddy peat & wet moss-olive flats)
    col_m, rough_m = build_biome_layer("BiomeM_Marsh", (0.04, 0.06, 0.03), (0.12, 0.16, 0.07), 0.52, 920)

    # Weighted 5-biome blend
    blend_col_rg = _add(mat, _mul(mat, col_r, w_r, -380, -700), _mul(mat, col_g, w_g, -380, -540), -160, -620)
    blend_col_ba = _add(mat, _mul(mat, col_b, w_b, -380, -340), _mul(mat, col_a, w_a, -380, -180), -160, -260)
    blend_col_rgba = _add(mat, blend_col_rg, blend_col_ba, 40, -440)
    biome_albedo = _add(mat, blend_col_rgba, _mul(mat, col_m, w_marsh, -160, -40), 160, -340)

    blend_rough_rg = _add(mat, _mul(mat, rough_r, w_r, -380, 120), _mul(mat, rough_g, w_g, -380, 240), -160, 180)
    blend_rough_ba = _add(mat, _mul(mat, rough_b, w_b, -380, 360), _mul(mat, rough_a, w_a, -380, 480), -160, 420)
    blend_rough_rgba = _add(mat, blend_rough_rg, blend_rough_ba, 40, 300)
    biome_roughness = _add(mat, blend_rough_rgba, _mul(mat, rough_m, w_marsh, -160, 620), 160, 360)

    # -------------------------------------------------------------------------
    # 4. Slope-Based Rocky Cliff Blending (Zero UV Stretching on Steep Slopes)
    # -------------------------------------------------------------------------
    vnorm = _create_expr(mat, unreal.MaterialExpressionVertexNormalWS, -900, 1220)
    norm_z = _create_expr(mat, unreal.MaterialExpressionComponentMask, -680, 1220)
    norm_z.set_editor_property("r", False)
    norm_z.set_editor_property("g", False)
    norm_z.set_editor_property("b", True)
    norm_z.set_editor_property("a", False)
    unreal.MaterialEditingLibrary.connect_material_expressions(vnorm, "", norm_z, "")

    cliff_start = _scalar_param(mat, "CliffSlopeStartZ", 0.84, -680, 1340, "SlopeCliff")
    cliff_range = _scalar_param(mat, "CliffSlopeRangeZ", 0.22, -680, 1440, "SlopeCliff")
    cliff_alpha = _saturate(mat, _div(mat, _sub(mat, cliff_start, norm_z, -440, 1260), cliff_range, -240, 1320), -60, 1320)

    cliff_dark = _vector_param(mat, "CliffRock_Dark", 0.13, 0.13, 0.14, 1.0, -680, 1560, "SlopeCliff")
    cliff_light = _vector_param(mat, "CliffRock_Light", 0.30, 0.29, 0.27, 1.0, -680, 1700, "SlopeCliff")
    cliff_col = _lerp(mat, cliff_dark, cliff_light, detail_mask, -360, 1620)
    cliff_rough = _scalar_param(mat, "CliffRock_Roughness", 0.78, -360, 1780, "SlopeCliff")

    albedo_with_cliff = _lerp(mat, biome_albedo, cliff_col, cliff_alpha, 280, -240)
    rough_with_cliff = _lerp(mat, biome_roughness, cliff_rough, cliff_alpha, 280, 360)

    # -------------------------------------------------------------------------
    # 5. Riverbed & Marsh Wetness / Darkening Near WaterTableZCm (-220 cm)
    # -------------------------------------------------------------------------
    world_z = _create_expr(mat, unreal.MaterialExpressionComponentMask, -680, 1980)
    world_z.set_editor_property("r", False)
    world_z.set_editor_property("g", False)
    world_z.set_editor_property("b", True)
    world_z.set_editor_property("a", False)
    unreal.MaterialEditingLibrary.connect_material_expressions(world_pos, "", world_z, "")

    water_z = _scalar_param(mat, "WaterTableZCm", -220.0, -680, 2100, "RiverWetness")
    wet_band = _scalar_param(mat, "WetTransitionCm", 160.0, -680, 2200, "RiverWetness")
    wet_mask = _one_minus(
        mat,
        _saturate(mat, _div(mat, _sub(mat, world_z, water_z, -420, 2020), wet_band, -220, 2060), -40, 2060),
        140,
        2060,
    )

    wet_darken = _scalar_param(mat, "WetDarkenFactor", 0.42, 140, 2180, "RiverWetness")
    wet_rough = _scalar_param(mat, "WetRoughness", 0.14, 140, 2280, "RiverWetness")

    darken_mult = _lerp(mat, _const(mat, 1.0, 140, 1940), wet_darken, wet_mask, 360, 2020)
    final_albedo = _mul(mat, albedo_with_cliff, darken_mult, 560, -180)
    final_roughness = _lerp(mat, rough_with_cliff, wet_rough, wet_mask, 560, 380)

    # Connect final outputs
    unreal.MaterialEditingLibrary.connect_material_property(final_albedo, "", unreal.MaterialProperty.MP_BASE_COLOR)
    unreal.MaterialEditingLibrary.connect_material_property(final_roughness, "", unreal.MaterialProperty.MP_ROUGHNESS)
    unreal.MaterialEditingLibrary.connect_material_property(
        _const(mat, 0.0, 560, 120), "", unreal.MaterialProperty.MP_METALLIC
    )
    unreal.MaterialEditingLibrary.connect_material_property(
        _const(mat, 0.35, 560, 240), "", unreal.MaterialProperty.MP_SPECULAR
    )

    unreal.MaterialEditingLibrary.layout_material_expressions(mat)
    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    unreal.log(f"[Cornucopia] Authored {MATERIALS_PACKAGE_PATH}/{TERRAIN_MATERIAL_NAME}")
    return mat


def main() -> None:
    build_hazard_emissive_material()
    build_arena_terrain_master_material()
    unreal.log("[Cornucopia] [M4.01] build_terrain_material.py completed successfully.")


if __name__ == "__main__":
    main()
