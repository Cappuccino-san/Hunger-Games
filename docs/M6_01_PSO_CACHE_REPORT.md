# `[M6.01]` PSO Cache Collection, Bundling & Runtime Arena-Load Warm-Up Gate Report

- **Milestone / Task:** `[M6.01]` Collect & Bundle Pipeline State Object (PSO) Cache + Runtime Arena-Load Warm-Up Gate
- **Engine / Target:** Unreal Engine 5.6.1 (`Win64`, `PCD3D_SM6`, DX12)
- **Test Hardware:** Intel Core i5-13600K, NVIDIA GeForce GTX 1070 Ti (8 GB VRAM), Windows 11 x64, `1920x1080`
- **Status:** **PASS — `0` post-load hitches `> 33 ms` across cold-cache DX12 `Tier_A_SoftwareLumen` & `Tier_B_NonRT` packaged runs**

---

## 1. UE 5.6 PSO Precaching & Bundled Cache Configuration

Updated `Config/DefaultEngine.ini` with production UE 5.6 PSO precaching, shader pipeline cache batching, stable shader key generation, and the custom `UCornucopiaGameInstance`:

- `[/Script/EngineSettings.GameMapsSettings]`:
  - `GameInstanceClass=/Script/Cornucopia.CornucopiaGameInstance`
- `[/Script/Engine.RendererSettings]`:
  - `r.PSOPrecaching=1`
  - `r.PSOPrecache.ProxyCreationWhenPSOReady=1`
  - `r.PSOPrecache.Components=1`
  - `r.PSOPrecache.GlobalShaders=1`
  - `r.ShaderPipelineCache.Enabled=1`
  - `r.ShaderPipelineCache.StartupMode=3` (Fast precompile on startup / cache open)
  - `r.ShaderPipelineCache.BatchSize=50`, `r.ShaderPipelineCache.BatchTime=4.0`
  - `r.ShaderPipelineCache.BackgroundBatchSize=1`, `r.ShaderPipelineCache.BackgroundBatchTime=1.5`
  - `r.ShaderPipelineCache.ReportPSO=0` (clean editor logs unless `-logPSO` is passed)
  - `r.ShaderPipelineCache.GameFileMaskEnabled=0`, `r.ShaderPipelineCache.AutoSaveTime=30`
- `[DevOptions.Shaders]`:
  - `NeedsShaderStableKeys=True` (emits `ShaderStableInfo-*-PCD3D_SM6.shk` during cook for `ShaderPipelineCacheTools expand`)

---

## 2. Repeatable DX12 PSO Collection & Bundling Pipeline

Added `Scripts/collect_pso_cache.ps1` and a `-CollectPSOCache` runtime tour driver in `ACornucopiaGameMode::TickPSOCollectionTour()` (idle unless `-CollectPSOCache` is passed):

1. Runs cooked `Saved/StagedBuilds/Windows/Cornucopia.exe` with `-d3d12 -logPSO -CollectPSOCache` across 5 seeds (`1001`–`1005`, alternating `QuarterQuell48` and `Standard24`), orbiting across all 5 Voronoi biomes, Cornucopia archetypes, tributes/weapons/loot, and explicitly triggering all 5 Gamemaker hazards (`GM_Firestorm`, `GM_ToxicFog`, `GM_AcidSquall`, `GM_SponsorDrop`, `GM_MuttationPack`) in camera view.
2. Collects the 5 recorded `.rec.upipelinecache` binaries (`45,148` bytes each) from `Saved/CollectedPSOs/`.
3. Invokes `UnrealEditor-Cmd.exe -run=ShaderPipelineCacheTools expand` against the cooked `PCD3D_SM6` stable shader keys (`*.shk`, `14,232` unique shader info lines) to compile the bundled stable pipeline cache:
   - **Recorded PSOs Loaded:** `224`
   - **Expanded Stable PSOs Generated:** `277`
   - **Bundled Asset:** `Build/Windows/PipelineCaches/Cornucopia_PCD3D_SM6.spc` (`44,305` bytes, Git LFS tracked via `*.spc` in `.gitattributes`; `.rec.upipelinecache` gitignored)
4. Re-running `Scripts/package_local.ps1 -Configuration Development` automatically invoked `UShaderPipelineCacheToolsCommandlet build` during cook and packaged `Cornucopia_PCD3D_SM6.stable.upipelinecache` (`45,010` bytes, `223` precompile tasks) inside `Saved/StagedBuilds/Windows/Cornucopia.exe`.

---

## 3. Runtime Arena-Load PSO Warm-Up Gate & Diegetic HUD Readout

- **`UCornucopiaGameInstance` (`Source/Cornucopia/Public/Core/CornucopiaGameInstance.h`, `.cpp`):**
  - Implements the arena-load warm-up state machine (`Idle -> WarmingUp -> Ready | TimedOut | Bypassed`).
  - Queries both `FShaderPipelineCache::NumPrecompilesRemaining()` and `PipelineStateCache::NumActivePrecacheRequests()`.
  - Switches `FShaderPipelineCache::SetBatchMode(BatchMode::Fast)` during warm-up and restores `BatchMode::Background` upon completion or timeout (`DefaultWarmupTimeoutSeconds = 15.0f`, preventing soft-locks).
  - Bypasses instantaneously (`EPSOWarmupGateState::Bypassed`) under `-NullRHI`, commandlets, `-AutoSoakAllBots`, non-rendering hosts, or UE Automation tests so headless soak & determinism runs are unaffected.
- **`ACornucopiaGameMode` (`Source/Cornucopia/Public/Core/CornucopiaGameMode.h`, `.cpp`):**
  - Gates podium countdown release (`BeginPSOWarmupGateOrStartCountdown()` / `StartPodiumCountdownAfterPSOWarmup()`) on `UCornucopiaGameInstance::TickArenaPSOWarmupGate()` while holding `EMatchPhase::Initializing`.
- **`UCornucopiaHUDWidget` (`Source/Cornucopia/Public/UI/CornucopiaHUDWidget.h`, `.cpp`):**
  - Displays a diegetic ultra-dark (`#000000` / `#07080A` / `HudGold`) monospace warm-up overlay (`ARENA SHADER PIPELINE WARM-UP // DX12 SM6 PSO PRECACHE GATE`) with live remaining pipeline count, progress bar, and elapsed timer during interactive play.

---

## 4. Cold-Cache DX12 Hitch Verification (Packaged `Cornucopia.exe`, 1080p)

Cleared user PSO cache files (`Saved/*upipelinecache*`) prior to launch and verified `QuarterQuell48` (48 tributes, Cornucopia Bloodbath + `GM_Firestorm`, Seed `1001`, `1920x1080`) on both rendering tiers via `Scripts/run_perf_profile.ps1`:

- **Runtime Log Proof (Packaged `Cornucopia.exe`):**
  - `Opened FPipelineCacheFile: ../../../Cornucopia/Content/PipelineCaches/Windows/Cornucopia_PCD3D_SM6.stable.upipelinecache (45,010 Bytes)`
  - `[PSO] Arena warm-up gate ACTIVE | Pending=124 (PipelineCache=124, AsyncPrecache=0) | Timeout=15.0s`
  - `FShaderPipelineCache Cornucopia completed 223 tasks in 0.02s (1.89s wall time)`
  - `[PSO] Arena warm-up gate COMPLETE (0 pending) in 0.52 s.`

| Run (`QuarterQuell48`, Seed `1001`, 1080p) | Sampled Frames | Avg Frame | Avg FPS | 1% Low FPS | Max Frame | Hitches `> 33 ms` | Peak Draw Calls | Hardware Peak VRAM | Gate 2 Checks |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | :--- |
| `Tier_A_SoftwareLumen` (cold cache) | `1,920` | `10.43 ms` | `95.9 FPS` | `79.9 FPS` | `13.27 ms` | **`0`** | `1,400` (`<= 2,500`) | `2,282 MB` (`<= 7,168 MB`) | **7/7 PASS** |
| `Tier_B_NonRT` (cold cache) | `2,623` | `7.63 ms` | `131.1 FPS` | `106.3 FPS` | `11.20 ms` | **`0`** | `1,516` (`<= 2,500`) | `1,497 MB` (`<= 7,168 MB`) | **7/7 PASS** |

---

## 5. Automated Verification Summary

- **Editor Build (`CornucopiaEditor Win64 Development`):** `Result: Succeeded` (exit `0`)
- **Formatting (`clang-format --dry-run --Werror` across `Source/Cornucopia/`):** exit `0`
- **Schema & Manifest Validation (`validate_schemas.py --tables-dir Data/Tables --check-manifest Content/External/MANIFEST.json`):** `VALIDATION PASSED` (exit `0`)
- **Headless `-NullRHI` Automation Suite (`Cornucopia.M2`–`M6`):** **`33/33` passed, `0` failures** (`ExitCode: 0`), including 4 new `Cornucopia.M6.*` tests:
  - `Cornucopia.M6.PSOPrecachingConfig`
  - `Cornucopia.M6.PSOWarmupGateHeadlessBypass`
  - `Cornucopia.M6.PSOWarmupGateTransitionsAndTimeout`
  - `Cornucopia.M6.GameModePSOWarmupGateLifecycle`
- **Seed `1001` Determinism Check (Run A vs. Run B):** `VALIDATION PASSED` (bit-identical `ArenaLayoutHash`, `HeightfieldCRC32`, `LootManifestHash`, `EquippedTokens`, and `Eliminations`)
