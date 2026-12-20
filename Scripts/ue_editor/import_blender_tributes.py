"""
UE 5.9 Editor Python Helper — One-Shot 5-Slot Batch Importer for All 48 Tributes (D01_Male_A..D12_Female_B).

Run headless (MUST use -AllowCommandletRendering, NEVER -NullRHI, so master materials compile):
    UnrealEditor-Cmd.exe Cornucopia.uproject -run=pythonscript -script=Scripts/ue_editor/import_blender_tributes.py -unattended -nop4 -nosplash -AllowCommandletRendering

Imports all 48 SKM_Tribute_D{01..12}_{Variant}.fbx files from Content/External/BlenderCharacters/
into /Game/Cornucopia/Character/Tributes/ sharing the 5 canonical master materials:
  Slot 0: MI_Tribute_D{01..12}_{Variant}  (M_TributeBakedPBR: BodyOutfit, Opaque)
  Slot 1: MI_Tribute_HeadSkinScalp_{Skin} (M_TributeHeadSkin: HeadSkin+Scalp, MSM_SUBSURFACE)
  Slot 2: MI_Tribute_HairLashes_{Hair}    (M_TributeHairCards: HairCards+LashesBrows, Masked Two-Sided)
  Slot 3: MI_Tribute_EyeOpaque_{Eye}      (M_TributeEyeOpaque: EyeSclera+EyeIris, Opaque glossy)
  Slot 4: MI_Tribute_EyeCornea            (M_TributeEyeCornea: Translucent Fresnel wet clearcoat)

Preserves TutorialTPP_Skeleton (70 bones with weapon_l + weapon_r), TutorialTPP_PhysicsAsset,
Corr_ShoulderR_Draw morph target, empty/absent .fbm/, and zero forbidden Editor/Tutorial dependencies.
"""

import os
import shutil
import sys
import unreal

_SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if _SCRIPT_DIR not in sys.path:
    sys.path.insert(0, _SCRIPT_DIR)

import import_d01_male_a_vertical_slice as vs_helper
import restore_tribute_pbr_materials as pbr_helper

CHAR_DIR = "/Game/Cornucopia/Character"
TRIBUTES_DIR = f"{CHAR_DIR}/Tributes"
TEXTURES_DIR = f"{TRIBUTES_DIR}/Textures"
MATERIALS_DIR = f"{TRIBUTES_DIR}/Materials"
SKEL_PATH = f"{CHAR_DIR}/TutorialTPP_Skeleton"
PHYS_PATH = f"{CHAR_DIR}/TutorialTPP_PhysicsAsset"

VARIANTS = ("Male_A", "Male_B", "Female_A", "Female_B")
SKIN_KEYS = ("Fair", "Warm", "Olive", "Deep")
HAIR_KEYS = ("Blonde", "Chestnut", "Auburn", "Espresso")
EYE_KEYS = ("BlueGrey", "Hazel", "Green", "Brown")


def _get_palette_keys(district: int, var_idx: int):
    if district == 1 and var_idx == 0:
        return ("Fair", "Blonde", "BlueGrey")
    s_key = SKIN_KEYS[(district * 3 + var_idx) % len(SKIN_KEYS)]
    h_key = HAIR_KEYS[(district * 5 + var_idx * 2) % len(HAIR_KEYS)]
    e_key = EYE_KEYS[(district * 7 + var_idx) % len(EYE_KEYS)]
    return (s_key, h_key, e_key)


def _ensure_dir(pkg_path: str) -> None:
    if not unreal.EditorAssetLibrary.does_directory_exist(pkg_path):
        unreal.EditorAssetLibrary.make_directory(pkg_path)


def _import_tex(png_path: str, asset_name: str, kind: str) -> unreal.Texture2D:
    if not os.path.isfile(png_path):
        raise RuntimeError(f"Missing required texture: {png_path}")
    return pbr_helper.import_texture_png(png_path, asset_name, tex_kind=kind)


def _audit_dependencies(pkg_path: str) -> list:
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    deps = reg.get_dependencies(unreal.Name(pkg_path), unreal.AssetRegistryDependencyOptions())
    bad = []
    for dep in deps:
        s = str(dep)
        if s.startswith("/Engine/Tutorial") or s.startswith("/Engine/Editor"):
            bad.append(f"{pkg_path} -> {s}")
    return bad


def import_all_48_tributes_5slot() -> None:
    proj_dir = os.path.abspath(unreal.Paths.project_dir())
    ext_dir = os.path.join(proj_dir, "Content", "External", "BlenderCharacters")
    tex_dir = os.path.join(ext_dir, "Textures")

    _ensure_dir(TRIBUTES_DIR)
    _ensure_dir(TEXTURES_DIR)
    _ensure_dir(MATERIALS_DIR)

    skeleton = unreal.EditorAssetLibrary.load_asset(SKEL_PATH)
    physics_asset = unreal.EditorAssetLibrary.load_asset(PHYS_PATH)
    if skeleton is None or physics_asset is None:
        raise RuntimeError("Missing TutorialTPP_Skeleton or TutorialTPP_PhysicsAsset")

    # 1. Import shared Body Normal/ORM + consolidated 5-slot shared atlases
    t_body_nrm = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_Normal.png"), "T_Tribute_D01_Male_A_Normal", "normal")
    t_body_orm = _import_tex(os.path.join(tex_dir, "T_Tribute_D01_Male_A_ORM.png"), "T_Tribute_D01_Male_A_ORM", "orm")

    t_skin_nrm = _import_tex(os.path.join(tex_dir, "T_Tribute_Shared_HeadSkinScalp_Normal.png"), "T_Tribute_Shared_HeadSkinScalp_Normal", "normal")
    t_skin_orm = _import_tex(os.path.join(tex_dir, "T_Tribute_Shared_HeadSkinScalp_ORM.png"), "T_Tribute_Shared_HeadSkinScalp_ORM", "orm")
    t_skin_thk = _import_tex(os.path.join(tex_dir, "T_Tribute_Shared_HeadSkinScalp_Thickness.png"), "T_Tribute_Shared_HeadSkinScalp_Thickness", "orm")

    t_hair_al = _import_tex(os.path.join(tex_dir, "T_Tribute_Shared_HairLashes_Alpha.png"), "T_Tribute_Shared_HairLashes_Alpha", "orm")
    t_hair_nrm = _import_tex(os.path.join(tex_dir, "T_Tribute_Shared_HairLashes_Normal.png"), "T_Tribute_Shared_HairLashes_Normal", "normal")
    t_hair_orm = _import_tex(os.path.join(tex_dir, "T_Tribute_Shared_HairLashes_ORM.png"), "T_Tribute_Shared_HairLashes_ORM", "orm")
    t_hair_flw = _import_tex(os.path.join(tex_dir, "T_Tribute_Shared_HairLashes_Flow.png"), "T_Tribute_Shared_HairLashes_Flow", "orm")

    skin_bcs = {
        k: _import_tex(os.path.join(tex_dir, f"T_Tribute_HeadSkinScalp_{k}_BaseColor.png"), f"T_Tribute_HeadSkinScalp_{k}_BaseColor", "basecolor")
        for k in SKIN_KEYS
    }
    hair_bcs = {
        k: _import_tex(os.path.join(tex_dir, f"T_Tribute_HairLashes_{k}_BaseColor.png"), f"T_Tribute_HairLashes_{k}_BaseColor", "basecolor")
        for k in HAIR_KEYS
    }
    eye_bcs = {
        k: _import_tex(os.path.join(tex_dir, f"T_Tribute_EyeOpaque_{k}_BaseColor.png"), f"T_Tribute_EyeOpaque_{k}_BaseColor", "basecolor")
        for k in EYE_KEYS
    }

    # 2. Ensure the 5 shared Master Materials (preserving verified FlowTex/ThicknessTex pins & Stage 1 fixes)
    m_baked = pbr_helper.ensure_baked_master_material(default_nrm_tex=t_body_nrm, default_orm_tex=t_body_orm)
    m_skin = vs_helper._ensure_skin_master(skin_bcs["Fair"], t_skin_nrm, t_skin_orm, t_skin_thk)
    m_hair = vs_helper._ensure_hair_master(hair_bcs["Blonde"], t_hair_nrm, t_hair_orm, t_hair_al, t_hair_flw)
    m_eye_op = vs_helper._ensure_eye_opaque_master(eye_bcs["BlueGrey"])
    m_cornea = vs_helper._ensure_cornea_master()

    # 3. Create shared palette Material Instances (4 Skin, 4 Hair, 4 EyeOpaque, 1 EyeCornea)
    mi_skins = {
        k: vs_helper._make_mi(
            f"MI_Tribute_HeadSkinScalp_{k}",
            m_skin,
            {"BaseColorTex": skin_bcs[k], "NormalTex": t_skin_nrm, "ORMTex": t_skin_orm, "ThicknessTex": t_skin_thk},
        )
        for k in SKIN_KEYS
    }
    mi_hairs = {
        k: vs_helper._make_mi(
            f"MI_Tribute_HairLashes_{k}",
            m_hair,
            {"BaseColorTex": hair_bcs[k], "NormalTex": t_hair_nrm, "ORMTex": t_hair_orm, "AlphaTex": t_hair_al, "FlowTex": t_hair_flw},
            {"Anisotropy": 0.65},
        )
        for k in HAIR_KEYS
    }
    mi_eyes = {
        k: vs_helper._make_mi(
            f"MI_Tribute_EyeOpaque_{k}",
            m_eye_op,
            {"BaseColorTex": eye_bcs[k]},
            {"Roughness": 0.05, "Specular": 0.68},
        )
        for k in EYE_KEYS
    }
    mi_cornea = vs_helper._make_mi("MI_Tribute_EyeCornea", m_cornea, {})

    # 4. Batch-import all 48 SKM_Tribute_D{01..12}_{Variant}.fbx files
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
    try:
        skm_data.set_editor_property("normal_import_method", unreal.FBXNormalImportMethod.FBXNIM_COMPUTE_NORMALS)
        skm_data.set_editor_property("compute_weighted_normals", True)
    except Exception:
        pass

    imported_count = 0
    bad_deps = []
    for d in range(1, 13):
        for vi, var in enumerate(VARIANTS):
            tag = f"D{d:02d}_{var}"
            skm_name = f"SKM_Tribute_{tag}"
            mi_body_name = f"MI_Tribute_{tag}"
            tex_body_name = f"T_Tribute_{tag}_BaseColor"
            fbx_path = os.path.join(ext_dir, f"{skm_name}.fbx")
            if not os.path.isfile(fbx_path):
                raise RuntimeError(f"Missing tribute FBX: {fbx_path}")

            t_body_bc = _import_tex(os.path.join(tex_dir, f"{tex_body_name}.png"), tex_body_name, "basecolor")
            mi_body = pbr_helper.ensure_baked_material_instance(mi_body_name, m_baked, t_body_bc, t_body_nrm, t_body_orm)

            s_key, h_key, e_key = _get_palette_keys(d, vi)
            slot_map = {
                unreal.Name(mi_body_name): mi_body,
                unreal.Name("MI_Tribute_HeadSkinScalp"): mi_skins[s_key],
                unreal.Name("MI_Tribute_HairLashes"): mi_hairs[h_key],
                unreal.Name("MI_Tribute_EyeOpaque"): mi_eyes[e_key],
                unreal.Name("MI_Tribute_EyeCornea"): mi_cornea,
            }

            task = unreal.AssetImportTask()
            task.set_editor_property("filename", fbx_path)
            task.set_editor_property("destination_path", TRIBUTES_DIR)
            task.set_editor_property("destination_name", skm_name)
            task.set_editor_property("replace_existing", True)
            task.set_editor_property("replace_existing_settings", True)
            task.set_editor_property("automated", True)
            task.set_editor_property("save", False)
            task.set_editor_property("options", opts)
            unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

            dst_pkg = f"{TRIBUTES_DIR}/{skm_name}"
            skm = unreal.EditorAssetLibrary.load_asset(dst_pkg)
            if skm is None or not isinstance(skm, unreal.SkeletalMesh):
                raise RuntimeError(f"Failed to import SkeletalMesh -> {dst_pkg}")

            ok = unreal.TributeCharacter.editor_bind_imported_tribute_mesh(skm, skeleton, physics_asset, slot_map, mi_body)
            if not ok:
                raise RuntimeError(f"editor_bind_imported_tribute_mesh failed for {skm_name}")

            # Normalize Blender .001 suffixes if any & guarantee exact canonical 5 slot names
            mats = list(skm.get_editor_property("materials"))
            if len(mats) != 5:
                raise RuntimeError(f"{skm_name} has {len(mats)} material slots (expected 5)!")
            canonical = (
                (mi_body_name, mi_body),
                ("MI_Tribute_HeadSkinScalp", mi_skins[s_key]),
                ("MI_Tribute_HairLashes", mi_hairs[h_key]),
                ("MI_Tribute_EyeOpaque", mi_eyes[e_key]),
                ("MI_Tribute_EyeCornea", mi_cornea),
            )
            for idx, (cname, mi_obj) in enumerate(canonical):
                mats[idx].set_editor_property("material_slot_name", unreal.Name(cname))
                mats[idx].set_editor_property("material_interface", mi_obj)
            skm.set_editor_property("materials", mats)

            morphs = [m.get_name() for m in skm.get_editor_property("morph_targets")]
            if "Corr_ShoulderR_Draw" not in morphs:
                raise RuntimeError(f"{skm_name} missing Corr_ShoulderR_Draw morph target!")

            unreal.EditorAssetLibrary.save_loaded_asset(skm, only_if_is_dirty=False)
            bad_deps.extend(_audit_dependencies(dst_pkg))

            # Clean any accidental .fbm directory
            fbm_dir = os.path.splitext(fbx_path)[0] + ".fbm"
            if os.path.isdir(fbm_dir):
                shutil.rmtree(fbm_dir, ignore_errors=True)

            imported_count += 1
            if imported_count == 1 or imported_count % 12 == 0 or imported_count == 48:
                unreal.log(f"[Import48Tributes] Imported {imported_count}/48: {skm_name} (5 slots, palette={s_key}/{h_key}/{e_key})")

    unreal.EditorAssetLibrary.save_loaded_asset(skeleton, only_if_is_dirty=True)
    if bad_deps:
        raise RuntimeError("Forbidden Editor/Tutorial dependencies detected:\n  " + "\n  ".join(bad_deps))

    unreal.log(f"[Import48Tributes] SUCCESS: Imported all {imported_count}/48 5-slot 70-bone tributes (0 errors, 0 forbidden deps).")


if __name__ == "__main__":
    import_all_48_tributes_5slot()
