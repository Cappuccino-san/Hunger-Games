"""
UE 5.6 Editor Python Helper — Enforces <= 2048 px MaxTextureSize ceiling across
all project and hydrated external textures under /Game/Cornucopia and /Game/External
to protect the 7.0 GB VRAM budget (§1.5 Failure Mode #7 / [M4.01]).

Run inside UE 5.6 Editor via Output Log:
    py Scripts/ue_editor/configure_biome_textures.py
Or headless:
    UnrealEditor-Cmd.exe Cornucopia.uproject -run=pythonscript -script=Scripts/ue_editor/configure_biome_textures.py -unattended -nop4 -nosplash
"""

import unreal

TARGET_ROOTS = ("/Game/Cornucopia", "/Game/External")
MAX_TEXTURE_SIZE = 2048


def clamp_textures_under_roots() -> dict[str, int]:
    asset_lib = unreal.EditorAssetLibrary
    total_scanned = 0
    modified_count = 0
    violations_remaining = 0

    for root in TARGET_ROOTS:
        if not asset_lib.does_directory_exist(root):
            unreal.log(f"[Cornucopia] Directory {root} does not exist yet (skipping until hydrated).")
            continue

        asset_paths = asset_lib.list_assets(root, recursive=True, include_folder=False)
        for path in asset_paths:
            asset = asset_lib.load_asset(path)
            if not isinstance(asset, unreal.Texture2D):
                continue

            total_scanned += 1
            current_max = int(asset.get_editor_property("max_texture_size"))
            size_x = int(asset.blueprint_get_size_x())
            size_y = int(asset.blueprint_get_size_y())

            needs_clamp = (current_max == 0 and (size_x > MAX_TEXTURE_SIZE or size_y > MAX_TEXTURE_SIZE)) or (
                current_max > MAX_TEXTURE_SIZE
            )
            # For /Game/External Megascans packs, always enforce an explicit <= 2048 cap even when current_max == 0
            if root == "/Game/External" and (current_max == 0 or current_max > MAX_TEXTURE_SIZE):
                needs_clamp = True

            if needs_clamp:
                asset.set_editor_property("max_texture_size", MAX_TEXTURE_SIZE)
                asset_lib.save_loaded_asset(asset, only_if_is_dirty=True)
                modified_count += 1
                current_max = int(asset.get_editor_property("max_texture_size"))

            effective_x = min(size_x, current_max) if current_max > 0 else size_x
            effective_y = min(size_y, current_max) if current_max > 0 else size_y
            if effective_x > MAX_TEXTURE_SIZE or effective_y > MAX_TEXTURE_SIZE:
                unreal.log_error(
                    f"[Cornucopia] Texture ceiling violation: {path} effective={effective_x}x{effective_y} > {MAX_TEXTURE_SIZE}px"
                )
                violations_remaining += 1

    unreal.log(
        f"[Cornucopia] Texture ceiling audit complete: scanned={total_scanned}, clamped={modified_count}, "
        f"violations={violations_remaining} (limit={MAX_TEXTURE_SIZE}px)."
    )
    if violations_remaining > 0:
        raise RuntimeError(f"{violations_remaining} textures exceed the {MAX_TEXTURE_SIZE}px ceiling.")

    return {
        "scanned": total_scanned,
        "clamped": modified_count,
        "violations": violations_remaining,
    }


if __name__ == "__main__":
    clamp_textures_under_roots()
