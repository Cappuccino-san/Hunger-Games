# Hunger Games (`Cornucopia`)

[![CI](https://github.com/Cappuccino-san/Hunger-Games/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/Cappuccino-san/Hunger-Games/actions/workflows/ci.yml)
![Unreal Engine](https://img.shields.io/badge/Unreal_Engine-5.6.1-0E1128?logo=unrealengine&logoColor=white)
![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white)
![clang-format](https://img.shields.io/badge/clang--format-21.1.6-262D3A?logo=llvm&logoColor=white)
![Git LFS](https://img.shields.io/badge/Git_LFS-Enabled-F05032?logo=git&logoColor=white)
![Platform](https://img.shields.io/badge/Platform-Windows-0078D6?logo=windows&logoColor=white)

Procedural 24- and 48-tribute survival arena prototype built in **Unreal Engine 5.6.1 (C++20)**, structured around a 6-milestone vertical-slice build plan ([ENGINEERING_BUILD_PLAN.md](docs/ENGINEERING_BUILD_PLAN.md)).

## Tech Stack & Prerequisites

* **Engine:** Unreal Engine 5.6.1 (`Core Components`, `Engine Source`, Windows target)
* **Compiler / SDKs:** Visual Studio 2022 C++ Build Tools (MSVC v143), Windows 10/11 SDK, `.NET Framework 4.8 SDK`
* **Version Control:** Git (SHA-1) + Git LFS (tracks `.uasset` and binary assets)
* **Tooling:** Python 3 (schema validation & UE Editor DataTable import), `clang-format 21.1.6`

## Repository Layout

* `Source/Cornucopia/` — C++ gameplay, procedural arena (`DynamicMesh` / `GeometryCore`), RNG, and telemetry modules
* `Data/Tables/` — Source-of-truth Phase 0 CSV schemas (`DT_ArenaBiomes`, `DT_CornucopiaArchetypes`, `DT_Items`, `DT_CraftRecipes`, `DT_TributeTokens`, `DT_ZonePhases`, `DT_GamemakerEvents`)
* `Content/Cornucopia/Data/` — Imported Unreal DataTable `.uasset` files (Git LFS)
* `Scripts/` — Schema validator (`validate_schemas.py`), local packaging/soak scripts, and UE Editor Python helpers (`ue_editor/import_datatables.py`)
* `docs/ENGINEERING_BUILD_PLAN.md` — Milestone specs, architecture constraints, and exit criteria

## Quick Start

1. **Set `UE5_ROOT`** to your UE 5.6.1 install directory:
   ```powershell
   [Environment]::SetEnvironmentVariable("UE5_ROOT", "D:\SN850X\UE_5.6", "User")
   ```
2. **Pull Git LFS assets** and verify Phase 0 CSV schemas + external manifest:
   ```powershell
   git lfs pull
   python Scripts/validate_schemas.py --tables-dir Data/Tables --check-manifest Content/External/MANIFEST.json
   ```
3. **Compile `CornucopiaEditor` (`Win64 Development`):**
   ```powershell
   & "$env:UE5_ROOT\Engine\Build\BatchFiles\Build.bat" CornucopiaEditor Win64 Development -Project="$PWD\Cornucopia.uproject" -WaitMutex -FromMsBuild
   ```
4. **Verify C++ style (`clang-format 21.1.6`):**
   ```powershell
   clang-format --dry-run --Werror (Get-ChildItem Source/Cornucopia -Recurse -Include *.h,*.cpp | ForEach-Object FullName)
   ```
5. **Re-import CSV DataTables (optional headless UE Editor command):**
   ```powershell
   & "$env:UE5_ROOT\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\Cornucopia.uproject" -run=pythonscript -script="$PWD\Scripts\ue_editor\import_datatables.py" -unattended -nop4 -nosplash
   ```

## Milestone Progress

| ID | Milestone | Status | Notes |
| :--- | :--- | :--- | :--- |
| `M0` | Repository, Git LFS, C++20 Skeleton, Phase 0 CSVs & CI | **Done** | 7 validated DataTables imported; GitHub Actions CI active |
| `M1.01` | `UArenaGeneratorSubsystem` & 8×8 `UDynamicMeshComponent` Terrain | **Done** | 1024 m² heightfield, Voronoi biomes, rivers/trails, BFS land-bridges, async Chaos collision, `UArenaWaypointGraph`, SHA-256 `ArenaLayoutHash` |
| `M1.02` | `ACornucopiaGenerator` (5 Archetypes & Mode-Scaled Ground-Snapped Loot) | **Done** | Star-Spire Pavilion `UDynamicMeshComponent` architecture (all 5 archetypes, zero-gap buried foundation skirts), color-coded `ALootPickupActor` silhouettes, `1.0x`/`1.8x` mode scaling (42/76), ground-snap + clearance validation, `LootManifestHash` telemetry |
| `M1.03` | `APodiumActor` Countdown Lock, Landmine & 24/48 Dual-Arc Placement | **Done** | `ACornucopiaGameState` 60 s countdown clock, `APodiumActor` dark-stone + beveled-gold launch blocks (buried `-85 cm` skirts), 45 m single ring (24) vs. 68 m / 75 m staggered dual-arc (48), slope/water validation + local 4 m pad flatten, `Damage.Hazard.Landmine` step-off detonation (`> 110 cm` before `T = 0`) |
| `M1.04` | `ATributeCharacter` 3P OTS CMC, GASP PoseSearch & `L_ArenaRuntime` | **Done** | `ATributeCharacter` (3P OTS camera 240/210/115 cm & 82°/78°/60° FOV, CMC walk/jog/sprint/crouch/slide/mantle, `UNavigationInvokerComponent`, `IAbilitySystemInterface` `State.PodiumLocked` lock/release & `CheckStepOffViolation()`), `ATributePlayerController` (Enhanced Input + `Content/Cornucopia/Input/*`), `UTributeAnimInstance` (UE 5.6 `FTransformTrajectory` PoseSearch + animated fallback), Data-Only `BP_TributeCharacter`, lit no-floor `L_ArenaRuntime.umap` (`1100 m` `NavMeshBoundsVolume`, `ACornucopiaGameMode`) |
| `M1.05` | Gate 1: Procedural Uniqueness & Bit-Identical Determinism (Seeds 1001–1010) | **Done** | Headless `-NullRHI` soak across Seeds `1001`–`1010` + duplicate Seed `1001` passed `validate_schemas.py`: `10/10` unique `ArenaLayoutHash` & `HeightfieldCRC32`, `4` distinct Cornucopia archetypes (`>= 3`), bit-identical Seed `1001` Run A vs. Run B (`ArenaLayoutHash`, `HeightfieldCRC32`, `CornucopiaArchetype`, `LootManifestHash`, `42/42` loot, `24/24` podiums), `0` unnavigable spawns, `0.00–2.00 cm` max loot gap, `0.56–0.74 s` gen time (`< 5.0 s`) — **Milestone 1 Complete** |
| `M2.01` | `UTributeAbilitySystemComponent`, `UTributeAttributeSet` & Vitals/Toxicity Decay | **Done** | All 9 GAS vitals (`Health`, `Stamina`, `Hydration`, `Nutrition`, `BodyTemp`, `Poise`, `BleedRate`, `Toxicity`, `Encumbrance`) + 8 `[0.85, 1.15]` token modifier clamps, periodic `0.25 s` `UMMC_VitalsDecay` + `UExecCalc_VitalsAttrition`, `UExecCalc_CombatDamage` (bone multipliers, poise-break `1.5x`, parry/block), `1.8 m` blood decal trail, Standard24/QuarterQuell48 biome untreated-water toxicity rolls, `State.Dead` + telemetry death flow, and PIE debug commands (`CornucopiaLogVitals`, `CornucopiaApplyDamage`, `CornucopiaApplyToxicity`, `CornucopiaDrinkUntreatedWater`, `CornucopiaSetVital`) |
| `M2.02` | `UTributeTokenComponent` (8 Bounded 5%–15% Passive GEs & Diegetic Charm) | **Done** | `UTributeTokenComponent` on `ATributeCharacter` reading `DT_TributeTokens` (lexicographically sorted with CSV/verbatim fallback) to apply a single infinite-duration passive `UGameplayEffect` (`AggregateBySource`, `StackLimitCount = 1`, `Token.*` via `UTargetTagsGameplayEffectComponent`), runtime `TokenTagCount == 0` guard + `[0.85, 1.15]` scalar clamps in `PreAttributeChange`/`PostGameplayEffectExecute`, pre-match player token selection (`-PlayerToken=` / `SetSelectedPlayerToken`) + deterministic `ECornucopiaRNGChannel::Tokens` AI assignment exported to `UCornucopiaTelemetrySubsystem`, socketed/bone-fallback procedural diegetic charm emblem per token, and PIE debug commands (`CornucopiaEquipToken`, `CornucopiaLogToken`) |
| `M2.03` | 5-Archetype GAS Melee, `180 ms` Parry, Hit-Stop & Ballistic Bow/Thrown Combat | **Done** | `DT_Items`-driven 5-archetype arsenal (`CombatKnife`, `Spear`, `Hatchet`/`Machete`, `RecurveBow`, `ImprovisedSling`) with procedural equipped silhouettes & montage slots; `UGA_MeleeAttack` (light `180/120/260 ms` & heavy `420/160/440 ms`, `1.75x` HP / `2.2x` Poise guard-break, `6`-substep socket melee sweeps, `30/45/65/80 ms` local `0.08x` hit-stop); `UGA_BlockParry` (`60 ms` `State.Blocking`, `180 ms` universal `State.ParryWindow` with `0` dmg, attacker poise break + `1.2 s` stagger, `+22` defender stamina); `UGA_Dodge` (`240 ms` `State.Dodging` i-frames); `UGA_RangedBow` (`0.25–1.15 s` draw, `BowDrawStaminaCost` drain, ADS zoom, gravity drop preview) & `UGA_ThrowWeapon` spawning deterministic `ACornucopiaProjectile` (`2.2x`/`1.0x`/`0.70x` bone zones, `100%` recoverable arrow/spear/knife stick); Enhanced Input combat bindings (`LMB`/`RMB`/`R`/`Q`/`G`/`X`/`E`/`Tab`/`1–5`) and PIE debug commands (`CornucopiaEquipWeapon`, `CornucopiaSpawnDummy`, `CornucopiaDummyAttack`, `CornucopiaDummyParry`, `CornucopiaLogCombat`) |
| `M2.03b` | Weapon-Aware Locomotion, Procedural Fallback Combat Animations & Movement Feel | **Done** | Natural orient-to-movement (`bOrientRotationToMovement = true`, `bUseControllerRotationYaw = false`) for Explore, Unarmed & standard Melee with smooth weapon-tuned `RotationRate`/acceleration/braking; camera-aligned strafe-lock reserved strictly for `State.BowDrawing` / `ETributeCameraMode::BowADS` and active `State.Blocking`; Component-Space `FTributeAnimInstanceProxy` procedural upper-body & posture solver eliminating `TutorialTPP` rifle-hold with distinct Unarmed/Knife/Hatchet/Spear/Bow/Sling stances, phase-driven (`Startup`/`Active`/`Recovery`) Light & Heavy melee swings/thrusts/chops, raised Block guard, crisp `180 ms` Parry flick, recoil stagger, left-hand upright Bow hold + progressive draw/release follow-through, and automatic `DefaultSlot` `FTributeWeaponMontages` override; movement polish with `140 ms` Jump/Crouch buffers, `120 ms` coyote time, airborne mantle catch, Slide-to-Jump fix, slope-aware steerable slide, smooth `OnStartCrouch`/`OnEndCrouch` camera height counter-offset, and `0` key Unarmed quick-toggle |
| `M2.04` | `UInventoryComponent`, Non-Pausing Radial Field Crafting & Minimalist Diegetic HUD | **Done** | Fixed `ACornucopiaProjectile` & OTS aim convergence (`8 cm` `ECC_Pawn`/`ECC_PhysicsBody`/`ECC_WorldDynamic`/`ECC_WorldStatic` sub-stepped sweeps + bone-zone refinement so Recurve Bow arrows, Sling stones, and thrown weapons reliably deal `2.2x`/`1.0x`/`0.70x` GAS damage, poise & bleed); implemented `UInventoryComponent` (all 21 `DT_Items` rows with CSV/C++ fallback, weight-based `Encumbrance` `[0, 30 kg]` + `+8 kg` Tactical Pack synced to `UTributeAttributeSet` driving `-15%` at `>75%` and `-35%`/no-sprint at `100%`, `E` pickup via `ALootPickupActor::ConsumePickup()`, `1`–`5` quick-slots, physical ground-snapped drop, unified ammo & debug-equip compatibility) and `UGA_ConsumeItem` (water, Quarter Quell untreated-water toxicity roll, rations, bandages clearing `100%` Bleed, antidotes); implemented `UCraftingComponent` + `UGA_FieldCraft` (non-pausing real-time crafting for all 6 `DT_CraftRecipes` scaled by `CraftDurationScale`, cancelling cleanly on sprint/dodge/combat/damage); built minimalist ultra-dark `#000000`/`#07080A` tabular monospace `UCornucopiaHUDWidget` & `UFieldCraftRadialWidget` (top sliding compass + alive counter + match clock, bottom-left ticked vital bars + Bleed/Toxicity alerts + Tribute Token badge, bottom-center `1`–`5` quick-slots + encumbrance bar, `[E]` pickup prompt, dynamic ranged reticle, zero minimap) |
| `M2.05` | Gate: M2 GAS Combat, Ballistics, Token Stacking & Field-Craft Verification | **Done** | Added headless UE Automation test suite (`Source/Cornucopia/Private/Tests/CornucopiaM2VerificationTests.cpp`, `6/6` `Cornucopia.M2.*` tests passing with `0` failures): verified all 9 GAS vitals & periodic decay/thresholds, all 8 Tribute Tokens (`StackCount == 1`, strict `[0.85, 1.15]` / `5%–15%` bounds & Failure Mode #5 single-stack + rogue-GE clamp guards), 5-archetype melee/directional sweeps/`180 ms` parry/poise-break `1.5x`/`45 ms` hit-stop/dodge i-frames, `ACornucopiaProjectile` gravity drop/`2.2x`–`1.0x`–`0.70x` bone zones/`100%` arrow & thrown spear recovery, `UInventoryComponent` `-15%`/`-35%` encumbrance & `+8 kg` Tactical Pack, and all 6 non-pausing `UCraftingComponent` recipes + combat/dodge cancellation (fixing passive survival-DOT self-cancellation in `UGA_ConsumeItem`/`UGA_FieldCraft` + `GameplayCueNotifyPaths`); headless `-game -NullRHI` Seed `1001` Run A vs. Run B passed `validate_schemas.py` with bit-identical `ArenaLayoutHash`, `HeightfieldCRC32`, `LootManifestHash`, and all 24 `EquippedTokens`, `0` `BP_TributeCharacter`/animation/gameplay-tag warnings — **Milestone 2 Complete** |
