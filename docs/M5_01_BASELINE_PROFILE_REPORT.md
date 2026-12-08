# `[M5.01]` Baseline Profiling Report — 48-Tribute Quarter Quell & Standard 24 (Tier A & Tier B)

## 1. Capture Environment & Methodology

- **Hardware:** NVIDIA GeForce GTX 1070 Ti (`8,060 MB` dedicated VRAM, Driver `32.0.15.8278`), 14-core / 20-thread CPU, Windows 11, DX12 (`PCD3D_SM6`)
- **Resolution:** `1920x1080` (`-ResX=1920 -ResY=1080 -windowed`)
- **Runner:** `UnrealEditor.exe Cornucopia.uproject /Game/Cornucopia/Maps/L_ArenaRuntime -game` (real wall-clock timestep; fixed timestep disabled)
- **Automated Harness:** `Scripts/run_perf_profile.ps1` + `UCornucopiaPerfProfilerSubsystem` + `ACornucopiaGameMode` (`-AutoSpectateBloodbath -MatchSeed=1001 -trace=cpu,gpu,frame,memory,ai,bookmark`)
  - Elevated spectator camera positioned at `(-3400, 0, CenterZ + 1450)` framing the Cornucopia clearing, all 24/48 tributes during the opening bloodbath rush, surrounding 5-biome HISM canopy (`20,089–21,053` instances), and an active Gamemaker `GM_Firestorm` triggered mid-capture.
  - `4.0 s` post-load warmup excluded from Gate 2 statistics; `25–30 s` post-warmup sampling window covering both **Bloodbath** (`Cornucopia_BloodbathStart`) and **Firestorm** (`Cornucopia_FirestormStart`) phases.
  - Hardware GPU VRAM (`nvidia-smi` 500 ms polling) + Unreal Insights `.utrace` headless timer statistics (`TimingInsights.ExportTimerStatistics -threads=GameThread,RenderThread,GPU`).
- **Local Trace Artifacts (gitignored under `Saved/Profiling/`):**
  - `Saved/Profiling/qq48_tierA_1001.utrace` (`1,134 MB`), `qq48_tierA_1001_summary.json`, `qq48_tierA_1001_frames.csv`, `qq48_tierA_1001_stats.csv`
  - `Saved/Profiling/qq48_tierB_1001.utrace` (`1,194 MB`), `qq48_tierB_1001_summary.json`, `qq48_tierB_1001_frames.csv`, `qq48_tierB_1001_stats.csv`
  - `Saved/Profiling/std24_tierA_1001.utrace` (`999 MB`), `std24_tierA_1001_summary.json`, `std24_tierA_1001_frames.csv`
  - `Saved/Profiling/std24_tierB_1001.utrace` (`1,135 MB`), `std24_tierB_1001_summary.json`, `std24_tierB_1001_frames.csv`

---

## 2. Gate 2 Baseline Matrix (Seed `1001` @ `1920x1080`)

| Metric | Gate 2 Ceiling | `QuarterQuell48` Tier A (`SoftwareLumen`) | `QuarterQuell48` Tier B (`NonRT`) | `Standard24` Tier A (`SoftwareLumen`) | `Standard24` Tier B (`NonRT`) |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Sampled Frames (BB / FS)** | — | `1,844` (`699` / `1,145`) | `2,066` (`838` / `1,228`) | `1,738` (`698` / `1,040`) | `2,350` (`946` / `1,404`) |
| **Avg Frame Time / FPS** | `<= 16.6 ms` (`>= 60 FPS`) | **PASS** `16.28 ms` (`61.4 FPS`) | **PASS** `12.11 ms` (`82.6 FPS`) | **PASS** `14.40 ms` (`69.5 FPS`) | **PASS** `10.65 ms` (`93.9 FPS`) |
| **Bloodbath Avg / 1% Low** | `<= 16.6 ms` / `>= 45 FPS` | `17.18 ms` / `19.0 FPS` | `11.94 ms` / `24.6 FPS` | `14.34 ms` / `29.4 FPS` | `10.58 ms` / `36.9 FPS` |
| **Firestorm Avg / 1% Low** | `<= 16.6 ms` / `>= 45 FPS` | `15.73 ms` / `27.8 FPS` | `12.23 ms` / `31.6 FPS` | `14.43 ms` / `36.8 FPS` | `10.69 ms` / **`46.6 FPS`** |
| **Overall P99 / 1% Low FPS** | `<= 22.2 ms` (`>= 45 FPS`) | **FAIL** `47.81 ms` (`20.9 FPS`) | **FAIL** `36.85 ms` (`27.1 FPS`) | **FAIL** `32.09 ms` (`31.2 FPS`) | **FAIL** `25.93 ms` (`38.6 FPS`) |
| **Max Frame Time** | `<= 33.0 ms` | **FAIL** `58.79 ms` | **FAIL** `57.70 ms` | **FAIL** `38.86 ms` | **PASS** `31.27 ms` |
| **Post-Load Hitches (`> 33 ms`)** | `0` | **FAIL** `67` | **FAIL** `47` | **FAIL** `14` | **PASS** `0` |
| **GameThread (Avg / Max)** | `<= 16.6 ms` | `11.96 ms` / `70.47 ms` | `10.12 ms` / `51.34 ms` | `7.75 ms` / `32.18 ms` | `7.51 ms` / `34.87 ms` |
| **RenderThread (Avg / Max)** | `<= 16.6 ms` | `15.03 ms` / `26.63 ms` | `10.79 ms` / `23.69 ms` | `14.12 ms` / `22.40 ms` | `10.27 ms` / `21.80 ms` |
| **RHIThread (Avg / Max)** | `<= 16.6 ms` | `4.54 ms` / `8.14 ms` | `3.94 ms` / `7.38 ms` | `4.30 ms` / `7.09 ms` | `3.53 ms` / `6.83 ms` |
| **GPU Frame Time (Avg / Max)** | `<= 16.6 ms` | `13.64 ms` / `16.88 ms` | `9.23 ms` / `11.63 ms` | `13.32 ms` / `16.70 ms` | `9.10 ms` / `11.25 ms` |
| **Draw Calls (Avg / Peak)** | `<= 2,500` | **PASS** `1,056` / `1,220` | **PASS** `1,220` / `1,382` | **PASS** `724` / `812` | **PASS** `873` / `984` |
| **Hardware Peak VRAM (`nvidia-smi`)** | `<= 7,168 MB` (`7.0 GB`) | **PASS** `2,501 MB` (`2.44 GB`) | **PASS** `1,421 MB` (`1.39 GB`) | **PASS** `2,551 MB` (`2.49 GB`) | **PASS** `1,425 MB` (`1.39 GB`) |
| **UE Texture Pool VRAM (Peak)** | `<= 2,500 MB` | **PASS** `1,297.9 MB` | **PASS** `304.2 MB` | **PASS** `1,297.9 MB` | **PASS** `304.2 MB` |
| **AI Tiers (Peak T0 / T1 / T2)** | `<= 8` / `<= 10` / `<= 30`* | **PASS** `8 / 10 / 30` | **PASS** `8 / 10 / 30` | **PASS** `8 / 10 / 6` | **PASS** `8 / 10 / 6` |
| **AI `UpdateTiers` (Avg / Max)** | — | `0.027 ms` / `0.781 ms` | `0.019 ms` / `0.570 ms` | `0.013 ms` / `0.479 ms` | `0.009 ms` / `0.502 ms` |
| **AI `Tier2Sim` (Avg / Max)** | — | `2.923 ms` / **`22.869 ms`** | `3.254 ms` / **`19.003 ms`** | `0.653 ms` / `3.612 ms` | `0.813 ms` / `9.008 ms` |
| **Audio Peak Voices / T2 Muted** | `<= 32` / `0` T2 played | **PASS** `16` / `0` | **PASS** `16` / `0` | **PASS** `16` / `0` | **PASS** `17` / `0` |
| **Biome HISM Buckets / Instances** | `<= 350` buckets | **PASS** `16` / `21,053` | **PASS** `16` / `21,053` | **PASS** `15` / `20,089` | **PASS** `15` / `20,089` |

> *Note: In `-AutoSpectateBloodbath`, Tribute 0 is converted to an AI bot so all 48 (or 24) tributes participate in the opening rush (`8` Tier-0 + `10` Tier-1 + `30` Tier-2 = `48` AI bots). In interactive play with 1 human player + 47 AI bots, the exact split is `8 / 10 / 29` (verified by `Cornucopia.M5.PerfProfilerAndCaptureContract`).*

---

## 3. Measured Bottlenecks & Unreal Insights Hotspots (Targets for `[M5.02]`)

Average FPS (`61.4–93.9 FPS`), Draw Calls (`812–1,382 <= 2,500`), Hardware VRAM (`1.39–2.49 GB <= 7.0 GB`), AI tier caps (`8/10/29–30`), and Audio voice caps (`16–17 <= 32`) **already pass Gate 2 with wide headroom** on the GTX 1070 Ti.

The **only failing Gate 2 metrics** are **`1%` low FPS (`20.9–38.6 FPS < 45 FPS`)** and **post-load hitches `> 33 ms` (`14–67` hitches)**, both caused by **periodic GameThread CPU spikes** clearly isolated in Unreal Insights:

### P0 — Lockstep `0.25 s` `AbilitySystemComponent` Periodic Vitals Hitch (Primary Cause of `> 33 ms` Hitches)
- **Measured Signal:** Hitch inter-arrival deltas in both `qq48_tierA_1001_frames.csv` and `qq48_tierB_1001_frames.csv` are strictly periodic at **`0.25 s`** (`[0.25, 0.25, 0.24, 0.26, 0.25, ...]`).
- **Unreal Insights Timer:** `AbilitySystemComponent` — **`4,507` calls**, **`2.935 s` inclusive**, **`38.41 ms` max** (Tier A) / **`38.06 ms` max** (Tier B).
- **Root Cause:** All 48 tributes spawn in one frame and start their `0.25 s` periodic `GE_VitalsDecay` (`UMMC_VitalsDecay` + `UExecCalc_VitalsAttrition`) in lockstep, causing all 48 ASCs to execute periodic gameplay effects on the exact same frame every `0.25 s`.
- **`[M5.02]` Action:** Stagger periodic vitals decay start times deterministically by `TributeId` (or replace per-tribute `0.25 s` GAS periodic GE firing on AI bots with a time-sliced `0.50 s` / `1.0 s` batch update) while preserving deterministic attrition math.

### P0 — `0.50 s` Burst `UAISignificanceSubsystem::StepTier2OffscreenSimulation` Spike
- **Measured Signal:** `Cornucopia_AISignificance_UpdateTiers` / `StepTier2OffscreenSimulation` spikes to **`22.87 ms`** (Tier A) and **`19.00 ms`** (Tier B) every `0.50 s` (`AvgAITier2SimMs = 2.92–3.25 ms`).
- **Root Cause:** All `29–30` Tier-2 offscreen bots evaluate waypoint graph movement, pairwise encounter checks, GAS `ApplyCombatDamageViaGAS`, and aftermath loot spawning in a single synchronous burst every `0.50 s`.
- **`[M5.02]` Action:** Time-slice Tier-2 offscreen bots across frames (e.g., `5–6` bots per tick with scaled `DeltaTime`) and cap/defer aftermath loot actor spawns to `<= 1` per frame so peak `Tier2SimMs` stays `< 1.0 ms`.

### P1 — Unnecessary AI Component Ticks (`CameraBoom` & `TributeTokenCharmDynamicMesh`)
- **Unreal Insights Timers:**
  - `CameraBoom` (`USpringArmComponent`): **`136,899` ticks / `1.234 s`** (Tier A) and **`194,002` ticks / `1.464 s`** (Tier B). Every AI bot (including Tier-2 offscreen bots) runs spring-arm collision probe sweeps every frame despite having no camera.
  - `TributeTokenCharmDynamicMesh`: **`115,149` ticks / `0.105 s`**.
- **`[M5.02]` Action:** Disable `CameraBoom`, `FollowCamera`, and static `TributeTokenCharmDynamicMesh` ticks on all AI tributes (`SetComponentTickEnabled(false)` + disable `bDoCollisionTest` on AI `CameraBoom`).

### P1 — Tier-0/1 CMC, Skeletal Animation & AI Controller Overhead
- **Unreal Insights Timers (`qq48_tierB_1001` / `qq48_tierA_1001`):**
  - `UCharacterMovementComponent_TickComponent`: `2.546 s` (Tier A) / `2.795 s` (Tier B) across `28k–38k` ticks.
  - `USkeletalMeshComponent_CompleteParallelAnimationEvaluation` + `TributeAnimInstance` + `USkeletalMeshComponent_TickAnimation`: `~1.55–1.61 s` combined (`33k–45k` calls, `TributeAnimInstance` max `38.47 ms`).
  - `BTService_TributeTacticalEval` (`0.720–0.761 s`) + `TributeAIController` (`0.572 s`).
- **`[M5.02]` Action:** Configure `VisibilityBasedAnimTickOption = OnlyTickPoseWhenRendered` and explicit URO frame-skip tables on Tier-1 bots (`AnimLOD1`), widen `BTService_TributeTacticalEval` interval for Tier-1 bots, and verify Tier-2 bots disable CMC/Mesh/Controller/NavInvoker/Overlap ticks cleanly.

### P2 — GPU & RenderThread Tuning (`DefaultScalability.ini` & Render Tier Presets)
- **Tier A (`Tier_A_SoftwareLumen`) GPU Breakdown (`13.64 ms` GPU / `15.03 ms` RT avg):**
  - `LumenScreenProbeGather`: `3.30 ms` avg (`6.54 ms` max)
  - `TemporalSuperResolution` (TSR `75%` -> `1080p`): `2.93 ms` avg (`5.90 ms` max)
  - `ShadowDepths` + `ShadowProjectionOnOpaque` + `RenderVirtualShadowMaps`: `2.55 ms` avg
  - `LumenReflections` (`0.59 ms` avg) + `UpdateRadianceCaches` (`0.56 ms` avg)
- **Tier B (`Tier_B_NonRT`) GPU Breakdown (`9.23 ms` GPU / `10.79 ms` RT avg):**
  - `TemporalSuperResolution` (TSR `72%` -> `1080p`): `2.75 ms` avg (`6.47 ms` max)
  - `ShadowDepths` (CSM): `0.82 ms` avg (`1.85 ms` max)
  - `ShadowProjectionOnOpaque`: `0.24 ms` avg
  - `DistanceFieldShadows` / `BeginRayTracedDistanceFieldShadow`: `0.16 ms` avg (`0.458 s` total — active unnecessarily in Tier B).
- **`[M5.02]` Action:** Set `r.DistanceFieldShadowing=0` in `Tier_B_NonRT` and tune `DefaultScalability.ini` (`Lumen.ScreenProbeGather.DownsampleFactor`, VSM physical page budget, and `AArenaTerrainChunk` / HISM shadow-cast cull distances) so Tier A Bloodbath average drops from `17.18 ms` to `<= 14.5 ms` with `1%` low `>= 50 FPS`.
