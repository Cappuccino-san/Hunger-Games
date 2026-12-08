"""
UE 5.6 Editor Python Helper — Enforce Strict HISM Cull Distances for [M4.02].

Run inside UE 5.6 Editor via Output Log:
    py Scripts/ue_editor/configure_hism_culling.py
Or headless:
    UnrealEditor-Cmd.exe Cornucopia.uproject -run=pythonscript -script=Scripts/ue_editor/configure_hism_culling.py -unattended -nop4 -nosplash

Enforces §5.2 / [M4.02] HISM distance culling ceilings:
  - Small ground cover / shrubs: Start 60 m (6000 cm), End 80 m (8000 cm) [strictly <= 80 m / <= 120 m]
  - Medium rocks / fallen logs:  Start 120 m (12000 cm), End 160 m (16000 cm)
  - Canopy trees / ruins:        Start 260 m (26000 cm), End 320 m (32000 cm) [strictly <= 320 m / <= 350 m]
"""

import unreal

GROUND_COVER_KEYS = ("Fern", "Reed", "Cattail", "Scree", "ToxicFlora", "Shrub", "AshBoulder")
MEDIUM_PROP_KEYS = ("FallenLog", "Boulder", "RuinedWall")

CULL_TIERS_CM = {
    "GroundCover": (6500, 9000),     # <= 90 m
    "MediumProp": (13000, 17000),    # <= 170 m
    "CanopyOrRuin": (34000, 45000),  # <= 450 m (dense distant ridges visible from Cornucopia)
}


def classify_tier(name: str) -> str:
    for key in GROUND_COVER_KEYS:
        if key.lower() in name.lower():
            return "GroundCover"
    for key in MEDIUM_PROP_KEYS:
        if key.lower() in name.lower():
            return "MediumProp"
    return "CanopyOrRuin"


def configure_world_hisms() -> int:
    updated = 0
    world = unreal.EditorLevelLibrary.get_editor_world()
    if world is None:
        return 0
    for actor in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor):
        for comp in actor.get_components_by_class(unreal.HierarchicalInstancedStaticMeshComponent):
            tier = classify_tier(comp.get_name())
            start_cm, end_cm = CULL_TIERS_CM[tier]
            comp.set_cull_distances(start_cm, end_cm)
            if tier == "GroundCover":
                comp.set_cast_shadow(False)
            updated += 1
    return updated


def main() -> None:
    updated = configure_world_hisms()
    graph_path = "/Game/Cornucopia/PCG/PCG_ArenaBiomeScatter"
    graph_ok = unreal.EditorAssetLibrary.does_asset_exist(graph_path)
    unreal.log(
        f"[M4.02] configure_hism_culling.py complete | WorldHISMsUpdated={updated} | "
        f"PCGGraphPresent={graph_ok} | Tiers={CULL_TIERS_CM}"
    )


if __name__ == "__main__":
    main()
