"""
UE 5.9 Editor Python Helper — Full Hyper-Real 2K PBR Material Pipeline for D01-D04 AI-3D Tributes.

Run headless (~10 seconds, no FBX reimport needed):
    UnrealEditor-Cmd.exe Cornucopia.uproject -run=pythonscript -script=Scripts/ue_editor/restore_tribute_pbr_materials.py -unattended -nop4 -nosplash -NullRHI

Creates/upgrades:
  - /Game/Cornucopia/Character/M_TributeBakedPBR
      * BaseColorTex (sRGB) * TintColor -> Base Color
      * NormalTex (TC_Normalmap, DirectX tangent-space) -> Normal
      * ORMTex (TC_Masks, linear):
          - R -> Ambient Occlusion
          - G * RoughnessScale -> Roughness (clamped 0.08..0.98)
          - B * MetallicScale  -> Metallic  (clamped 0.00..1.00)
      * Specular = 0.50, used_with_skeletal_mesh = True
  - /Game/Cornucopia/Character/Tributes/Textures/T_Tribute_D0X_*_{BaseColor,Normal,ORM}
  - /Game/Cornucopia/Character/Tributes/Materials/MI_Tribute_D0X_* (parent = M_TributeBakedPBR)
And binds each MI_Tribute_D0X_* directly onto slot 0 of /Game/Cornucopia/Character/Tributes/SKM_Tribute_D0X_*.
Also verifies D05-D12 still have their 5-slot Mat_* materials intact.
"""

import os
import unreal

CHAR_DIR = "/Game/Cornucopia/Character"
TRIBUTES_DIR = f"{CHAR_DIR}/Tributes"
TEXTURES_DIR = f"{TRIBUTES_DIR}/Textures"
MATERIALS_DIR = f"{TRIBUTES_DIR}/Materials"
BAKED_MASTER_NAME = "M_TributeBakedPBR"
BAKED_MASTER_PATH = f"{CHAR_DIR}/{BAKED_MASTER_NAME}"

REQUIRED_D05_SLOTS = ("Mat_Skin", "Mat_Hair", "Mat_Shirt", "Mat_PantsBoots", "Mat_Trim")
DISTRICTS_AI3D = (1, 2, 3, 4)
VARIANTS = ("Male_A", "Male_B", "Female_A", "Female_B")


def _ensure_dir(package_path: str) -> None:
    if not unreal.EditorAssetLibrary.does_directory_exist(package_path):
        unreal.EditorAssetLibrary.make_directory(package_path)


def ensure_baked_master_material(default_nrm_tex=None, default_orm_tex=None) -> unreal.Material:
    """Create or rebuild M_TributeBakedPBR with full 3-map PBR graph (BaseColor + Normal + ORM)."""
    mel = unreal.MaterialEditingLibrary
    if unreal.EditorAssetLibrary.does_asset_exist(BAKED_MASTER_PATH):
        mat = unreal.EditorAssetLibrary.load_asset(BAKED_MASTER_PATH)
        if not isinstance(mat, unreal.Material):
            raise RuntimeError(f"Asset at {BAKED_MASTER_PATH} is not a Material")
        mel.delete_all_material_expressions(mat)
    else:
        asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
        mat = asset_tools.create_asset(BAKED_MASTER_NAME, CHAR_DIR, unreal.Material, unreal.MaterialFactoryNew())

    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_SURFACE)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("used_with_skeletal_mesh", True)

    white_tex = unreal.EditorAssetLibrary.load_asset("/Engine/EngineResources/WhiteSquareTexture")

    # --- Base Color: BaseColorTex * TintColor ---
    tex_base = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -620, -240)
    tex_base.set_editor_property("parameter_name", "BaseColorTex")
    tex_base.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    if white_tex is not None:
        tex_base.set_editor_property("texture", white_tex)

    tint_param = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -620, -20)
    tint_param.set_editor_property("parameter_name", "TintColor")
    tint_param.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))

    mul_base = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -280, -140)
    mel.connect_material_expressions(tex_base, "RGB", mul_base, "A")
    mel.connect_material_expressions(tint_param, "", mul_base, "B")
    mel.connect_material_property(mul_base, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # --- Packed ORM Map: R=AO, G=Roughness, B=Metallic ---
    tex_orm = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -620, 220)
    tex_orm.set_editor_property("parameter_name", "ORMTex")
    if default_orm_tex is not None:
        tex_orm.set_editor_property("texture", default_orm_tex)
    elif white_tex is not None:
        tex_orm.set_editor_property("texture", white_tex)
    tex_orm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)

    # Metallic: ORM.B * MetallicScale -> Clamp(0..1)
    met_scale = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -620, 480)
    met_scale.set_editor_property("parameter_name", "MetallicScale")
    met_scale.set_editor_property("default_value", 1.0)

    mul_met = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -320, 340)
    mel.connect_material_expressions(tex_orm, "B", mul_met, "A")
    mel.connect_material_expressions(met_scale, "", mul_met, "B")

    clamp_met = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -140, 340)
    clamp_met.set_editor_property("min_default", 0.0)
    clamp_met.set_editor_property("max_default", 1.0)
    mel.connect_material_expressions(mul_met, "", clamp_met, "")
    mel.connect_material_property(clamp_met, "", unreal.MaterialProperty.MP_METALLIC)

    # Roughness: ORM.G * RoughnessScale -> Clamp(0.08..0.98)
    rgh_scale = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -620, 580)
    rgh_scale.set_editor_property("parameter_name", "RoughnessScale")
    rgh_scale.set_editor_property("default_value", 1.0)

    mul_rgh = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -320, 480)
    mel.connect_material_expressions(tex_orm, "G", mul_rgh, "A")
    mel.connect_material_expressions(rgh_scale, "", mul_rgh, "B")

    clamp_rgh = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -140, 480)
    clamp_rgh.set_editor_property("min_default", 0.08)
    clamp_rgh.set_editor_property("max_default", 0.98)
    mel.connect_material_expressions(mul_rgh, "", clamp_rgh, "")
    mel.connect_material_property(clamp_rgh, "", unreal.MaterialProperty.MP_ROUGHNESS)

    # Ambient Occlusion: lift floor [0.45..1.0] so shadowed dark fabric folds never crush to #000000
    ao_min = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -320, 180)
    ao_min.set_editor_property("r", 0.45)
    ao_max = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -320, 240)
    ao_max.set_editor_property("r", 1.0)
    ao_lerp = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -140, 200)
    mel.connect_material_expressions(ao_min, "", ao_lerp, "A")
    mel.connect_material_expressions(ao_max, "", ao_lerp, "B")
    mel.connect_material_expressions(tex_orm, "R", ao_lerp, "Alpha")
    mel.connect_material_property(ao_lerp, "", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    # Subtle 0.04 BaseColor ambient floor prevents pure #000000 grazing shadow crush on dark charcoal sleeves
    em_c = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -280, -40)
    em_c.set_editor_property("r", 0.04)
    em_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -140, -60)
    mel.connect_material_expressions(mul_base, "", em_mul, "A")
    mel.connect_material_expressions(em_c, "", em_mul, "B")
    mel.connect_material_property(em_mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    # Specular: crisp PBR default 0.50
    spec_const = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -180, 120)
    spec_const.set_editor_property("r", 0.50)
    mel.connect_material_property(spec_const, "", unreal.MaterialProperty.MP_SPECULAR)

    # --- Tangent-Space DirectX Normal Map ---
    tex_nrm = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -620, 720)
    tex_nrm.set_editor_property("parameter_name", "NormalTex")
    if default_nrm_tex is not None:
        tex_nrm.set_editor_property("texture", default_nrm_tex)
    tex_nrm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    mel.connect_material_property(tex_nrm, "RGB", unreal.MaterialProperty.MP_NORMAL)

    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    unreal.log(f"[RestoreTributePBR] Upgraded {BAKED_MASTER_PATH} (BaseColor + Normal + ORM, used_with_skeletal_mesh=True)")
    return mat


def import_texture_png(png_abs_path: str, asset_name: str, tex_kind: str = "basecolor") -> unreal.Texture2D:
    dst_pkg = f"{TEXTURES_DIR}/{asset_name}"
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", png_abs_path)
    task.set_editor_property("destination_path", TEXTURES_DIR)
    task.set_editor_property("destination_name", asset_name)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", False)

    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    tex = unreal.EditorAssetLibrary.load_asset(dst_pkg)
    if tex is None or not isinstance(tex, unreal.Texture2D):
        raise RuntimeError(f"Failed to import texture: {png_abs_path} -> {dst_pkg}")

    if tex_kind == "normal":
        tex.set_editor_property("srgb", False)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
    elif tex_kind == "orm":
        tex.set_editor_property("srgb", False)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    else:
        tex.set_editor_property("srgb", True)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)

    unreal.EditorAssetLibrary.save_loaded_asset(tex, only_if_is_dirty=False)
    return tex


def ensure_baked_material_instance(
    mi_name: str,
    parent_mat: unreal.Material,
    base_color_tex: unreal.Texture2D,
    normal_tex: unreal.Texture2D,
    orm_tex: unreal.Texture2D,
) -> unreal.MaterialInstanceConstant:
    mi_pkg = f"{MATERIALS_DIR}/{mi_name}"
    mel = unreal.MaterialEditingLibrary
    if unreal.EditorAssetLibrary.does_asset_exist(mi_pkg):
        mi = unreal.EditorAssetLibrary.load_asset(mi_pkg)
    else:
        mi = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            mi_name, MATERIALS_DIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew()
        )
    if mi is None or not isinstance(mi, unreal.MaterialInstanceConstant):
        raise RuntimeError(f"Failed to create/load material instance: {mi_pkg}")

    mel.set_material_instance_parent(mi, parent_mat)
    mel.set_material_instance_texture_parameter_value(mi, "BaseColorTex", base_color_tex)
    if normal_tex is not None:
        mel.set_material_instance_texture_parameter_value(mi, "NormalTex", normal_tex)
    if orm_tex is not None:
        mel.set_material_instance_texture_parameter_value(mi, "ORMTex", orm_tex)
    mel.set_material_instance_vector_parameter_value(mi, "TintColor", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
    mel.set_material_instance_scalar_parameter_value(mi, "MetallicScale", 1.0)
    mel.set_material_instance_scalar_parameter_value(mi, "RoughnessScale", 1.0)
    mel.update_material_instance(mi)
    unreal.EditorAssetLibrary.save_loaded_asset(mi, only_if_is_dirty=False)
    return mi


def restore_all_tribute_pbr_materials() -> None:
    _ensure_dir(TEXTURES_DIR)
    _ensure_dir(MATERIALS_DIR)

    proj_dir = os.path.abspath(unreal.Paths.project_dir())
    ext_dir = os.path.join(proj_dir, "Content", "External", "BlenderCharacters")
    tex_dir = os.path.join(ext_dir, "Textures")

    # Pre-import default Normal & ORM textures so master material samplers match TC_Normalmap / TC_Masks
    def_nrm_png = os.path.join(tex_dir, "T_Tribute_D01_Male_A_Normal.png")
    def_orm_png = os.path.join(tex_dir, "T_Tribute_D01_Male_A_ORM.png")
    def_nrm_tex = import_texture_png(def_nrm_png, "T_Tribute_D01_Male_A_Normal", tex_kind="normal") if os.path.isfile(def_nrm_png) else None
    def_orm_tex = import_texture_png(def_orm_png, "T_Tribute_D01_Male_A_ORM", tex_kind="orm") if os.path.isfile(def_orm_png) else None

    master = ensure_baked_master_material(default_nrm_tex=def_nrm_tex, default_orm_tex=def_orm_tex)

    restored = 0
    for d in DISTRICTS_AI3D:
        for var in VARIANTS:
            skm_name = f"SKM_Tribute_D{d:02d}_{var}"
            mi_name = f"MI_Tribute_D{d:02d}_{var}"
            base_name = f"T_Tribute_D{d:02d}_{var}_BaseColor"
            nrm_name = f"T_Tribute_D{d:02d}_{var}_Normal"
            orm_name = f"T_Tribute_D{d:02d}_{var}_ORM"

            base_png = os.path.join(tex_dir, f"{base_name}.png")
            nrm_png = os.path.join(tex_dir, f"{nrm_name}.png")
            orm_png = os.path.join(tex_dir, f"{orm_name}.png")

            if not os.path.isfile(base_png):
                unreal.log_warning(f"[RestoreTributePBR] Missing baked BaseColor: {base_png}")
                continue

            base_tex = import_texture_png(base_png, base_name, tex_kind="basecolor")
            nrm_tex = import_texture_png(nrm_png, nrm_name, tex_kind="normal") if os.path.isfile(nrm_png) else None
            orm_tex = import_texture_png(orm_png, orm_name, tex_kind="orm") if os.path.isfile(orm_png) else None

            mi = ensure_baked_material_instance(mi_name, master, base_tex, nrm_tex, orm_tex)

            skm_pkg = f"{TRIBUTES_DIR}/{skm_name}"
            skm = unreal.EditorAssetLibrary.load_asset(skm_pkg)
            if skm is None or not isinstance(skm, unreal.SkeletalMesh):
                unreal.log_warning(f"[RestoreTributePBR] Missing skeletal mesh: {skm_pkg}")
                continue

            mats = list(skm.get_editor_property("materials"))
            if not mats:
                unreal.log_warning(f"[RestoreTributePBR] {skm_name} has 0 material slots!")
                continue
            # Guard multi-slot hero vertical-slice meshes (e.g. D01_Male_A 8-slot PBR/SSS/Hair/Eye):
            # only update Slot 0 body material and never clobber Slots 1..N!
            mats[0].set_editor_property("material_interface", mi)
            mats[0].set_editor_property("material_slot_name", unreal.Name(mi_name))
            skm.set_editor_property("materials", mats)
            unreal.EditorAssetLibrary.save_loaded_asset(skm, only_if_is_dirty=False)
            restored += 1
            unreal.log(f"[RestoreTributePBR] Bound full PBR {mi_name} -> Slot 0 of {skm_name} (preserved {len(mats)} total slots)")

    # Sanity-check D05-D12 multi-slot Mat_* materials remain intact
    d05_issues = []
    for d in range(5, 13):
        for var in VARIANTS:
            skm_name = f"SKM_Tribute_D{d:02d}_{var}"
            skm = unreal.EditorAssetLibrary.load_asset(f"{TRIBUTES_DIR}/{skm_name}")
            if skm is None:
                d05_issues.append(f"{skm_name}: missing")
                continue
            mats = list(skm.get_editor_property("materials"))
            slot_names = {str(m.get_editor_property("material_slot_name")) for m in mats}
            missing = [s for s in REQUIRED_D05_SLOTS if s not in slot_names]
            nulls = [str(m.get_editor_property("material_slot_name")) for m in mats if m.get_editor_property("material_interface") is None]
            if missing or nulls:
                d05_issues.append(f"{skm_name}: missing={missing} null={nulls}")

    if d05_issues:
        unreal.log_warning("[RestoreTributePBR] D05-D12 issues:\n  " + "\n  ".join(d05_issues))
    else:
        unreal.log("[RestoreTributePBR] All 32 D05-D12 tribute meshes verified intact with 5-slot Mat_* materials.")

    unreal.log(f"[RestoreTributePBR] DONE: Upgraded full 2K PBR (BaseColor+Normal+ORM) on {restored}/16 D01-D04 tribute meshes.")


if __name__ == "__main__":
    restore_all_tribute_pbr_materials()
