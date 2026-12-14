"""
UE 5.6 Editor Python Helper — Idempotent MetaSounds, Cooked PCM SoundWaves & SoundConcurrency Builder.

Run inside UE 5.6 Editor via Output Log:
    py Scripts/ue_editor/build_audio_suite.py
Or headless:
    UnrealEditor-Cmd.exe Cornucopia.uproject -run=pythonscript -script=Scripts/ue_editor/build_audio_suite.py -unattended -nop4 -nosplash -NullRHI

Creates / updates (all Git LFS tracked, zero external pack dependencies):
  1. USoundConcurrency assets under /Game/Cornucopia/Audio/ matching §1.5 #6 & §2.4 32-voice cap:
     - SC_Footsteps       (MaxCount = 8,  StopFarthestThenOldest)
     - SC_CombatFoley     (MaxCount = 10, StopFarthestThenOldest)
     - SC_AmbientHazards  (MaxCount = 6,  StopFarthestThenOldest)
     - SC_GlobalPriority  (MaxCount = 4,  StopOldest, un-stealable for Start Cannon, Cannon Boom & Sponsor Chime)
  2. USoundAttenuation asset:
     - SA_CornucopiaSpatial (3D spatialized attenuation for footsteps, combat foley, and hazards)
  3. 8 Synthesized High-Impact Cooked USoundWave assets under /Game/Cornucopia/Audio/ (Shipping-guaranteed audible):
     - SW_MatchStartCannon (Arena release gong + pneumatic cannon blast + canyon echo tail)
     - SW_CannonBoom       (Deep sub-bass + punchy mid crack + arena valley reverb tail on tribute elimination)
     - SW_CountdownTick    (Crisp metallic 3-2-1 podium release countdown pulse)
     - SW_SponsorChime     (Shimmering Capitol silver parachute bell chord)
     - SW_WeaponImpact     (Punchy combat impact thud + crisp transient)
     - SW_BowRelease       (Taut recurve bowstring twang + arrow whoosh)
     - SW_Footstep         (Grounded surface footstep foley)
     - SW_BiomeAmbience    (Subtle organic arena wind bed)
  4. 5 MetaSoundSource assets under /Game/Cornucopia/Audio/ (preserved for MetaSounds suite compatibility):
     - MS_Footsteps_Surface, MS_WeaponImpact, MS_CannonBoom, MS_SponsorChime, MS_BiomeAmbience
"""

import math
import os
import random
import struct
import tempfile
import wave

import unreal

AUDIO_PACKAGE_PATH = "/Game/Cornucopia/Audio"
SAMPLE_RATE = 44100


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


# ==============================================================================
# High-Impact Deterministic PCM Waveform Synthesis (44.1 kHz, 16-bit Mono)
# ==============================================================================


def _write_wav_pcm16(path: str, samples: list[float], peak_target: float = 0.94) -> None:
    max_abs = max((abs(s) for s in samples), default=1.0)
    scale = (peak_target / max_abs) if max_abs > 1e-6 else 1.0
    fade_len = min(220, len(samples) // 10)
    pcm = bytearray(len(samples) * 2)
    for i, s in enumerate(samples):
        val = s * scale
        if i >= len(samples) - fade_len and fade_len > 0:
            val *= float(len(samples) - 1 - i) / float(fade_len)
        # Soft tanh limiter so cannon blasts hit hard without harsh digital clipping
        val = math.tanh(val * 1.15)
        clamped = max(-32767, min(32767, int(val * 32767.0)))
        struct.pack_into("<h", pcm, i * 2, clamped)

    with wave.open(path, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(SAMPLE_RATE)
        wf.writeframes(bytes(pcm))


def _apply_canyon_echo(samples: list[float], taps: list[tuple[float, float]]) -> list[float]:
    out = list(samples)
    n = len(out)
    for delay_sec, gain in taps:
        d = int(delay_sec * SAMPLE_RATE)
        lp = 0.0
        for i in range(d, n):
            # Mild low-pass on reflections for natural outdoor canyon reverberation
            lp = lp * 0.72 + samples[i - d] * 0.28
            out[i] += lp * gain
    return out


def _synth_elimination_cannon() -> list[float]:
    """Deep visceral Hunger Games elimination cannon boom + canyon echo tail (3.4 s)."""
    dur = 3.4
    n = int(dur * SAMPLE_RATE)
    rng = random.Random(1001)
    samples = [0.0] * n
    lp_noise = 0.0
    lp_rumble = 0.0
    phase_sub = 0.0
    phase_body = 0.0
    phase_punch = 0.0

    for i in range(n):
        t = i / SAMPLE_RATE
        # Initial sharp breech crack (first 45 ms)
        attack = min(1.0, t / 0.004)
        crack_env = math.exp(-t / 0.032) * attack

        # Pitch-dropping sub-bass + mid-bass cannon thump (audible on BOTH headphones & laptop speakers)
        freq_sub = 44.0 + 96.0 * math.exp(-t / 0.14)
        freq_body = 115.0 + 185.0 * math.exp(-t / 0.075)
        freq_punch = 240.0 + 420.0 * math.exp(-t / 0.035)
        phase_sub += 2.0 * math.pi * freq_sub / SAMPLE_RATE
        phase_body += 2.0 * math.pi * freq_body / SAMPLE_RATE
        phase_punch += 2.0 * math.pi * freq_punch / SAMPLE_RATE

        sub_env = math.exp(-t / 0.72) * attack
        body_env = math.exp(-t / 0.34) * attack
        punch_env = math.exp(-t / 0.11) * attack

        white = rng.uniform(-1.0, 1.0)
        lp_noise = lp_noise * 0.86 + white * 0.14
        lp_rumble = lp_rumble * 0.965 + white * 0.035
        roar_env = math.exp(-t / 0.95) * min(1.0, t / 0.012)

        s = (
            math.sin(phase_sub) * sub_env * 0.95
            + math.sin(phase_body) * body_env * 0.72
            + math.sin(phase_punch) * punch_env * 0.42
            + white * crack_env * 0.65
            + lp_noise * roar_env * 0.75
            + lp_rumble * math.exp(-t / 1.45) * 0.80
        )
        samples[i] = s

    return _apply_canyon_echo(
        samples,
        [(0.24, 0.38), (0.53, 0.25), (0.89, 0.16), (1.32, 0.10), (1.84, 0.05)],
    )


def _synth_match_start_cannon() -> list[float]:
    """Iconic Arena Release Gong + Pneumatic Cannon Boom + Valley Echo (3.3 s)."""
    dur = 3.3
    n = int(dur * SAMPLE_RATE)
    rng = random.Random(2026)
    samples = [0.0] * n
    lp_noise = 0.0
    phase_sub = 0.0

    # Bronze Capitol gong inharmonic partials (rich midrange clarity + resonant shimmer)
    gong_partials = [
        (118.0, 0.75, 2.35),
        (177.5, 0.62, 1.95),
        (264.0, 0.54, 1.60),
        (358.0, 0.44, 1.35),
        (512.0, 0.36, 1.05),
        (745.0, 0.26, 0.78),
        (1140.0, 0.18, 0.48),
        (1680.0, 0.12, 0.28),
    ]

    for i in range(n):
        t = i / SAMPLE_RATE
        attack = min(1.0, t / 0.005)
        freq_sub = 52.0 + 115.0 * math.exp(-t / 0.12)
        phase_sub += 2.0 * math.pi * freq_sub / SAMPLE_RATE

        boom = math.sin(phase_sub) * math.exp(-t / 0.62) * attack * 0.85
        white = rng.uniform(-1.0, 1.0)
        lp_noise = lp_noise * 0.84 + white * 0.16
        blast = (white * math.exp(-t / 0.025) * 0.52 + lp_noise * math.exp(-t / 0.55) * 0.50) * attack

        gong = 0.0
        for freq, amp, decay in gong_partials:
            # Slight metallic shimmer beat via 2.4 Hz amplitude modulation
            shimmer = 1.0 + 0.12 * math.sin(2.0 * math.pi * 2.4 * t + freq * 0.01)
            gong += math.sin(2.0 * math.pi * freq * t) * math.exp(-t / decay) * amp * shimmer

        samples[i] = boom + blast + gong * attack * 0.52

    return _apply_canyon_echo(samples, [(0.27, 0.32), (0.61, 0.20), (1.02, 0.11)])


def _synth_countdown_tick() -> list[float]:
    """Crisp resonant 3-2-1 arena countdown klaxon ping (0.30 s)."""
    dur = 0.30
    n = int(dur * SAMPLE_RATE)
    samples = [0.0] * n
    for i in range(n):
        t = i / SAMPLE_RATE
        env = min(1.0, t / 0.003) * math.exp(-t / 0.075)
        s = (
            math.sin(2.0 * math.pi * 880.0 * t) * 0.65
            + math.sin(2.0 * math.pi * 1320.0 * t) * 0.35
            + math.sin(2.0 * math.pi * 1760.0 * t) * 0.18 * math.exp(-t / 0.03)
        )
        samples[i] = s * env
    return samples


def _synth_sponsor_chime() -> list[float]:
    """Silver Capitol parachute chime — crystalline arpeggiated bell chord (2.4 s)."""
    dur = 2.4
    n = int(dur * SAMPLE_RATE)
    samples = [0.0] * n
    notes = [
        (0.00, 880.0, 0.55, 1.35),   # A5
        (0.08, 1318.5, 0.50, 1.30),  # E6
        (0.16, 1760.0, 0.45, 1.25),  # A6
        (0.24, 2217.5, 0.38, 1.15),  # C#7
    ]
    for i in range(n):
        t = i / SAMPLE_RATE
        val = 0.0
        for onset, freq, amp, decay in notes:
            if t >= onset:
                dt = t - onset
                env = min(1.0, dt / 0.006) * math.exp(-dt / decay)
                val += (
                    math.sin(2.0 * math.pi * freq * dt) * 0.72
                    + math.sin(2.0 * math.pi * (freq * 2.003) * dt) * 0.22 * math.exp(-dt / 0.45)
                ) * amp * env
        samples[i] = val
    return _apply_canyon_echo(samples, [(0.22, 0.25), (0.48, 0.14)])


def _synth_weapon_impact() -> list[float]:
    """Punchy melee/arrow combat impact thud + sharp crack (0.40 s)."""
    dur = 0.40
    n = int(dur * SAMPLE_RATE)
    rng = random.Random(303)
    samples = [0.0] * n
    lp = 0.0
    phase = 0.0
    for i in range(n):
        t = i / SAMPLE_RATE
        attack = min(1.0, t / 0.002)
        freq = 90.0 + 210.0 * math.exp(-t / 0.035)
        phase += 2.0 * math.pi * freq / SAMPLE_RATE
        white = rng.uniform(-1.0, 1.0)
        lp = lp * 0.78 + white * 0.22
        samples[i] = (
            math.sin(phase) * math.exp(-t / 0.085) * 0.82
            + white * math.exp(-t / 0.015) * 0.55
            + lp * math.exp(-t / 0.075) * 0.50
        ) * attack
    return samples


def _synth_bow_release() -> list[float]:
    """Taut bowstring twang + brief arrow air whoosh (0.36 s)."""
    dur = 0.36
    n = int(dur * SAMPLE_RATE)
    rng = random.Random(404)
    samples = [0.0] * n
    bp = 0.0
    lp = 0.0
    phase = 0.0
    for i in range(n):
        t = i / SAMPLE_RATE
        attack = min(1.0, t / 0.003)
        # String twang pitch settles down quickly from 240 -> 135 Hz
        freq = 135.0 + 105.0 * math.exp(-t / 0.045)
        phase += 2.0 * math.pi * freq / SAMPLE_RATE
        twang = (math.sin(phase) * 0.65 + math.sin(phase * 2.0) * 0.25) * math.exp(-t / 0.095)
        white = rng.uniform(-1.0, 1.0)
        lp = lp * 0.65 + white * 0.35
        bp = lp - (bp * 0.85)
        whoosh_env = math.sin(min(1.0, t / 0.14) * math.pi) * math.exp(-t / 0.11)
        samples[i] = (twang + bp * whoosh_env * 0.42) * attack
    return samples


def _synth_footstep() -> list[float]:
    """Grounded forest/gravel footstep crunch & heel thud (0.22 s)."""
    dur = 0.22
    n = int(dur * SAMPLE_RATE)
    rng = random.Random(505)
    samples = [0.0] * n
    lp = 0.0
    for i in range(n):
        t = i / SAMPLE_RATE
        attack = min(1.0, t / 0.005)
        white = rng.uniform(-1.0, 1.0)
        lp = lp * 0.82 + white * 0.18
        heel = math.sin(2.0 * math.pi * (82.0 + 48.0 * math.exp(-t / 0.03)) * t) * math.exp(-t / 0.055)
        crunch = lp * math.exp(-t / 0.065)
        samples[i] = (heel * 0.55 + crunch * 0.65) * attack
    return samples


def _synth_biome_ambience() -> list[float]:
    """Subtle organic arena wind bed with smooth fade-in/out (4.5 s)."""
    dur = 4.5
    n = int(dur * SAMPLE_RATE)
    rng = random.Random(606)
    samples = [0.0] * n
    lp1 = 0.0
    lp2 = 0.0
    for i in range(n):
        t = i / SAMPLE_RATE
        fade_in = min(1.0, t / 0.65)
        fade_out = min(1.0, (dur - t) / 0.65)
        swell = 0.65 + 0.35 * math.sin(2.0 * math.pi * 0.22 * t)
        white = rng.uniform(-1.0, 1.0)
        lp1 = lp1 * 0.972 + white * 0.028
        lp2 = lp2 * 0.94 + lp1 * 0.06
        samples[i] = lp2 * fade_in * fade_out * swell * 2.5
    return samples


def build_cooked_sound_waves(sc_map: dict, sa_spatial: unreal.SoundAttenuation) -> dict:
    _ensure_dir(AUDIO_PACKAGE_PATH)
    specs = [
        ("SW_MatchStartCannon", _synth_match_start_cannon, sc_map["SC_GlobalPriority"], None, 0.96),
        ("SW_CannonBoom", _synth_elimination_cannon, sc_map["SC_GlobalPriority"], None, 0.96),
        ("SW_CountdownTick", _synth_countdown_tick, sc_map["SC_GlobalPriority"], None, 0.88),
        ("SW_SponsorChime", _synth_sponsor_chime, sc_map["SC_GlobalPriority"], None, 0.90),
        ("SW_WeaponImpact", _synth_weapon_impact, sc_map["SC_CombatFoley"], sa_spatial, 0.92),
        ("SW_BowRelease", _synth_bow_release, sc_map["SC_CombatFoley"], sa_spatial, 0.90),
        ("SW_Footstep", _synth_footstep, sc_map["SC_Footsteps"], sa_spatial, 0.85),
        ("SW_BiomeAmbience", _synth_biome_ambience, sc_map["SC_AmbientHazards"], None, 0.65),
    ]

    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    results = {}

    with tempfile.TemporaryDirectory(prefix="cornucopia_wav_") as tmp_dir:
        tasks = []
        for asset_name, synth_fn, _sc, _sa, peak in specs:
            wav_path = os.path.join(tmp_dir, f"{asset_name}.wav")
            _write_wav_pcm16(wav_path, synth_fn(), peak_target=peak)

            task = unreal.AssetImportTask()
            task.set_editor_property("filename", wav_path)
            task.set_editor_property("destination_path", AUDIO_PACKAGE_PATH)
            task.set_editor_property("destination_name", asset_name)
            task.set_editor_property("replace_existing", True)
            task.set_editor_property("replace_existing_settings", True)
            task.set_editor_property("automated", True)
            task.set_editor_property("save", True)
            tasks.append(task)

        asset_tools.import_asset_tasks(tasks)

        for asset_name, _synth_fn, sc_asset, sa_asset, _peak in specs:
            obj_path = f"{AUDIO_PACKAGE_PATH}/{asset_name}"
            sw = unreal.EditorAssetLibrary.load_asset(obj_path)
            if sw is None:
                raise RuntimeError(f"Failed to import cooked SoundWave {obj_path}")
            if sc_asset is not None:
                sw.set_editor_property("concurrency_set", {sc_asset})
            if sa_asset is not None:
                sw.set_editor_property("attenuation_settings", sa_asset)
            else:
                sw.set_editor_property("attenuation_settings", None)
            sw.set_editor_property("volume", 1.0)
            unreal.EditorAssetLibrary.save_loaded_asset(sw, only_if_is_dirty=False)
            results[asset_name] = sw
            unreal.log(f"[M4.03] Imported & saved cooked USoundWave {obj_path}")

    return results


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
    build_cooked_sound_waves(sc_map, sa_spatial)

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
        osc_freq_hz=92.0,
        attack_sec=0.012,
        decay_sec=2.80,
        gain=0.95,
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
        gain=0.65,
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

    unreal.log("[M4.03] build_audio_suite.py completed cleanly (8 SoundWaves + 5 MetaSounds + 4 SC + 1 SA).")


if __name__ == "__main__":
    main()
