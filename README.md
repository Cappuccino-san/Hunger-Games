# Project Cornucopia — Hunger Games Survival Arena

[![CI](https://github.com/Cappuccino-san/Hunger-Games/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/Cappuccino-san/Hunger-Games/actions/workflows/ci.yml)
[![Release](https://img.shields.io/badge/Release-v1.0.4-blue)](https://github.com/Cappuccino-san/Hunger-Games/releases)
![Unreal Engine](https://img.shields.io/badge/Unreal_Engine-5.9.0-0E1128?logo=unrealengine&logoColor=white)
![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white)
![clang-format](https://img.shields.io/badge/clang--format-21.1.6-262D3A?logo=llvm&logoColor=white)
![Git LFS](https://img.shields.io/badge/Git_LFS-70_Assets_(3.58_MiB)-F05032?logo=git&logoColor=white)
![Platform](https://img.shields.io/badge/Platform-Windows_x64-0078D6?logo=windows&logoColor=white)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

**Project Cornucopia** is a deterministic, 24- and 48-tribute Hunger Games survival arena built in **Unreal Engine 5.9.0 (C++20)** — engineered from the ground up with `90%+` text-editable C++/CSV/INI architecture, zero third-party asset dependencies in Git, and standalone `Win64 Shipping` packaging. Every match generates a fresh `1024 m × 1024 m` 5-biome arena from a single integer seed while reproducing bit-identical terrain, Cornucopia layout, loot manifests, token assignments, and simulation outcomes across runs.

---

## Key Systems

* **Deterministic 5-Biome Procedural Arena (`UArenaGeneratorSubsystem`):** Chunked `8×8` `UDynamicMeshComponent` heightfield (`1024 m × 1024 m`, `2 m` vertex spacing, async Chaos collision) driven by 8 isolated splitmix64 `FRandomStream` channels (`Terrain`, `Biomes`, `Cornucopia`, `Loot`, `Podiums`, `Tokens`, `AI`, `Gamemaker`). Guarantees all 5 Voronoi biomes per seed (`Forest`, `RuinedUrban`, `AridBadlands`, `AlpineTundra`, `SwampMarsh`) with a single-draw-call RGBA vertex-splat terrain shader, `PCG_ArenaBiomeScatter` HISM foliage/rock scatter (`~20k–21k` instances in `15–16` buckets with solid blocker collision and tiered cull distances), dynamic NavMesh invokers, and SHA-256 `ArenaLayoutHash` telemetry.
* **5-Archetype Star-Spire Cornucopia (`ACornucopiaGenerator`):** Procedurally constructs 1 of 5 distinct plinth layouts (`CORN_ClassicHorn`, `CORN_MonolithicRing`, `CORN_RuinedAmphitheater`, `CORN_SplitBridgeClearing`, `CORN_SunkenVault`) with buried foundation skirts, walkable stair ramps, and mode-scaled ground-snapped loot rings (`42` items in `Standard24`; `76` in `QuarterQuell48`, `0.00–2.00 cm` max ground gap).
* **Dual Match Modes (`Standard24` & `QuarterQuell48`):** Supports classic 24-tribute matches (`45 m` single podium ring) and Parametric + Lore-Lite 50th Quarter Quell 48-tribute matches (`68 m / 75 m` staggered dual-arc podiums, `1.8x` loot scaling, heightened environmental toxicity). Includes `60 s` podium lock countdown and step-off `Damage.Hazard.Landmine` detonation.
* **GAS 9-Attribute Vitals & 5-Archetype Directional Combat:** Full `GameplayAbilities` stack tracking `Health`, `Stamina`, `Hydration`, `Nutrition`, `BodyTemp`, `Poise`, `BleedRate`, `Toxicity`, and weight-based `Encumbrance`. Supports 5 weapon archetypes (`CombatKnife`, `Spear`, `Hatchet`/`Machete`, `RecurveBow`, `ImprovisedSling`) with socket-swept directional melee, `180 ms` universal parry window (`+22` stamina & attacker stagger), `240 ms` dodge i-frames, decoupled ranged ADS/bow draw, `2.2x / 1.0x / 0.70x` bone-zone ballistics with `100%` arrow/spear recovery, and physical death weapon/loot drops.
* **8 Bounded Tribute Tokens (`UTributeTokenComponent`):** Single-stack passive Gameplay Effects strictly clamped to `[0.85, 1.15]` (`5%–15%` modifiers) with socketed diegetic charms and runtime stacking/rogue-GE guards.
* **3-Tier AI LOD (`UAISignificanceSubsystem`) & `N×N` Trust Matrix (`UTributeTrustSubsystem`):** Scales cleanly to 47 autonomous bots via dynamic distance partitioning — **Tier 0** (nearest `8` @ `60 Hz`, full CMC/BT/EQS/Crowd), **Tier 1** (ranks `9–18` `<= 150 m` @ `10 Hz` + URO `AnimLOD1`), and **Tier 2** (`> 150 m`, up to `30` bots @ `2 Hz` time-sliced waypoint-graph & GAS offscreen simulation). Directed `N×N` trust drives organic `2–4` tribute alliances, truce trades, friendly-fire suppression, and escalating endgame betrayal (`<= 6` alive, forced dissolution at `<= 2`).
* **Gamemaker Director (`UGamemakerDirectorSubsystem`) & Shrinking Hazard Zone:** Time-paced arena events (`GM_Firestorm`, `GM_ToxicFog`, `GM_AcidSquall`, `GM_MuttationPack`, `GM_SponsorDrop`) with universal `8–10 s` diegetic countdown pop-ups and a 6-phase collapsing storm boundary (`1080 s` hard cap).
* **Bundled DX12 SM6 PSO Cache & 32-Voice Audio Budget:** Ships `Build/Windows/PipelineCaches/Cornucopia_PCD3D_SM6.spc` (`277` expanded stable PSOs → `223–224` binary PSOs compiled into `Cornucopia-Windows.pak`) gated by `UCornucopiaGameInstance`'s runtime arena-load warm-up (`0.52 s` warm-up, `0` post-load hitches `> 33 ms`), paired with a 32-voice `UCornucopiaAudioSubsystem` (`MetaSounds` + 4 `USoundConcurrency` buckets, `0` Tier-2 voices).

---

## Verified Performance & Reliability Benchmarks

### Gate 2 — 4-Cell DX12 Performance (`1920×1080`, GTX 1070 Ti 8 GB, Seed `1001`, Bloodbath + `GM_Firestorm`)

All **28/28 Gate 2 checks PASS** (`13,530` sampled frames, **`0` post-load hitches `> 33 ms`**; full Unreal Insights breakdown in [docs/M5_02_OPTIMIZATION_REPORT.md](docs/M5_02_OPTIMIZATION_REPORT.md) and [docs/M5_03_GATE_VERIFICATION_REPORT.md](docs/M5_03_GATE_VERIFICATION_REPORT.md)):

| Mode & Render Tier | Avg FPS (Frame) | 1% Low FPS (P99) | Max Frame | Hitches `> 33 ms` | Peak VRAM (`nvidia-smi`) | Peak Draw Calls |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| **`Standard24` — `Tier_A_SoftwareLumen`** | **`95.9 FPS`** (`10.43 ms`) | **`78.2 FPS`** (`12.79 ms`) | `15.06 ms` | **`0`** | `2,290 MB` (`2.24 GB`) | `855` (`732` avg) |
| **`Standard24` — `Tier_B_NonRT`** | **`131.9 FPS`** (`7.58 ms`) | **`103.3 FPS`** (`9.68 ms`) | `12.54 ms` | **`0`** | `1,562 MB` (`1.53 GB`) | `953` (`838` avg) |
| **`QuarterQuell48` — `Tier_A_SoftwareLumen`** | **`93.9 FPS`** (`10.65 ms`) | **`76.1 FPS`** (`13.15 ms`) | `17.13 ms` | **`0`** | `2,291 MB` (`2.24 GB`) | `1,235` (`1,090` avg) |
| **`QuarterQuell48` — `Tier_B_NonRT`** | **`129.1 FPS`** (`7.75 ms`) | **`100.4 FPS`** (`9.96 ms`) | `13.01 ms` | **`0`** | `1,580 MB` (`1.54 GB`) | `1,342` (`1,189` avg) |

> **Packaged `Win64 Shipping` (`v1.0.2`, `701.18 MiB`, DX12 `1080p`):** `QuarterQuell48` Tier A **`103.2 FPS`** avg (`9.69 ms`) / **`84.4 FPS`** 1% low (`11.85 ms` P99, `0` post-load hitches `> 33 ms`, `18/32` peak audio voices, `223` bundled SM6 PSOs, `69/69` project assets cooked); prior `v1.0.0` cold-cache baseline: `Standard24` Tier A `102.2 FPS` / `83.3 FPS` 1% low, `QuarterQuell48` Tier A `104.9 FPS` / `89.5 FPS` 1% low (`0` hitches).

### Reliability, Determinism & Automation Verification

* **21-Match Headless `-NullRHI` Soak (`Seeds 1001–1010` + `2001–2005` `Standard24` + `3001–3005` `QuarterQuell48` + duplicate `1001`):** `0` crashes/asserts, `0` unnavigable spawns, `0` stuck NavMesh bots, `20/20` unique `ArenaLayoutHash`, `5/5` Cornucopia archetypes, `100%` match termination `<= 1080 s` (`214.5–694.8 s`), `0.66–0.75 s` arena generation (`< 5.0 s`), `0.00–2.00 cm` max loot gap, `100%` Gamemaker trigger rate (`0` early `< 300 s` firestorms), and `0` token win-rate skew violations (`p >= 0.165` vs. `alpha = 0.01`).
* **Bit-Identical Determinism (Seed `1001` Run A vs. Run B):** Exact match on `ArenaLayoutHash` (`32e8a0b38f40ad3b...`), `HeightfieldCRC32` (`2946f894`), `CornucopiaArchetype` (`CORN_RuinedAmphitheater`), `LootManifestHash` (`5bf07cc5f0cea718...`), `42/42` loot, `24/24` podiums, `EquippedTokens` (`ebc9ad2809d6c7ca`), and all `23` `Eliminations` (`f9e82ec753930fdc`).
* **Headless Automation Suite (`-NullRHI`):** **`39/39` tests PASS (`0` failures)** covering `Cornucopia.M2.*`–`M6.*` plus `v1.0.1` and `v1.0.2` regression coverage.
* **`v1.0.1` Polish & Stability Fixes:** Resolved early podium landmine death elimination/restart soft-locks, added Cornucopia cover-box AI whisker/flank avoidance, and baked solid trunk/boulder collision directly into `SM_Biome_*` static meshes.

### What's New in `v1.0.2`

* **Clean `OpenLevel` Match Transitions (`UCornucopiaGameInstance`):** Routed Restart Match, Play Again, and Main Menu → Enter Arena through clean `OpenLevel` reloads with a session PSO fast-path and ungrouped numeric seed-input parsing.
* **District `1–12` Character Pipeline & Blender FBX Workflow:** Cooked project-owned character rig (`Content/Cornucopia/Character/*`), multi-zone tactical uniform PBR materials (`Mat_Skin`, `Mat_Hair`, `Mat_Shirt`, `Mat_PantsBoots`, `Mat_Trim`), District `1–12` (`1M+1F` / `2M+2F`) roster with back/front jersey plates, 8 anatomy-fitted 3D tribute tokens, and a drop-in Blender FBX import/export pipeline ([docs/BLENDER_CHARACTER_GUIDE.md](docs/BLENDER_CHARACTER_GUIDE.md)).
* **Cooked 44.1 kHz PCM `USoundWave` Audio Suite:** Bundled 8 cooked 44.1 kHz PCM `USoundWave` assets (`SW_MatchStartCannon`, `SW_CannonBoom`, `SW_CountdownTick`, `SW_SponsorChime`, `SW_WeaponImpact`, `SW_BowRelease`, `SW_Footstep`, `SW_BiomeAmbience`) delivering 3-2-1 countdown ticks, T=0 start cannon, and global elimination cannons in `Win64_Shipping`.
* **Shipping-Safe Ranged Aiming & Ballistics HUD:** Added ranged ADS/draw reticle, charge/ammo readout, and projected Slate ballistic trajectory arc + impact ring for the Recurve Bow and Improvised Sling.
* **Podium Skip, Snare Trap & Bleeding Feedback:** Added `[Y]` keybind + `[Y] SKIP COUNTDOWN TO 10s` HUD pill, deployable `AWireSnareTrapActor` (`TRAP_Snare`), and pulsing crimson bleeding HUD vignette, alert banner, hit-flash, and cooked `M_BloodDecal` ground blood trails.

---

### v1.0.4 Highlights
- **48 MPFB2 Human Tribute Models (`SKM_Tribute_D01–D12`):** Overhauled all 48 District 1–12 Male/Female tributes in Blender 4.5 on the 67-bone `TutorialTPP_Skeleton` with clean shoulder/arm skinning, natural relaxed hands/thumbs, tailored District uniforms (removed flat red enemy overrides), flush front/back jersey number plates, snug wrist token cuffs, unique hairstyles, and 8 deterministic per-Tribute 3D iris colors (`Mat_EyeWhite` + `Mat_EyeIris`).
- **Palm-Seated Weapon Grips, Two-Handed Spears & Quiver/Arrow Split:** Corrected UE5 left-handed palm anchor offsets (`hand_r`/`hand_l`) and removed stale forward handle shifts across all melee and bow meshes, added a two-handed left-forward/right-back stance for Spears and Trident (renamed from `Barbed Trident`), oriented ground arrow quivers (`SM_AMMO_Arrow`) and leather slings (`SM_WPN_ImprovisedSling`) horizontally, and added a dedicated single broadhead arrow projectile (`SM_PROJ_Arrow`) so bows fire arrows instead of quivers.
- **Left Arm Bone Axis Fix & Slope-Aware AI Pathing:** Resolved the 90° left elbow/wrist twist in `UTributeAnimInstance` (`lowerarm_l +Y` / `hand_l -Z`) and upgraded `ATributeAIController` with `WalkableFloorZ` ground-slope lookahead, `±90°/±125°` escape bearings, and hill-oscillation unstuck recovery.
- **Senior-Dev Repo Governance:** Added `.github/dependabot.yml`, PR/issue templates, `SECURITY.md`, `.env*` gitignore hygiene, and one-command `Scripts/reimport_all_blender_assets.ps1`.

### v1.0.3 Highlights
- **Strict Cornucopia Loot Placement & Safe Overhang Drops:** Locked Cornucopia spawns strictly to walkable plinth decks and designated interior pedestals across all 5 archetypes (zero spire/arch/branch spawns) and clamped dropped/aftermath loot strictly to local floor geometry under overhangs (`40/40` headless automation tests PASS).
- **Orbiting Cornucopia Main Menu:** Replaced the static menu backdrop with a live, lit orbiting camera framing the procedural Cornucopia; defaults to Standard (24 Tributes), a fresh randomized Arena Seed every launch, and Token `1/8` with clean non-ID labels.
- **Options & Keybindings Overlay:** Accessible from both the Main Menu and `[Esc]` Pause Menu with live Mouse Sensitivity, Invert Y-Axis, Master Volume, Tactical Minimap toggle, Render Tier toggle, and click-to-rebind Enhanced Input controls persisted across `OpenLevel` reloads.
- **9-Slot Backpack Expansion & Weapon-First Hotbar:** Picking up an Expedition Pack (`GEAR_TacticalPack`) expands the hotbar from `1–5` to `1–9` (`+4` bonus slots, `+8 kg` carry cap), auto-sorting carried gear cleanly as **Melee → Recurve Bow → Sling → Medical → Consumables → Traps**.
- **Context-Aware Combat HUD:** Dynamic bottom keybind strip adapts automatically to your held weapon (melee vs. ranged vs. unarmed) and live custom keybinds, paired with an auto-widening bottom-left Tribute Token badge.

## Controls & Quick Start

### Player Controls

| Input | Action | Input | Action |
| :--- | :--- | :--- | :--- |
| `W` `A` `S` `D` / `Mouse` | Move / 3P OTS Camera | `E` | Loot / Interact |
| `Space` / `Shift` / `C` (`Ctrl`) | Jump & Mantle / Sprint / Crouch & Slide | `1`–`5` (`1`–`9` with Expedition Pack) / `0` / `Tab` / `Z` | Quick-Slots / Unarmed / Cycle / Drop |
| `LMB` | Light Melee / Draw & Fire Bow or Sling | `F` / `B` | Non-Pausing Radial Field Crafting |
| `RMB` | Block (`180 ms` Parry) / Decoupled Ranged ADS | `T` | Propose / Break Alliance Truce |
| `MMB` / `R` / `Q` / `G` / `X` | Heavy Attack / Parry / Throw / Dodge (`240 ms` i-frames) | `M` | Tactical Zone Map |
| `Y` | Skip Podium Countdown to `10 s` | `Esc` (`P`) | Pause Menu |

### Run Standalone `Cornucopia.exe` (No Editor Required)

```powershell
# Standard 24-Tribute Match (1080p DX12, Tier A Software Lumen)
& "Saved/StagedBuilds/Win64_Shipping/Cornucopia.exe" -d3d12 -MatchMode=Standard24 -MatchSeed=1001 -RenderTier=Tier_A_SoftwareLumen -ResX=1920 -ResY=1080 -windowed

# 50th Quarter Quell 48-Tribute Match (1080p DX12, Tier B Non-RT fallback)
& "Saved/StagedBuilds/Win64_Shipping/Cornucopia.exe" -d3d12 -MatchMode=QuarterQuell48 -MatchSeed=1001 -RenderTier=Tier_B_NonRT -ResX=1920 -ResY=1080 -windowed
```

### Build, Test & Package From Source

**Prerequisites:** Unreal Engine `5.9.0`, Visual Studio 2022 C++ Build Tools (MSVC v143 + Windows SDK + `.NET 4.8`), Git LFS, Python 3, `clang-format 21.1.6`.

```powershell
# 1. Configure UE5_ROOT, pull LFS assets (70 files, 3.58 MiB), and validate Phase 0 schemas
[Environment]::SetEnvironmentVariable("UE5_ROOT", "D:\SN850X\UE_5.9", "User")
git lfs pull
python Scripts/validate_schemas.py --tables-dir Data/Tables --check-manifest Content/External/MANIFEST.json

# 2. Compile CornucopiaEditor (Win64 Development)
& "$env:UE5_ROOT\Engine\Build\BatchFiles\Build.bat" CornucopiaEditor Win64 Development -Project="$PWD\Cornucopia.uproject" -WaitMutex -FromMsBuild

# 3. Run headless dual-mode soak & determinism verification, or 4-cell DX12 perf profiling
pwsh -File Scripts/run_soak_test.ps1 -DualModeSoak
pwsh -File Scripts/run_perf_profile.ps1 -Mode Both -RenderTier Both -Seed 1001 -UseEditorGame

# 4. Package standalone Win64 Shipping executable (IoStore + Oodle + bundled DX12 SM6 PSO cache)
pwsh -File Scripts/package_local.ps1 -Configuration Shipping -Clean
```

---

## Architecture, Directory Map & Milestone Reports

```text
Hunger-Games/
├── Source/Cornucopia/           # C++20 gameplay module (AI, Arena, Audio, Character, Core, Data, Gamemaker, GAS, UI, Tests)
├── Data/Tables/                 # Source-of-truth Phase 0 CSVs (7 schemas: Biomes, Archetypes, Items, Recipes, Tokens, Zones, Events)
├── Content/Cornucopia/          # 69 Git LFS .uasset/.umap files (DataTables, PCG, Character Rig & PBR Materials, Procedural Biome Meshes, Audio, Input, Map)
├── Build/Windows/PipelineCaches/# Bundled DX12 SM6 PSO cache (Cornucopia_PCD3D_SM6.spc, Git LFS)
├── Scripts/                     # Schema validator, soak & perf harnesses, PSO collector, local RunUAT packager, UE Editor Python builders
└── docs/                        # Engineering blueprint, Blender character guide, and M5–M6 verification reports
```

### Authoring Guides & Documentation

* **[Blender Character Authoring & Drop-In Guide](docs/BLENDER_CHARACTER_GUIDE.md):** Export the exact UE 5.9 `TutorialTPP` rig/scale template, sculpt Male & Female tribute meshes in Blender with 5-slot PBR materials (`Mat_Skin`, `Mat_Hair`, `Mat_Shirt`, `Mat_PantsBoots`, `Mat_Trim`), and import drop-in FBX replacements with zero manual retargeting.

### Completed Milestones (`M0`–`M6`) & Verification Reports

| Milestone | Scope | Status | Reference |
| :--- | :--- | :---: | :--- |
| **`M0`** | Repo, Git LFS, C++20 skeleton, 7 Phase 0 CSVs & GitHub Actions CI | **Done** | [ENGINEERING_BUILD_PLAN.md](docs/ENGINEERING_BUILD_PLAN.md) |
| **`M1`** | `8×8` `DynamicMesh` arena, 5 Cornucopia archetypes, podiums, `ATributeCharacter` & Gate 1 determinism | **Done** | [ENGINEERING_BUILD_PLAN.md](docs/ENGINEERING_BUILD_PLAN.md) |
| **`M2`** | GAS 9-attribute vitals, 8 Tribute Tokens, 5-archetype combat/ballistics, inventory, radial craft & HUD | **Done** | [ENGINEERING_BUILD_PLAN.md](docs/ENGINEERING_BUILD_PLAN.md) |
| **`M3`** | 3-tier AI LOD (`47` bots), BT/EQS, `N×N` alliances/betrayal, Gamemaker Director & dual-mode soak | **Done** | [ENGINEERING_BUILD_PLAN.md](docs/ENGINEERING_BUILD_PLAN.md) |
| **`M4`** | Master 5-biome RGBA terrain shader, dense `PCG_ArenaBiomeScatter`, 32-voice MetaSounds & RenderTier toggle | **Done** | [ENGINEERING_BUILD_PLAN.md](docs/ENGINEERING_BUILD_PLAN.md) |
| **`M5`** | Unreal Insights 4-cell baseline, P0–P2 48-bot optimizations (`93.9–131.9 FPS`, `0` hitches) & 21-match audit | **Done** | [Baseline](docs/M5_01_BASELINE_PROFILE_REPORT.md) · [Optimization](docs/M5_02_OPTIMIZATION_REPORT.md) · [Gate 2/3 Report](docs/M5_03_GATE_VERIFICATION_REPORT.md) |
| **`M6`** | Bundled DX12 SM6 PSO cache + warm-up gate, `Win64 Shipping/Dev` packaging & Gate 4 clean-clone verification | **Done** | [PSO Report](docs/M6_01_PSO_CACHE_REPORT.md) · [Packaging Report](docs/M6_02_PACKAGING_REPORT.md) · [Clean-Clone Gate](docs/M6_03_CLEAN_CLONE_GATE_REPORT.md) |

---

## License

Licensed under the [MIT License](LICENSE) — Copyright (c) 2026 Nicholas Napoli.
