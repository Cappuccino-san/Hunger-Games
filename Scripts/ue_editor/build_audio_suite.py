"""
UE 5.6 Editor Python Helper — Idempotent MetaSounds & SoundConcurrency Audio Suite Builder for [M4.03].

Run inside UE 5.6 Editor via Output Log:
    py Scripts/ue_editor/build_audio_suite.py
Or headless:
    UnrealEditor-Cmd.exe Cornucopia.uproject -run=pythonscript -script=Scripts/ue_editor/build_audio_suite.py -unattended -nop4 -nosplash

Creates / updates (all Git LFS tracked, zero external pack dependencies):
  1. USoundConcurrency assets under /Game/Cornucopia/Audio/ matching §1.5 #6 & §2.4 32-voice cap:
     - SC_Footsteps       (MaxCount = 8,  StopFarthestThenOldest)
     - SC_CombatFoley     (MaxCount = 10, StopFarthestThenOldest)
     - SC_AmbientHazards  (MaxCount = 6,  StopFarthestThenOldest)
     - SC_GlobalPriority  (MaxCount = 4,  StopOldest, un-stealable for Cannon Boom & Sponsor Chime)
  2. USoundAttenuation asset:
     - SA_CornucopiaSpatial (3D spatialized attenuation for footsteps, combat foley, and hazards)
  3. 5 MetaSoundSource assets under /Game/Cornucopia/Audio/:
     - MS_Footsteps_Surface
     - MS_WeaponImpact
     - MS_CannonBoom
     - MS_SponsorChime
     - MS_BiomeAmbience
"""

import unreal

AUDIO_PACKAGE_PATH = "/Game/Cornucopia/Audio"


def _ensure_dir(package_path: str) -> None:
    if not unreal.EditorAssetLibrary.does_directory_exist(package_path):
        unreal.EditorAssetLibrary.make_directory(package_path)


def _create_or_load_asset(asset_name: str, asset_class, factory_cls):
    _ensure_dir(AUDIO_PACKAGE_PATH)
    obj_path = f"{AUDIO_PACKAGE_PATH}/{asset_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(obj_path):
        existing = unreal.EditorAssetLibrary.load_asset(obj_path)
        if existing is not None and isinstance(existing, asset_class):
            return existing
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    created = asset_tools.create_asset(asset_name, AUDIO_PACKAGE_PATH, asset_class, factory_cls())
    if created is None:
        raise RuntimeError(f"Failed to create asset {obj_path}")
    return created


def build_sound_concurrency_assets() -> dict:
    specs = [
        ("SC_Footsteps", 8, unreal.MaxConcurrentResolutionRule.STOP_FARTHEST_THEN_OLDEST),
        ("SC_CombatFoley", 10, unreal.MaxConcurrentResolutionRule.STOP_FARTHEST_THEN_OLDEST),
        ("SC_AmbientHazards", 6, unreal.MaxConcurrentResolutionRule.STOP_FARTHEST_THEN_OLDEST),
        ("SC_GlobalPriority", 4, unreal.MaxConcurrentResolutionRule.STOP_OLDEST),
    ]
    results = {}
    for name, max_count, rule in specs:
        sc = _create_or_load_asset(name, unreal.SoundConcurrency, unreal.SoundConcurrencyFactory)
        settings = sc.get_editor_property("concurrency")
        settings.set_editor_property("max_count", int(max_count))
        settings.set_editor_property("limit_to_owner", False)
        settings.set_editor_property("resolution_rule", rule)
        sc.set_editor_property("concurrency", settings)
        unreal.EditorAssetLibrary.save_loaded_asset(sc, only_if_is_dirty=False)
        results[name] = sc
        unreal.log(f"[M4.03] Built {AUDIO_PACKAGE_PATH}/{name} (MaxCount={max_count})")
    return results


def build_spatial_attenuation() -> unreal.SoundAttenuation:
    sa = _create_or_load_asset("SA_CornucopiaSpatial", unreal.SoundAttenuation, unreal.SoundAttenuationFactory)
    settings = sa.get_editor_property("attenuation")
    settings.set_editor_property("attenuate", True)
    settings.set_editor_property("spatialize", True)
    settings.set_editor_property("falloff_distance", 6500.0)
    sa.set_editor_property("attenuation", settings)
    unreal.EditorAssetLibrary.save_loaded_asset(sa, only_if_is_dirty=False)
    unreal.log(f"[M4.03] Built {AUDIO_PACKAGE_PATH}/SA_CornucopiaSpatial")
    return sa


def _build_procedural_metasound(
    asset_name: str,
    osc_freq_hz: float,
    attack_sec: float,
    decay_sec: float,
    gain: float,
    use_noise_mix: bool,
    int_param_name: str,
    concurrency_asset: unreal.SoundConcurrency,
    attenuation_asset: unreal.SoundAttenuation,
) -> unreal.MetaSoundSource:
    _ensure_dir(AUDIO_PACKAGE_PATH)
    builder_sub = unreal.get_engine_subsystem(unreal.MetaSoundBuilderSubsystem)
    editor_sub = unreal.get_editor_subsystem(unreal.MetaSoundEditorSubsystem)

    if builder_sub is None or editor_sub is None:
        raise RuntimeError("MetaSoundBuilderSubsystem or MetaSoundEditorSubsystem unavailable.")

    builder_name = unreal.Name(f"Builder_{asset_name}")
    builder, on_play_out, on_finished_in, audio_outs, create_res = builder_sub.create_source_builder(
        builder_name,
        unreal.MetaSoundOutputAudioFormat.MONO,
        is_one_shot=True,
    )
    if create_res != unreal.MetaSoundBuilderResult.SUCCEEDED or builder is None:
        raise RuntimeError(f"create_source_builder failed for {asset_name}: {create_res}")

    # Optional integer parameter input (SurfaceIndex / WeaponArchetype / BiomeIndex)
    if int_param_name:
        int_lit, _ = builder_sub.create_int_meta_sound_literal(0)
        builder.add_graph_input_node(unreal.Name(int_param_name), unreal.Name("Int32"), int_lit, False)

    # 1. Add Sine Oscillator or Noise source (UE 5.6 exact FNodeClassName)
    if use_noise_mix:
        noise_class = unreal.MetasoundFrontendClassName(
            namespace=unreal.Name("UE"), name=unreal.Name("Noise"), variant=unreal.Name("Audio")
        )
        src_node, src_res = builder.add_node_by_class_name(noise_class, 1)
    else:
        sine_class = unreal.MetasoundFrontendClassName(
            namespace=unreal.Name("UE"), name=unreal.Name("Sine"), variant=unreal.Name("Audio")
        )
        src_node, src_res = builder.add_node_by_class_name(sine_class, 1)
        if src_res == unreal.MetaSoundBuilderResult.SUCCEEDED:
            freq_in, _ = builder.find_node_input_by_name(src_node, unreal.Name("Frequency"))
            freq_lit, _ = builder_sub.create_float_meta_sound_literal(float(osc_freq_hz))
            builder.set_node_input_default(freq_in, freq_lit)

    # 2. Add AD Envelope (Audio) triggered by On Play -> finishes On Finished
    env_class = unreal.MetasoundFrontendClassName(
        namespace=unreal.Name("AD Envelope"), name=unreal.Name("AD Envelope"), variant=unreal.Name("Audio")
    )
    env_node, env_res = builder.add_node_by_class_name(env_class, 1)

    # 3. Multiply Source Audio * Envelope Audio
    mul_class = unreal.MetasoundFrontendClassName(
        namespace=unreal.Name("UE"), name=unreal.Name("Multiply"), variant=unreal.Name("Audio")
    )
    mul_node, mul_res = builder.add_node_by_class_name(mul_class, 1)

    if (
        src_res == unreal.MetaSoundBuilderResult.SUCCEEDED
        and env_res == unreal.MetaSoundBuilderResult.SUCCEEDED
        and mul_res == unreal.MetaSoundBuilderResult.SUCCEEDED
    ):
        env_trigger, _ = builder.find_node_input_by_name(env_node, unreal.Name("Trigger"))
        env_attack, _ = builder.find_node_input_by_name(env_node, unreal.Name("Attack Time"))
        env_decay, _ = builder.find_node_input_by_name(env_node, unreal.Name("Decay Time"))
        env_out, _ = builder.find_node_output_by_name(env_node, unreal.Name("Out Envelope"))
        env_done, _ = builder.find_node_output_by_name(env_node, unreal.Name("On Done"))

        atk_lit, _ = builder_sub.create_float_meta_sound_literal(float(attack_sec))
        dec_lit, _ = builder_sub.create_float_meta_sound_literal(float(decay_sec))
        builder.set_node_input_default(env_attack, atk_lit)
        builder.set_node_input_default(env_decay, dec_lit)

        builder.connect_nodes(on_play_out, env_trigger)
        builder.connect_nodes(env_done, on_finished_in)

        src_out, _ = builder.find_node_output_by_name(src_node, unreal.Name("Audio"))
        mul_in_a, _ = builder.find_node_input_by_name(mul_node, unreal.Name("PrimaryOperand"))
        mul_in_b, _ = builder.find_node_input_by_name(mul_node, unreal.Name("AdditionalOperands"))
        mul_out, _ = builder.find_node_output_by_name(mul_node, unreal.Name("Out"))

        builder.connect_nodes(src_out, mul_in_a)
        builder.connect_nodes(env_out, mul_in_b)

        if len(audio_outs) > 0:
            builder.connect_nodes(mul_out, audio_outs[0])
    else:
        raise RuntimeError(
            f"[M4.03] Failed to wire MetaSound graph for {asset_name} (src={src_res}, env={env_res}, mul={mul_res})"
        )

    obj_path = f"{AUDIO_PACKAGE_PATH}/{asset_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(obj_path):
        unreal.EditorAssetLibrary.delete_asset(obj_path)

    asset_doc = editor_sub.build_to_asset(
        builder,
        "Cornucopia",
        asset_name,
        AUDIO_PACKAGE_PATH,
        template_sound_wave=None,
    )
    ms_asset = unreal.EditorAssetLibrary.load_asset(obj_path)
    if ms_asset is None:
        raise RuntimeError(f"Failed to load built MetaSoundSource at {obj_path} (doc={asset_doc})")

    # Bind default concurrency & optional spatial attenuation directly onto the MetaSoundSource asset
    if concurrency_asset is not None:
        ms_asset.set_editor_property("concurrency_set", {concurrency_asset})
    if attenuation_asset is not None:
        ms_asset.set_editor_property("attenuation_settings", attenuation_asset)

    unreal.EditorAssetLibrary.save_loaded_asset(ms_asset, only_if_is_dirty=False)
    unreal.log(f"[M4.03] Built MetaSoundSource {obj_path}")
    return ms_asset


def main() -> None:
    sc_map = build_sound_concurrency_assets()
    sa_spatial = build_spatial_attenuation()

    _build_procedural_metasound(
        "MS_Footsteps_Surface",
        osc_freq_hz=140.0,
        attack_sec=0.008,
        decay_sec=0.14,
        gain=0.45,
        use_noise_mix=True,
        int_param_name="SurfaceIndex",
        concurrency_asset=sc_map["SC_Footsteps"],
        attenuation_asset=sa_spatial,
    )
    _build_procedural_metasound(
        "MS_WeaponImpact",
        osc_freq_hz=210.0,
        attack_sec=0.005,
        decay_sec=0.22,
        gain=0.65,
        use_noise_mix=False,
        int_param_name="WeaponArchetype",
        concurrency_asset=sc_map["SC_CombatFoley"],
        attenuation_asset=sa_spatial,
    )
    _build_procedural_metasound(
        "MS_CannonBoom",
        osc_freq_hz=52.0,
        attack_sec=0.015,
        decay_sec=2.80,
        gain=0.85,
        use_noise_mix=False,
        int_param_name="",
        concurrency_asset=sc_map["SC_GlobalPriority"],
        attenuation_asset=None,
    )
    _build_procedural_metasound(
        "MS_SponsorChime",
        osc_freq_hz=880.0,
        attack_sec=0.020,
        decay_sec=2.20,
        gain=0.60,
        use_noise_mix=False,
        int_param_name="",
        concurrency_asset=sc_map["SC_GlobalPriority"],
        attenuation_asset=None,
    )
    _build_procedural_metasound(
        "MS_BiomeAmbience",
        osc_freq_hz=110.0,
        attack_sec=0.40,
        decay_sec=4.20,
        gain=0.18,
        use_noise_mix=True,
        int_param_name="BiomeIndex",
        concurrency_asset=sc_map["SC_AmbientHazards"],
        attenuation_asset=None,
    )

    unreal.log("[M4.03] build_audio_suite.py completed cleanly.")


if __name__ == "__main__":
    main()
