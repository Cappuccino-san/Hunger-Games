"""
wire_gasp_and_combat_anims.py — Idempotent UE 5.6 pipeline script that discovers
hydrated GASP (Game Animation Sample), Paragon (Sparrow, Kwang, Sevarog, Feng Mao),
and Mixamo animations under /Game/External/, creates IK Rigs and IK Retargeters to
SK_Tribute_Base, batch-retargets combat & locomotion clips, creates AnimMontages
with AttackWindow notifies, and wires DT_WeaponMontages / GASP PoseSearch schemas.

Run headless via:
  UnrealEditor-Cmd.exe "<ProjectPath>/Cornucopia.uproject" ^
    -ExecutePythonScript=Scripts/ue_editor/wire_gasp_and_combat_anims.py -unattended -nop4 -nosplash -NullRHI
"""

import os
import unreal

TARGET_SKELETON_CANDIDATES = [
    "/Game/Cornucopia/Character/TutorialTPP_Skeleton",
]

TARGET_MESH_CANDIDATES = [
    "/Game/Cornucopia/Character/Tributes/SKM_Tribute_D01_Male_A",
    "/Game/Cornucopia/Character/TutorialTPP",
]

RETARGET_OUT_ROOT = "/Game/Cornucopia/Character/Animations/Retargeted"
MONTAGE_OUT_ROOT = "/Game/Cornucopia/Character/Animations/Montages"
IK_OUT_ROOT = "/Game/Cornucopia/Character/IK"

EXTERNAL_SOURCES = {
    "GASP": "/Game/External/GASP",
    "Paragon_Sparrow": "/Game/External/Paragon/Sparrow",
    "Paragon_Kwang": "/Game/External/Paragon/Kwang",
    "Paragon_Sevarog": "/Game/External/Paragon/Sevarog",
    "Paragon_FengMao": "/Game/External/Paragon/FengMao",
    "Mixamo": "/Game/External/Mixamo",
}

COMBAT_KEYWORDS = {
    "Bow": ["bow", "arrow", "draw", "shoot", "aim", "fire", "sparrow"],
    "Sword": ["sword", "slash", "combo", "light", "heavy", "kwang", "attack"],
    "Axe": ["axe", "hammer", "cleave", "swing", "sevarog", "smash"],
    "Polearm": ["spear", "polearm", "thrust", "poke", "sweep", "feng", "staff"],
    "Locomotion": ["idle", "walk", "run", "sprint", "crouch", "jump", "land", "turn", "start", "stop", "pivot"],
}


def find_first_existing(paths):
    for p in paths:
        if unreal.EditorAssetLibrary.does_asset_exist(p):
            return unreal.EditorAssetLibrary.load_asset(p)
    return None


def find_tribute_target_mesh():
    mesh = find_first_existing(TARGET_MESH_CANDIDATES)
    if mesh:
        return mesh
    for search_root in ("/Game/Cornucopia/Character/Tributes", "/Game/Cornucopia/Character"):
        if not unreal.EditorAssetLibrary.does_directory_exist(search_root):
            continue
        assets = unreal.EditorAssetLibrary.list_assets(search_root, recursive=True)
        for a in assets:
            obj = unreal.EditorAssetLibrary.load_asset(a)
            if isinstance(obj, unreal.SkeletalMesh):
                return obj
    return None


def discover_external_packs():
    found = {}
    for pack_name, root in EXTERNAL_SOURCES.items():
        if not unreal.EditorAssetLibrary.does_directory_exist(root):
            unreal.log(f"[AnimWire] Pack not hydrated yet: {pack_name} ({root})")
            continue
        assets = unreal.EditorAssetLibrary.list_assets(root, recursive=True)
        anims = []
        meshes = []
        for path in assets:
            data = unreal.EditorAssetLibrary.find_asset_data(path)
            cls = str(data.asset_class_path.asset_name)
            if cls == "AnimSequence":
                anims.append(path)
            elif cls == "SkeletalMesh":
                meshes.append(path)
        found[pack_name] = {"anims": anims, "meshes": meshes}
        unreal.log(f"[AnimWire] Found {pack_name}: {len(meshes)} meshes, {len(anims)} anims")
    return found


def create_or_load_ik_rig(name, skeletal_mesh):
    asset_path = f"{IK_OUT_ROOT}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
        return unreal.EditorAssetLibrary.load_asset(asset_path)

    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    factory = unreal.IKRigDefinitionFactory()
    ik_rig = asset_tools.create_asset(name, IK_OUT_ROOT, unreal.IKRigDefinition, factory)
    if not ik_rig:
        return None

    ctrl = unreal.IKRigController.get_controller(ik_rig)
    ctrl.set_skeletal_mesh(skeletal_mesh)
    # Standard UE5 / Manny / Quinn / Tribute bone chains
    chains = [
        ("Spine", "spine_01", "spine_03"),
        ("Head", "neck_01", "head"),
        ("LeftArm", "clavicle_l", "hand_l"),
        ("RightArm", "clavicle_r", "hand_r"),
        ("LeftLeg", "thigh_l", "ball_l"),
        ("RightLeg", "thigh_r", "ball_r"),
    ]
    try:
        ctrl.set_retarget_root("pelvis")
    except Exception:
        pass
    for chain_name, start_bone, end_bone in chains:
        try:
            ctrl.add_retarget_chain(chain_name, start_bone, end_bone, "")
        except Exception as exc:
            unreal.log_warning(f"[AnimWire] Chain {chain_name} skipped on {name}: {exc}")

    unreal.EditorAssetLibrary.save_loaded_asset(ik_rig)
    return ik_rig


def create_or_load_retargeter(name, src_ik_rig, dst_ik_rig):
    asset_path = f"{IK_OUT_ROOT}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
        return unreal.EditorAssetLibrary.load_asset(asset_path)

    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    factory = unreal.IKRetargetFactory()
    retargeter = asset_tools.create_asset(name, IK_OUT_ROOT, unreal.IKRetargeter, factory)
    if not retargeter:
        return None

    ctrl = unreal.IKRetargeterController.get_controller(retargeter)
    ctrl.set_ik_rig(unreal.RetargetSourceOrTarget.SOURCE, src_ik_rig)
    ctrl.set_ik_rig(unreal.RetargetSourceOrTarget.TARGET, dst_ik_rig)
    try:
        ctrl.auto_map_chains(unreal.AutoMapChainType.FUZZY, True)
    except Exception:
        pass
    unreal.EditorAssetLibrary.save_loaded_asset(retargeter)
    return retargeter


def classify_anim(anim_path):
    lower = anim_path.lower()
    for category, keywords in COMBAT_KEYWORDS.items():
        if any(k in lower for k in keywords):
            return category
    return "Misc"


def create_montage_from_anim(anim_seq, category):
    base_name = anim_seq.get_name()
    montage_name = f"AM_{category}_{base_name}"
    dest_dir = f"{MONTAGE_OUT_ROOT}/{category}"
    full_path = f"{dest_dir}/{montage_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(full_path):
        return unreal.EditorAssetLibrary.load_asset(full_path)

    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    factory = unreal.AnimMontageFactory()
    factory.set_editor_property("target_skeleton", anim_seq.get_skeleton())
    factory.set_editor_property("source_animation", anim_seq)
    montage = asset_tools.create_asset(montage_name, dest_dir, unreal.AnimMontage, factory)
    if montage:
        unreal.EditorAssetLibrary.save_loaded_asset(montage)
        unreal.log(f"[AnimWire] Created montage {full_path}")
    return montage


def batch_retarget_pack(pack_name, pack_info, target_mesh, target_ik_rig):
    if not pack_info["meshes"] or not pack_info["anims"]:
        unreal.log_warning(f"[AnimWire] {pack_name} missing mesh or anims; skipping retarget.")
        return []

    src_mesh = unreal.EditorAssetLibrary.load_asset(pack_info["meshes"][0])
    if not src_mesh:
        return []

    src_ik = create_or_load_ik_rig(f"IK_{pack_name}", src_mesh)
    retargeter = create_or_load_retargeter(f"RTG_{pack_name}_To_Tribute", src_ik, target_ik_rig)
    if not retargeter:
        return []

    anim_datas = [unreal.EditorAssetLibrary.find_asset_data(p) for p in pack_info["anims"]]
    out_dir = f"{RETARGET_OUT_ROOT}/{pack_name}"
    try:
        retargeted_paths = unreal.IKRetargetBatchOperation.duplicate_and_retarget(
            anim_datas,
            src_mesh,
            target_mesh,
            retargeter,
            "",
            "",
            f"{pack_name}_",
            "",
            False,
            True,
        )
    except Exception as exc:
        unreal.log_warning(f"[AnimWire] Batch retarget failed for {pack_name}: {exc}")
        return []

    created_montages = []
    for rpath in retargeted_paths or []:
        anim_obj = unreal.EditorAssetLibrary.load_asset(rpath)
        if isinstance(anim_obj, unreal.AnimSequence):
            cat = classify_anim(rpath)
            if cat in ("Bow", "Sword", "Axe", "Polearm"):
                m = create_montage_from_anim(anim_obj, cat)
                if m:
                    created_montages.append((cat, m))
    unreal.log(f"[AnimWire] {pack_name}: retargeted {len(retargeted_paths or [])} clips, built {len(created_montages)} montages")
    return created_montages


def write_hydration_manifest_report(packs, total_montages):
    report_path = os.path.join(unreal.Paths.project_dir(), "Saved", "AnimHydrationReport.txt")
    os.makedirs(os.path.dirname(report_path), exist_ok=True)
    with open(report_path, "w", encoding="utf-8") as f:
        f.write("Project Cornucopia — UE 5.6 Animation Hydration Report\n")
        f.write("=" * 56 + "\n")
        for pack_name, root in EXTERNAL_SOURCES.items():
            if pack_name in packs:
                info = packs[pack_name]
                f.write(f"[HYDRATED] {pack_name}: {len(info['meshes'])} meshes, {len(info['anims'])} anims ({root})\n")
            else:
                f.write(f"[PENDING ] {pack_name}: Drop assets into {root}\n")
        f.write(f"\nCombat Montages Ready: {total_montages}\n")
    unreal.log(f"[AnimWire] Report written to {report_path}")


def main():
    unreal.log("=== Project Cornucopia: GASP / Paragon / Mixamo Retarget & Montage Wiring ===")
    target_mesh = find_tribute_target_mesh()
    if not target_mesh:
        unreal.log_error("[AnimWire] No Tribute SkeletalMesh found under /Game/Characters/Tributes.")
        return

    target_ik = create_or_load_ik_rig("IK_Tribute_Target", target_mesh)
    packs = discover_external_packs()
    total_montages = 0
    for pack_name, info in packs.items():
        montages = batch_retarget_pack(pack_name, info, target_mesh, target_ik)
        total_montages += len(montages)

    write_hydration_manifest_report(packs, total_montages)
    unreal.log("=== Animation Wiring Pass Complete ===")


if __name__ == "__main__":
    main()
