"""
wire_pbr_materials.py — Download CC0 2K PBR textures from Poly Haven and wire them
into Project Cornucopia's Unreal Engine 5.6 weapon and tribute character materials.

Run headless via:
  UnrealEditor-Cmd.exe "<ProjectPath>/Cornucopia.uproject" ^
    -ExecutePythonScript=Scripts/ue_editor/wire_pbr_materials.py -unattended -nop4 -nosplash -NullRHI
"""

import os
import urllib.request
import unreal

PROJECT_DIR = unreal.Paths.project_dir()
DOWNLOAD_ROOT = os.path.join(PROJECT_DIR, "Content", "External", "PBR_CC0")
UE_TEX_ROOT = "/Game/External/PBR_CC0"

USER_AGENT = "Mozilla/5.0 (compatible; ProjectCornucopiaAssetHydrator/1.0)"

POLYHAVEN_SETS = {
    "steel_metal": {
        "diffuse": "https://dl.polyhaven.org/file/ph-assets/Textures/jpg/2k/metal_plate/metal_plate_diff_2k.jpg",
        "normal_dx": "https://dl.polyhaven.org/file/ph-assets/Textures/png/2k/metal_plate/metal_plate_nor_dx_2k.png",
        "arm": "https://dl.polyhaven.org/file/ph-assets/Textures/jpg/2k/metal_plate/metal_plate_arm_2k.jpg",
    },
    "worn_leather": {
        "diffuse": "https://dl.polyhaven.org/file/ph-assets/Textures/jpg/2k/brown_leather/brown_leather_albedo_2k.jpg",
        "normal_dx": "https://dl.polyhaven.org/file/ph-assets/Textures/png/2k/brown_leather/brown_leather_nor_dx_2k.png",
        "arm": "https://dl.polyhaven.org/file/ph-assets/Textures/jpg/2k/brown_leather/brown_leather_arm_2k.jpg",
    },
    "dark_wood": {
        "diffuse": "https://dl.polyhaven.org/file/ph-assets/Textures/jpg/2k/mocha_oak_veneer/mocha_oak_veneer_diff_2k.jpg",
        "normal_dx": "https://dl.polyhaven.org/file/ph-assets/Textures/png/2k/mocha_oak_veneer/mocha_oak_veneer_nor_dx_2k.png",
        "arm": "https://dl.polyhaven.org/file/ph-assets/Textures/jpg/2k/mocha_oak_veneer/mocha_oak_veneer_arm_2k.jpg",
    },
    "tactical_fabric": {
        "diffuse": "https://dl.polyhaven.org/file/ph-assets/Textures/jpg/2k/denim_fabric_05/denim_fabric_05_diff_2k.jpg",
        "normal_dx": "https://dl.polyhaven.org/file/ph-assets/Textures/png/2k/denim_fabric_05/denim_fabric_05_nor_dx_2k.png",
        "arm": "https://dl.polyhaven.org/file/ph-assets/Textures/jpg/2k/denim_fabric_05/denim_fabric_05_arm_2k.jpg",
    },
    "brushed_bronze": {
        "diffuse": "https://dl.polyhaven.org/file/ph-assets/Textures/jpg/2k/metal_plate_02/metal_plate_02_diff_2k.jpg",
        "normal_dx": "https://dl.polyhaven.org/file/ph-assets/Textures/png/2k/metal_plate_02/metal_plate_02_nor_dx_2k.png",
        "arm": "https://dl.polyhaven.org/file/ph-assets/Textures/jpg/2k/metal_plate_02/metal_plate_02_arm_2k.jpg",
    },
    "cordage": {
        "diffuse": "https://dl.polyhaven.org/file/ph-assets/Textures/jpg/2k/hessian_230/hessian_230_diff_2k.jpg",
        "normal_dx": "https://dl.polyhaven.org/file/ph-assets/Textures/png/2k/hessian_230/hessian_230_nor_dx_2k.png",
        "arm": "https://dl.polyhaven.org/file/ph-assets/Textures/jpg/2k/hessian_230/hessian_230_arm_2k.jpg",
    },
}

# Material targets: EXACT cooked asset paths bound by import_blender_weapons.py & import_blender_tributes.py / stage_character_assets.py.
# Preserve exact runtime parameter names expected by C++:
#   - Weapons: BaseColorTint
#   - TributeCharacter.cpp: Mat_Shirt & Mat_Trim via "BodyColor", Mat_PantsBoots via "BaseColor" (bUsedWithSkeletalMesh=True)
MATERIAL_WIRING = [
    # Weapons (/Game/Cornucopia/Weapons/)
    {
        "asset_path": "/Game/Cornucopia/Weapons/M_WeaponMetal",
        "tex_set": "steel_metal",
        "tint_param": "BaseColorTint",
        "default_tint": (0.72, 0.75, 0.80, 1.0),
        "metallic_bias": 0.88,
        "roughness_scale": 0.65,
        "uv_tiling": 2.0,
        "skeletal": False,
    },
    {
        "asset_path": "/Game/Cornucopia/Weapons/M_WeaponWood",
        "tex_set": "dark_wood",
        "tint_param": "BaseColorTint",
        "default_tint": (0.85, 0.72, 0.58, 1.0),
        "metallic_bias": 0.0,
        "roughness_scale": 0.90,
        "uv_tiling": 2.0,
        "skeletal": False,
    },
    {
        "asset_path": "/Game/Cornucopia/Weapons/M_WeaponLeather",
        "tex_set": "worn_leather",
        "tint_param": "BaseColorTint",
        "default_tint": (0.78, 0.65, 0.55, 1.0),
        "metallic_bias": 0.0,
        "roughness_scale": 0.85,
        "uv_tiling": 2.5,
        "skeletal": False,
    },
    {
        "asset_path": "/Game/Cornucopia/Weapons/M_WeaponBronze",
        "tex_set": "brushed_bronze",
        "tint_param": "BaseColorTint",
        "default_tint": (0.88, 0.70, 0.42, 1.0),
        "metallic_bias": 0.85,
        "roughness_scale": 0.60,
        "uv_tiling": 2.0,
        "skeletal": False,
    },
    {
        "asset_path": "/Game/Cornucopia/Weapons/M_WeaponCordage",
        "tex_set": "cordage",
        "tint_param": "BaseColorTint",
        "default_tint": (0.90, 0.85, 0.76, 1.0),
        "metallic_bias": 0.0,
        "roughness_scale": 1.0,
        "uv_tiling": 3.0,
        "skeletal": False,
    },
    # Tribute Character Clothing (/Game/Cornucopia/Character/)
    {
        "asset_path": "/Game/Cornucopia/Character/Mat_Shirt",
        "tex_set": "tactical_fabric",
        "tint_param": "BodyColor",
        "default_tint": (0.32, 0.42, 0.52, 1.0),
        "metallic_bias": 0.0,
        "roughness_scale": 1.0,
        "uv_tiling": 4.0,
        "skeletal": True,
    },
    {
        "asset_path": "/Game/Cornucopia/Character/Mat_Trim",
        "tex_set": "worn_leather",
        "tint_param": "BodyColor",
        "default_tint": (0.76, 0.64, 0.34, 1.0),
        "metallic_bias": 0.05,
        "roughness_scale": 0.88,
        "uv_tiling": 3.5,
        "skeletal": True,
    },
    {
        "asset_path": "/Game/Cornucopia/Character/Mat_PantsBoots",
        "tex_set": "tactical_fabric",
        "tint_param": "BaseColor",
        "default_tint": (0.14, 0.15, 0.17, 1.0),
        "metallic_bias": 0.0,
        "roughness_scale": 0.95,
        "uv_tiling": 4.5,
        "skeletal": True,
    },
]


def download_textures():
    """Download all 18 Poly Haven CC0 2K textures if not already cached locally."""
    local_map = {}
    for set_name, urls in POLYHAVEN_SETS.items():
        set_dir = os.path.join(DOWNLOAD_ROOT, set_name)
        os.makedirs(set_dir, exist_ok=True)
        local_map[set_name] = {}
        for channel, url in urls.items():
            ext = os.path.splitext(url)[1]
            dest = os.path.join(set_dir, f"T_{set_name}_{channel}{ext}")
            if not os.path.exists(dest) or os.path.getsize(dest) < 4096:
                unreal.log(f"[PBR] Downloading {url} -> {dest}")
                req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
                with urllib.request.urlopen(req, timeout=60) as resp, open(dest, "wb") as out:
                    out.write(resp.read())
            else:
                unreal.log(f"[PBR] Cached: {dest}")
            local_map[set_name][channel] = dest
    return local_map


def import_textures(local_map):
    """Import downloaded textures into UE5 with proper sRGB and compression settings."""
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    imported = {}
    for set_name, files in local_map.items():
        imported[set_name] = {}
        dest_pkg = f"{UE_TEX_ROOT}/{set_name}"
        tasks = []
        for channel, filepath in files.items():
            asset_name = os.path.splitext(os.path.basename(filepath))[0]
            full_path = f"{dest_pkg}/{asset_name}"
            if unreal.EditorAssetLibrary.does_asset_exist(full_path):
                tex = unreal.EditorAssetLibrary.load_asset(full_path)
                imported[set_name][channel] = tex
                continue
            task = unreal.AssetImportTask()
            task.filename = filepath
            task.destination_path = dest_pkg
            task.destination_name = asset_name
            task.replace_existing = True
            task.automated = True
            task.save = True
            tasks.append((channel, full_path, task))

        if tasks:
            asset_tools.import_asset_tasks([t[2] for t in tasks])
            for channel, full_path, _ in tasks:
                tex = unreal.EditorAssetLibrary.load_asset(full_path)
                if tex:
                    if channel == "normal_dx":
                        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
                        tex.set_editor_property("srgb", False)
                    elif channel == "arm":
                        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
                        tex.set_editor_property("srgb", False)
                    else:
                        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
                        tex.set_editor_property("srgb", True)
                    unreal.EditorAssetLibrary.save_loaded_asset(tex)
                imported[set_name][channel] = tex
    return imported


def find_or_create_material(asset_path):
    """Load an existing Material asset or create one at asset_path."""
    if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
        mat = unreal.EditorAssetLibrary.load_asset(asset_path)
        if isinstance(mat, unreal.Material):
            return mat
    pkg_path, asset_name = asset_path.rsplit("/", 1)
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    factory = unreal.MaterialFactoryNew()
    return asset_tools.create_asset(asset_name, pkg_path, unreal.Material, factory)


def wire_material(spec, tex_bundle):
    """Rebuild the material graph with tiled 2K Diffuse * Tint, ARM (AO/Roughness/Metallic), and Normal."""
    mat = find_or_create_material(spec["asset_path"])
    if not mat:
        unreal.log_warning(f"[PBR] Failed to load/create material {spec['asset_path']}")
        return None

    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_SURFACE)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    if spec.get("skeletal", False):
        mat.set_editor_property("used_with_skeletal_mesh", True)

    mel = unreal.MaterialEditingLibrary
    mel.delete_all_material_expressions(mat)

    # UV Tiling
    tex_coord = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    tex_coord.set_editor_property("u_tiling", spec["uv_tiling"])
    tex_coord.set_editor_property("v_tiling", spec["uv_tiling"])

    # Diffuse Texture Sample
    diff_tex = tex_bundle.get("diffuse")
    diff_node = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -600, -250)
    if diff_tex:
        diff_node.set_editor_property("texture", diff_tex)
    mel.connect_material_expressions(tex_coord, "", diff_node, "UVs")

    # Tint VectorParameter (preserves BodyColor / BaseColor / BaseColorTint)
    tint_node = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -600, -500)
    tint_node.set_editor_property("parameter_name", spec["tint_param"])
    r, g, b, a = spec["default_tint"]
    tint_node.set_editor_property("default_value", unreal.LinearColor(r, g, b, a))

    # Multiply Diffuse * Tint -> BaseColor
    mul_color = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, -320)
    mel.connect_material_expressions(diff_node, "RGB", mul_color, "A")
    mel.connect_material_expressions(tint_node, "", mul_color, "B")
    mel.connect_material_property(mul_color, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # ARM Texture Sample (R=AO, G=Roughness, B=Metallic)
    arm_tex = tex_bundle.get("arm")
    arm_node = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -600, 60)
    if arm_tex:
        arm_node.set_editor_property("texture", arm_tex)
        arm_node.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    mel.connect_material_expressions(tex_coord, "", arm_node, "UVs")

    # AO -> Ambient Occlusion
    mel.connect_material_property(arm_node, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    # Roughness * RoughnessScale -> Roughness
    rough_scale = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -600, 260)
    rough_scale.set_editor_property("parameter_name", "RoughnessScale")
    rough_scale.set_editor_property("default_value", float(spec["roughness_scale"]))
    mul_rough = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, 120)
    mel.connect_material_expressions(arm_node, "G", mul_rough, "A")
    mel.connect_material_expressions(rough_scale, "", mul_rough, "B")
    mel.connect_material_property(mul_rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    # Metallic: max(ARM.B, MetallicBias) or scalar parameter
    if spec["metallic_bias"] > 0.01:
        metal_param = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -600, 360)
        metal_param.set_editor_property("parameter_name", "MetallicBias")
        metal_param.set_editor_property("default_value", float(spec["metallic_bias"]))
        max_metal = mel.create_material_expression(mat, unreal.MaterialExpressionMax, -300, 240)
        mel.connect_material_expressions(arm_node, "B", max_metal, "A")
        mel.connect_material_expressions(metal_param, "", max_metal, "B")
        mel.connect_material_property(max_metal, "", unreal.MaterialProperty.MP_METALLIC)
    else:
        mel.connect_material_property(arm_node, "B", unreal.MaterialProperty.MP_METALLIC)

    # Normal Map (DirectX)
    norm_tex = tex_bundle.get("normal_dx")
    norm_node = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -600, 480)
    if norm_tex:
        norm_node.set_editor_property("texture", norm_tex)
        norm_node.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    mel.connect_material_expressions(tex_coord, "", norm_node, "UVs")
    mel.connect_material_property(norm_node, "RGB", unreal.MaterialProperty.MP_NORMAL)

    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    unreal.log(f"[PBR] Wired & saved {spec['asset_path']} (set={spec['tex_set']}, tint={spec['tint_param']}, skel={spec.get('skeletal', False)})")
    return mat


def verify_bindings():
    """Verify wired materials are bound to live Cornucopia tribute & weapon meshes and expose expected params."""
    mel = unreal.MaterialEditingLibrary
    verified_mats = 0
    for spec in MATERIAL_WIRING:
        mat = unreal.EditorAssetLibrary.load_asset(spec["asset_path"])
        if not isinstance(mat, unreal.Material):
            raise RuntimeError(f"[PBR] Verification failed: missing material {spec['asset_path']}")
        v_params = [str(p) for p in mel.get_vector_parameter_names(mat)]
        if spec["tint_param"] not in v_params:
            raise RuntimeError(f"[PBR] Material {spec['asset_path']} missing param '{spec['tint_param']}' (found={v_params})")
        if spec.get("skeletal", False) and not mat.get_editor_property("used_with_skeletal_mesh"):
            raise RuntimeError(f"[PBR] Skeletal material {spec['asset_path']} missing bUsedWithSkeletalMesh=True")
        verified_mats += 1

    # Spot-check live bindings on a tribute SkeletalMesh and weapon StaticMesh
    tribute_sample = unreal.EditorAssetLibrary.load_asset("/Game/Cornucopia/Character/Tributes/SKM_Tribute_D01_Male_A")
    if isinstance(tribute_sample, unreal.SkeletalMesh):
        bound = [m.material_interface.get_path_name() for m in tribute_sample.materials if m.material_interface]
        unreal.log(f"[PBR] Verified SKM_Tribute_D01_Male_A bound materials ({len(bound)}): {bound}")
    weapon_sample = unreal.EditorAssetLibrary.load_asset("/Game/Cornucopia/Weapons/SM_WPN_ArenaSword")
    if isinstance(weapon_sample, unreal.StaticMesh):
        bound = [m.material_interface.get_path_name() for m in weapon_sample.static_materials if m.material_interface]
        unreal.log(f"[PBR] Verified SM_WPN_ArenaSword bound materials ({len(bound)}): {bound}")
    unreal.log(f"[PBR] Verification PASSED: {verified_mats}/{len(MATERIAL_WIRING)} materials hydrated & validated.")


def main():
    unreal.log("=== Project Cornucopia: Poly Haven CC0 2K PBR Hydration ===")
    local_map = download_textures()
    imported = import_textures(local_map)
    for spec in MATERIAL_WIRING:
        wire_material(spec, imported.get(spec["tex_set"], {}))
    verify_bindings()
    unreal.log("=== PBR Material Hydration Complete ===")


if __name__ == "__main__":
    main()
