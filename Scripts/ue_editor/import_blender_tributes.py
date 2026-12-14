"""
UE 5.6 Editor Python Helper — One-Command Idempotent Blender FBX Tribute Importer.

Run headless:
    UnrealEditor-Cmd.exe Cornucopia.uproject -run=pythonscript -script=Scripts/ue_editor/import_blender_tributes.py -unattended -nop4 -nosplash -NullRHI

Imports every *.fbx placed inside Content/External/BlenderCharacters/ into
/Game/Cornucopia/Character/Tributes/, binds each SkeletalMesh to
/Game/Cornucopia/Character/TutorialTPP_Skeleton and /Game/Cornucopia/Character/TutorialTPP_PhysicsAsset,
assigns the cooked multi-slot PBR materials (Mat_Skin, Mat_Hair, Mat_Shirt, Mat_PantsBoots, Mat_Trim;
fallback M_TributeCharacter), audits zero /Engine/Tutorial or /Engine/Editor dependencies, and saves
every .uasset ready for cooking (/Game/Cornucopia/Character is already in DirectoriesToAlwaysCook).

Supported drop-in filenames:
  - SKM_Tribute_Male_A.fbx, SKM_Tribute_Male_B.fbx, SKM_Tribute_Female_A.fbx, SKM_Tribute_Female_B.fbx
  - Optional per-tribute overrides: SKM_Tribute_00.fbx .. SKM_Tribute_47.fbx
"""

import os
import unreal

CHAR_DIR = "/Game/Cornucopia/Character"
TRIBUTES_DST_DIR = f"{CHAR_DIR}/Tributes"
SKEL_PATH = f"{CHAR_DIR}/TutorialTPP_Skeleton"
PHYS_PATH = f"{CHAR_DIR}/TutorialTPP_PhysicsAsset"
DEFAULT_MAT_PATH = f"{CHAR_DIR}/M_TributeCharacter"

MULTISLOT_MAT_NAMES = (
    "Mat_Skin",
    "Mat_Hair",
    "Mat_Shirt",
    "Mat_PantsBoots",
    "Mat_Trim",
)


def _ensure_directory(package_path: str) -> None:
    if not unreal.EditorAssetLibrary.does_directory_exist(package_path):
        unreal.EditorAssetLibrary.make_directory(package_path)


def _load_required_asset(asset_path: str, expected_type):
    obj = unreal.EditorAssetLibrary.load_asset(asset_path)
    if obj is None or not isinstance(obj, expected_type):
        raise RuntimeError(
            f"Required character pipeline asset missing or wrong type: {asset_path} "
            f"(run Scripts/ue_editor/stage_character_assets.py first)"
        )
    return obj


def _build_fbx_import_options(skeleton: unreal.Skeleton) -> unreal.FbxImportUI:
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
    return opts


def import_blender_tributes() -> None:
    project_dir = os.path.abspath(unreal.Paths.project_dir())
    fbx_src_dir = os.path.join(project_dir, "Content", "External", "BlenderCharacters")
    os.makedirs(fbx_src_dir, exist_ok=True)

    fbx_files = sorted(
        f for f in os.listdir(fbx_src_dir)
        if f.lower().endswith(".fbx") and os.path.isfile(os.path.join(fbx_src_dir, f))
    )

    if not fbx_files:
        unreal.log(
            f"[ImportBlenderTributes] No .fbx files found in {fbx_src_dir}. "
            "Drop SKM_Tribute_Male_A.fbx / Female_A.fbx / Male_B.fbx / Female_B.fbx (or SKM_Tribute_00..47.fbx) "
            "and re-run. Nothing to import (clean idempotent no-op)."
        )
        return

    _ensure_directory(TRIBUTES_DST_DIR)

    skeleton = _load_required_asset(SKEL_PATH, unreal.Skeleton)
    physics_asset = _load_required_asset(PHYS_PATH, unreal.PhysicsAsset)
    default_mat = _load_required_asset(DEFAULT_MAT_PATH, unreal.MaterialInterface)

    slot_mat_map = {}
    for mat_name in MULTISLOT_MAT_NAMES:
        mat_asset = _load_required_asset(f"{CHAR_DIR}/{mat_name}", unreal.MaterialInterface)
        slot_mat_map[unreal.Name(mat_name)] = mat_asset

    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    imported_meshes = []

    for fbx_filename in fbx_files:
        fbx_abs_path = os.path.join(fbx_src_dir, fbx_filename)
        asset_name = os.path.splitext(fbx_filename)[0]
        dst_asset_path = f"{TRIBUTES_DST_DIR}/{asset_name}"

        task = unreal.AssetImportTask()
        task.set_editor_property("filename", fbx_abs_path)
        task.set_editor_property("destination_path", TRIBUTES_DST_DIR)
        task.set_editor_property("destination_name", asset_name)
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("replace_existing_settings", True)
        task.set_editor_property("automated", True)
        task.set_editor_property("save", False)
        task.set_editor_property("options", _build_fbx_import_options(skeleton))

        asset_tools.import_asset_tasks([task])

        imported_mesh = unreal.EditorAssetLibrary.load_asset(dst_asset_path)
        if imported_mesh is None or not isinstance(imported_mesh, unreal.SkeletalMesh):
            raise RuntimeError(f"Failed to import SkeletalMesh from {fbx_abs_path} -> {dst_asset_path}")

        ok = unreal.TributeCharacter.editor_bind_imported_tribute_mesh(
            imported_mesh, skeleton, physics_asset, slot_mat_map, default_mat
        )
        if not ok:
            raise RuntimeError(f"ATributeCharacter.editor_bind_imported_tribute_mesh failed for {dst_asset_path}")

        unreal.EditorAssetLibrary.save_loaded_asset(imported_mesh, only_if_is_dirty=False)
        imported_meshes.append(imported_mesh)
        unreal.log(f"[ImportBlenderTributes] Imported & bound {fbx_filename} -> {dst_asset_path}")

    # Audit zero forbidden Editor/Tutorial dependencies on every imported tribute mesh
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
    for mesh in imported_meshes:
        pkg_name = mesh.get_outer().get_name()
        deps = asset_reg.get_dependencies(pkg_name, dep_options)
        for dep in (deps or []):
            dep_str = str(dep)
            if any(dep_str.startswith(prefix) for prefix in forbidden_prefixes):
                violations.append(f"{pkg_name} -> {dep_str}")

    if violations:
        raise RuntimeError(
            "Forbidden Editor/Tutorial dependencies found in imported Blender tributes:\n  "
            + "\n  ".join(violations)
        )

    unreal.log(
        f"[ImportBlenderTributes] SUCCESS: Imported & saved {len(imported_meshes)} Blender tribute skeletal "
        f"mesh(es) under {TRIBUTES_DST_DIR}, bound to {SKEL_PATH} & {PHYS_PATH}."
    )


if __name__ == "__main__":
    import_blender_tributes()
