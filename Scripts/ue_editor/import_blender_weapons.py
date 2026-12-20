"""
UE 5.6 Editor Python Helper — One-Command Idempotent Blender FBX Weapon/Ammo/Trap Importer.

Run headless:
    UnrealEditor-Cmd.exe Cornucopia.uproject -ExecutePythonScript=Scripts/ue_editor/import_blender_weapons.py -unattended -nop4 -nosplash -NullRHI
"""

import os
import unreal

WEAPONS_DST_DIR = "/Game/Cornucopia/Weapons"

WEAPON_MAT_SPECS = {
    "M_WeaponMetal":   ((0.54, 0.56, 0.60), 0.86, 0.32, None),
    "M_WeaponBronze":  ((0.56, 0.40, 0.18), 0.85, 0.34, None),
    "M_WeaponWood":    ((0.26, 0.15, 0.08), 0.00, 0.66, None),
    "M_WeaponLeather": ((0.20, 0.11, 0.06), 0.00, 0.58, None),
    "M_WeaponCordage": ((0.40, 0.33, 0.24), 0.00, 0.88, None),
    "M_WeaponPoison":  ((0.12, 0.68, 0.14), 0.00, 0.42, (0.03, 0.20, 0.04)),
}

SLOT_TO_MAT = {
    "Mat_WeaponMetal":   "M_WeaponMetal",
    "Mat_WeaponBronze":  "M_WeaponBronze",
    "Mat_WeaponWood":    "M_WeaponWood",
    "Mat_WeaponLeather": "M_WeaponLeather",
    "Mat_WeaponCordage": "M_WeaponCordage",
    "Mat_WeaponPoison":  "M_WeaponPoison",
}


def _ensure_directory(package_path: str) -> None:
    if not unreal.EditorAssetLibrary.does_directory_exist(package_path):
        unreal.EditorAssetLibrary.make_directory(package_path)


def _create_or_update_weapon_materials() -> dict:
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    mel = unreal.MaterialEditingLibrary
    mats = {}

    for mat_name, (rgb, metallic, roughness, emissive) in WEAPON_MAT_SPECS.items():
        pkg_path = f"{WEAPONS_DST_DIR}/{mat_name}"
        mat = unreal.EditorAssetLibrary.load_asset(pkg_path)
        if mat is None or not isinstance(mat, unreal.Material):
            mat = asset_tools.create_asset(mat_name, WEAPONS_DST_DIR, unreal.Material, unreal.MaterialFactoryNew())
        if mat is None:
            raise RuntimeError(f"Failed to create material {pkg_path}")

        mel.delete_all_material_expressions(mat)

        c_base = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -300, -160)
        c_base.set_editor_property("constant", unreal.LinearColor(rgb[0], rgb[1], rgb[2], 1.0))
        mel.connect_material_property(c_base, "", unreal.MaterialProperty.MP_BASE_COLOR)

        c_met = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 0)
        c_met.set_editor_property("r", float(metallic))
        mel.connect_material_property(c_met, "", unreal.MaterialProperty.MP_METALLIC)

        c_rgh = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 120)
        c_rgh.set_editor_property("r", float(roughness))
        mel.connect_material_property(c_rgh, "", unreal.MaterialProperty.MP_ROUGHNESS)

        if emissive is not None:
            c_em = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -300, 240)
            c_em.set_editor_property("constant", unreal.LinearColor(emissive[0], emissive[1], emissive[2], 1.0))
            mel.connect_material_property(c_em, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

        mel.recompile_material(mat)
        unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
        mats[mat_name] = mat
        unreal.log(f"[ImportBlenderWeapons] Staged cooked material {pkg_path}")

    return mats


def _build_static_fbx_options() -> unreal.FbxImportUI:
    opts = unreal.FbxImportUI()
    opts.set_editor_property("automated_import_should_detect_type", False)
    opts.set_editor_property("mesh_type_to_import", unreal.FBXImportType.FBXIT_STATIC_MESH)
    opts.set_editor_property("import_mesh", True)
    opts.set_editor_property("import_as_skeletal", False)
    opts.set_editor_property("import_animations", False)
    opts.set_editor_property("import_materials", False)
    opts.set_editor_property("import_textures", False)

    sm_data = opts.static_mesh_import_data
    sm_data.set_editor_property("combine_meshes", True)
    sm_data.set_editor_property("auto_generate_collision", True)
    sm_data.set_editor_property("generate_lightmap_u_vs", True)
    return opts


def _build_skeletal_weapon_fbx_options() -> unreal.FbxImportUI:
    opts = unreal.FbxImportUI()
    opts.set_editor_property("automated_import_should_detect_type", False)
    opts.set_editor_property("mesh_type_to_import", unreal.FBXImportType.FBXIT_SKELETAL_MESH)
    opts.set_editor_property("import_mesh", True)
    opts.set_editor_property("import_as_skeletal", True)
    opts.set_editor_property("import_animations", False)
    opts.set_editor_property("import_materials", False)
    opts.set_editor_property("import_textures", False)
    opts.set_editor_property("create_physics_asset", False)
    sk_data = opts.skeletal_mesh_import_data
    sk_data.set_editor_property("import_morph_targets", True)
    sk_data.set_editor_property("update_skeleton_reference_pose", True)
    return opts


def import_blender_weapons() -> None:
    project_dir = os.path.abspath(unreal.Paths.project_dir())
    fbx_src_dir = os.path.join(project_dir, "Content", "External", "BlenderWeapons")
    os.makedirs(fbx_src_dir, exist_ok=True)

    fbx_files = sorted(
        f for f in os.listdir(fbx_src_dir)
        if f.lower().endswith(".fbx") and os.path.isfile(os.path.join(fbx_src_dir, f))
    )
    if not fbx_files:
        unreal.log(f"[ImportBlenderWeapons] No .fbx files found in {fbx_src_dir}.")
        return

    _ensure_directory(WEAPONS_DST_DIR)
    mats = _create_or_update_weapon_materials()
    default_mat = mats["M_WeaponMetal"]

    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    imported_meshes = []

    for fbx_filename in fbx_files:
        fbx_abs_path = os.path.join(fbx_src_dir, fbx_filename)
        asset_name = os.path.splitext(fbx_filename)[0]
        dst_asset_path = f"{WEAPONS_DST_DIR}/{asset_name}"
        is_skeletal_weapon = asset_name.startswith("SK_")

        task = unreal.AssetImportTask()
        task.set_editor_property("filename", fbx_abs_path)
        task.set_editor_property("destination_path", WEAPONS_DST_DIR)
        task.set_editor_property("destination_name", asset_name)
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("replace_existing_settings", True)
        task.set_editor_property("automated", True)
        task.set_editor_property("save", False)
        task.set_editor_property("options", _build_skeletal_weapon_fbx_options() if is_skeletal_weapon else _build_static_fbx_options())

        asset_tools.import_asset_tasks([task])

        mesh = unreal.EditorAssetLibrary.load_asset(dst_asset_path)
        if is_skeletal_weapon:
            if mesh is None or not isinstance(mesh, unreal.SkeletalMesh):
                raise RuntimeError(f"Failed to import SkeletalMesh from {fbx_abs_path} -> {dst_asset_path}")
            sk_mats = mesh.get_editor_property("materials")
            for idx, smat in enumerate(sk_mats):
                slot_name = str(smat.get_editor_property("material_slot_name"))
                target_key = SLOT_TO_MAT.get(slot_name, "M_WeaponWood")
                smat.set_editor_property("material_interface", mats.get(target_key, default_mat))
            mesh.set_editor_property("materials", sk_mats)
            morphs = [str(m.get_name()) for m in (mesh.get_editor_property("morph_targets") or [])]
            skel = mesh.get_editor_property("skeleton")
            if skel is not None:
                unreal.EditorAssetLibrary.save_loaded_asset(skel, only_if_is_dirty=False)
            unreal.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False)
            imported_meshes.append(mesh)
            unreal.log(f"[ImportBlenderWeapons] Imported Skeletal Weapon: {dst_asset_path} | Morphs={morphs} | Skeleton={skel.get_name() if skel else 'None'}")
            continue

        if mesh is None or not isinstance(mesh, unreal.StaticMesh):
            raise RuntimeError(f"Failed to import StaticMesh from {fbx_abs_path} -> {dst_asset_path}")

        static_mats = mesh.get_editor_property("static_materials")
        for idx, smat in enumerate(static_mats):
            slot_name = str(smat.get_editor_property("material_slot_name"))
            target_key = SLOT_TO_MAT.get(slot_name, "M_WeaponMetal")
            mesh.set_material(idx, mats.get(target_key, default_mat))

        # Phase 6: Verify & sync StaticMesh sockets against Content/Data/WeaponGripManifest.json
        manifest_path = os.path.join(project_dir, "Content", "Data", "WeaponGripManifest.json")
        if os.path.isfile(manifest_path):
            import json
            with open(manifest_path, "r", encoding="utf-8") as mf:
                manifest_data = json.load(mf).get("weapons", {})
            if asset_name in manifest_data:
                w_entry = manifest_data[asset_name]
                expected = {
                    "Grip_Primary": w_entry.get("grip_primary", {}).get("ue5_location_cm"),
                    "Aim_Ref": w_entry.get("aim_ref", {}).get("ue5_location_cm"),
                }
                if "grip_secondary" in w_entry:
                    expected["Grip_Secondary"] = w_entry["grip_secondary"].get("ue5_location_cm")
                for sname, loc in expected.items():
                    if not loc:
                        continue
                    sock = mesh.find_socket(sname)
                    if sock is None:
                        sock = unreal.StaticMeshSocket(outer=mesh)
                        sock.set_editor_property("socket_name", sname)
                        mesh.add_socket(sock)
                    sock.set_editor_property("relative_location", unreal.Vector(float(loc[0]), float(loc[1]), float(loc[2])))
                    sock.set_editor_property("relative_rotation", unreal.Rotator(0.0, 0.0, 0.0))

        unreal.EditorAssetLibrary.save_loaded_asset(mesh, only_if_is_dirty=False)
        imported_meshes.append(mesh)
        unreal.log(f"[ImportBlenderWeapons] Imported & bound {fbx_filename} -> {dst_asset_path} ({len(static_mats)} slots)")

    # Audit zero forbidden Editor/Tutorial dependencies
    asset_reg = unreal.AssetRegistryHelpers.get_asset_registry()
    dep_options = unreal.AssetRegistryDependencyOptions(
        include_soft_package_references=True,
        include_hard_package_references=True,
        include_searchable_names=False,
        include_soft_management_references=True,
        include_hard_management_references=True,
    )
    forbidden = ("/Engine/Tutorial", "/Engine/Editor")
    violations = []
    for asset in list(mats.values()) + imported_meshes:
        if isinstance(asset, str):
            pkg_name = asset.split(".")[0]
        else:
            pkg_name = asset.get_outer().get_name()
        for dep in (asset_reg.get_dependencies(pkg_name, dep_options) or []):
            dep_str = str(dep)
            if any(dep_str.startswith(p) for p in forbidden):
                violations.append(f"{pkg_name} -> {dep_str}")

    if violations:
        raise RuntimeError("Forbidden dependencies in imported weapon assets:\n  " + "\n  ".join(violations))

    unreal.log(f"[ImportBlenderWeapons] SUCCESS: Imported & saved {len(imported_meshes)} weapon/ammo/trap meshes under {WEAPONS_DST_DIR}.")


if __name__ == "__main__":
    import_blender_weapons()
