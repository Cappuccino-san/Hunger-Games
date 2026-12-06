# Project Cornucopia — Deterministic UE 5.6 Engineering Build Plan & Repository Blueprint

- **Target Engine:** Unreal Engine 5.6 (`BuildSettingsVersion.V5`, C++20, Windows 11 x64 Standalone `.exe`)
- **Repository Target:** `https://github.com/Cappuccino-san/Hunger-Games`
- **Match Modes:** `EMatchMode::Standard24` (1 Player + 23 AI) and `EMatchMode::QuarterQuell48` (1 Player + 47 AI, Parametric + Lore-Lite)
- **Camera & Locomotion:** Strictly 3rd-Person Over-The-Shoulder (OTS), `UCharacterMovementComponent` (CMC) + UE 5.6 Game Animation Sample (GASP) PoseSearch Motion Matching (Manny/Quinn rig)
- **Terrain Backbone:** Chunked 8×8 `UDynamicMeshComponent` grid (`128 m/cell`, `1024 m × 1024 m` arena) via `GeometryCore`/`GeometryFramework`, async Chaos complex-as-simple collision cooking, 4-channel RGBA vertex-color biome splatting, runtime `UPCGComponent` scattering, Dynamic NavMesh Invokers
- **Distant AI Backbone:** 3-Tier `UAISignificanceSubsystem` with Abstracted Deterministic Offscreen Simulation for Tier 2 (`>150 m`)

---

## 1. System Architecture & Failure-Mode Matrix

### 1.1 C++ Module Layout (`Source/Cornucopia/`)

```text
Source/
├── Cornucopia.Target.cs
├── CornucopiaEditor.Target.cs
└── Cornucopia/
    ├── Cornucopia.Build.cs
    ├── Public/
    │   ├── Core/
    │   │   ├── CornucopiaModule.h
    │   │   ├── CornucopiaTypes.h                 // EMatchMode, EBiomeType, ECornucopiaArchetype, FMatchConfig
    │   │   ├── CornucopiaRNGSubsystem.h          // UGameInstanceSubsystem: FRandomStream isolated sub-streams
    │   │   ├── CornucopiaGameMode.h              // Match lifecycle, countdown, podium spawn, win/termination
    │   │   ├── CornucopiaGameState.h             // Alive count, active zone phase, match clock, ArenaLayoutHash
    │   │   ├── CornucopiaTelemetrySubsystem.h    // UWorldSubsystem: Saved/Telemetry/match_<mode>_<seed>.json
    │   │   └── CornucopiaGameplayTags.h          // UE_DECLARE_GAMEPLAY_TAG_EXTERN native tags
    │   ├── Arena/
    │   │   ├── ArenaGeneratorSubsystem.h         // UWorldSubsystem: 8x8 DynamicMesh heightfield, Voronoi biomes, rivers
    │   │   ├── ArenaTerrainChunk.h               // AActor: UDynamicMeshComponent + vertex splat + async collision
    │   │   ├── CornucopiaGenerator.h             // AActor: 5 archetypes, cover/pedestal scatter, mode-scaled loot
    │   │   ├── PodiumActor.h                     // AActor: Movement lock, step-off landmine trigger, Niagara blast
    │   │   ├── ArenaHazardZoneActor.h            // AActor: Shrinking lethal perimeter + Quarter Quell toxic edge
    │   │   └── ArenaWaypointGraph.h              // Coarse nav graph baked post-terrain for Tier-2 offscreen AI
    │   ├── GAS/
    │   │   ├── TributeAbilitySystemComponent.h   // Custom ASC with tag-stacking guards & token effect tracking
    │   │   ├── TributeAttributeSet.h             // Health, Stamina, Hydration, Nutrition, BodyTemp, Poise, BleedRate, Toxicity, Encumbrance
    │   │   ├── TributeTokenComponent.h           // Applies bounded 5%-15% passive GE + Token.* tag + charm mesh
    │   │   ├── Abilities/
    │   │   │   ├── GA_MeleeAttack.h              // Light/Heavy directional swing, socket sub-stepped sweep, hit-stop
    │   │   │   ├── GA_BlockParry.h               // Stance block + 180 ms universal parry window + poise reflect
    │   │   │   ├── GA_RangedBow.h                // Draw stamina drain, trajectory preview, ballistic arrow spawn
    │   │   │   ├── GA_ThrowWeapon.h              // Recoverable spear/knife/rock ballistic throw
    │   │   │   ├── GA_FieldCraft.h               // Non-pausing radial craft progress + recipe validation
    │   │   │   └── GA_ConsumeItem.h              // Eat/drink/bandage + Quarter Quell untreated-water toxicity roll
    │   │   └── Effects/
    │   │       ├── MMC_VitalsDecay.h             // UGameplayModMagnitudeCalculation for biome/encumbrance decay
    │   │       └── ExecCalc_CombatDamage.h       // UGameplayEffectExecutionCalculation (bone zones, poise, bleed)
    │   ├── Character/
    │   │   ├── TributeCharacter.h                // Shared player/AI base: CMC + GASP PoseSearch + ASC + Inventory + Token
    │   │   ├── TributePlayerController.h         // Enhanced Input mapping, free-look podium lock, HUD binding
    │   │   ├── InventoryComponent.h              // Weight-based encumbrance, equipped weapon slots, loot pickup
    │   │   └── BallisticProjectile.h             // Gravity-drop arrow/spear/rock, bone hit, world-stick recovery
    │   ├── AI/
    │   │   ├── TributeAIController.h             // UAIPerceptionComponent (Sight + MetaSounds Hearing), BT, EQS
    │   │   ├── AISignificanceSubsystem.h         // UWorldSubsystem: 3-tier distance LOD + Tier-2 offscreen sim
    │   │   ├── TributeTrustSubsystem.h           // UWorldSubsystem: Dynamic N×N directed trust matrix + alliances/betrayal
    │   │   ├── Tasks/                            // BTTask_EvaluateCornucopiaRush, BTTask_SeekWaterAndBoil, BTTask_CraftItem
    │   │   └── EQS/                              // EnvQueryGenerator_LootInRadius, EnvQueryTest_ZoneSafety
    │   ├── Gamemaker/
    │   │   ├── GamemakerDirectorSubsystem.h      // UWorldSubsystem: Stall timer, clustering heatmaps, event dispatch
    │   │   ├── HazardFirestormActor.h            // Localized rolling inferno + radial burn GE
    │   │   ├── HazardToxicFogActor.h             // Creeping low-lying toxic volume + Toxicity GE
    │   │   ├── MuttationCharacter.h              // 3-hound fast-pursuit pack AI
    │   │   └── SponsorParachuteActor.h           // Silver parachute drop, MetaSound chime, skyward beacon
    │   ├── Audio/
    │   │   └── CornucopiaAudioSubsystem.h        // Voice concurrency budget enforcement, cannon boom, AI hearing bridge
    │   ├── Data/
    │   │   └── CornucopiaDataRows.h              // FTableRowBase USTRUCTs matching all 7 Phase 0 CSVs
    │   └── UI/
    │       ├── CornucopiaHUDWidget.h             // UUserWidget C++ base: compass, vital ticks, token badge, sky counter
    │       └── FieldCraftRadialWidget.h          // Non-pausing radial craft overlay
    └── Private/                                  // 1:1 mirror of Public/
```

### 1.2 `Cornucopia.Build.cs` Module Dependencies

- **PublicDependencyModuleNames:** `Core`, `CoreUObject`, `Engine`, `InputCore`, `EnhancedInput`, `GameplayAbilities`, `GameplayTags`, `GameplayTasks`, `AIModule`, `NavigationSystem`, `GeometryCore`, `GeometryFramework`, `DynamicMesh`, `PCG`, `Niagara`, `UMG`, `Slate`, `SlateCore`, `PoseSearch`, `Chooser`, `MotionTrajectory`
- **PrivateDependencyModuleNames:** `Json`, `JsonUtilities`, `MetasoundEngine`, `AudioModulation`, `Chaos`, `PhysicsCore`, `RenderCore`, `RHI`, `DeveloperSettings`

### 1.3 C++ vs. Blueprint & Automation Boundary (≥90% Text-Editable)

| Layer | Authoritative Format | Owner | Rule |
| :--- | :--- | :--- | :--- |
| Core Simulation, Arena Gen, RNG, GAS, AI LOD, Trust, Gamemaker, Telemetry | C++ (`Source/Cornucopia/`) | Code Agent | 100% logic in C++; zero tick graphs in Blueprints |
| Balance Tuning, Biomes, Archetypes, Tokens, Items, Recipes, Zone/Event Curves | Raw CSV (`Data/Tables/*.csv`) | Code Agent | Imported deterministically into `UDataTable` via UE Editor Python script |
| Engine/Render/Audio/Input Configs | INI (`Config/*.ini`) | Code Agent | Explicit `Tier_A_SoftwareLumen` and `Tier_B_NonRT` presets |
| Asset Wiring, DataTable Import, LOD Setup, Collision Presets | UE Editor Python (`Scripts/ue_editor/*.py`) | Code Agent + Editor Exec | Repeatable headless `-run=pythonscript` execution |
| Character Mesh, GASP PoseSearch DB, AnimMontages, PCG Graphs, MetaSounds, Niagara, Thin Data-Only BPs | `.uasset` (`Content/Cornucopia/`) | Manual UE Editor Clicks | Strict Data-Only BPs inheriting C++ bases; zero Blueprint EventGraph gameplay logic |
| Third-Party Fab/Megascans/GASP Assets | Excluded (`Content/External/`) | Local Hydration (`MANIFEST.json`) | Git-ignored; never committed to Git or Git LFS |

### 1.4 Runtime Procedural Generation Dataflow

1. **Stage 0 — Match Bootstrap & Seed Isolation (`ACornucopiaGameMode::InitGame`):** Parses `-MatchSeed=<int32>` and `-MatchMode=Standard24|QuarterQuell48` (or UI selection). Calls `UCornucopiaRNGSubsystem::InitializeMatchSeed(Seed)` creating 8 deterministic, isolated `FRandomStream` channels (`Terrain`, `Biomes`, `Cornucopia`, `Loot`, `Podiums`, `Tokens`, `AI`, `Gamemaker`) using splitmix64-derived child seeds so changing AI decisions never perturbs terrain or loot rolls.
2. **Stage 1 — Heightfield, Voronoi Biomes & Spline Carving (`UArenaGeneratorSubsystem::GenerateArena`):**
   - Generates a `1024 m × 1024 m` continuous heightfield sampled across an `8 × 8` chunk grid (`128 m × 128 m` per `AArenaTerrainChunk`, `65 × 65` vertices per chunk = `2.0 m` vertex spacing, stitched border normals).
   - Evaluates domain-warped 2D Voronoi cells seeded with 3–5 randomized `DT_ArenaBiomes` archetypes around a mandatory flattened central Cornucopia clearing (`radius = 65 m` for Standard 24, `90 m` for Quarter Quell 48, smooth Hermite transition apron `30 m`).
   - Carves 1–2 sinuous spline rivers/gorges and 3–4 radial foot trails into the heightfield; writes biome blend weights into RGBA vertex colors (`R=Forest, G=Rock/Highland, B=Scorched/Mud, A=Riverbed/Marsh`) and water depth metadata into a lightweight `512 × 512` `TArray<uint8>` biome/walkability lookup grid (`2.0 m/texel`).
   - Builds `FDynamicMesh3` per chunk on worker threads via `ParallelFor`, assigns to `UDynamicMeshComponent`, and triggers async Chaos complex-as-simple collision cooking (`bUseAsyncCooking = true`).
3. **Stage 2 — Procedural Cornucopia & Scaled Loot (`ACornucopiaGenerator::GenerateStructure`):**
   - Selects 1 of 5 archetypes from `DT_CornucopiaArchetypes.csv` using the `Cornucopia` RNG stream.
   - Spawns modular structural meshes (HISM/ISM batched per mesh), perimeter cover crates/pedestals, and computes exact ground-snap transforms via downward `ECC_WorldStatic` line traces against cooked terrain collision + capsule sweep clearance checks.
   - Evaluates distance-tiered loot rings (`Center 0–14 m`, `Mid 14–30 m`, `Outer 30–50 m`) scaled by mode multiplier (`1.0x` = 42 spawns for Standard 24; `1.8x` = 76 spawns for Quarter Quell 48) using the `Loot` RNG stream.
4. **Stage 3 — Radial Podium Ring & Walkability Validation (`ACornucopiaGameMode::PlacePodiums`):**
   - Places 24 podiums on a `45 m` circle (Standard 24, `~11.78 m` chord spacing) or 48 podiums on a staggered dual-arc ring (`68 m` inner arc of 24 + `75 m` outer arc of 24 offset by `7.5°`, guaranteeing `≥10.2 m` inter-tribute spacing).
   - Validates each podium coordinate against terrain slope (`≤22°`), water depth (`=0 m`), and Cornucopia obstacle clearance; if rejected, applies deterministic local terrain flattening (`4 m` pad) before locking `APodiumActor` Z-height.
5. **Stage 4 — Runtime PCG Scattering (`UPCGComponent::GenerateLocal`):**
   - Passes `MatchSeed` and the `512 × 512` biome/exclusion mask into chunk-scoped `UPCGComponent` volumes.
   - Scatters Megascans trees, shrubs, boulders, ruins, and Quarter Quell toxic flora strictly outside the Cornucopia clearing + podium buffer (`clearingRadius + 10 m`) using HISM instancing with enforced cull distances.
6. **Stage 5 — Dynamic NavMesh Invokers, Coarse Waypoint Graph & Hash Commit:**
   - Enables `UNavigationInvokerComponent` (`TileGenerationRadius = 120 m`, `TileRemovalRadius = 180 m`) on player, Tier-0, and Tier-1 tributes (`RuntimeGeneration = DynamicModifiersOnly` / `Dynamic`).
   - Simultaneously constructs `UArenaWaypointGraph` (a `32 × 32` coarse walkable cell graph = `32 m` spacing, validated against slope `≤38°`, water walkability, and flood-fill connectivity from `(0,0)` Cornucopia center) in `<25 ms` on CPU for Tier-2 offscreen AI navigation and spawn-island rejection.
   - Computes SHA-256 `ArenaLayoutHash` over `{MatchSeed, MatchMode, BiomeSeedPoints, HeightfieldQuantizedCRC32, CornucopiaArchetypeID, LootPlacementManifest}` and writes header metadata to `UCornucopiaTelemetrySubsystem`.

### 1.5 Top 7 Failure Modes & Concrete Engineering Mitigations

| # | Failure Mode | Root Cause | Concrete Engineering Mitigation | Verification Metric |
| :--- | :--- | :--- | :--- | :--- |
| 1 | **Runtime Procedural Terrain NavMesh Islands / Unwalkable Podiums** | Steep river gorges or random noise isolate spawn/loot regions or tilt podiums | (a) Post-heightfield BFS flood-fill on the `512×512` walkability grid from `(0,0)`; any disconnected walkable pocket gets an automatic spline land-bridge/ford carved (`maxSlope ≤ 28°`). (b) Podium ring enforces Hermite flattening pads (`4 m` radius, `0°` slope, above water table). (c) Every loot spawn and bot destination queries `UArenaWaypointGraph::IsConnectedToCenter()`. | `0` unnavigable spawns across 10-seed soak test |
| 2 | **48-Tribute Quarter Quell CPU/Animation Frame Spikes** | 47 simultaneous `UCharacterMovementComponent` ticks, PoseSearch queries, and SkeletalMesh skinning exceed 16.6 ms | Strict 3-tier `UAISignificanceSubsystem` budget: **Tier 0** (nearest 8): 60 Hz full CMC + PoseSearch + BT/EQS; **Tier 1** (ranks 9–18, `≤150 m`): 10 Hz throttled CMC (`NavWalking`), AnimLOD1 simple blendspace, `bEnableUpdateRateOptimizations=true`; **Tier 2** (ranks 19–47, `>150 m`): CMC & SkeletalMesh tick disabled (`SetComponentTickEnabled(false)`), coarse `UArenaWaypointGraph` position stepping + deterministic RNG offscreen combat at 1–2 Hz. | `≤16.6 ms` avg, `≥45 FPS` 1% lows in 48-bot bloodbath |
| 3 | **Cornucopia Bloodbath Bot Dogpile Deadlocks** | 23–47 bots pathing simultaneously to the same center loot crate collide via RVO/NavMesh and freeze | (a) Opening-rush reservation ledger in `ACornucopiaGenerator`: max `2` bots may reserve any single loot item; excess bots auto-divert to outer-ring loot or immediate flee vectors based on `Bravery` trait (`DT_TributeArchetypes`). (b) Reciprocal Avoidance (`UCrowdFollowingComponent`) disabled during Tier-1 transition; unstuck watchdog detects `<1.0 m` progress over `4.0 s` and injects lateral impulse + EQS re-query. | `0` stuck bots (`<1 m` over `20 s`) in soak telemetry |
| 4 | **Procedural Cornucopia Loot Clipping / Floating Geometry** | Randomized archetype meshes overlap loot spawn anchors or sit above sloped ground | Two-phase spawn validation: (1) Downward `LineTraceSingleByChannel(ECC_WorldStatic)` from `Z+1000 cm` to find exact floor/pedestal surface. (2) `OverlapBlockingTestByChannel` with item bounding box + `8 cm` margin; on overlap, spiral-search up to 8 deterministic radial offsets (`+45 cm` step) before dropping the spawn slot cleanly and logging to telemetry. | `0` floating (`>5 cm`) or intersecting loot items |
| 5 | **GAS Tag / Tribute Token Modifier Stacking Bugs** | Re-applying infinite token `UGameplayEffect`s on respawn/load or combining consumables exceeds 5%–15% cap | (a) All Tribute Token GEs use `EGameplayEffectStackingType::AggregateBySource`, `StackLimitCount = 1`, and unique `Token.*` grant tags. (b) `UTributeTokenComponent::ApplyToken` asserts `TokenTagCount == 0` before applying and clamps every attribute modifier in `UTributeAttributeSet::PostGameplayEffectExecute` within strict `[0.85, 1.15]` scalar bounds. (c) Automated unit check in `validate_schemas.py` enforces `0.05 <= abs(ModifierMagnitude) <= 0.15`. | `100%` schema validator pass; token win-rate variance `≤1.5x` baseline |
| 6 | **Audio Voice-Count Saturation Under 48-Bot Combat** | 47 bots triggering footsteps, weapon swings, vocalizations, and arrow impacts exhaust audio channels (`MaxChannels = 32`) | `UCornucopiaAudioSubsystem` enforces `USoundConcurrency` groups: `SC_Footsteps` (`MaxCount=8`, `StopFarthestThenOldest`), `SC_CombatFoley` (`MaxCount=10`), `SC_AmbientHazards` (`MaxCount=6`), `SC_GlobalPriority` (`MaxCount=4`, un-stealable for Cannon Boom & Sponsor Chime). Tier-2 bots emit zero audio assets (only synthetic hearing/cannon events). | Zero voice starvation; cannon boom & player combat 100% audible |
| 7 | **VRAM Spikes Across Procedural Biome Transitions** | Blending 5 Megascans biomes simultaneously loads >10 GB of 4K textures into 8 GB VRAM | (a) Hard texture streaming pool ceiling (`r.Streaming.PoolSize=2500` MB for Tier A, `2000` MB for Tier B). (b) Max `2K` (`2048×2048`) albedo/normal/ORM cap on foliage/terrain via `MaxTextureSize` Python enforcement script; 1 shared Master Landscape/DynamicMesh Material using 4 packed ORM texture arrays (1 draw call per chunk). (c) Biome PCG assets share max 3 tree + 3 rock variants per biome with aggressive HISM cull distances (`120 m` shrubs, `350 m` canopy). | Peak VRAM `≤7.0 GB` across all 10 seeds |

---

## 2. Phase 0 Raw Numeric Schemas & Budgets

### 2.1 3Cs Movement, Camera & Combat Timings

| System | Parameter | Numeric Value | Notes |
| :--- | :--- | :--- | :--- |
| **Locomotion (CMC + GASP)** | Walk / Jog / Sprint Speed | `220 / 430 / 640 cm/s` | Scaled by Encumbrance (`-15%` at >75% weight, `-35%` at 100%) |
| **Locomotion** | Crouch / Prone-Slide Speed | `210 / 720 cm/s` | Slide duration `0.65 s`, stamina cost `18` |
| **Locomotion** | Mantle Height Range | `60 – 210 cm` | GASP Motion Matching traversal chooser |
| **Camera (3P OTS)** | Arm Length (Explore / Combat / Bow ADS) | `240 / 210 / 115 cm` | Socket offset `(0, 48, 62)` cm; FOV `82° / 78° / 60°` |
| **Melee Combat** | Light Attack (Windup / Active / Recovery) | `180 / 120 / 260 ms` | Socket sub-stepped sweep (`6` sub-steps/frame) |
| **Melee Combat** | Heavy Attack (Windup / Active / Recovery) | `420 / 160 / 440 ms` | `1.75x` HP dmg, `2.2x` Poise dmg, breaks non-parried block |
| **Defense** | Block Activation / Universal Parry Window | `60 ms` / `180 ms` | Successful parry: `0` HP dmg, `-100%` attacker Poise, `1.2 s` stagger |
| **Hit Feel** | Hit-Stop (Light / Heavy / Parry / Kill) | `30 / 45 / 65 / 80 ms` | Local custom time dilation (`0.08`) on attacker & victim only |
| **Ballistics (Bow)** | Min / Full Draw Time | `0.25 s / 1.15 s` | Stamina drain `9.0 /s` while holding full draw |
| **Ballistics (Bow)** | Arrow Speed (Min / Full Draw) & Gravity | `2800 / 7400 cm/s`, `1.0x g` | Bone multipliers: Head `2.2x`, Torso `1.0x`, Limbs `0.70x` |
| **Ballistics (Thrown)** | Spear / Knife / Rock Speed | `3400 / 4200 / 3000 cm/s` | Spears & knives stick in world/corpses (`100%` recoverable) |
| **Podium Lock** | Countdown Duration & Landmine Radius | `60.0 s` / `110 cm` step-off | Free camera yaw/pitch; instant `9999` blast dmg if `Dist2D > 110 cm` while `T > 0` |

### 2.2 GAS Attribute Decay & Threshold Equations (`UTributeAttributeSet`)

| Attribute | Base / Range | Baseline Decay / Regen Formula (per second) | Threshold Penalties |
| :--- | :--- | :--- | :--- |
| `Health` | `100` `[0, 100]` | `-BleedRate - HazardDPS - StarvationDPS - DehydrationDPS - ToxicityDPS` | `<= 0`: Elimination (Cannon + Sky Counter + Telemetry) |
| `Stamina` | `100` `[0, 100]` | Regen: `+18.0 * HydrationFactor * EncumbranceFactor` (after `1.2 s` delay); Sprint: `-11.0/s` | `< 15`: Cannot Heavy Attack or Sprint; `0`: `2.0 s` Exhausted tag |
| `Hydration` | `100` `[0, 100]` | `-0.14 * BiomeHeatMult * (1 + 0.5 * IsSprinting)` | `< 30`: `-30%` Stamina Regen; `0`: `1.2 HP/s` Dehydration DPS |
| `Nutrition` | `100` `[0, 100]` | `-0.085 * (1 + 0.35 * IsSprinting)` | `< 25`: `-15%` Max Stamina; `0`: `0.75 HP/s` Starvation DPS |
| `BodyTemp` | `37.0°C` `[32, 42]` | Converges toward `BiomeAmbientTemp + ClothingMod + FireProximity` at `0.04 °C/s` | `< 35.0°C`: Hypothermia (`-20%` draw speed); `> 39.5°C`: Heatstroke (`2x` Hydration drain) |
| `Poise` | `100` `[0, 100]` | Regen `+22.0/s` after `2.5 s` without taking hit | `<= 0`: `State.PoiseBroken` (`1.4 s` vulnerability, `1.5x` incoming melee dmg) |
| `BleedRate` | `0` `[0, 15]` | Decays naturally by `-0.05/s` unless bandaged (`-100%` via Bandage) | `> 0`: Drains `Health` at `BleedRate HP/s`; spawns trackable blood decal every `1.8 m` |
| `Toxicity` | `0` `[0, 100]` | Natural clearance `-0.25/s`; Quarter Quell untreated water adds `+35` instantly | `> 20`: `Toxicity * 0.04 HP/s` + blurred vignette; cleared by Antidote/Boiled Water rest |
| `Encumbrance` | `0` `[0, 30 kg]` | Sum of `InventoryComponent` item weights | `> 22.5 kg` (`75%`): `-15%` move speed; `>= 30 kg`: sprint disabled |

### 2.3 Hazard-Zone Collapse Curves (18-Minute = 1080 s Hard Cap)

| Phase | Standard 24 Start–End (s) | Standard 24 Radius (m) | Standard 24 Edge DPS | Quarter Quell 48 Start–End (s) | Quarter Quell 48 Radius (m) | Quarter Quell 48 Edge DPS |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `Phase_0_Podium` | `0 – 60` | `512` (Static) | `0` | `0 – 60` | `512` (Static) | `0` |
| `Phase_1_Bloodbath` | `60 – 240` | `512 -> 420` | `2.0` | `60 – 200` | `512 -> 380` | `3.5` |
| `Phase_2_Hunt` | `240 – 450` | `420 -> 280` | `4.5` | `200 – 390` | `380 -> 230` | `6.5` |
| `Phase_3_Squeeze` | `450 – 660` | `280 -> 150` | `8.0` | `390 – 600` | `230 -> 120` | `11.0` |
| `Phase_4_Finale` | `660 – 870` | `150 -> 55` | `14.0` | `600 – 820` | `120 -> 45` | `18.0` |
| `Phase_5_SuddenDeath` | `870 – 1080` | `55 -> 0` | `25.0` | `820 – 1080` | `45 -> 0` | `35.0` |

### 2.4 Performance, Memory & 48-Tribute AI LOD Budgets (1080p Standalone)

| Resource | Hard Ceiling | Allocation Breakdown (Quarter Quell 48-Tribute Worst Case) |
| :--- | :--- | :--- |
| **Total Frame Time** | `≤ 16.6 ms` (avg), `≤ 22.2 ms` (1% low = 45 FPS) | Game Thread `≤ 10.5 ms` \| Render Thread `≤ 9.5 ms` \| GPU `≤ 14.5 ms` |
| **Game Thread — AI & Anim** | `≤ 4.8 ms` | Tier 0 (8 bots @ 60 Hz): `2.4 ms` \| Tier 1 (10 bots @ 10 Hz): `1.1 ms` \| Tier 2 (29 bots @ 1–2 Hz abstracted): `0.35 ms` \| Trust/Gamemaker/Perception: `0.95 ms` |
| **Game Thread — Player/GAS/Physics** | `≤ 3.5 ms` | Player CMC + PoseSearch: `1.2 ms` \| GAS/Attributes/Projectiles: `1.0 ms` \| Chaos Physics/Traces: `1.3 ms` |
| **Peak VRAM** | `≤ 7.0 GB` | Textures (`r.Streaming.PoolSize`): `2.5 GB` (Tier A) / `2.0 GB` (Tier B) \| Meshes & DynamicMesh Chunks: `1.1 GB` \| Render Targets/VSM/Lumen/TSR: `2.0 GB` \| Audio/Niagara/Driver Overhead: `1.0 GB` |
| **Draw Calls** | `≤ 2,500` | Terrain (64 chunks, culled to ~18 visible): `~40` \| PCG HISM Foliage/Rocks: `~350` \| Cornucopia Modular ISM: `~90` \| Characters (Tier 0+1 visible): `~420` \| VFX/Decals/UI/Shadows: `~1,100` (Total `~2,000`, `500` headroom) |
| **PSO Hitches (Post-Load)** | `0` hitches `> 33 ms` | Bundled PSO Cache + Runtime `r.PSOPrecaching=1` warm-up screen during Arena Generation |
| **Audio Active Voices** | `≤ 32` concurrent | Footsteps `8`, Combat `10`, Hazards/Ambience `6`, UI/Cannon/Sponsor `4`, Voice/Bow/Craft `4` |

### 2.5 Phase 0 Raw CSV Schemas

All 7 CSVs are authored and validated in `Data/Tables/` (exact files scaffolded in this repository and checked by `Scripts/validate_schemas.py`):
- [DT_Items.csv](file:///d:/SN850X/Home/Documents/Projects/Hunger-Games/Data/Tables/DT_Items.csv)
- [DT_CraftRecipes.csv](file:///d:/SN850X/Home/Documents/Projects/Hunger-Games/Data/Tables/DT_CraftRecipes.csv)
- [DT_TributeTokens.csv](file:///d:/SN850X/Home/Documents/Projects/Hunger-Games/Data/Tables/DT_TributeTokens.csv)
- [DT_ArenaBiomes.csv](file:///d:/SN850X/Home/Documents/Projects/Hunger-Games/Data/Tables/DT_ArenaBiomes.csv)
- [DT_CornucopiaArchetypes.csv](file:///d:/SN850X/Home/Documents/Projects/Hunger-Games/Data/Tables/DT_CornucopiaArchetypes.csv)
- [DT_ZonePhases.csv](file:///d:/SN850X/Home/Documents/Projects/Hunger-Games/Data/Tables/DT_ZonePhases.csv)
- [DT_GamemakerEvents.csv](file:///d:/SN850X/Home/Documents/Projects/Hunger-Games/Data/Tables/DT_GamemakerEvents.csv)

---

## 3. Atomic Vertical-Slice Milestones (`M0`–`M6`)

### `M0` — Repository, Git LFS, C++ Skeleton & Phase 0 Schemas
- **Code-Agent Files:** `Cornucopia.uproject`, `Source/Cornucopia.Target.cs`, `Source/CornucopiaEditor.Target.cs`, `Source/Cornucopia/Cornucopia.Build.cs`, `Source/Cornucopia/Public/Core/{CornucopiaTypes.h,CornucopiaRNGSubsystem.h,CornucopiaGameplayTags.h,CornucopiaTelemetrySubsystem.h}`, `Source/Cornucopia/Public/Data/CornucopiaDataRows.h`, `Config/{DefaultEngine.ini,DefaultGame.ini,DefaultInput.ini,DefaultScalability.ini}`, `Data/Tables/*.csv` (7 tables), `Content/External/MANIFEST.json`, `Scripts/{package_local.ps1,run_soak_test.ps1,validate_schemas.py}`, `Scripts/ue_editor/import_datatables.py`, `.gitignore`, `.gitattributes`, `.github/workflows/ci.yml`.
- **Manual UE Editor Clicks:** Install UE 5.6 + VS 2022 C++ Game Dev workload; right-click `Cornucopia.uproject` -> Generate Visual Studio project files -> Build `Development Editor Win64`; run `Scripts/ue_editor/import_datatables.py` via Editor Output Log (`py Scripts/ue_editor/import_datatables.py`).
- **Commit Boundary:** `feat(m0): scaffold UE 5.6 C++ project, Phase 0 CSVs, dual-tier configs, and CI`.
- **Hard Exit Criteria:** `python Scripts/validate_schemas.py` exits `0`; `CornucopiaEditor` compiles with 0 errors/warnings; all 7 `UDataTable` assets import cleanly into `Content/Cornucopia/Data/`.

### `M1` — Runtime Procedural Arena, Variable Cornucopia, Dynamic Podiums & 3Cs
- **Code-Agent Files:** `Source/Cornucopia/Public/Arena/{ArenaGeneratorSubsystem.h,ArenaTerrainChunk.h,CornucopiaGenerator.h,PodiumActor.h,ArenaWaypointGraph.h}`, `Source/Cornucopia/Public/Character/{TributeCharacter.h,TributePlayerController.h}`, `Source/Cornucopia/Public/Core/{CornucopiaGameMode.h,CornucopiaGameState.h}`, `Scripts/ue_editor/setup_base_maps.py`.
- **C++ Contracts:**
  - `UArenaGeneratorSubsystem::GenerateArena(int32 MatchSeed, EMatchMode Mode)` -> builds 64 `AArenaTerrainChunk`s, Voronoi biomes, spline rivers, walkability BFS flood-fill, `UArenaWaypointGraph`, and returns `FString ArenaLayoutHash`.
  - `ACornucopiaGenerator::GenerateStructure(const FCornucopiaArchetypeRow&, EMatchMode)` -> spawns modular cover/pedestals + validated ground-snapped loot anchors.
  - `APodiumActor::CheckStepOffViolation(const FVector& TributeLoc)` -> triggers landmine detonation if `MatchTime < 0 && Dist2D > 110.f`.
- **Manual UE Editor Clicks:** Hydrate UE 5.6 **Game Animation Sample (GASP)** from Fab into `Content/External/GASP/`; create `BP_TributeCharacter` inheriting `ATributeCharacter` pointing to Manny/Quinn mesh + GASP PoseSearch AnimBP; create persistent empty `L_ArenaRuntime.umap` containing only `SkyAtmosphere`, `DirectionalLight`, `SkyLight`, `NavMeshBoundsVolume` (`1100 m × 1100 m × 400 m`), and `PostProcessVolume`.
- **Commit Boundary:** `feat(m1): runtime DynamicMesh arena, variable Cornucopia, dynamic podiums, and GASP 3Cs`.
- **Hard Exit Criteria:** Seeds `1001`–`1010` produce 10 distinct `ArenaLayoutHash` values in `<5.0 s` generation time; re-running seed `1001` yields identical hash & vertex checksum; stepping off podium before `T=0` detonates player; GASP sprint/crouch/mantle operates smoothly in 3P OTS.

### `M2` — GAS Combat, Ballistics, Tribute Tokens, Field Crafting & Diegetic HUD
- **Code-Agent Files:** `Source/Cornucopia/Public/GAS/{TributeAbilitySystemComponent.h,TributeAttributeSet.h,TributeTokenComponent.h}`, `Source/Cornucopia/Public/GAS/Abilities/{GA_MeleeAttack.h,GA_BlockParry.h,GA_RangedBow.h,GA_ThrowWeapon.h,GA_FieldCraft.h,GA_ConsumeItem.h}`, `Source/Cornucopia/Public/GAS/Effects/{MMC_VitalsDecay.h,ExecCalc_CombatDamage.h}`, `Source/Cornucopia/Public/Character/{InventoryComponent.h,BallisticProjectile.h}`, `Source/Cornucopia/Public/UI/{CornucopiaHUDWidget.h,FieldCraftRadialWidget.h}`.
- **Manual UE Editor Clicks:** Assign 5 combat AnimMontages (Knife, Spear, Hatchet, Bow Draw/Release, Throw) + Hit-React/Parry-Stagger montages on `BP_TributeCharacter`; style `WBP_CornucopiaHUD` (`#000000` / `#07080a`, monospace tabular numerals, top compass, bottom vital ticks, token badge, zero minimap); assign thin Data-Only `GE_*` Blueprints if Niagara cues are attached.
- **Commit Boundary:** `feat(m2): GAS 5-archetype combat, ballistics, Tribute Tokens, field crafting, and HUD`.
- **Hard Exit Criteria:** Light/heavy/block/180 ms parry/poise-break/45 ms hit-stop verified against dummy tribute; bow drop + head/torso/limb multipliers + arrow/spear recovery working; all 8 Tribute Tokens apply exact bounded `5%–15%` modifiers with `StackCount == 1`; radial crafting creates Bandage, Boiled Water, Snare Trap, and Improvised Spear without pausing.

### `M3` — Scalable 23/47-Bot AI, 50th Quarter Quell Mode, Trust Matrix, Zone & Gamemaker
- **Code-Agent Files:** `Source/Cornucopia/Public/AI/{TributeAIController.h,AISignificanceSubsystem.h,TributeTrustSubsystem.h}`, `Source/Cornucopia/Public/AI/Tasks/*.h`, `Source/Cornucopia/Public/AI/EQS/*.h`, `Source/Cornucopia/Public/Arena/ArenaHazardZoneActor.h`, `Source/Cornucopia/Public/Gamemaker/{GamemakerDirectorSubsystem.h,HazardFirestormActor.h,HazardToxicFogActor.h,MuttationCharacter.h,SponsorParachuteActor.h}`.
- **C++ Contracts:**
  - `UAISignificanceSubsystem::UpdateTiers(const FVector& PlayerLoc, float DeltaTime)` -> sorts alive bots by distance, enforces `8` Tier-0 (`60 Hz`), `10` Tier-1 (`10 Hz` + AnimLOD1), rest Tier-2 (`1–2 Hz` offscreen graph + RNG combat).
  - `UTributeTrustSubsystem::InitializeMatrix(int32 TributeCount)` -> allocates `N×N` float trust matrix (`[-1.0, 1.0]`), forms 2–4 bot alliances (`Trust >= 0.65`), enforces betrayal decay when `AliveCount <= 6`.
  - `UGamemakerDirectorSubsystem::EvaluatePacing(float MatchTime)` -> triggers events when stall timer `>= 90 s` (Standard) or `>= 60 s` (Quarter Quell) or cluster density threshold exceeded.
- **Manual UE Editor Clicks:** Create `BT_TributeMain` and 4 `EQS_*` assets wired to C++ tasks/tests; create Data-Only `BP_MuttationHound`, `BP_HazardFirestorm`, `BP_HazardToxicFog`, `BP_SponsorParachute` with placeholder Niagara emitters.
- **Commit Boundary:** `feat(m3): 3-tier 48-bot AI, N×N trust matrix, Quarter Quell mode, zone, and Gamemaker`.
- **Hard Exit Criteria:** 10-seed `-NullRHI` soak test (5 Standard 24 + 5 Quarter Quell 48) completes with `0` crashes, `0` stuck bots, `100%` termination `<= 18 min`, `>= 20%` Gamemaker trigger rate.

### `M4` — Procedural Biome Visual Pass (Runtime PCG/Megascans), Lighting & MetaSounds
- **Code-Agent Files:** `Source/Cornucopia/Public/Audio/CornucopiaAudioSubsystem.h`, `Scripts/ue_editor/{configure_biome_textures.py,configure_hism_culling.py}` (clamps Megascans textures to `≤2048px`, builds ORM material instances, sets HISM cull distances).
- **Manual UE Editor Clicks:** Hydrate Megascans biome packs per `Content/External/MANIFEST.json`; build `M_ArenaTerrain_Master` reading RGBA vertex colors for 4-biome triplanar blending; author `PCG_ArenaBiomeScatter` graph consuming `MatchSeed` + slope/water/clearing exclusion attributes; author MetaSounds (`MS_Footsteps_Surface`, `MS_WeaponImpact`, `MS_CannonBoom`, `MS_SponsorChime`, `MS_BiomeAmbience`) + `USoundConcurrency` assets matching §2.4 budgets.
- **Commit Boundary:** `feat(m4): runtime PCG Megascans biomes, master terrain shader, and MetaSounds`.
- **Hard Exit Criteria:** All 5 biomes visibly distinct across seeds `1001`–`1010`; zero floating PCG foliage inside Cornucopia clearing; audio voice count never exceeds `32` in 48-bot combat.

### `M5` — Profiling, Multi-Seed & Quarter Quell Soak Hardening
- **Code-Agent Files:** Tune `UAISignificanceSubsystem`, `ArenaTerrainChunk` LOD distances, `Config/DefaultScalability.ini`, and `Scripts/validate_schemas.py` telemetry statistical checks.
- **Manual UE Editor Clicks:** Capture **Unreal Insights** (`-trace=cpu,gpu,frame,memory,loadtime`) in packaged `Shipping` and `Test` builds on both `Tier_A_SoftwareLumen` and `Tier_B_NonRT` during 48-tribute Cornucopia bloodbath + Firestorm.
- **Commit Boundary:** `perf(m5): meet 60fps/7GB VRAM/2500 draw call ceilings across 48-tribute Quarter Quell`.
- **Hard Exit Criteria:** Unreal Insights traces pass all §5.2 ceilings; 10-seed soak telemetry passes `validate_schemas.py --telemetry-dir Saved/Telemetry`.

### `M6` — PSO Precaching, Packaging & Clean-Clone Smoke Verification
- **Code-Agent Files:** `Scripts/package_local.ps1` (with `-ShaderPDB` & bundled PSO cache collection), `Config/DefaultEngine.ini` (`r.PSOPrecaching=1`, `r.ShaderPipelineCache.Enabled=1`), loading-screen PSO warm-up gate in `UCornucopiaGameInstance`.
- **Manual UE Editor Clicks:** Run 1 full match across all 5 biomes & Gamemaker events with `-logPSO`, package `Saved/CollectedPSOs` into `Build/Windows/PipelineCaches/Cornucopia_PCD3D_SM6.spc`, re-cook standalone `.exe`.
- **Commit Boundary:** `release(m6): bundled PSO cache, standalone Win64 packaging, and clean-clone verification`.
- **Hard Exit Criteria:** `0` post-load PSO hitches `>33 ms`; clean clone + LFS pull + `MANIFEST.json` hydration + `Scripts/package_local.ps1` compiles, cooks, and packages standalone `.exe` with `0` missing references.

---

## 4. GitHub Repository, Git LFS & Local Automation Pack

### 4.1 PowerShell 7 Sync Commands for Existing Repo (`Cappuccino-san/Hunger-Games`)

Run these commands from `d:\SN850X\Home\Documents\Projects\Hunger-Games` after authenticating `gh`:

```powershell
# 1. Re-authenticate GitHub CLI (fixes expired keyring token for Cappuccino-san)
gh auth login -h github.com -p https -w
gh auth setup-git

# 2. Verify local Git LFS and origin remote (already configured during M0 scaffold)
git lfs status
git remote -v

# 3. Fetch existing origin/main (contains existing README.md) and rebase local M0 commit cleanly
git fetch origin main
git rebase origin/main
# If README.md conflicts, keep both or take the Cornucopia README:
#   git checkout --theirs README.md; git add README.md; git rebase --continue

# 4. Push main branch + LFS objects cleanly to Cappuccino-san/Hunger-Games
git push -u origin main
```

### 4.2 Dual-Tier Rendering Presets (`Config/DefaultEngine.ini` & `Config/DefaultScalability.ini`)

- **`Tier_A_SoftwareLumen` (Default for RTX 2060+ / RX 6600+ 8–11 GB VRAM):** Software Lumen GI (`r.DynamicGlobalIlluminationMethod=1`, `r.Lumen.HardwareRayTracing=0`), Virtual Shadow Maps (`r.Shadow.Virtual.Enable=1`), TSR (`r.AntiAliasingMethod=4`, `r.ScreenPercentage=75`), `r.Streaming.PoolSize=2500`.
- **`Tier_B_NonRT` (Fallback for GTX 1070/1080/1660 / Non-RT 8 GB VRAM):** Screen Space GI (`r.DynamicGlobalIlluminationMethod=2`, `r.ReflectionMethod=2`), Cascaded Shadow Maps (`r.Shadow.Virtual.Enable=0`, `r.Shadow.CSM.MaxCascades=3`), TSR (`r.AntiAliasingMethod=4`, `r.ScreenPercentage=72`), `r.Streaming.PoolSize=2000`.
- Switchable at runtime via `Cornucopia.RenderTier 0` (Tier A) or `Cornucopia.RenderTier 1` (Tier B) console command / Settings UI (`ApplyNonResolutionSettings`).

---

## 5. Objective Verification Gates

### 5.1 Gate 1 — Procedural Uniqueness & Determinism Gate

```powershell
# Generate 10 distinct seeds (1001-1010) + duplicate seed 1001 determinism verification
pwsh -File Scripts/run_soak_test.ps1 -Seeds 1001,1002,1003,1004,1005,1006,1007,1008,1009,1010 -Mode Standard24 -DeterminismVerifySeed 1001
python Scripts/validate_schemas.py --tables-dir Data/Tables --telemetry-dir Saved/Telemetry --require-uniqueness 10 --verify-determinism-seed 1001
```

- **Pass Criteria:**
  - Seeds `1001`–`1010` yield `10/10` (`100%`) unique `ArenaLayoutHash` values and `≥3` distinct `CornucopiaArchetype` values.
  - Seed `1001` Run A vs. Run B produces byte-identical `ArenaLayoutHash`, `CornucopiaArchetype`, `LootManifestHash`, and elimination event timeline.

### 5.2 Gate 2 — Unreal Insights Performance Gate (Standard 24 & Quarter Quell 48)

```powershell
# Launch packaged standalone .exe with Unreal Insights CPU/GPU/Memory tracing in 48-tribute Quarter Quell
& "Saved/StagedBuilds/Windows/Cornucopia.exe" -MatchMode=QuarterQuell48 -MatchSeed=1001 -AutoSpectateBloodbath -RenderTier=Tier_A_SoftwareLumen -trace=cpu,gpu,frame,memory,bookmark -tracefile="Saved/Profiling/qq48_tierA_1001.utrace"
& "Saved/StagedBuilds/Windows/Cornucopia.exe" -MatchMode=QuarterQuell48 -MatchSeed=1001 -AutoSpectateBloodbath -RenderTier=Tier_B_NonRT -trace=cpu,gpu,frame,memory,bookmark -tracefile="Saved/Profiling/qq48_tierB_1001.utrace"
```

- **Pass Criteria (both `Tier_A_SoftwareLumen` and `Tier_B_NonRT` at 1080p):**
  - Average frame time `≤ 16.6 ms` (`≥ 60 FPS`).
  - `1%` low FPS `≥ 45 FPS` (`≤ 22.2 ms`) during 48-tribute Cornucopia bloodbath and active Gamemaker Firestorm.
  - Peak GPU VRAM `≤ 7.0 GB` (`7168 MB`).
  - Peak Mesh Draw Calls `≤ 2,500`.
  - Post-load PSO/shader compilation hitches `> 33 ms`: `0`.

### 5.3 Gate 3 — Dual-Mode 10-Seed Automated Soak Test (`-NullRHI`)

```powershell
pwsh -File Scripts/run_soak_test.ps1 -DualModeSoak
python Scripts/validate_schemas.py --tables-dir Data/Tables --telemetry-dir Saved/Telemetry --soak-gate
```

- **Pass Criteria (5 Standard 24 seeds `2001`–`2005` + 5 Quarter Quell 48 seeds `3001`–`3005`):**
  - `0` crashes, `0` ensure/check assertions, `0` unnavigable spawn errors.
  - `0` stuck NavMesh bots (`< 1.0 m` displacement over `20.0 s` outside combat/ambush state).
  - `100%` match termination `≤ 1080 s` (18 minutes).
  - Tribute Token balance: no token win rate exceeds `1.5x` baseline across the soak corpus.
  - Gamemaker trigger rate `≥ 20%` of matches (`≥ 2/10`).

### 5.4 Gate 4 — Clean-Clone Build & Package Smoke Test

```powershell
git clone https://github.com/Cappuccino-san/Hunger-Games.git C:\Temp\CornucopiaCleanCheck
Set-Location C:\Temp\CornucopiaCleanCheck
git lfs pull
python Scripts/validate_schemas.py --tables-dir Data/Tables --check-manifest Content/External/MANIFEST.json
pwsh -File Scripts/package_local.ps1 -Configuration Development -Clean
```

- **Pass Criteria:**
  - `git lfs pull` completes cleanly within free LFS quota (`< 500 MB` repo LFS footprint).
  - `MANIFEST.json` hydration check passes with `0` missing required external packs.
  - `RunUAT BuildCookRun` compiles C++, cooks all assets, and outputs `Saved/StagedBuilds/Windows/Cornucopia.exe` with `0` errors and `0` missing asset reference warnings.
