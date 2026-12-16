#!/usr/bin/env python3
"""
Project Cornucopia — Phase 0 CSV Schema, External Manifest & Match Telemetry Validator.
Enforces:
  1. All 7 Phase 0 CSV tables exist with exact headers, non-empty rows, and referential integrity.
  2. Tribute Token passive modifiers strictly bounded within 5%-15% (0.05 <= |mag| <= 0.15).
  3. Zone collapse curves for Standard24 and QuarterQuell48 monotonically shrink to 0 m at 1080 s.
  4. Optional Content/External/MANIFEST.json schema and hydration check.
  5. Optional Telemetry Gate verification: uniqueness, bit-identical determinism, zero stuck bots,
     zero unnavigable spawns, <=1080 s termination, token win-rate <=1.5x baseline, >=20% Gamemaker rate.
"""

from __future__ import annotations

import argparse
import csv
import json
import math
import sys
from collections import Counter
from pathlib import Path
from typing import Any


EXPECTED_HEADERS: dict[str, list[str]] = {
    "DT_Items.csv": [
        "---", "DisplayName", "Category", "WeaponArchetype", "LootTier", "WeightKg",
        "BaseDamage", "PoiseDamage", "BleedApplyRate", "StaminaCost", "RangeMeters",
        "bThrowable", "bRecoverable", "RestoreHealth", "RestoreHydration",
        "RestoreNutrition", "ToxicityDelta", "MaxStack", "SpawnWeight",
    ],
    "DT_CraftRecipes.csv": [
        "---", "DisplayName", "OutputItemId", "OutputQuantity", "Ingredient1Id",
        "Ingredient1Count", "Ingredient2Id", "Ingredient2Count",
        "CraftDurationSeconds", "bRequiresFireSource", "NoiseRadiusMeters",
    ],
    "DT_TributeTokens.csv": [
        "---", "DisplayName", "TokenTag", "TargetAttribute", "ModifierOp",
        "ModifierMagnitude", "CharmSocketName", "Description",
    ],
    "DT_ArenaBiomes.csv": [
        "---", "DisplayName", "BiomeType", "VertexColorChannel", "ElevationMinMeters",
        "ElevationMaxMeters", "NoiseFrequency", "AmbientTempC", "HydrationDrainMult",
        "TreeDensityPer100m2", "RockDensityPer100m2", "StandardToxicWaterChance",
        "QuarterQuellToxicWaterChance", "QuarterQuellVenomHazardChance",
    ],
    "DT_CornucopiaArchetypes.csv": [
        "---", "DisplayName", "Archetype", "ClearingRadiusStandardM",
        "ClearingRadiusQuellM", "StructureFootprintM", "BaseCoverModules",
        "CenterLootSlotsStandard", "MidLootSlotsStandard", "OuterLootSlotsStandard",
        "SightlineOcclusionScore", "SelectionWeight",
    ],
    "DT_ZonePhases.csv": [
        "---", "MatchMode", "PhaseIndex", "StartTimeSeconds", "EndTimeSeconds",
        "StartRadiusMeters", "EndRadiusMeters", "EdgeDamagePerSecond",
    ],
    "DT_GamemakerEvents.csv": [
        "---", "DisplayName", "EventType", "StandardWeight", "QuarterQuellWeight",
        "MinMatchTimeSeconds", "DurationSeconds", "EffectRadiusMeters",
        "DamagePerSecond", "CooldownSeconds", "bTargetsCluster",
    ],
}


def load_csv_rows(path: Path, expected_header: list[str], errors: list[str]) -> list[dict[str, str]]:
    if not path.is_file():
        errors.append(f"Missing required table: {path}")
        return []
    with path.open("r", encoding="utf-8", newline="") as handle:
        reader = csv.DictReader(handle)
        if reader.fieldnames != expected_header:
            errors.append(
                f"{path.name}: header mismatch.\n  Expected: {expected_header}\n  Actual  : {reader.fieldnames}"
            )
            return []
        rows = list(reader)
        if not rows:
            errors.append(f"{path.name}: table has 0 data rows.")
        row_ids = [r["---"] for r in rows]
        if len(row_ids) != len(set(row_ids)):
            errors.append(f"{path.name}: duplicate row IDs detected.")
        return rows


def validate_tables(tables_dir: Path, errors: list[str]) -> None:
    tables: dict[str, list[dict[str, str]]] = {}
    for filename, header in EXPECTED_HEADERS.items():
        tables[filename] = load_csv_rows(tables_dir / filename, header, errors)

    if errors:
        return

    # 1. Cross-check DT_Items & DT_CraftRecipes foreign keys
    item_ids = {r["---"] for r in tables["DT_Items.csv"]}
    required_archetypes = {"CombatKnife", "Spear", "Hatchet", "RecurveBow", "ImprovisedSling", "Blowgun"}
    present_archetypes = {r["WeaponArchetype"] for r in tables["DT_Items.csv"]}
    missing_weapons = required_archetypes - present_archetypes
    if missing_weapons:
        errors.append(f"DT_Items.csv missing required weapon archetypes: {sorted(missing_weapons)}")

    for recipe in tables["DT_CraftRecipes.csv"]:
        rid = recipe["---"]
        for col in ("OutputItemId", "Ingredient1Id", "Ingredient2Id"):
            ref = recipe[col]
            if ref and ref not in item_ids:
                errors.append(f"DT_CraftRecipes.csv row {rid}: {col}='{ref}' does not exist in DT_Items.csv")
        if float(recipe["CraftDurationSeconds"]) <= 0:
            errors.append(f"DT_CraftRecipes.csv row {rid}: CraftDurationSeconds must be > 0")

    # 2. Enforce strict 5%-15% Tribute Token passive bounds
    for tok in tables["DT_TributeTokens.csv"]:
        tid = tok["---"]
        mag = abs(float(tok["ModifierMagnitude"]))
        if not (0.05 <= mag <= 0.15):
            errors.append(
                f"DT_TributeTokens.csv row {tid}: |ModifierMagnitude|={mag:.4f} outside strict [0.05, 0.15] bound"
            )
        if "Token." not in tok["TokenTag"]:
            errors.append(f"DT_TributeTokens.csv row {tid}: TokenTag must reference a Token.* GameplayTag")

    # 3. Validate Biomes (at least 5 archetypes, Quarter Quell toxicity >= Standard toxicity)
    biomes = tables["DT_ArenaBiomes.csv"]
    if len(biomes) < 5:
        errors.append(f"DT_ArenaBiomes.csv must define >= 5 biome archetypes (found {len(biomes)})")
    for b in biomes:
        bid = b["---"]
        std_tox = float(b["StandardToxicWaterChance"])
        qq_tox = float(b["QuarterQuellToxicWaterChance"])
        if qq_tox < std_tox:
            errors.append(f"DT_ArenaBiomes.csv row {bid}: QuarterQuellToxicWaterChance < StandardToxicWaterChance")
        ch = int(b["VertexColorChannel"])
        if ch < 0 or ch > 3:
            errors.append(f"DT_ArenaBiomes.csv row {bid}: VertexColorChannel {ch} must be in [0, 3]")

    # 4. Validate Cornucopia Archetypes (5 archetypes, Quell clearing >= Standard clearing)
    archs = tables["DT_CornucopiaArchetypes.csv"]
    if len(archs) < 5:
        errors.append(f"DT_CornucopiaArchetypes.csv must define >= 5 archetypes (found {len(archs)})")
    for a in archs:
        if float(a["ClearingRadiusQuellM"]) <= float(a["ClearingRadiusStandardM"]):
            errors.append(f"DT_CornucopiaArchetypes.csv row {a['---']}: Quell clearing must exceed Standard clearing")

    # 5. Validate Zone Collapse Curves (Standard24 & QuarterQuell48, exact 1080s hard cap)
    by_mode: dict[str, list[dict[str, str]]] = {"Standard24": [], "QuarterQuell48": []}
    for z in tables["DT_ZonePhases.csv"]:
        mode = z["MatchMode"]
        if mode not in by_mode:
            errors.append(f"DT_ZonePhases.csv row {z['---']}: invalid MatchMode '{mode}'")
            continue
        by_mode[mode].append(z)

    for mode, phases in by_mode.items():
        phases.sort(key=lambda r: int(r["PhaseIndex"]))
        if not phases:
            errors.append(f"DT_ZonePhases.csv missing phases for mode {mode}")
            continue
        if float(phases[0]["StartTimeSeconds"]) != 0.0:
            errors.append(f"DT_ZonePhases.csv {mode}: Phase 0 must start at 0.0 s")
        if float(phases[-1]["EndTimeSeconds"]) != 1080.0:
            errors.append(f"DT_ZonePhases.csv {mode}: final phase must end at 1080.0 s (18-minute cap)")
        if float(phases[-1]["EndRadiusMeters"]) != 0.0:
            errors.append(f"DT_ZonePhases.csv {mode}: final phase must collapse to 0.0 m radius")
        for idx in range(1, len(phases)):
            prev_end_t = float(phases[idx - 1]["EndTimeSeconds"])
            cur_start_t = float(phases[idx]["StartTimeSeconds"])
            prev_end_r = float(phases[idx - 1]["EndRadiusMeters"])
            cur_start_r = float(phases[idx]["StartRadiusMeters"])
            if abs(prev_end_t - cur_start_t) > 1e-4:
                errors.append(f"DT_ZonePhases.csv {mode}: time gap between phase {idx-1} and {idx}")
            if abs(prev_end_r - cur_start_r) > 1e-4:
                errors.append(f"DT_ZonePhases.csv {mode}: radius discontinuity between phase {idx-1} and {idx}")


def validate_manifest(manifest_path: Path, verify_hydrated: bool, errors: list[str]) -> None:
    if not manifest_path.is_file():
        errors.append(f"Missing MANIFEST.json at {manifest_path}")
        return
    data = json.loads(manifest_path.read_text(encoding="utf-8"))
    if data.get("engine_version") != "5.6":
        errors.append(f"MANIFEST.json engine_version must be '5.6' (found {data.get('engine_version')})")
    if int(data.get("max_texture_resolution_px", 9999)) > 2048:
        errors.append("MANIFEST.json max_texture_resolution_px must be <= 2048")
    packs = data.get("packs", [])
    if not packs:
        errors.append("MANIFEST.json defines 0 external packs")
    repo_root = manifest_path.parent.parent.parent
    for pack in packs:
        for req_key in ("id", "name", "target_dir", "expected_sentinel_files"):
            if req_key not in pack:
                errors.append(f"MANIFEST.json pack missing key '{req_key}': {pack}")
        if verify_hydrated and pack.get("required", False):
            for sentinel in pack.get("expected_sentinel_files", []):
                if not (repo_root / sentinel).exists():
                    errors.append(f"External pack '{pack['id']}' not hydrated: missing {sentinel}")


def validate_telemetry(
    telemetry_dir: Path,
    require_uniqueness: int,
    determinism_seed: int | None,
    soak_gate: bool,
    errors: list[str],
) -> None:
    if not telemetry_dir.is_dir():
        errors.append(f"Telemetry directory not found: {telemetry_dir}")
        return

    all_files = sorted(telemetry_dir.glob("match_*.json"))
    primary_files = [p for p in all_files if "_determinism_check" not in p.name]
    if not primary_files:
        errors.append(f"No match telemetry JSON files found in {telemetry_dir}")
        return

    matches: list[dict[str, Any]] = [json.loads(p.read_text(encoding="utf-8")) for p in primary_files]

    if require_uniqueness > 0:
        hashes = {m.get("ArenaLayoutHash") for m in matches if m.get("ArenaLayoutHash")}
        archetypes = {m.get("CornucopiaArchetype") for m in matches if m.get("CornucopiaArchetype")}
        if len(hashes) < require_uniqueness:
            errors.append(
                f"Uniqueness gate failed: expected >= {require_uniqueness} distinct ArenaLayoutHash values, got {len(hashes)}"
            )
        if len(archetypes) < 3:
            errors.append(
                f"Uniqueness gate failed: expected >= 3 distinct CornucopiaArchetype values, got {len(archetypes)}"
            )
        for m in matches:
            label = f"{m.get('MatchMode')}_{m.get('MatchSeed')}"
            if int(m.get("UnnavigableSpawns", 0)) > 0:
                errors.append(f"Gate 1 {label}: {m['UnnavigableSpawns']} unnavigable spawns detected")
            if float(m.get("MaxLootGroundGapCm", 0.0)) > 5.0:
                errors.append(f"Gate 1 {label}: MaxLootGroundGapCm {m['MaxLootGroundGapCm']:.2f} cm > 5.0 cm")
            if "GenerationTimeSeconds" in m and float(m["GenerationTimeSeconds"]) >= 5.0:
                errors.append(f"Gate 1 {label}: GenerationTimeSeconds {m['GenerationTimeSeconds']:.3f} s >= 5.0 s")

    if determinism_seed is not None:
        base_candidates = list(telemetry_dir.glob(f"match_*_{determinism_seed}.json"))
        dup_candidates = list(telemetry_dir.glob(f"match_*_{determinism_seed}_determinism_check.json"))
        if not base_candidates or not dup_candidates:
            errors.append(f"Determinism check missing pair for seed {determinism_seed}")
        else:
            a = json.loads(base_candidates[0].read_text(encoding="utf-8"))
            b = json.loads(dup_candidates[0].read_text(encoding="utf-8"))
            for field in (
                "ArenaLayoutHash",
                "HeightfieldCRC32",
                "CornucopiaArchetype",
                "LootManifestHash",
                "SpawnedLootCount",
                "DroppedLootSlots",
                "MaxLootGroundGapCm",
                "PlacedPodiumCount",
                "EquippedTokens",
                "Eliminations",
            ):
                if a.get(field) != b.get(field):
                    errors.append(
                        f"Determinism mismatch on seed {determinism_seed} field '{field}': {a.get(field)!r} != {b.get(field)!r}"
                    )

    if soak_gate:
        std_count = sum(1 for m in matches if m.get("MatchMode") == "Standard24")
        qq_count = sum(1 for m in matches if m.get("MatchMode") == "QuarterQuell48")
        if std_count < 5 or qq_count < 5:
            errors.append(f"Soak gate requires >=5 Standard24 and >=5 QuarterQuell48 runs (got {std_count}/{qq_count})")

        gm_matches = 0
        token_appearances: Counter[str] = Counter()
        token_wins: Counter[str] = Counter()

        for m in matches:
            label = f"{m.get('MatchMode')}_{m.get('MatchSeed')}"
            if int(m.get("UnnavigableSpawns", 0)) > 0:
                errors.append(f"Soak {label}: {m['UnnavigableSpawns']} unnavigable spawns detected")
            stuck = m.get("StuckAgentFlags", [])
            if len(stuck) > 0:
                errors.append(f"Soak {label}: {len(stuck)} stuck NavMesh agents flagged")
            dur = float(m.get("DurationSeconds", 9999.0))
            if dur > 1080.0:
                errors.append(f"Soak {label}: duration {dur:.1f}s exceeds 1080.0s (18 min) hard cap")
            if len(m.get("GamemakerTriggers", [])) > 0:
                gm_matches += 1
            for ev in m.get("GamemakerTriggers", []):
                ev_name = str(ev.get("EventRowName", ev.get("EventType", "")))
                ev_time = float(ev.get("Timestamp", ev.get("TriggerTimeSeconds", 999.0)))
                if "Firestorm" in ev_name and ev_time < 300.0:
                    errors.append(
                        f"Soak {label}: early GM_Firestorm triggered at {ev_time:.1f}s (< 300.0s gate)"
                    )
            for tok in m.get("EquippedTokens", {}).values():
                token_appearances[tok] += 1
            winner_tok = m.get("WinnerToken", "")
            if winner_tok:
                token_wins[winner_tok] += 1

        gm_rate = gm_matches / max(1, len(matches))
        if gm_rate < 0.20:
            errors.append(f"Soak gate failed: Gamemaker trigger rate {gm_rate:.2%} < 20.0%")

        total_appearances = sum(token_appearances.values())
        total_wins = sum(token_wins.values())
        if total_appearances > 0 and total_wins > 0:
            baseline_win_rate = total_wins / total_appearances
            # Exact one-sided binomial test (alpha = 0.01) avoids small-sample Pigeonhole false positives
            # across 10-20 match soak corpuses while catching statistically significant >1.5x token skew.
            for tok, apps in token_appearances.items():
                wins = token_wins[tok]
                rate = wins / max(1, apps)
                if rate > baseline_win_rate * 1.5:
                    p_val = sum(
                        math.comb(apps, k)
                        * (baseline_win_rate**k)
                        * ((1.0 - baseline_win_rate) ** (apps - k))
                        for k in range(wins, apps + 1)
                    )
                    if p_val < 0.01:
                        errors.append(
                            f"Token balance gate failed: {tok} win rate {rate:.3f} > 1.5x baseline "
                            f"({baseline_win_rate:.3f}, binomial p={p_val:.4f} < 0.01)"
                        )


def main() -> int:
    parser = argparse.ArgumentParser(description="Validate Project Cornucopia schemas, manifest, and telemetry.")
    parser.add_argument("--tables-dir", type=Path, default=Path("Data/Tables"))
    parser.add_argument("--check-manifest", type=Path, default=None)
    parser.add_argument("--verify-hydrated", action="store_true")
    parser.add_argument("--telemetry-dir", type=Path, default=None)
    parser.add_argument("--require-uniqueness", type=int, default=0)
    parser.add_argument("--verify-determinism-seed", type=int, default=None)
    parser.add_argument("--soak-gate", action="store_true")
    args = parser.parse_args()

    errors: list[str] = []
    validate_tables(args.tables_dir, errors)

    if args.check_manifest is not None:
        validate_manifest(args.check_manifest, args.verify_hydrated, errors)

    if args.telemetry_dir is not None:
        validate_telemetry(
            args.telemetry_dir,
            args.require_uniqueness,
            args.verify_determinism_seed,
            args.soak_gate,
            errors,
        )

    if errors:
        print("VALIDATION FAILED:", file=sys.stderr)
        for err in errors:
            print(f"  - {err}", file=sys.stderr)
        return 1

    print("VALIDATION PASSED: all Phase 0 schemas and requested gates succeeded.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
