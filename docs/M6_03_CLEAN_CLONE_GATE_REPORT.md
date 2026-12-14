# `[M6.03]` Gate 4 — Clean-Clone, Git LFS Pull, MANIFEST Hydration & RunUAT Smoke Test Report

- **Milestone / Gate:** `[M6.03]` Gate: M6 Clean-Clone, Git LFS Pull, MANIFEST Hydration & RunUAT Smoke Test (`docs/ENGINEERING_BUILD_PLAN.md` §5.4)
- **Repository & Verified Commit:** `https://github.com/Cappuccino-san/Hunger-Games.git` (`origin/main` @ `4ca8c736cb7bdd3f22f95c71405866be5542a6f6`)
- **Clean-Clone Directory:** `D:\SN850X\Temp\Cornucopia_CleanClone` (freshly cloned outside workspace; deleted after verification)
- **Engine / Target:** Unreal Engine 5.6.1 (`D:\SN850X\UE_5.6`, `Win64`, `Shipping`, `PCD3D_SM6` / DX12, IoStore + Oodle Pak Compression + Bundled PSO Cache)
- **Test Hardware:** Intel Core i5-13600K, NVIDIA GeForce GTX 1070 Ti (8 GB VRAM), Windows 11 x64, `1920x1080`
- **Status:** **PASS — Gate 4 and Milestone 6 Complete (All Milestones `M0`–`M6` Complete & Verified).**

---

## 1. Fresh Clone & Git LFS Pull Audit

Executed from a fresh external directory (`D:\SN850X\Temp\Cornucopia_CleanClone`) with zero shared build caches or workspace references:

```powershell
git clone https://github.com/Cappuccino-san/Hunger-Games.git D:\SN850X\Temp\Cornucopia_CleanClone
Set-Location D:\SN850X\Temp\Cornucopia_CleanClone
git lfs pull
```

| Check | Result | Pass Criteria |
| :--- | :--- | :--- |
| **`git clone` + `git lfs pull` Exit Codes** | `CloneExit = 0`, `LfsExit = 0` (`3.74 s` total) | Exit `0` |
| **Cloned `HEAD` vs. `origin/main`** | `4ca8c736cb7bdd3f22f95c71405866be5542a6f6` (exact match) | Exact match |
| **LFS-Tracked Files Resolved** | **`49 / 49`** (`48` `Content/Cornucopia/**/*.{uasset,umap}` + `Build/Windows/PipelineCaches/Cornucopia_PCD3D_SM6.spc`) | `100%` resolved |
| **Unresolved LFS Pointer Text Files** | **`0`** (verified byte-level header check across all `49` files) | `0` pointers |
| **Total Git LFS Footprint** | **`913,903` bytes (`892.48 KiB` / `0.872 MiB`)** | `< 500 MB` free LFS quota |

---

## 2. Phase 0 Schema & `MANIFEST.json` Hydration / Policy Audit

Executed inside `D:\SN850X\Temp\Cornucopia_CleanClone`:

```powershell
python Scripts/validate_schemas.py --tables-dir Data/Tables --check-manifest Content/External/MANIFEST.json
```

- **Validator Result:** `VALIDATION PASSED: all Phase 0 schemas and requested gates succeeded.` (`ExitCode = 0`).
- **Policy & Self-Contained Fallback Compliance:**
  - Zero third-party Fab/Megascans/GASP binary packs are committed to Git or Git LFS (`Content/External/` in the clean clone contains only `MANIFEST.json`, strictly obeying the `.gitignore` exclusion policy).
  - Project Cornucopia's runtime and cook pipeline is **100% self-contained** via its procedural asset fallback suite: `UDynamicMeshComponent` terrain/Cornucopia/podiums/weapons/charms, 16 procedural biome `StaticMesh` assets (`Content/Cornucopia/Environment/`), `M_ArenaTerrainMaster` & `M_HazardEmissive` (`Content/Cornucopia/Materials/`), procedural `MetaSounds` & `USoundConcurrency` assets (`Content/Cornucopia/Audio/`), `PCG_ArenaBiomeScatter` (`Content/Cornucopia/PCG/`), and `TutorialTPP` + Component-Space `FTributeAnimInstanceProxy` fallback in `BP_TributeCharacter`.
  - Clean-clone cooking with an unhydrated `Content/External/` directory produced **`0` missing-asset or redirector errors/warnings**, confirming optional Fab/Megascans packs (`Content/External/MANIFEST.json`) are never hard-required to compile, cook, or run the standalone `.exe`.

---

## 3. One-Command Clean-Clone `RunUAT` Build, Cook & Package (`Shipping -Clean`)

Executed inside `D:\SN850X\Temp\Cornucopia_CleanClone` with `$env:UE5_ROOT = "D:\SN850X\UE_5.6"`:

```powershell
.\Scripts\package_local.ps1 -Configuration Shipping -Clean
```

| Metric | Clean-Clone Result | Pass Criteria |
| :--- | :--- | :--- |
| **Script / `RunUAT` Exit Code** | **`0`** (`BuildCookRun time: 68.55 s`; total `69.36 s`) | Exit `0` |
| **C++ Compile (`CornucopiaEditor` + `Cornucopia Shipping`)** | **`0` errors** (`Build command time: 54.60 s`) | `0` errors |
| **Cook Summary** | `Success - 0 error(s), 17 warning(s)` (`492` cooked, `7` platform-skipped, `10.93 s`) | `0` errors |
| **Missing-Asset / Redirector Errors or Warnings** | **`0`** (all 17 cook warnings are benign `LogConsoleManager` `SetByScalability` notices) | `0` |
| **`Content/Cornucopia/` Asset Coverage** | **`48 / 48` cooked (`0` missing)** | `48 / 48` |
| **Bundled SM6 PSO Cache Compilation** | `Loaded 224 stable PSOs` (`0` rejected, `53` merged) → **`223` binary PSOs** (`38` graphics, `185` compute) written to `Cornucopia_PCD3D_SM6.stable.upipelinecache` (`45,010` bytes) | Compiled & bundled |
| **`.pak` Verification (`UnrealPak -List`)** | Confirmed `"Cornucopia/Content/PipelineCaches/Windows/Cornucopia_PCD3D_SM6.stable.upipelinecache"` (`45,010` bytes, SHA-1 `9D2491797DBFD92A8AC4C15D59E6C4F2E75FAF3F`) packed in `Cornucopia-Windows.pak` (`10.32 MiB`) | Present in `.pak` |
| **Archived Package (`Saved/StagedBuilds/Win64_Shipping/`)** | `31` files, **`699.37 MiB`** (`733,341,491` bytes); `Cornucopia-Windows.ucas` `181.18 MiB`, `Cornucopia-Windows.pak` `10.32 MiB`, `global.ucas` `2.74 MiB` | Standalone `.exe` emitted |

---

## 4. Isolated Standalone `.exe` DX12 Smoke Tests (`1920x1080`)

Launched `D:\SN850X\Temp\Cornucopia_CleanClone\Saved\StagedBuilds\Win64_Shipping\Cornucopia.exe` directly in DX12 (`-d3d12 -ResX=1920 -ResY=1080 -windowed`) with `WorkingDirectory` inside the clean-clone archive and **zero dependency on the original workspace or IDE**.

### 4.1 `QuarterQuell48` Bloodbath + Firestorm DX12 PSO & Frame-Time Smoke Test

- **Command:** `Cornucopia.exe -d3d12 -MatchMode=QuarterQuell48 -MatchSeed=1001 -AutoSpectateBloodbath -RenderTier=Tier_A_SoftwareLumen -ProfilePrefix=cleanclone_qq48_tierA_1001 -ProfileWarmup=5 -ProfileDuration=15 -ProfileFirestormDelay=8 -ResX=1920 -ResY=1080 -windowed -unattended -nop4 -nosplash -nopause`
- **Execution:** Attempt 1 hit a transient host-CPU Oodle decompression fault (`ExitCode = 3` at `7.22 s`); Attempt 2 completed cleanly (`ExitCode = 0`, `24.08 s`).
- **Metrics (`%LOCALAPPDATA%\Cornucopia\Saved\Profiling\cleanclone_qq48_tierA_1001_summary.json`):**

| Metric | Clean-Clone Shipping Result | Gate 2 / Gate 4 Ceiling | Status |
| :--- | ---: | ---: | :--- |
| **Sampled Frames** | `1,432` (`295` Bloodbath + `1,137` Firestorm; `488` warmup) | — | **PASS** |
| **Average Frame Time / FPS** | `10.48 ms` (**`95.4 FPS`**) | `<= 16.6 ms` (`>= 60 FPS`) | **PASS** |
| **`1%` Low FPS (`P99`)** | **`82.1 FPS`** (`12.17 ms`) | `>= 45 FPS` (`<= 22.2 ms`) | **PASS** |
| **Max Frame Time** | **`14.21 ms`** | — | **PASS** |
| **Post-Load PSO Hitches `> 33 ms`** | **`0`** | `0` | **PASS** |
| **Peak Draw Calls** | `1,387` (`1,212` avg) | `<= 2,500` | **PASS** |
| **AI Significance Tiers** | `8` Tier-0 / `10` Tier-1 / `30` Tier-2 (`48` tributes) | `8 / 10 / rest` | **PASS** |
| **Audio Active Voices / Tier-2 Muted** | `15` / `0` | `<= 32` / `0` | **PASS** |
| **HISM Buckets / Biome Instances** | `16` / `21,053` | `<= 350` buckets | **PASS** |
| **Gate 2 Checks** | **`6 / 6` PASS** | `6 / 6` | **PASS** |

### 4.2 `Standard24` Full-Match Termination / Victory Screen DX12 Smoke Test

- **Command:** `Cornucopia.exe -d3d12 -MatchMode=Standard24 -MatchSeed=1001 -AutoSoakAllBots -RenderTier=Tier_A_SoftwareLumen -ResX=1920 -ResY=1080 -windowed -unattended -nop4 -nosplash -nopause`
- **Execution:** Passed on Attempt 1 (`ExitCode = 0`, `53.12 s`).
- **Telemetry (`%LOCALAPPDATA%\Cornucopia\Saved\Telemetry\match_Standard24_1001.json`):**
  - **Arena Generation:** `0.535 s` (`< 5.0 s`), `ArenaLayoutHash = 32e8a0b38f40ad3b6655752837c72111f51207dc208ffd24afc9769194917136`, `HeightfieldCRC32 = 2946f894`, `CornucopiaArchetype = CORN_RuinedAmphitheater`, `LootManifestHash = 5bf07cc5f0cea7187a98a56fc583a429b93757a969c95a821e6ae3da050843c5` (**bit-identical** to `[M6.02]` workspace build).
  - **Spawns & Geometry:** `24 / 24` podiums placed, `42` loot items spawned (`0` dropped, `0.0 cm` max ground gap), `0` unnavigable spawns, `0` stuck bots.
  - **Full Match Lifecycle:** `23 / 23` eliminations, `2` Gamemaker triggers (`GM_ToxicFog` @ `180.0 s`, `GM_MuttationPack` @ `353.0 s`; `4` Gamemaker events), `12` alliance events, terminated cleanly at **`360.50 s`** (`<= 1080 s`) with Winner Tribute `5` (`TOK_MockingjayPin`) and **`0` crashes or missing-content errors**.

---

## 5. Temporary Directory Cleanup & Repo Impact

- **Temp Cleanup:** Deleted `D:\SN850X\Temp\Cornucopia_CleanClone` (`Test-Path` confirmed `False`) — zero temporary build artifacts left on `D:\SN850X`.
- **Clean-Clone Script / Config Fixes Needed:** **`0`** — `Scripts/package_local.ps1`, `Scripts/validate_schemas.py`, `Config/DefaultGame.ini`, and `Config/DefaultEngine.ini` worked cleanly from a fresh clone with zero modifications.
