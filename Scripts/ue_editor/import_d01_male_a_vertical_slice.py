"""
UE 5.9 Editor Python Helper — Dedicated Guarded 8-Slot Vertical-Slice Importer for D01_Male_A ONLY.

Run headless:
    UnrealEditor-Cmd.exe Cornucopia.uproject -run=pythonscript -script=Scripts/ue_editor/import_d01_male_a_vertical_slice.py -unattended -nop4 -nosplash -NullRHI

Imports ONLY Content/External/BlenderCharacters/SKM_Tribute_D01_Male_A_PathB1_CleanHead.fbx
into /Game/Cornucopia/Character/Tributes/SKM_Tribute_D01_Male_A, binds TutorialTPP_Skeleton +
TutorialTPP_PhysicsAsset, imports all Path B3 2K/1K textures with exact sRGB/compression settings,
and builds/binds all 8 dedicated UE 5.9 materials:
  Slot 0: MI_Tribute_D01_Male_A       (M_TributeBakedPBR: BaseColor + DirectX Normal + ORM)
  Slot 1: MI_Tribute_D01_HeadSkin     (M_TributeHeadSkin: Subsurface + BaseColor + Normal + ORM)
  Slot 2: MI_Tribute_D01_Scalp        (M_TributeBakedPBR: golden-blonde matched root scalp)
  Slot 3: MI_Tribute_D01_HairCards    (M_TributeHairCards: Masked Two-Sided + dual-lobe specular)
  Slot 4: MI_Tribute_D01_EyeSclera    (M_TributeEyeOpaque: glossy wet sclera + caruncle)
  Slot 5: MI_Tribute_D01_EyeIris      (M_TributeEyeOpaque: radial fibrous blue-grey iris)
  Slot 6: MI_Tribute_D01_EyeCornea    (M_TributeEyeCornea: Translucent wet clearcoat meniscus)
  Slot 7: MI_Tribute_D01_LashesBrows  (M_TributeLashesBrows: Masked Two-Sided lashes/brows)

Does NOT touch any other tribute mesh (D01_Male_B .. D12_Female_B).
"""

import os
import sys
import unreal

_SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if _SCRIPT_DIR not in sys.path:
    sys.path.insert(0, _SCRIPT_DIR)

import restore_tribute_pbr_materials as pbr_helper

CHAR_DIR = "/Game/Cornucopia/Character"
TRIBUTES_DIR = f"{CHAR_DIR}/Tributes"
TEXTURES_DIR = f"{TRIBUTES_DIR}/Textures"
MATERIALS_DIR = f"{TRIBUTES_DIR}/Materials"
SKEL_PATH = f"{CHAR_DIR}/TutorialTPP_Skeleton"
PHYS_PATH = f"{CHAR_DIR}/TutorialTPP_PhysicsAsset"


def _ensure_dir(pkg_path: str) -> None:
    if not unreal.EditorAssetLibrary.does_directory_exist(pkg_path):
        unreal.EditorAssetLibrary.make_directory(pkg_path)


def _import_tex(png_path: str, asset_name: str, kind: str) -> unreal.Texture2D:
    if not os.path.isfile(png_path):
        raise RuntimeError(f"Missing required D01_Male_A texture: {png_path}")
    return pbr_helper.import_texture_png(png_path, asset_name, tex_kind=kind)


def _create_or_reset_mat(mat_name: str, folder: str = CHAR_DIR) -> unreal.Material:
    mel = unreal.MaterialEditingLibrary
    pkg = f"{folder}/{mat_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(pkg):
        mat = unreal.EditorAssetLibrary.load_asset(pkg)
        mel.delete_all_material_expressions(mat)
    else:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            mat_name, folder, unreal.Material, unreal.MaterialFactoryNew()
        )
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_SURFACE)
    mat.set_editor_property("used_with_skeletal_mesh", True)
    return mat


def _ensure_skin_master(def_bc, def_nrm, def_orm, def_thick) -> unreal.Material:
    mel = unreal.MaterialEditingLibrary
    mat = _create_or_reset_mat("M_TributeHeadSkin")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_SUBSURFACE)

    t_bc = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -560, -240)
    t_bc.set_editor_property("parameter_name", "BaseColorTex")
    t_bc.set_editor_property("texture", def_bc)
    t_bc.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    skin_tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -560, -140)
    skin_tint.set_editor_property("parameter_name", "SkinTint")
    skin_tint.set_editor_property("default_value", unreal.LinearColor(0.80, 0.75, 0.72, 1.0))
    mul_bc = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -280, -200)
    mel.connect_material_expressions(t_bc, "RGB", mul_bc, "A")
    mel.connect_material_expressions(skin_tint, "", mul_bc, "B")
    mel.connect_material_property(mul_bc, "", unreal.MaterialProperty.MP_BASE_COLOR)

    sss_col = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -560, -40)
    sss_col.set_editor_property("parameter_name", "SubsurfaceColor")
    sss_col.set_editor_property("default_value", unreal.LinearColor(0.58, 0.24, 0.18, 1.0))
    mel.connect_material_property(sss_col, "", unreal.MaterialProperty.MP_SUBSURFACE_COLOR)

    t_thick = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -560, 60)
    t_thick.set_editor_property("parameter_name", "ThicknessTex")
    t_thick.set_editor_property("texture", def_thick)
    t_thick.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    # ThicknessTex is a thin_mask (bright=thin tissue like ears/nose, dark=thick bone).
    # Under MSM_SUBSURFACE, lower MP_OPACITY = MORE scatter, higher = LESS scatter -> invert via 1 - x.
    one_minus = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -380, 60)
    mel.connect_material_expressions(t_thick, "R", one_minus, "")
    min_opac = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -380, 140)
    min_opac.set_editor_property("parameter_name", "MinSubsurfaceOpacity")
    min_opac.set_editor_property("default_value", 0.30)
    max_opac = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -380, 220)
    max_opac.set_editor_property("parameter_name", "MaxSubsurfaceOpacity")
    max_opac.set_editor_property("default_value", 0.95)
    lerp_opac = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -180, 80)
    mel.connect_material_expressions(min_opac, "", lerp_opac, "A")
    mel.connect_material_expressions(max_opac, "", lerp_opac, "B")
    mel.connect_material_expressions(one_minus, "", lerp_opac, "Alpha")
    mel.connect_material_property(lerp_opac, "", unreal.MaterialProperty.MP_OPACITY)

    t_orm = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -560, 220)
    t_orm.set_editor_property("parameter_name", "ORMTex")
    t_orm.set_editor_property("texture", def_orm)
    t_orm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    mel.connect_material_property(t_orm, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    mel.connect_material_property(t_orm, "G", unreal.MaterialProperty.MP_ROUGHNESS)

    spec_c = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -260, 120)
    spec_c.set_editor_property("r", 0.28)
    mel.connect_material_property(spec_c, "", unreal.MaterialProperty.MP_SPECULAR)

    t_nrm = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -560, 420)
    t_nrm.set_editor_property("parameter_name", "NormalTex")
    t_nrm.set_editor_property("texture", def_nrm)
    t_nrm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    mel.connect_material_property(t_nrm, "RGB", unreal.MaterialProperty.MP_NORMAL)

    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    return mat


def _ensure_hair_master(def_bc, def_nrm, def_orm, def_alpha, def_flow) -> unreal.Material:
    mel = unreal.MaterialEditingLibrary
    mat = _create_or_reset_mat("M_TributeHairCards")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("opacity_mask_clip_value", 0.30)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    t_bc = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -560, -240)
    t_bc.set_editor_property("parameter_name", "BaseColorTex")
    t_bc.set_editor_property("texture", def_bc)
    t_bc.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    skin_tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -560, -140)
    skin_tint.set_editor_property("parameter_name", "SkinTint")
    skin_tint.set_editor_property("default_value", unreal.LinearColor(0.80, 0.75, 0.72, 1.0))
    mul_bc = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -280, -200)
    mel.connect_material_expressions(t_bc, "RGB", mul_bc, "A")
    mel.connect_material_expressions(skin_tint, "", mul_bc, "B")
    mel.connect_material_property(mul_bc, "", unreal.MaterialProperty.MP_BASE_COLOR)

    t_orm = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -560, 0)
    t_orm.set_editor_property("parameter_name", "ORMTex")
    t_orm.set_editor_property("texture", def_orm)
    t_orm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    # Lift HairCards AO floor [0.65..1.0] & add subtle 0.06 BaseColor ambient fill to prevent pitch-black card crevices
    ao_min = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -380, -40)
    ao_min.set_editor_property("r", 0.65)
    ao_max = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -380, 10)
    ao_max.set_editor_property("r", 1.0)
    ao_lerp = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -220, -20)
    mel.connect_material_expressions(ao_min, "", ao_lerp, "A")
    mel.connect_material_expressions(ao_max, "", ao_lerp, "B")
    mel.connect_material_expressions(t_orm, "R", ao_lerp, "Alpha")
    mel.connect_material_property(ao_lerp, "", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    mel.connect_material_property(t_orm, "G", unreal.MaterialProperty.MP_ROUGHNESS)

    em_scale = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -380, -140)
    em_scale.set_editor_property("r", 0.06)
    em_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -220, -160)
    mel.connect_material_expressions(t_bc, "RGB", em_mul, "A")
    mel.connect_material_expressions(em_scale, "", em_mul, "B")
    mel.connect_material_property(em_mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    t_flow = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -560, 120)
    t_flow.set_editor_property("parameter_name", "FlowTex")
    t_flow.set_editor_property("texture", def_flow)
    t_flow.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    # FlowTex is an RGB tangent-space direction map [0,1] -> unpack (RGB * 2 - 1), normalize -> MP_TANGENT.
    c_two = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -420, 180)
    c_two.set_editor_property("r", 2.0)
    mul_flow = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, 120)
    mel.connect_material_expressions(t_flow, "RGB", mul_flow, "A")
    mel.connect_material_expressions(c_two, "", mul_flow, "B")
    c_one = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 200)
    c_one.set_editor_property("r", 1.0)
    sub_flow = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -180, 120)
    mel.connect_material_expressions(mul_flow, "", sub_flow, "A")
    mel.connect_material_expressions(c_one, "", sub_flow, "B")
    nrm_flow = mel.create_material_expression(mat, unreal.MaterialExpressionNormalize, -60, 120)
    mel.connect_material_expressions(sub_flow, "", nrm_flow, "")
    mel.connect_material_property(nrm_flow, "", unreal.MaterialProperty.MP_TANGENT)

    aniso = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -260, 20)
    aniso.set_editor_property("parameter_name", "Anisotropy")
    aniso.set_editor_property("default_value", 0.65)
    mel.connect_material_property(aniso, "", unreal.MaterialProperty.MP_ANISOTROPY)

    spec_c = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -260, 60)
    spec_c.set_editor_property("r", 0.58)
    mel.connect_material_property(spec_c, "", unreal.MaterialProperty.MP_SPECULAR)

    t_nrm = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -560, 260)
    t_nrm.set_editor_property("parameter_name", "NormalTex")
    t_nrm.set_editor_property("texture", def_nrm)
    t_nrm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    mel.connect_material_property(t_nrm, "RGB", unreal.MaterialProperty.MP_NORMAL)

    t_al = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -560, 460)
    t_al.set_editor_property("parameter_name", "AlphaTex")
    t_al.set_editor_property("texture", def_alpha)
    t_al.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    mel.connect_material_property(t_al, "R", unreal.MaterialProperty.MP_OPACITY_MASK)

    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    return mat


def _ensure_eye_opaque_master(def_bc) -> unreal.Material:
    mel = unreal.MaterialEditingLibrary
    mat = _create_or_reset_mat("M_TributeEyeOpaque")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    t_bc = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -480, -160)
    t_bc.set_editor_property("parameter_name", "BaseColorTex")
    t_bc.set_editor_property("texture", def_bc)
    t_bc.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    mel.connect_material_property(t_bc, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)

    rgh = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -480, 60)
    rgh.set_editor_property("parameter_name", "Roughness")
    rgh.set_editor_property("default_value", 0.06)
    mel.connect_material_property(rgh, "", unreal.MaterialProperty.MP_ROUGHNESS)

    spec = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -480, 180)
    spec.set_editor_property("parameter_name", "Specular")
    spec.set_editor_property("default_value", 0.65)
    mel.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR)

    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    return mat


def _ensure_cornea_master() -> unreal.Material:
    mel = unreal.MaterialEditingLibrary
    mat = _create_or_reset_mat("M_TributeEyeCornea")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    try:
        mat.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE)
    except Exception:
        pass

    bc = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -420, -120)
    bc.set_editor_property("constant", unreal.LinearColor(0.0, 0.0, 0.0, 1.0))
    mel.connect_material_property(bc, "", unreal.MaterialProperty.MP_BASE_COLOR)

    rgh = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -420, 40)
    rgh.set_editor_property("r", 0.02)
    mel.connect_material_property(rgh, "", unreal.MaterialProperty.MP_ROUGHNESS)

    spec = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -420, 140)
    spec.set_editor_property("r", 0.95)
    mel.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR)

    # Fresnel-only specular shell: near-zero center opacity (0.02) so iris & pupil read crystal-clear under 9.5 sun
    fresnel = mel.create_material_expression(mat, unreal.MaterialExpressionFresnel, -420, 240)
    fresnel.set_editor_property("exponent", 4.0)
    fresnel.set_editor_property("base_reflect_fraction", 0.02)
    op_min = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -420, 340)
    op_min.set_editor_property("r", 0.02)
    op_max = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -420, 410)
    op_max.set_editor_property("r", 0.22)
    op_lerp = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -200, 260)
    mel.connect_material_expressions(op_min, "", op_lerp, "A")
    mel.connect_material_expressions(op_max, "", op_lerp, "B")
    mel.connect_material_expressions(fresnel, "", op_lerp, "Alpha")
    mel.connect_material_property(op_lerp, "", unreal.MaterialProperty.MP_OPACITY)

    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    return mat


def _ensure_lashes_master(def_bc, def_alpha) -> unreal.Material:
    mel = unreal.MaterialEditingLibrary
    mat = _create_or_reset_mat("M_TributeLashesBrows")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("opacity_mask_clip_value", 0.22)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    t_bc = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -480, -160)
    t_bc.set_editor_property("parameter_name", "BaseColorTex")
    t_bc.set_editor_property("texture", def_bc)
    t_bc.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    mel.connect_material_property(t_bc, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)

    rgh = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -480, 60)
    rgh.set_editor_property("r", 0.65)
    mel.connect_material_property(rgh, "", unreal.MaterialProperty.MP_ROUGHNESS)

    t_al = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -480, 180)
    t_al.set_editor_property("parameter_name", "AlphaTex")
    t_al.set_editor_property("texture", def_alpha)
    t_al.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    mel.connect_material_property(t_al, "R", unreal.MaterialProperty.MP_OPACITY_MASK)

    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    return mat


def _make_mi(mi_name: str, parent_mat: unreal.Material, tex_params: dict, scalar_params: dict = None):
    mel = unreal.MaterialEditingLibrary
    pkg = f"{MATERIALS_DIR}/{mi_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(pkg):
        mi = unreal.EditorAssetLibrary.load_asset(pkg)
    else:
        mi = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            mi_name, MATERIALS_DIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew()
        )
    mel.set_material_instance_parent(mi, parent_mat)
    for k, v in (tex_params or {}).items():
        if v is not None:
            mel.set_material_instance_texture_parameter_value(mi, k, v)
    for k, v in (scalar_params or {}).items():
        mel.set_material_instance_scalar_parameter_value(mi, k, float(v))
    mel.update_material_instance(mi)
    unreal.EditorAssetLibrary.save_loaded_asset(mi, only_if_is_dirty=False)
    return mi


def import_d01_male_a_vertical_slice() -> None:
    proj_dir = os.path.abspath(unreal.Paths.project_dir())
    ext_dir = os.path.join(proj_dir, "Content", "External", "BlenderCharacters")
    tex_dir = os.path.join(ext_dir, "Textures")
    fbx_path = os.path.join(ext_dir, "SKM_Tribute_D01_Male_A_PathB1_CleanHead.fbx")
    if not os.path.isfile(fbx_path):
        raise RuntimeError(f"Missing D01_Male_A FBX: {fbx_path}")

    _ensure_dir(TRIBUTES_DIR)
    _ensure_dir(TEXTURES_DIR)
    _ensure_dir(MATERIALS_DIR)

    skeleton = unreal.EditorAssetLibrary.load_asset(SKEL_PATH)
    physics_asset = unreal.EditorAssetLibrary.load_asset(PHYS_PATH)
    if skeleton is None or physics_asset is None:
        raise RuntimeError("Missing TutorialTPP_Skeleton or TutorialTPP_PhysicsAsset")

    # 1. Import all D01_Male_A Path B3 textures with exact sRGB/compression settings
    t_body_bc = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_BaseColor.png"), "T_Tribute_D01_Male_A_BaseColor", "basecolor")
    t_body_nrm = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_Normal.png"), "T_Tribute_D01_Male_A_Normal", "normal")
    t_body_orm = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_ORM.png"), "T_Tribute_D01_Male_A_ORM", "orm")

    t_skin_bc = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_HeadSkin_BaseColor.png"), "T_Tribute_D01_Male_A_HeadSkin_BaseColor", "basecolor")
    t_skin_nrm = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_HeadSkin_Normal.png"), "T_Tribute_D01_Male_A_HeadSkin_Normal", "normal")
    t_skin_orm = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_HeadSkin_ORM.png"), "T_Tribute_D01_Male_A_HeadSkin_ORM", "orm")
    t_skin_thick = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_HeadSkin_Thickness.png"), "T_Tribute_D01_Male_A_HeadSkin_Thickness", "orm")

    t_scalp_bc = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_Scalp_BaseColor.png"), "T_Tribute_D01_Male_A_Scalp_BaseColor", "basecolor")
    t_scalp_nrm = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_Scalp_Normal.png"), "T_Tribute_D01_Male_A_Scalp_Normal", "normal")

    t_hc_bc = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_HairCards_BaseColor.png"), "T_Tribute_D01_Male_A_HairCards_BaseColor", "basecolor")
    t_hc_nrm = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_HairCards_Normal.png"), "T_Tribute_D01_Male_A_HairCards_Normal", "normal")
    t_hc_orm = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_HairCards_ORM.png"), "T_Tribute_D01_Male_A_HairCards_ORM", "orm")
    t_hc_al = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_HairCards_Alpha.png"), "T_Tribute_D01_Male_A_HairCards_Alpha", "orm")
    t_hc_flow = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_HairCards_Flow.png"), "T_Tribute_D01_Male_A_HairCards_Flow", "orm")

    t_scl_bc = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_EyeSclera_BaseColor.png"), "T_Tribute_D01_Male_A_EyeSclera_BaseColor", "basecolor")
    t_iris_bc = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_EyeIris_BaseColor.png"), "T_Tribute_D01_Male_A_EyeIris_BaseColor", "basecolor")
    t_lb_bc = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_LashesBrows_BaseColor.png"), "T_Tribute_D01_Male_A_LashesBrows_BaseColor", "basecolor")
    t_lb_al = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_LashesBrows_Alpha.png"), "T_Tribute_D01_Male_A_LashesBrows_Alpha", "orm")

    # 2. Ensure dedicated master materials & 8 Material Instances
    m_baked = pbr_helper.ensure_baked_master_material(default_nrm_tex=t_body_nrm, default_orm_tex=t_body_orm)
    m_skin = _ensure_skin_master(t_skin_bc, t_skin_nrm, t_skin_orm, t_skin_thick)
    m_hair = _ensure_hair_master(t_hc_bc, t_hc_nrm, t_hc_orm, t_hc_al, t_hc_flow)
    m_eye_op = _ensure_eye_opaque_master(t_scl_bc)
    m_cornea = _ensure_cornea_master()
    m_lashes = _ensure_lashes_master(t_lb_bc, t_lb_al)

    mi_body = pbr_helper.ensure_baked_material_instance("MI_Tribute_D01_Male_A", m_baked, t_body_bc, t_body_nrm, t_body_orm)
    mi_skin = _make_mi("MI_Tribute_D01_HeadSkin", m_skin, {"BaseColorTex": t_skin_bc, "NormalTex": t_skin_nrm, "ORMTex": t_skin_orm, "ThicknessTex": t_skin_thick})
    mi_scalp = pbr_helper.ensure_baked_material_instance("MI_Tribute_D01_Scalp", m_baked, t_scalp_bc, t_scalp_nrm, t_skin_orm)
    mi_hc = _make_mi("MI_Tribute_D01_HairCards", m_hair, {"BaseColorTex": t_hc_bc, "NormalTex": t_hc_nrm, "ORMTex": t_hc_orm, "AlphaTex": t_hc_al, "FlowTex": t_hc_flow})
    mi_sclera = _make_mi("MI_Tribute_D01_EyeSclera", m_eye_op, {"BaseColorTex": t_scl_bc}, {"Roughness": 0.05, "Specular": 0.65})
    mi_iris = _make_mi("MI_Tribute_D01_EyeIris", m_eye_op, {"BaseColorTex": t_iris_bc}, {"Roughness": 0.08, "Specular": 0.55})
    mi_cornea = _make_mi("MI_Tribute_D01_EyeCornea", m_cornea, {})
    mi_lashes = _make_mi("MI_Tribute_D01_LashesBrows", m_lashes, {"BaseColorTex": t_lb_bc, "AlphaTex": t_lb_al})

    slot_map = {
        unreal.Name("MI_Tribute_D01_Male_A"): mi_body,
        unreal.Name("MI_Tribute_D01_HeadSkin"): mi_skin,
        unreal.Name("MI_Tribute_D01_Scalp"): mi_scalp,
        unreal.Name("MI_Tribute_D01_HairCards"): mi_hc,
        unreal.Name("MI_Tribute_D01_EyeSclera"): mi_sclera,
        unreal.Name("MI_Tribute_D01_EyeIris"): mi_iris,
        unreal.Name("MI_Tribute_D01_EyeCornea"): mi_cornea,
        unreal.Name("MI_Tribute_D01_LashesBrows"): mi_lashes,
    }

    # 3. Import ONLY SKM_Tribute_D01_Male_A_PathB1_CleanHead.fbx -> /Game/Cornucopia/Character/Tributes/SKM_Tribute_D01_Male_A
    opts = unreal.FbxImportUI()
    opts.set_editor_property("automated_import_should_detect_type", False)
    opts.set_editor_property("mesh_type_to_import", unreal.FBXImportType.FBXIT_SKELETAL_MESH)
    opts.set_editor_property("import_mesh", True)
    opts.set_editor_property("import_as_skeletal", True)
    opts.set_editor_property("import_animations", False)
    opts.set_editor_property("import_materials", False)
    opts.set_editor_property("import_textures", False)
    opts.set_editor_property("create_physics_asset", False)
    opts.set_editor_property("skeleton", skeleton)
    skm_data = opts.skeletal_mesh_import_data
    skm_data.set_editor_property("import_morph_targets", True)
    skm_data.set_editor_property("update_skeleton_reference_pose", False)
    skm_data.set_editor_property("use_t0_as_ref_pose", True)
    skm_data.set_editor_property("preserve_smoothing_groups", True)
    skm_data.set_editor_property("import_meshes_in_bone_hierarchy", True)

    task = unreal.AssetImportTask()
    task.set_editor_property("filename", fbx_path)
    task.set_editor_property("destination_path", TRIBUTES_DIR)
    task.set_editor_property("destination_name", "SKM_Tribute_D01_Male_A")
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("replace_existing_settings", True)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", False)
    task.set_editor_property("options", opts)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

    dst_pkg = f"{TRIBUTES_DIR}/SKM_Tribute_D01_Male_A"
    skm = unreal.EditorAssetLibrary.load_asset(dst_pkg)
    if skm is None or not isinstance(skm, unreal.SkeletalMesh):
        raise RuntimeError(f"Failed to import D01_Male_A SkeletalMesh -> {dst_pkg}")

    ok = unreal.TributeCharacter.editor_bind_imported_tribute_mesh(skm, skeleton, physics_asset, slot_map, mi_body)
    if not ok:
        raise RuntimeError("editor_bind_imported_tribute_mesh failed for SKM_Tribute_D01_Male_A")

    # Normalize Blender's duplicate suffix (MI_Tribute_D01_Male_A_001 -> MI_Tribute_D01_Male_A) so
    # Cornucopia.Arsenal.Tribute48MeshesHydrate finds the exact canonical Slot 0 name.
    mats = list(skm.get_editor_property("materials"))
    if mats and str(mats[0].get_editor_property("material_slot_name")).startswith("MI_Tribute_D01_Male_A"):
        mats[0].set_editor_property("material_slot_name", unreal.Name("MI_Tribute_D01_Male_A"))
        skm.set_editor_property("materials", mats)

    # Save TutorialTPP_Skeleton cleanly if weapon_l/weapon_r bone sync marked it dirty (zero Load Errors)
    unreal.EditorAssetLibrary.save_loaded_asset(skeleton, only_if_is_dirty=True)
    unreal.EditorAssetLibrary.save_loaded_asset(skm, only_if_is_dirty=False)
    mats = list(skm.get_editor_property("materials"))
    unreal.log(f"[ImportD01VerticalSlice] Bound {len(mats)} material slots on {dst_pkg}:")
    for idx, sm in enumerate(mats):
        mi_ref = sm.get_editor_property("material_interface")
        unreal.log(f"  Slot {idx}: {sm.get_editor_property('material_slot_name')} -> {mi_ref.get_path_name() if mi_ref else 'NONE'}")

    # Audit morph targets, texture compression, and .fbm directory hygiene
    for label, tex in (("ThicknessTex", t_skin_thick), ("FlowTex", t_hc_flow)):
        comp = tex.get_editor_property("compression_settings")
        srgb = tex.get_editor_property("srgb")
        unreal.log(f"[ImportD01VerticalSlice] {label}: compression={comp} srgb={srgb}")
    fbm_dir = os.path.join(ext_dir, "SKM_Tribute_D01_Male_A_PathB1_CleanHead.fbm")
    if os.path.isdir(fbm_dir):
        fbm_entries = os.listdir(fbm_dir)
        unreal.log(f"[ImportD01VerticalSlice] FBM dir {fbm_dir}: {len(fbm_entries)} entries ({fbm_entries})")
    else:
        unreal.log(f"[ImportD01VerticalSlice] FBM dir absent (clean): {fbm_dir}")

    morphs = [m.get_name() for m in skm.get_editor_property("morph_targets")]
    unreal.log(f"[ImportD01VerticalSlice] MorphTargets ({len(morphs)}): {morphs}")
    if "Corr_ShoulderR_Draw" not in morphs:
        raise RuntimeError("Missing Corr_ShoulderR_Draw morph target after UE 5.9 import!")

    unreal.log("[ImportD01VerticalSlice] SUCCESS: D01_Male_A imported with 8 dedicated PBR/SSS/Hair/Eye slots.")


if __name__ == "__main__":
    import_d01_male_a_vertical_slice()
