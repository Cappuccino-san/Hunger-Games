"""
UE 5.6 Editor Python Helper — Export Exact TutorialTPP Skeleton & Scale Template for Blender.

Run headless (uses -ExecutePythonScript + -RenderOffscreen so UE 5.6's FBX exporter has a valid render scene):
    UnrealEditor-Cmd.exe Cornucopia.uproject -ExecutePythonScript=Scripts/ue_editor/export_blender_template.py -RenderOffscreen -unattended -nop4 -nosplash

Exports:
  1. /Game/Cornucopia/Character/TutorialTPP (SkeletalMesh + TutorialTPP_Skeleton + skin weights + bind pose)
     -> Tools/BlenderTemplate/TutorialTPP_RigTemplate.fbx
  2. /Game/Cornucopia/Character/Tutorial_Idle (AnimSequence reference pose on TutorialTPP_Skeleton)
     -> Tools/BlenderTemplate/Tutorial_Idle_RefPose.fbx
  3. Exact bone hierarchy & scale metadata summary -> Tools/BlenderTemplate/TutorialTPP_Skeleton_Info.json

All outputs live under Tools/ (gitignored) so artists can sculpt Male & Female tribute meshes in Blender
matching exact 1.0 cm UE scale and TutorialTPP_Skeleton bone names, then drop FBX files into
Content/External/BlenderCharacters/ for one-command import via Scripts/ue_editor/import_blender_tributes.py.
"""

import json
import os
import unreal

MESH_ASSET_PATH = "/Game/Cornucopia/Character/TutorialTPP"
SKEL_ASSET_PATH = "/Game/Cornucopia/Character/TutorialTPP_Skeleton"
IDLE_ASSET_PATH = "/Game/Cornucopia/Character/Tutorial_Idle"


def _configure_fbx_options(export_anim: bool) -> unreal.FbxExportOption:
    opts = unreal.FbxExportOption()
    opts.set_editor_property("fbx_export_compatibility", unreal.FbxExportCompatibility.FBX_2020)
    opts.set_editor_property("ascii", False)
    opts.set_editor_property("force_front_x_axis", False)
    opts.set_editor_property("vertex_color", True)
    opts.set_editor_property("level_of_detail", False)
    opts.set_editor_property("collision", False)
    opts.set_editor_property("export_morph_targets", True)
    opts.set_editor_property("export_preview_mesh", export_anim)
    opts.set_editor_property("map_skeletal_motion_to_root", False)
    opts.set_editor_property("export_local_time", True)
    # Disable material-input texture baking so headless -NullRHI export never invokes GPU MeshMergeUtilities
    opts.set_editor_property("bake_material_inputs", unreal.FbxMaterialBakeMode.DISABLED)
    return opts


def _run_fbx_export(asset_obj, output_fbx_path: str, export_anim: bool) -> None:
    task = unreal.AssetExportTask()
    task.set_editor_property("object", asset_obj)
    task.set_editor_property("filename", output_fbx_path)
    task.set_editor_property("selected", False)
    task.set_editor_property("replace_identical", True)
    task.set_editor_property("prompt", False)
    task.set_editor_property("automated", True)
    task.set_editor_property("options", _configure_fbx_options(export_anim))

    ok = unreal.Exporter.run_asset_export_task(task)
    if not ok or not os.path.isfile(output_fbx_path):
        raise RuntimeError(f"FBX export failed for {asset_obj.get_path_name()} -> {output_fbx_path}")

    size_bytes = os.path.getsize(output_fbx_path)
    if size_bytes < 1024:
        raise RuntimeError(f"Exported FBX unexpectedly small ({size_bytes} bytes): {output_fbx_path}")
    unreal.log(f"[ExportBlenderTemplate] Exported {asset_obj.get_path_name()} -> {output_fbx_path} ({size_bytes:,} bytes)")


def _collect_skeleton_metadata(skel_mesh: unreal.SkeletalMesh, skeleton: unreal.Skeleton) -> dict:
    bounds = skel_mesh.get_bounds()
    origin = bounds.origin
    extent = bounds.box_extent

    bone_names = []
    if hasattr(skel_mesh, "get_editor_property"):
        try:
            ref_skel = skeleton.get_editor_property("reference_skeleton")
            if ref_skel is not None and hasattr(ref_skel, "get_num"):
                for idx in range(ref_skel.get_num()):
                    bone_names.append(str(ref_skel.get_bone_name(idx)))
        except Exception:
            pass

    if not bone_names:
        try:
            sk_comp_info = unreal.AnimationLibrary.get_bone_pose_for_frame
            _ = sk_comp_info
        except Exception:
            pass

    # Reliable UE 5.6 fallback via USkeletalMeshEditorSubsystem or SkinWeightModifier
    if not bone_names:
        try:
            modifier = unreal.SkinWeightModifier()
            if modifier.set_skeletal_mesh(skel_mesh):
                bone_names = [str(b) for b in modifier.get_all_bone_names()]
        except Exception as exc:
            unreal.log_warning(f"[ExportBlenderTemplate] Could not enumerate bones via SkinWeightModifier: {exc}")

    return {
        "source_skeletal_mesh": skel_mesh.get_path_name(),
        "source_skeleton": skeleton.get_path_name(),
        "skeleton_name": skeleton.get_name(),
        "bounds_origin_cm": [round(float(origin.x), 3), round(float(origin.y), 3), round(float(origin.z), 3)],
        "bounds_extent_cm": [round(float(extent.x), 3), round(float(extent.y), 3), round(float(extent.z), 3)],
        "approx_height_cm": round(float(extent.z) * 2.0, 2),
        "bone_count": len(bone_names),
        "bones": bone_names,
    }


def export_blender_template() -> None:
    project_dir = os.path.abspath(unreal.Paths.project_dir())
    out_dir = os.path.join(project_dir, "Tools", "BlenderTemplate")
    os.makedirs(out_dir, exist_ok=True)

    skel_mesh = unreal.EditorAssetLibrary.load_asset(MESH_ASSET_PATH)
    skeleton = unreal.EditorAssetLibrary.load_asset(SKEL_ASSET_PATH)
    idle_anim = unreal.EditorAssetLibrary.load_asset(IDLE_ASSET_PATH)

    if skel_mesh is None or not isinstance(skel_mesh, unreal.SkeletalMesh):
        raise RuntimeError(f"Failed to load SkeletalMesh: {MESH_ASSET_PATH}")
    if skeleton is None or not isinstance(skeleton, unreal.Skeleton):
        raise RuntimeError(f"Failed to load Skeleton: {SKEL_ASSET_PATH}")
    if idle_anim is None or not isinstance(idle_anim, unreal.AnimSequence):
        raise RuntimeError(f"Failed to load AnimSequence: {IDLE_ASSET_PATH}")

    # 1. Export TutorialTPP SkeletalMesh (skeleton + skin weights + bind pose)
    rig_fbx_path = os.path.join(out_dir, "TutorialTPP_RigTemplate.fbx")
    _run_fbx_export(skel_mesh, rig_fbx_path, export_anim=False)

    # 2. Export Tutorial_Idle reference pose (skeleton + preview mesh + idle pose)
    idle_fbx_path = os.path.join(out_dir, "Tutorial_Idle_RefPose.fbx")
    _run_fbx_export(idle_anim, idle_fbx_path, export_anim=True)

    # 3. Emit exact bone list & height metadata for verification and Blender guide accuracy
    meta = _collect_skeleton_metadata(skel_mesh, skeleton)
    meta_path = os.path.join(out_dir, "TutorialTPP_Skeleton_Info.json")
    with open(meta_path, "w", encoding="utf-8") as fh:
        json.dump(meta, fh, indent=2)

    unreal.log(
        f"[ExportBlenderTemplate] SUCCESS: Exported rig ({rig_fbx_path}) & idle ref pose ({idle_fbx_path}); "
        f"bones={meta['bone_count']}, height={meta['approx_height_cm']} cm."
    )


if __name__ == "__main__":
    export_blender_template()
