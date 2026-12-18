"""
UE 5.6 Editor Python Helper — Fast Baked PBR Material Restorer for D01-D04 AI-3D Tributes.

Run headless (~5 seconds, no FBX reimport needed):
    UnrealEditor-Cmd.exe Cornucopia.uproject -run=pythonscript -script=Scripts/ue_editor/restore_tribute_pbr_materials.py -unattended -nop4 -nosplash -NullRHI

Creates/updates:
  - /Game/Cornucopia/Character/M_TributeBakedPBR (used_with_skeletal_mesh=True, BaseColorTex * TintColor)
  - /Game/Cornucopia/Character/Tributes/Textures/T_Tribute_D0X_*_BaseColor (imported from .fbm PNGs)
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


def ensure_baked_master_material() -> unreal.Material:
    mel = unreal.MaterialEditingLibrary
    if unreal.EditorAssetLibrary.does_asset_exist(BAKED_MASTER_PATH):
        mat = unreal.EditorAssetLibrary.load_asset(BAKED_MASTER_PATH)
        if isinstance(mat, unreal.Material):
            if not mat.get_editor_property("used_with_skeletal_mesh"):
                mat.set_editor_property("used_with_skeletal_mesh", True)
                mel.recompile_material(mat)
                unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
            return mat

    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    mat = asset_tools.create_asset(BAKED_MASTER_NAME, CHAR_DIR, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_SURFACE)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    mat.set_editor_property("used_with_skeletal_mesh", True)

    tex_param = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -520, -140)
    tex_param.set_editor_property("parameter_name", "BaseColorTex")
    white_tex = unreal.EditorAssetLibrary.load_asset("/Engine/EngineResources/WhiteSquareTexture")
    if white_tex is not None:
        tex_param.set_editor_property("texture", white_tex)

    tint_param = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -520, 120)
    tint_param.set_editor_property("parameter_name", "TintColor")
    tint_param.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))

    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -200, -40)
    mel.connect_material_expressions(tex_param, "RGB", mul, "A")
    mel.connect_material_expressions(tint_param, "", mul, "B")
    mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_BASE_COLOR)

    met = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -260, 180)
    met.set_editor_property("parameter_name", "Metallic")
    met.set_editor_property("default_value", 0.02)
    mel.connect_material_property(met, "", unreal.MaterialProperty.MP_METALLIC)

    rgh = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -260, 300)
    rgh.set_editor_property("parameter_name", "Roughness")
    rgh.set_editor_property("default_value", 0.72)
    mel.connect_material_property(rgh, "", unreal.MaterialProperty.MP_ROUGHNESS)

    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    unreal.log(f"[RestoreTributePBR] Created {BAKED_MASTER_PATH} (used_with_skeletal_mesh=True)")
    return mat


def import_texture_png(png_abs_path: str, asset_name: str) -> unreal.Texture2D:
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
    tex.set_editor_property("srgb", True)
    tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
    unreal.EditorAssetLibrary.save_loaded_asset(tex, only_if_is_dirty=False)
    return tex


def ensure_baked_material_instance(mi_name: str, parent_mat: unreal.Material, base_color_tex: unreal.Texture2D) -> unreal.MaterialInstanceConstant:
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
    mel.set_material_instance_vector_parameter_value(mi, "TintColor", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
    mel.set_material_instance_scalar_parameter_value(mi, "Metallic", 0.02)
    mel.set_material_instance_scalar_parameter_value(mi, "Roughness", 0.72)
    mel.update_material_instance(mi)
    unreal.EditorAssetLibrary.save_loaded_asset(mi, only_if_is_dirty=False)
    return mi


def restore_all_tribute_pbr_materials() -> None:
    _ensure_dir(TEXTURES_DIR)
    _ensure_dir(MATERIALS_DIR)

    master = ensure_baked_master_material()
    proj_dir = os.path.abspath(unreal.Paths.project_dir())
    ext_dir = os.path.join(proj_dir, "Content", "External", "BlenderCharacters")

    restored = 0
    for d in DISTRICTS_AI3D:
        for var in VARIANTS:
            skm_name = f"SKM_Tribute_D{d:02d}_{var}"
            mi_name = f"MI_Tribute_D{d:02d}_{var}"
            tex_name = f"T_Tribute_D{d:02d}_{var}_BaseColor"
            png_path = os.path.join(ext_dir, f"{skm_name}.fbm", f"{tex_name}.png")
            if not os.path.isfile(png_path):
                unreal.log_warning(f"[RestoreTributePBR] Missing baked texture: {png_path}")
                continue

            tex = import_texture_png(png_path, tex_name)
            mi = ensure_baked_material_instance(mi_name, master, tex)

            skm_pkg = f"{TRIBUTES_DIR}/{skm_name}"
            skm = unreal.EditorAssetLibrary.load_asset(skm_pkg)
            if skm is None or not isinstance(skm, unreal.SkeletalMesh):
                unreal.log_warning(f"[RestoreTributePBR] Missing skeletal mesh: {skm_pkg}")
                continue

            mats = list(skm.get_editor_property("materials"))
            if not mats:
                unreal.log_warning(f"[RestoreTributePBR] {skm_name} has 0 material slots!")
                continue
            mats[0].set_editor_property("material_interface", mi)
            mats[0].set_editor_property("material_slot_name", unreal.Name(mi_name))
            skm.set_editor_property("materials", mats)
            unreal.EditorAssetLibrary.save_loaded_asset(skm, only_if_is_dirty=False)
            restored += 1
            unreal.log(f"[RestoreTributePBR] Bound {mi_name} -> {skm_name} ({tex_name})")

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

    unreal.log(f"[RestoreTributePBR] DONE: Restored baked PBR textures on {restored}/16 D01-D04 tribute meshes.")


if __name__ == "__main__":
    restore_all_tribute_pbr_materials()
