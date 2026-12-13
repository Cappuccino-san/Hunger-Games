# `[M5.02]` 48-Tribute Performance Optimization Report (Before vs. After)

## 1. Capture Environment & Methodology

- **Hardware:** NVIDIA GeForce GTX 1070 Ti (`8,060 MB` dedicated VRAM), 14-core / 20-thread CPU, Windows 11, DX12 (`PCD3D_SM6`)
- **Resolution:** `1920x1080` (`-ResX=1920 -ResY=1080 -windowed`)
- **Runner:** `UnrealEditor.exe Cornucopia.uproject /Game/Cornucopia/Maps/L_ArenaRuntime -game`
- **Harness:** `Scripts/run_perf_profile.ps1 -Mode Both -RenderTier Both -Seed 1001 -UseEditorGame` (`4 s` warmup, `30 s` post-warmup bloodbath + `GM_Firestorm` at `16 s`, Unreal Insights `.utrace` headless timer export + `nvidia-smi` 500 ms hardware VRAM polling)
- **Baseline Reference:** [docs/M5_01_BASELINE_PROFILE_REPORT.md](M5_01_BASELINE_PROFILE_REPORT.md) (commit `f33de2b` / `e0a770b`)

---

## 2. Gate 2 Full 4-Cell Results (Seed `1001` @ `1920x1080`)

All **28/28 Gate 2 checks (`7/7` per cell across all 4 cells)** now **PASS** with wide headroom — **`0` post-load hitches `> 33 ms`** across **13,530** sampled frames.

| Metric | Gate 2 Ceiling | `QuarterQuell48` Tier A (`SoftwareLumen`) | `QuarterQuell48` Tier B (`NonRT`) | `Standard24` Tier A (`SoftwareLumen`) | `Standard24` Tier B (`NonRT`) |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Sampled Frames (BB / FS)** | — | `2,819` (`1,168` / `1,651`) | `3,875` (`1,629` / `2,246`) | `2,878` (`1,190` / `1,688`) | `3,958` (`1,667` / `2,291`) |
| **Avg Frame Time / FPS** | `<= 16.6 ms` (`>= 60 FPS`) | **PASS** `10.65 ms` (`93.9 FPS`) | **PASS** `7.75 ms` (`129.1 FPS`) | **PASS** `10.43 ms` (`95.9 FPS`) | **PASS** `7.58 ms` (`131.9 FPS`) |
| **Bloodbath Avg / 1% Low** | `<= 16.6 ms` / `>= 45 FPS` | **PASS** `10.28 ms` / `77.8 FPS` | **PASS** `7.37 ms` / `109.3 FPS` | **PASS** `10.08 ms` / `80.1 FPS` | **PASS** `7.20 ms` / `109.1 FPS` |
| **Firestorm Avg / 1% Low** | `<= 16.6 ms` / `>= 45 FPS` | **PASS** `10.91 ms` / `75.1 FPS` | **PASS** `8.02 ms` / `98.8 FPS` | **PASS** `10.67 ms` / `77.9 FPS` | **PASS** `7.86 ms` / `102.0 FPS` |
| **Overall P99 / 1% Low FPS** | `<= 22.2 ms` (`>= 45 FPS`) | **PASS** `13.15 ms` (`76.1 FPS`) | **PASS** `9.96 ms` (`100.4 FPS`) | **PASS** `12.79 ms` (`78.2 FPS`) | **PASS** `9.68 ms` (`103.3 FPS`) |
| **Max Frame Time** | `<= 33.0 ms` | **PASS** `17.13 ms` | **PASS** `13.01 ms` | **PASS** `15.06 ms` | **PASS** `12.54 ms` |
| **Post-Load Hitches (`> 33 ms`)** | `0` | **PASS** `0` | **PASS** `0` | **PASS** `0` | **PASS** `0` |
| **GameThread (Avg / Max)** | `<= 10.5 ms` avg | **PASS** `4.03 ms` / `8.18 ms` | **PASS** `3.83 ms` / `9.75 ms` | **PASS** `3.58 ms` / `9.84 ms` | **PASS** `3.43 ms` / `6.96 ms` |
| **RenderThread (Avg / Max)** | `<= 16.6 ms` | `10.64 ms` / `16.68 ms` | `7.74 ms` / `13.60 ms` | `10.42 ms` / `14.82 ms` | `7.57 ms` / `11.81 ms` |
| **RHIThread (Avg / Max)** | `<= 16.6 ms` | `4.72 ms` / `10.00 ms` | `3.22 ms` / `8.59 ms` | `5.07 ms` / `9.97 ms` | `3.34 ms` / `5.46 ms` |
| **GPU Frame Time (Avg / Max)** | `<= 14.5 ms` avg | **PASS** `10.02 ms` / `15.40 ms` | **PASS** `7.11 ms` / `10.97 ms` | **PASS** `9.81 ms` / `14.32 ms` | **PASS** `6.96 ms` / `9.55 ms` |
| **Draw Calls (Avg / Peak)** | `<= 2,500` | **PASS** `1,090` / `1,235` | **PASS** `1,189` / `1,342` | **PASS** `732` / `855` | **PASS** `838` / `953` |
| **Hardware Peak VRAM (`nvidia-smi`)** | `<= 7,168 MB` (`7.0 GB`) | **PASS** `2,291 MB` (`2.24 GB`) | **PASS** `1,580 MB` (`1.54 GB`) | **PASS** `2,290 MB` (`2.24 GB`) | **PASS** `1,562 MB` (`1.53 GB`) |
| **UE Texture Pool VRAM (Peak)** | `<= 2,500 MB` | **PASS** `1,072.2 MB` | **PASS** `345.7 MB` | **PASS** `1,072.2 MB` | **PASS** `345.7 MB` |
| **AI Tiers (Peak T0 / T1 / T2)** | `<= 8` / `<= 10` / `<= 30` | **PASS** `8 / 10 / 30` | **PASS** `8 / 10 / 30` | **PASS** `8 / 10 / 6` | **PASS** `8 / 10 / 6` |
| **AI `UpdateTiers` (Avg / Max)** | — | `0.019 ms` / `0.322 ms` | `0.019 ms` / `0.350 ms` | `0.008 ms` / `0.388 ms` | `0.008 ms` / `0.378 ms` |
| **AI `Tier2Sim` (Avg / Max)** | `<= 0.35 ms` avg | **PASS** `0.044 ms` / `1.759 ms` | **PASS** `0.032 ms` / `1.534 ms` | **PASS** `0.007 ms` / `1.446 ms` | **PASS** `0.006 ms` / `1.540 ms` |
| **Audio Peak Voices / T2 Muted** | `<= 32` / `0` T2 played | **PASS** `15` / `0` | **PASS** `17` / `0` | **PASS** `18` / `0` | **PASS** `18` / `0` |
| **Biome HISM Buckets / Instances** | `<= 350` buckets | **PASS** `16` / `21,053` | **PASS** `16` / `21,053` | **PASS** `15` / `20,089` | **PASS** `15` / `20,089` |

---

## 3. Before vs. After Delta Summary (`[M5.01]` -> `[M5.02]`)

| Cell | Metric | `[M5.01]` Baseline | `[M5.02]` Optimized | Improvement |
| :--- | :--- | :--- | :--- | :--- |
| **`QuarterQuell48` Tier A** | Avg FPS / Frame Time | `61.4 FPS` (`16.28 ms`) | **`93.9 FPS`** (`10.65 ms`) | **`+52.9%` FPS (`-5.63 ms`)** |
| **`QuarterQuell48` Tier A** | 1% Low FPS (P99) | `20.9 FPS` (`47.81 ms`) | **`76.1 FPS`** (`13.15 ms`) | **`+264.1%` 1% low (`-34.66 ms`)** |
| **`QuarterQuell48` Tier A** | Post-Load Hitches (`> 33 ms`) | `67` (Max `58.79 ms`) | **`0`** (Max `17.13 ms`) | **`-100%` hitches** |
| **`QuarterQuell48` Tier A** | GameThread Avg / Max | `11.96 ms` / `70.47 ms` | **`4.03 ms` / `8.18 ms`** | **`-66.3%` avg / `-88.4%` max** |
| **`QuarterQuell48` Tier A** | GPU Avg | `13.64 ms` | **`10.02 ms`** | **`-26.5%` GPU ms** |
| **`QuarterQuell48` Tier B** | Avg FPS / 1% Low / Hitches | `82.6` / `27.1 FPS` / `47` | **`129.1` / `100.4 FPS` / `0`** | **`+56.3%` avg / `+270.5%` 1% low** |
| **`Standard24` Tier A** | Avg FPS / 1% Low / Hitches | `69.5` / `31.2 FPS` / `14` | **`95.9` / `78.2 FPS` / `0`** | **`+38.0%` avg / `+150.6%` 1% low** |
| **`Standard24` Tier B** | Avg FPS / 1% Low / Hitches | `93.9` / `38.6 FPS` / `0` | **`131.9` / `103.3 FPS` / `0`** | **`+40.5%` avg / `+167.6%` 1% low** |

### Unreal Insights Timer Reductions (`QuarterQuell48` Tier A / Tier B)

- **`FTimerManager_Tick`:** `2.925 s` (`59.47 ms` max) -> **`0.216 s` (`0.411 ms` max)** (`145x` lower peak)
- **`AbilitySystemComponent`:** `2.935 s` (`38.41 ms` max) -> **`0.231 s` (`0.006 ms` avg)** (`12.7x` lower inclusive time)
- **`Cornucopia_AISignificance_Tier2Slice`:** `2.923 ms` avg / `22.87 ms` max -> **`0.044 ms` avg / `1.76 ms` max** (`66x` faster avg)
- **`CameraBoom`:** `1.234 s` (`136,899` ticks) -> **`0.067 s` (`0.001 ms` avg)** (`18.4x` lower)
- **`BTService_TributeTacticalEval`:** `0.761 s` (`1.14 ms` max) -> **`0.080 s` (`0.19 ms` max)** (`9.5x` lower)
- **`LumenScreenProbeGather` (Tier A GPU):** `3.30 ms` avg -> **`1.68 ms` avg** (`1.96x` faster)
- **`DistanceFieldShadows` (Tier B GPU):** `0.458 s` total -> **`0.000 s`** (eliminated)

---

## 4. Optimizations Implemented

- **P0 — Load-Frame-Immune `GE_VitalsDecay` Staggering & Consolidated GAS Execution** (`TributeAbilitySystemComponent.h/.cpp`, `MMC_VitalsDecay.cpp`, `TributeAttributeSet.cpp`):
  - Deterministically staggered `GE_TributeVitalsDecay_Runtime` startup by `TributeId` across `15` distinct frames via `GFrameCounter` (`PendingVitalsStartFrame = GFrameCounter + 2 + (TributeId % 15)`), making phase spreading immune to long initial arena-generation frames.
  - Consolidated the 7 per-vital MMC modifiers directly into `UExecCalc_VitalsAttrition::Execute_Implementation` (emitting `FGameplayModifierEvaluatedData` only for non-zero deltas with O(1) cached biome table lookups and exact §2.2 attrition math) and scoped `ExtractPrimaryDamageTag`/`SyncStatusTags` in `PostGameplayEffectExecute` to relevant attributes only.
- **P0 — Fractional 2 Hz Tier-2 Offscreen Time-Slicing & Rate-Limited Aftermath Loot** (`AISignificanceSubsystem.h/.cpp`, `InventoryComponent.h/.cpp`, `TributeCharacter.cpp`):
  - Replaced the synchronous `0.50 s` all-bots `StepTier2OffscreenSimulation` burst with a fractional 2 Hz budget (`~1` Tier-2 bot/frame in `QuarterQuell48`, capped `<= 3` bots/frame and `<= 1` encounter/frame), preserving deterministic `TributeId` round-robin ordering and synchronous `ForceStepTier2OffscreenSim` for unit tests.
  - Added `UInventoryComponent::ExtractAftermathLootDrops` + `SpawnSingleAftermathLootDrop` and a FIFO queue in `UAISignificanceSubsystem` capping offscreen aftermath loot spawns to strictly `<= 1` `ALootPickupActor`/frame.
- **P1 — Stripped Wasted AI & Static Mesh Component Ticks** (`TributeCharacter.h/.cpp`, `TributeTokenComponent.cpp`, `LootPickupActor.cpp`, `HazardFirestormActor.cpp`):
  - Disabled `CameraBoom` (`bDoCollisionTest = false`, `bEnableCameraLag = false`), `FollowCamera`, and `UpdateCameraTargets` / crouch-camera updates on AI-controlled tributes (restored automatically on PlayerController possession).
  - Disabled component ticking on static `TributeTokenCharmDynamicMesh`, `OverrideCharmStaticMesh`, `FallbackBodyMesh`, `EquippedWeaponMesh`, `BowStringMesh`, `DrawnArrowMesh`, `LootPickupActor::VisualMeshComponent`, and `HazardFirestormActor::HazardVolumeMesh`.
  - Guarded `ATributeCharacter::UpdateAllianceBodyTint` fallback material assignment with `ParentMat->bUsedWithSkeletalMesh` to prevent mid-match `TutorialTPP` RenderThread material-usage fallback hitches.
- **P1 — Tier-1 AnimLOD1 URO, Tier-2 Component Silencing & Widened Tier-1 BT Eval** (`AISignificanceSubsystem.cpp`, `CornucopiaBTTasks.h/.cpp`):
  - Configured explicit Tier-1 `FAnimUpdateRateParameters` (`bShouldUseLodMap = true`, `LODToFrameSkipMap`, `bInterpolateSkippedFrames = true`, `ShiftBucket` staggering by `TributeId`), silenced Tier-2 skeleton updates (`bPauseAnims = true`, `bNoSkeletonUpdate = true`, `ForcedLOD=2`), capsule overlaps, `PathFollowingComponent`, `BrainComponent`, and `ASC` component ticks.
  - Widened `UBTService_TributeTacticalEval` cadence to `0.50 s` on Tier-1 bots (and skipped on Tier-2) while preventing `bCallTickOnSearchStart` re-entry thrashing via per-node instance memory.
- **P2 — GPU & RenderThread Scalability Preset Enforcement** (`Config/DefaultScalability.ini`, `Config/DefaultEngine.ini`, `CornucopiaGameMode.cpp`, `ArenaTerrainChunk.cpp`, `ArenaBiomeScatterActor.cpp`, `Scripts/run_perf_profile.ps1`):
  - Enforced all Tier A (`SoftwareLumen`: `ScreenProbeGather.DownsampleFactor=32`, `TracingOctahedronResolution=6`, `Radiosity.ProbeSpacing=6`, `Reflections.DownsampleFactor=2`, `MaxRoughnessToTrace=0.35`, `VSM MaxPhysicalPages=1024`, `ResolutionLodBiasDirectional=0.5`, `VolumetricFog.GridPixelSize=24`, `DistanceFieldShadowing=0`) and Tier B (`NonRT`: `r.DistanceFieldShadowing=0`, `SSGI.HalfRes=1`, `CSM MaxCascades=3`) CVars inside `ACornucopiaGameMode::ApplyRenderTierPreset()` so `-game`/PIE runs never inherit un-tuned Epic defaults.
  - Disabled unnecessary component ticks, overlap events, distance-field lighting, far shadows, and contact shadows on `AArenaTerrainChunk` and `AArenaBiomeScatterActor` HISM buckets while preserving bit-identical `ScatterHash`.
  - Removed the UE 5.6 `-trace=memory` channel from `Scripts/run_perf_profile.ps1` (keeping `-trace=cpu,gpu,frame,ai,bookmark`) to prevent startup allocator deadlocks and keep `.utrace` captures compact (`~100–144 MB`).

---

## 5. Verification Gates

- **Build:** `CornucopiaEditor Win64 Development` compiled cleanly (`0` errors, `0` warnings).
- **Formatting & Schemas:** `clang-format --dry-run --Werror` passed (`0` violations) and `python Scripts/validate_schemas.py --tables-dir Data/Tables --check-manifest Content/External/MANIFEST.json` passed.
- **Headless Automation Suite (`-NullRHI`):** **`29/29` tests PASSED (`0` failures)** across `Cornucopia.M2.*`, `Cornucopia.M3.*`, `Cornucopia.M4.*`, and `Cornucopia.M5.*`, confirming all GAS vitals/combat math, AI significance partitioning/hysteresis, Tier-2 offscreen combat determinism, 10-seed 5-biome `ScatterHash` uniqueness, and dual RenderTier toggles remain intact.
