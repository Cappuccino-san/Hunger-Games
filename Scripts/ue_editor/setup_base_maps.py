"""
UE 5.6 Editor Python Helper — Deterministic [M1.04] Base Map, Enhanced Input & Tribute BP Setup.
Run inside UE 5.6 Editor via Output Log:
    py Scripts/ue_editor/setup_base_maps.py
Or headless:
    UnrealEditor-Cmd.exe Cornucopia.uproject -run=pythonscript -script=Scripts/ue_editor/setup_base_maps.py -unattended -nop4 -nosplash

Creates / updates:
  1. /Game/Cornucopia/Input/IA_* + IMC_TributeDefault (Enhanced Input assets)
  2. /Game/Cornucopia/Blueprints/BP_TributeCharacter (strictly Data-Only BP inheriting ATributeCharacter)
  3. /Game/Cornucopia/Maps/L_ArenaRuntime (lit empty runtime level: DirectionalLight, SkyAtmosphere,
     SkyLight, ExponentialHeightFog, PostProcessVolume, 1100 m x 1100 m x 400 m NavMeshBoundsVolume,
     no static floor, ACornucopiaGameMode configured)
"""

import os
import unreal

INPUT_PACKAGE_PATH = "/Game/Cornucopia/Input"
BLUEPRINTS_PACKAGE_PATH = "/Game/Cornucopia/Blueprints"
MAPS_PACKAGE_PATH = "/Game/Cornucopia/Maps"
ARENA_MAP_OBJECT_PATH = f"{MAPS_PACKAGE_PATH}/L_ArenaRuntime"
TRIBUTE_BP_NAME = "BP_TributeCharacter"
TRIBUTE_BP_OBJECT_PATH = f"{BLUEPRINTS_PACKAGE_PATH}/{TRIBUTE_BP_NAME}"


def _ensure_directory(package_path: str) -> None:
    if not unreal.EditorAssetLibrary.does_directory_exist(package_path):
        unreal.EditorAssetLibrary.make_directory(package_path)


def _load_or_create_input_action(
    asset_tools: unreal.AssetTools,
    asset_name: str,
    value_type: unreal.InputActionValueType,
) -> unreal.InputAction:
    object_path = f"{INPUT_PACKAGE_PATH}/{asset_name}"
    existing = unreal.EditorAssetLibrary.load_asset(object_path)
    if existing is not None:
        action = existing
    else:
        factory = unreal.InputAction_Factory()
        action = asset_tools.create_asset(asset_name, INPUT_PACKAGE_PATH, unreal.InputAction, factory)
    if action is None:
        raise RuntimeError(f"Failed to create or load InputAction: {object_path}")

    action.set_editor_property("value_type", value_type)
    unreal.EditorAssetLibrary.save_loaded_asset(action, only_if_is_dirty=False)
    return action


def create_enhanced_input_assets() -> dict[str, object]:
    _ensure_directory(INPUT_PACKAGE_PATH)
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

    ia_move = _load_or_create_input_action(asset_tools, "IA_Move", unreal.InputActionValueType.AXIS2D)
    ia_look = _load_or_create_input_action(asset_tools, "IA_Look", unreal.InputActionValueType.AXIS2D)
    ia_jump = _load_or_create_input_action(asset_tools, "IA_Jump", unreal.InputActionValueType.BOOLEAN)
    ia_sprint = _load_or_create_input_action(asset_tools, "IA_Sprint", unreal.InputActionValueType.BOOLEAN)
    ia_walk = _load_or_create_input_action(asset_tools, "IA_WalkToggle", unreal.InputActionValueType.BOOLEAN)
    ia_crouch = _load_or_create_input_action(asset_tools, "IA_CrouchSlide", unreal.InputActionValueType.BOOLEAN)
    ia_aim = _load_or_create_input_action(asset_tools, "IA_Aim", unreal.InputActionValueType.BOOLEAN)
    ia_stance = _load_or_create_input_action(asset_tools, "IA_CameraStance", unreal.InputActionValueType.BOOLEAN)

    imc_path = f"{INPUT_PACKAGE_PATH}/IMC_TributeDefault"
    imc = unreal.EditorAssetLibrary.load_asset(imc_path)
    if imc is None:
        imc_factory = unreal.InputMappingContext_Factory()
        imc = asset_tools.create_asset("IMC_TributeDefault", INPUT_PACKAGE_PATH, unreal.InputMappingContext, imc_factory)
    if imc is None:
        raise RuntimeError(f"Failed to create or load InputMappingContext: {imc_path}")

    imc.unmap_all()

    def make_key(key_name: str) -> unreal.Key:
        k = unreal.Key()
        k.import_text(key_name)
        return k

    def make_swizzle_yxz() -> unreal.InputModifierSwizzleAxis:
        mod = unreal.InputModifierSwizzleAxis(outer=imc)
        mod.order = unreal.InputAxisSwizzle.YXZ
        return mod

    def make_negate_all() -> unreal.InputModifierNegate:
        # InputModifierNegate defaults to bX=True, bY=True, bZ=True
        return unreal.InputModifierNegate(outer=imc)

    def add_mapping(
        action: unreal.InputAction,
        key_name: str,
        modifiers: list[unreal.InputModifier] | None = None,
    ) -> unreal.EnhancedActionKeyMapping:
        mapping = unreal.EnhancedActionKeyMapping()
        mapping.action = action
        mapping.key = make_key(key_name)
        if modifiers:
            mapping.modifiers = modifiers
        return mapping

    mappings = [
        # WASD + Gamepad Left Stick -> IA_Move
        add_mapping(ia_move, "W", [make_swizzle_yxz()]),
        add_mapping(ia_move, "S", [make_swizzle_yxz(), make_negate_all()]),
        add_mapping(ia_move, "D"),
        add_mapping(ia_move, "A", [make_negate_all()]),
        add_mapping(ia_move, "Gamepad_Left2D"),
        # Mouse2D & Gamepad Right Stick -> IA_Look (Y sign handled by ATributePlayerController::bInvertLookY)
        add_mapping(ia_look, "Mouse2D"),
        add_mapping(ia_look, "Gamepad_Right2D"),
        # Actions
        add_mapping(ia_jump, "SpaceBar"),
        add_mapping(ia_jump, "Gamepad_FaceButton_Bottom"),
        add_mapping(ia_sprint, "LeftShift"),
        add_mapping(ia_sprint, "Gamepad_LeftThumbstick"),
        add_mapping(ia_walk, "LeftAlt"),
        add_mapping(ia_crouch, "C"),
        add_mapping(ia_crouch, "LeftControl"),
        add_mapping(ia_crouch, "Gamepad_FaceButton_Right"),
        add_mapping(ia_aim, "RightMouseButton"),
        add_mapping(ia_aim, "Gamepad_LeftTrigger"),
        add_mapping(ia_stance, "V"),
    ]
    imc.set_editor_property("mappings", mappings)

    unreal.EditorAssetLibrary.save_loaded_asset(imc, only_if_is_dirty=False)
    unreal.log(f"[Cornucopia] Authored Enhanced Input assets in {INPUT_PACKAGE_PATH}")
    return {"imc": imc, "actions": [ia_move, ia_look, ia_jump, ia_sprint, ia_walk, ia_crouch, ia_aim, ia_stance]}


def create_tribute_character_blueprint() -> None:
    _ensure_directory(BLUEPRINTS_PACKAGE_PATH)
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

    bp = unreal.EditorAssetLibrary.load_asset(TRIBUTE_BP_OBJECT_PATH)
    if bp is None:
        factory = unreal.BlueprintFactory()
        factory.set_editor_property("parent_class", unreal.TributeCharacter)
        bp = asset_tools.create_asset(TRIBUTE_BP_NAME, BLUEPRINTS_PACKAGE_PATH, unreal.Blueprint, factory)
        if bp is None:
            raise RuntimeError(f"Failed to create Blueprint: {TRIBUTE_BP_OBJECT_PATH}")

    # Strict §1.3 Data-Only Blueprint rule: zero EventGraph logic, no hard External/ references when unhydrated.
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    unreal.EditorAssetLibrary.save_loaded_asset(bp, only_if_is_dirty=False)
    unreal.log(f"[Cornucopia] Authored Data-Only Blueprint: {TRIBUTE_BP_OBJECT_PATH}")


def create_arena_runtime_map() -> None:
    _ensure_directory(MAPS_PACKAGE_PATH)

    level_subsystem = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actor_subsystem = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    if unreal.EditorAssetLibrary.does_asset_exist(ARENA_MAP_OBJECT_PATH):
        loaded = level_subsystem.load_level(ARENA_MAP_OBJECT_PATH)
        if not loaded:
            raise RuntimeError(f"Failed to load existing level at {ARENA_MAP_OBJECT_PATH}")
    else:
        created = level_subsystem.new_level(ARENA_MAP_OBJECT_PATH)
        if not created:
            raise RuntimeError(f"Failed to create new level at {ARENA_MAP_OBJECT_PATH}")

    # Strip any default actors (including any default floor mesh) so the map has ZERO static floor geometry.
    for existing_actor in list(actor_subsystem.get_all_level_actors()):
        if isinstance(existing_actor, (unreal.WorldSettings, unreal.Brush)):
            # Keep default brush / world settings owned by the world itself
            if existing_actor.get_name().startswith("Brush") or isinstance(existing_actor, unreal.WorldSettings):
                continue
        actor_subsystem.destroy_actor(existing_actor)

    # 1. DirectionalLight (Crisp midday sun, Movable, shadows enabled — zero pink/magenta sunset horizon band)
    sun = actor_subsystem.spawn_actor_from_class(
        unreal.DirectionalLight,
        unreal.Vector(0.0, 0.0, 2000.0),
        unreal.Rotator(pitch=-46.0, yaw=-42.0, roll=0.0),
    )
    sun.set_actor_label("Sun_DirectionalLight")
    sun_comp = sun.get_component_by_class(unreal.DirectionalLightComponent)
    if sun_comp is not None:
        sun_comp.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
        sun_comp.set_editor_property("intensity", 9.5)
        sun_comp.set_editor_property("atmosphere_sun_light", True)
        sun_comp.set_editor_property("cast_shadows", True)
        sun_comp.set_editor_property("dynamic_shadow_distance_movable_light", 25000.0)
        sun_comp.set_editor_property("light_color", unreal.Color(255, 250, 240, 255))

    # 2. SkyAtmosphere (crisp natural blue daylight sky + neutral cool ground bounce, zero magenta horizon tint)
    sky_atmo = actor_subsystem.spawn_actor_from_class(
        unreal.SkyAtmosphere,
        unreal.Vector(0.0, 0.0, 0.0),
        unreal.Rotator(0.0, 0.0, 0.0),
    )
    sky_atmo.set_actor_label("Arena_SkyAtmosphere")
    sky_atmo_comp = sky_atmo.get_component_by_class(unreal.SkyAtmosphereComponent)
    if sky_atmo_comp is not None:
        sky_atmo_comp.set_editor_property("ground_albedo", unreal.Color(108, 118, 124, 255))
        sky_atmo_comp.set_editor_property("rayleigh_scattering", unreal.LinearColor(0.175, 0.410, 1.0, 1.0))
        sky_atmo_comp.set_editor_property("mie_scattering_scale", 0.003996)
        sky_atmo_comp.set_editor_property("mie_absorption_scale", 0.000444)
        sky_atmo_comp.set_editor_property("mie_anisotropy", 0.78)
        sky_atmo_comp.set_editor_property("multi_scattering_factor", 1.0)

    # 3. SkyLight (Movable + Real Time Capture for Software Lumen & Tier B Non-RT)
    sky_light = actor_subsystem.spawn_actor_from_class(
        unreal.SkyLight,
        unreal.Vector(0.0, 0.0, 2500.0),
        unreal.Rotator(0.0, 0.0, 0.0),
    )
    sky_light.set_actor_label("Arena_SkyLight")
    sky_comp = sky_light.get_component_by_class(unreal.SkyLightComponent)
    if sky_comp is not None:
        sky_comp.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
        sky_comp.set_editor_property("real_time_capture", True)
        sky_comp.set_editor_property("intensity", 1.0)

    # 4. ExponentialHeightFog (crisp natural daylight sky-blue haze, zero magenta/pink horizon band)
    fog = actor_subsystem.spawn_actor_from_class(
        unreal.ExponentialHeightFog,
        unreal.Vector(0.0, 0.0, 500.0),
        unreal.Rotator(0.0, 0.0, 0.0),
    )
    fog.set_actor_label("Arena_ExponentialHeightFog")
    fog_comp = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
    if fog_comp is not None:
        fog_comp.set_editor_property("fog_density", 0.004)
        fog_comp.set_editor_property("fog_height_falloff", 0.24)
        fog_comp.set_editor_property("fog_max_opacity", 0.55)
        fog_comp.set_editor_property("start_distance", 3800.0)
        fog_comp.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.42, 0.60, 0.86, 1.0))
        fog_comp.set_editor_property("directional_inscattering_luminance", unreal.LinearColor(0.86, 0.90, 0.95, 1.0))
        fog_comp.set_volumetric_fog(True)

    # 5. Unbound PostProcessVolume (balanced auto-exposure for outdoor daylight arena)
    ppv = actor_subsystem.spawn_actor_from_class(
        unreal.PostProcessVolume,
        unreal.Vector(0.0, 0.0, 0.0),
        unreal.Rotator(0.0, 0.0, 0.0),
    )
    ppv.set_actor_label("Arena_PostProcessVolume")
    ppv.set_editor_property("unbound", True)
    pp_settings = ppv.get_editor_property("settings")
    pp_settings.set_editor_property("override_auto_exposure_min_brightness", True)
    pp_settings.set_editor_property("auto_exposure_min_brightness", 0.35)
    pp_settings.set_editor_property("override_auto_exposure_max_brightness", True)
    pp_settings.set_editor_property("auto_exposure_max_brightness", 1.80)
    ppv.set_editor_property("settings", pp_settings)

    # 6. NavMeshBoundsVolume covering 1100 m x 1100 m x 400 m (110,000 x 110,000 x 40,000 cm)
    nav_vol = actor_subsystem.spawn_actor_from_class(
        unreal.NavMeshBoundsVolume,
        unreal.Vector(0.0, 0.0, 5000.0),
        unreal.Rotator(pitch=0.0, yaw=0.0, roll=0.0),
    )
    nav_vol.set_actor_label("Arena_NavMeshBoundsVolume")
    # Ensure brush geometry exists (200x200x200 cm cube scaled to 1100 m x 1100 m x 400 m)
    origin, extent = nav_vol.get_actor_bounds(False)
    if extent.x < 1.0 or extent.y < 1.0 or extent.z < 1.0:
        cube_builder = unreal.CubeBuilder()
        cube_builder.set_editor_property("x", 200.0)
        cube_builder.set_editor_property("y", 200.0)
        cube_builder.set_editor_property("z", 200.0)
        nav_vol.set_editor_property("brush_builder", cube_builder)
        try:
            unreal.EditorLevelLibrary.replace_selected_actors(None)
        except Exception:
            pass
    nav_vol.set_actor_scale3d(unreal.Vector(550.0, 550.0, 200.0))
    origin, extent = nav_vol.get_actor_bounds(False)
    unreal.log(f"[Cornucopia] NavMeshBoundsVolume bounds: origin={origin}, extent={extent}")

    # 7. Configure WorldSettings DefaultGameMode = ACornucopiaGameMode
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if world is not None:
        ws = world.get_world_settings()
        if ws is not None:
            ws.set_editor_property("default_game_mode", unreal.CornucopiaGameMode)

    saved = level_subsystem.save_current_level()
    if not saved:
        raise RuntimeError(f"Failed to save level {ARENA_MAP_OBJECT_PATH}")

    unreal.log(f"[Cornucopia] Authored runtime arena level: {ARENA_MAP_OBJECT_PATH} (no static floor, ACornucopiaGameMode)")


def main() -> None:
    create_enhanced_input_assets()
    create_tribute_character_blueprint()
    create_arena_runtime_map()
    unreal.log("[Cornucopia] [M1.04] setup_base_maps.py completed successfully.")


if __name__ == "__main__":
    main()
