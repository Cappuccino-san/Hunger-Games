"""
UE 5.6 Editor Python Helper — Enforces <= 2048 px MaxTextureSize ceiling across
hydrated Content/External/ Megascans and weapon packs to protect the 7.0 GB VRAM budget.
"""

import unreal

TARGET_ROOT = "/Game/External"
MAX_TEXTURE_SIZE = 2048


def clamp_external_textures() -> None:
    asset_lib = unreal.EditorAssetLibrary
    if not asset_lib.does_directory_exist(TARGET_ROOT):
        unreal.log_warning(f"[Cornucopia] {TARGET_ROOT} does not exist yet. Hydrate MANIFEST.json packs first.")
        return

    asset_paths = asset_lib.list_assets(TARGET_ROOT, recursive=True, include_folder=False)
    modified_count = 0

    for path in asset_paths:
        asset = asset_lib.load_asset(path)
        if isinstance(asset, unreal.Texture2D):
            current_max = asset.get_editor_property("max_texture_size")
            if current_max == 0 or current_max > MAX_TEXTURE_SIZE:
                asset.set_editor_property("max_texture_size", MAX_TEXTURE_SIZE)
                asset_lib.save_loaded_asset(asset, only_if_is_dirty=True)
                modified_count += 1

    unreal.log(f"[Cornucopia] Clamped {modified_count} Texture2D assets under {TARGET_ROOT} to <= {MAX_TEXTURE_SIZE}px.")


if __name__ == "__main__":
    clamp_external_textures()
