# `[M6.02]` Standalone Win64 Packaging Report (`Development` & `Shipping`)

- **Milestone / Task:** `[M6.02]` Package Standalone Win64 Shipping/Development `.exe` via `Scripts/package_local.ps1`
- **Engine / Target:** Unreal Engine 5.6.1 (`Win64`, `PCD3D_SM6` / DX12, IoStore + Oodle Pak Compression + Bundled PSO Cache)
- **Test Hardware:** Intel Core i5-13600K, NVIDIA GeForce GTX 1070 Ti (8 GB VRAM), Windows 11 x64, `1920x1080`
- **C++ Shipping Compatibility:** **`0` C++ edits required** — `Cornucopia Win64 Shipping` compiled cleanly on the first pass alongside `Cornucopia Win64 Development` and `CornucopiaEditor Win64 Development`.
- **Status:** **PASS — Both `Win64 Development` and `Win64 Shipping` standalone executables packaged (`ExitCode = 0`), audited (`48/48` assets cooked, `0` cook errors / missing-asset warnings, bundled SM6 PSO cache verified), and smoke-tested across `Standard24` & `QuarterQuell48`.**

---

## 1. Packaging Configuration & Script Hardening

1. **`Config/DefaultGame.ini` (`[/Script/UnrealEd.ProjectPackagingSettings]`):**
   - Retained `BuildConfiguration=PPBC_Shipping`, `bCookMapsOnly=True`, `bUsePakFile=True`, `bUseIoStore=True`, `bShareMaterialShaderCode=True`, `bSharedMaterialNativeLibraries=True`, and `+MapsToCook=(FilePath="/Game/Cornucopia/Maps/L_ArenaRuntime")`.
   - Added all remaining runtime-loaded `/Game/Cornucopia/*` asset directories to `DirectoriesToAlwaysCook`:
     - `/Game/Cornucopia/Audio` (10 MetaSounds / Concurrency / Spatialization assets)
     - `/Game/Cornucopia/Blueprints` (`BP_TributeCharacter`)
     - `/Game/Cornucopia/Data` (7 Phase 0 `UDataTable` assets)
     - `/Game/Cornucopia/Environment` (`M_BiomePropMaster` + 16 procedural biome StaticMeshes)
     - `/Game/Cornucopia/Input` (9 Enhanced Input actions & `IMC_TributeDefault`)
     - `/Game/Cornucopia/Materials` (`M_ArenaTerrainMaster`, `M_HazardEmissive`)
     - `/Game/Cornucopia/PCG` (`PCG_ArenaBiomeScatter`)
2. **`Scripts/package_local.ps1`:**
   - Added `-archive -archivedirectory="<ArchiveRoot>"` (defaulting to `Saved/StagedBuilds/Win64_<Configuration>`, overridable via `-ArchiveRoot`) so `Win64_Development` and `Win64_Shipping` coexist side-by-side without overwriting each other while preserving the standard `Saved/StagedBuilds/Windows/Cornucopia.exe` staging output.
3. **`.gitignore`:**
   - Added `Dist/` alongside `Saved/` so all staged/archived standalone `.exe`, `.pak`, `.ucas`, and `.utoc` binaries remain untracked and gitignored.

---

## 2. Build & Package Size Breakdown

| Configuration | Command | RunUAT Time | Exit Code | Total Archived Size | File Count | Game Binary (`Cornucopia/Binaries/Win64/`) | Output Path |
| :--- | :--- | ---: | ---: | ---: | ---: | ---: | :--- |
| **`Win64 Development`** | `pwsh -File Scripts/package_local.ps1 -Configuration Development -Clean` | `83.14 s` | `0` | **`1,051.60 MiB`** (`1,102,683,110` B) | `49` | `Cornucopia.exe` (`331.08 MiB`, incl. `.pdb` debug symbols) | `Saved/StagedBuilds/Win64_Development/Cornucopia.exe` |
| **`Win64 Shipping`** | `pwsh -File Scripts/package_local.ps1 -Configuration Shipping -Clean` | `72.31 s` | `0` | **`699.38 MiB`** (`733,357,363` B) | `31` | `Cornucopia-Win64-Shipping.exe` (`161.64 MiB`) | `Saved/StagedBuilds/Win64_Shipping/Cornucopia.exe` (also staged at `Saved/StagedBuilds/Windows/Cornucopia.exe`) |

### IoStore & Pak Container Breakdown (`Cornucopia/Content/Paks/`)

| File | `Win64 Development` | `Win64 Shipping` | Notes |
| :--- | ---: | ---: | :--- |
| `Cornucopia-Windows.ucas` | `181.18 MiB` (`189,979,376` B) | `181.18 MiB` (`189,983,472` B) | Compressed IoStore container (`492` cooked packages, `1,867` chunks) |
| `Cornucopia-Windows.pak` | `10.32 MiB` (`10,825,020` B) | `10.32 MiB` (`10,817,894` B) | Non-IoStore UFS content including `Cornucopia_PCD3D_SM6.stable.upipelinecache` |
| `Cornucopia-Windows.utoc` | `0.17 MiB` (`182,050` B) | `0.17 MiB` (`182,050` B) | IoStore Table of Contents |
| `global.ucas` | `2.74 MiB` (`2,872,240` B) | `2.74 MiB` (`2,872,240` B) | Global shader & initial-load container |
| `global.utoc` | `722` B | `722` B | Global IoStore Table of Contents |

---

## 3. Cook Log & Bundled Asset Audit

Audited full `RunUAT BuildCookRun` logs (`Saved/Logs/package_development.log` and `Saved/Logs/package_shipping.log`) and cooked outputs (`Saved/Cooked/Windows/Cornucopia/Content/`):

- **Cook Result:** `Success - 0 error(s), 17 warning(s)` (`Packages Cooked: 492, Packages Skipped by Platform: 7, Total Packages: 499`; Cook time `11.13 s`).
- **Missing Asset / Redirector Warnings:** **`0`** (all 17 warnings are benign `LogConsoleManager` `SetByScalability` lower-priority-than-`SetByProjectSetting` notices from `DefaultScalability.ini` vs. `DefaultEngine.ini`).
- **`Content/Cornucopia/` Asset Coverage:** **`48 / 48` cooked (`0` missing)** — all 7 `UDataTable` assets (`DT_ArenaBiomes`, `DT_CornucopiaArchetypes`, `DT_CraftRecipes`, `DT_GamemakerEvents`, `DT_Items`, `DT_TributeTokens`, `DT_ZonePhases`), `L_ArenaRuntime.umap`, all 10 Audio/MetaSounds/Concurrency assets, all 17 Environment biome meshes + `M_BiomePropMaster`, all 9 Enhanced Input assets, `M_ArenaTerrainMaster`, `M_HazardEmissive`, `PCG_ArenaBiomeScatter`, and `BP_TributeCharacter`.
- **Bundled DX12 SM6 PSO Cache Verification:**
  - Input: `Build/Windows/PipelineCaches/Cornucopia_PCD3D_SM6.spc` (`44,305` bytes) + `14,259` unique `PCD3D_SM6` shader info lines (`ShaderStableInfo-*-PCD3D_SM6.shk`).
  - `UShaderPipelineCacheToolsCommandlet build`: `Loaded 224 stable PSOs ... 0 PSOs rejected, 53 PSOs merged -> Re-deduplicated into 224 binary PSOs ... 0 vertex shaders are used with an inconsistent vertex format`.
  - Output: `Saved/Cooked/Windows/Cornucopia/Content/PipelineCaches/Windows/Cornucopia_PCD3D_SM6.stable.upipelinecache` (`45,010` bytes), automatically packed into `Cornucopia-Windows.pak`.

---

## 4. Standalone `.exe` DX12 Smoke & Performance Tests (`1920x1080`)

All tests launched the standalone executables directly in DX12 (`-d3d12 -ResX=1920 -ResY=1080 -windowed`) with **zero Editor / IDE dependency**.

### 4.1 Interactive Bloodbath + Firestorm DX12 Smoke & Gate 2 Performance

| Build & Mode (Seed `1001`, `1920x1080`) | Render Tier | Sampled Frames | Avg Frame / FPS | 1% Low FPS | Max Frame | Hitches `> 33 ms` | Peak Draw Calls | Hw Peak VRAM | Audio Voices | HISM Buckets / Instances | Gate 2 Checks |
| :--- | :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | :--- |
| **`Win64 Shipping`** — `Standard24` | `Tier_A_SoftwareLumen` | `1,535` | `9.78 ms` (**`102.2 FPS`**) | **`83.3 FPS`** | `13.03 ms` | **`0`** | `953` | n/a (Shipping direct) | `15` | `15 / 20,089` | **6/6 PASS** |
| **`Win64 Shipping`** — `QuarterQuell48` | `Tier_A_SoftwareLumen` | `1,574` | `9.53 ms` (**`104.9 FPS`**) | **`89.5 FPS`** | `11.73 ms` | **`0`** | `1,376` | n/a (Shipping direct) | `12` | `16 / 21,053` | **6/6 PASS** |
| **`Win64 Development`** — `QuarterQuell48` | `Tier_A_SoftwareLumen` | `1,403` | `10.70 ms` (**`93.5 FPS`**) | **`78.1 FPS`** | `17.39 ms` | **`0`** | `1,350` | **`2,257 MB`** (`<= 7,168 MB`) | `16` | `16 / 21,053` | **7/7 PASS** |
| **`Win64 Development`** — `QuarterQuell48` | `Tier_B_NonRT` | `1,923` | `7.80 ms` (**`128.1 FPS`**) | **`106.5 FPS`** | `9.80 ms` | **`0`** | `1,510` | **`1,497 MB`** (`<= 7,168 MB`) | `14` | `16 / 21,053` | **7/7 PASS** |

- **Development Runtime Log Audit (`Cornucopia.log`):**
  - `Opened FPipelineCacheFile: ../../../Cornucopia/Content/PipelineCaches/Windows/Cornucopia_PCD3D_SM6.stable.upipelinecache ... with 223 entries.`
  - `FShaderPipelineCache starting pipeline cache 'Cornucopia' and enqueued 223 tasks for precompile. (cache contains 223, 223 eligible, 0 had missing shaders. 0 already compiled).`
  - `[PSO] Arena warm-up gate ACTIVE | Pending=124 -> [PSO] Arena warm-up gate COMPLETE (0 pending) in 0.52 s.`
  - **`0` missing-package, missing-asset, linker, or streaming errors.**

### 4.2 Standalone Shipping Full-Match Termination Smoke Tests (`-AutoSoakAllBots`, DX12 `1920x1080`)

| Executable & Mode | Exit Code | `ArenaLayoutHash` (prefix) | Archetype | Podiums | Loot (Dropped / Gap) | Unnavigable Spawns | Eliminations | Gamemaker Events | Alliance Events | Match Duration | Winner |
| :--- | ---: | :--- | :--- | ---: | :--- | ---: | ---: | ---: | ---: | ---: | :--- |
| `Saved/StagedBuilds/Windows/Cornucopia.exe` (`Standard24`, Seed `1001`) | **`0`** | `32e8a0b38f40ad3b` | `CORN_RuinedAmphitheater` | `24 / 24` | `42` (`0` dropped, `0 cm` gap) | `0` | `23 / 23` | `4` | `12` | `360.5 s` | Tribute `5` (`TOK_MockingjayPin`) |
| `Saved/StagedBuilds/Windows/Cornucopia.exe` (`QuarterQuell48`, Seed `1001`) | **`0`** | `396ac5dcf7acd00e` | `CORN_RuinedAmphitheater` | `48 / 48` | `76` (`0` dropped, `0 cm` gap) | `0` | `47 / 47` | `6` | `18` | `447.9 s` | Tribute `16` (`TOK_IronRing`) |

> **Note on Shipping `Saved/` Path:** Standard UE 5.6 Shipping builds write runtime `Saved/` outputs (telemetry, profiling summaries, config) to `%LOCALAPPDATA%\Cornucopia\Saved\` rather than the read-only install directory.

---

## 5. Verification Gates Summary

- **Schema & Manifest Validation (`python Scripts/validate_schemas.py --tables-dir Data/Tables --check-manifest Content/External/MANIFEST.json`):** `VALIDATION PASSED` (exit `0`).
- **Git Hygiene (`git status -s`):** `0` tracked or untracked binaries under `Saved/StagedBuilds/` or `Dist/` (both gitignored).
- **C++ / Automation Baseline:** `0` C++ source files modified; `[M6.01]` verification (`33/33` headless `-NullRHI` `Cornucopia.M2.*`–`M6.*` tests, `clang-format --dry-run --Werror`, and Seed `1001` determinism) remains intact.
