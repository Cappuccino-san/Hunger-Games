# UE 5.9.0 Phase B Report (`feat/ue59-phaseB`)

- **Date:** 2026-12-18
- **Base Commit / Branch:** `d6f3101` (`feat/ue59-upgrade`, Phase A parity) -> `feat/ue59-phaseB`
- **Backup Stash:** `stash@{0}` (`wip-phase6-d01-d04`) remains intact in `git stash list` until you choose to drop it.
- **Engine / Toolchain:** Unreal Engine `5.9.0` (`CL-61469031`) at `D:\SN850X\UE_5.9`, `clang-format` checked across `112` C++ files.
- **Status:** **PASS — Editor Build, Headless Suite & CI Hygiene Complete** (packaged cooks, fresh PSO cache collection, and `Tier_B_NonRT` 1080p DX12 benchmark deferred for manual run).

---

## 1. Completed Tracks

### Track 1 — `Tier_B_NonRT` Modernization (SSGI -> Lumen Irradiance Volume + CSM Reuse)
- **`Source/Cornucopia/Private/Core/CornucopiaGameMode.cpp`:**
  - Replaced deprecated SSGI (`r.DynamicGlobalIlluminationMethod=2`, `r.SSGI.HalfRes`, `r.SSGI.Quality`) with UE 5.9 Lumen Irradiance Volume (`r.DynamicGlobalIlluminationMethod=1`, `r.Lumen.FinalGatherMethod=0`, `r.Lumen.TraceMeshSDFs.Allow=0`, `r.LumenScene.SurfaceCache.AtlasSize=2048`, `CardTexelDensityScale=50`, `CardMinResolution=2`, `CardMaxResolution=256`, `CardClipSphereCulling.Radius=2500`, `DirectLighting.MaxLightsPerTile=4`, `DirectLighting.UpdateFactor=128`, `Radiosity.UpdateFactor=128`, `Radiosity.ProbeSpacing=4`, `Radiosity.HemisphereProbeResolution=3`, `ShortRangeAO.DownsampleFactor=1`, `SliceCount=1`, `BentNormal=0`, `TranslucencyVolume.GridPixelSize=128`, `ShareRadianceCacheWithOpaque=1`, `SpatialFilter=0`), SSR (`r.ReflectionMethod=2`, `r.Lumen.Reflections.Allow=0`), and CSM depth reuse (`r.Shadow.CSMShadowDepthReuse=1`, `.Interval=2`, `.FarInterval=4`).
  - Updated `Tier_A_SoftwareLumen` to explicitly reset `r.Lumen.FinalGatherMethod=1`, `r.Lumen.Reflections.Allow=1`, `SurfaceCache.AtlasSize=3584`, `CardTexelDensityScale=100`, `CardMinResolution=4`, `CardMaxResolution=512`, `CardClipSphereCulling.Radius=0`, `DirectLighting.UpdateFactor=64`, `TranslucencyVolume.GridPixelSize=64`, `ShareRadianceCacheWithOpaque=0`, `SpatialFilter=1`, and `r.Shadow.CSMShadowDepthReuse=0`.
- **`Source/Cornucopia/Private/Tests/CornucopiaM4VisualTests.cpp`:** updated RenderTier assertions for `r.DynamicGlobalIlluminationMethod=1`, `r.Lumen.FinalGatherMethod` (`0` / `1`), and `r.Shadow.CSMShadowDepthReuse=1`.

### Track 2 — Startup Log Cleanup & Memory Tracking
- **`Config/DefaultEngine.ini`:** changed `r.PSOPrecache.GlobalShaders=1` -> `r.PSOPrecache.GlobalShaders=0` (probe dropped the `24` startup DX12 `80070057` / compute pipeline errors to `0` while keeping `r.PSOPrecaching=1` and `r.PSOPrecache.Components=1`).
- **`Source/Cornucopia/Private/Character/TributeCharacter.cpp`:** `DestroyDistrictJerseyPlates()` now renames dying `DistrictJerseyBackMesh` / `DistrictJerseyFrontMesh` components via `MakeUniqueObjectName` (`REN_DontCreateRedirectors | REN_NonTransactional`) before `DestroyComponent()` to avoid same-name `UObject` overwrite cleanup hitches. Headless suite log reported `0` overwrite warnings.
- **Deferred:** profile the `+1.13–1.31 GiB` non-texture VRAM growth observed in Phase A (`3,632 MB` Tier A / `2,732 MB` Tier B on GTX 1070 Ti driver `582.78`) using UE 5.9 Memory Insights.

### Track 3 — Restored `wip-phase6-d01-d04` onto UE 5.9.0
- Applied `stash@{0}` (`wip-phase6-d01-d04`), removed the stray untracked `Microsoft/` directory, and resolved the single conflict in `CornucopiaM4VisualTests.cpp` (kept stashed Phase 6 jersey bounds: `MaxAllowedBackY = -10.0`, `MinAllowedFrontY = 10.8` on `/Tributes/SKM_Tribute_*`).
- Restored `48` updated tribute meshes, `16` D01–D04 `*_AI3D.uasset` meshes, `SK_WPN_RecurveBow` (+ skeleton), `ABP_TributeCharacter`, `AO_TributeAimOffset`, `IK_Tribute_Target`, `Content/Data/*.json`, `WeaponGripManifest.*`, `WireTributeAnimBlueprintCommandlet.*`, Blender/editor Python scripts, `Data/Tables/DT_Items.csv`, and `Cornucopia.Build.cs` editor-only modules (`UnrealEd`, `BlueprintGraph`, `AnimGraph`, `AnimGraphRuntime` guarded by `Target.bBuildEditor`).
- **Deferred:** `Scripts/ue_editor/import_blender_tributes.py` still uses legacy `FbxImportUI`; UE 5.9's quad-retention option (`bool bRetainPolygons = false`) resides in Interchange (`InterchangeGenericAssetsPipelineSharedSettings.h:112`) and was left unmigrated to avoid breaking existing imports blindly.

### Track 4 — Editor-Only Unreal MCP & Repo Prep
- **`Cornucopia.uproject`:** enabled `ModelContextProtocol`, `ToolsetRegistry`, and `AllToolsets`, all scoped to `"TargetAllowList": ["Editor"]` so Game/Shipping cooks exclude them.
- **Verified UE 5.9 MCP setup (`ModelContextProtocolSettings.h/.cpp`):**
  - Settings path: `Editor Preferences -> AgenticWorkflows -> Model Context Protocol` (`EditorPerProjectUserSettings`).
  - Defaults: `bAutoStartServer = false` (override with `-ModelContextProtocolStartServer`; commandlets skip auto-start unless passed explicitly), port from `UE::ModelContextProtocol::DefaultServerPort` (doc comment example: `8000`, override with `-ModelContextProtocolPort=N`), URL path from `UE::ModelContextProtocol::DefaultServerUrlPath` (example: `/mcp`), `bEnableToolSearch` controls on-demand vs. eager tool registration, and loopback origins (`localhost`, `127.0.0.1`, `[::1]`) are allowed by default.
  - Generate client config inside Editor console: `ModelContextProtocol.GenerateClientConfig <ClaudeCode|Cursor|VSCode|Gemini|Codex|All>`.
- **`README.md`:** updated UE `5.6.1` -> `5.9.0`, `UE_5.6` -> `UE_5.9`, and `UE 5.6` -> `UE 5.9`. `.github/workflows/ci.yml` already had `0` `5.6` references.

---

## 2. Verification Gates

| Check | Result |
| :--- | :--- |
| `validate_schemas.py --tables-dir Data/Tables --check-manifest Content/External/MANIFEST.json` | **PASS** (`ExitCode=0`) |
| `CornucopiaEditor Win64 Development` (`Build.bat`) | **PASS** (`ExitCode=0`, `216.22 s`, `1` benign engine-side `Fab` plugin warning) |
| Headless `-NullRHI` `Cornucopia.*` Automation Suite | **PASS** (`44/44` passed, `0` failed, `0` `DistrictJersey` overwrite warnings) |
| `clang-format --dry-run --Werror` (`Source/Cornucopia`, `112` files) | **PASS** (`ExitCode=0`; `29` whitespace/wrap edits applied post-build) |
| Git LFS check (`git check-attr filter`, `98` binary files) | **PASS** (`0` non-LFS assets) |
| Leftover `5.6` text scan (`README.md`, `Scripts/ue_editor`, `Scripts/blender`, `Source/Cornucopia`) | **PASS** (`0` hits) |
| `Content/External` violations / forbidden artifacts | **PASS** (`0` / `0`) |

---

## 3. Manual Follow-Ups (Not Re-Run in Headless Phase B)

1. **Packaged builds & PSO cache:** Re-package `Win64_Development` / `Win64_Shipping` and re-collect `Cornucopia_PCD3D_SM6.spc` after Phase B asset/shader changes (including `GlobalShaders=0` verification in a packaged log).
2. **1080p DX12 benchmark:** Re-run `Scripts/run_perf_profile.ps1` to measure the new `Tier_B_NonRT` Lumen Irradiance Volume + `CSMShadowDepthReuse` preset (and optionally test `r.Shadow.Virtual.ProjectionMethodDirectional=1` SPCSS on Tier A).
3. **Visual spot-check in Unreal Editor:** Inspect the restored D01–D04 AI-3D meshes/materials (`MI_Tribute_*`), `SK_WPN_RecurveBow`, `TutorialTPP_Skeleton` bone sync, full-match `DistrictJersey` spawn logs, and the pink horizon tint observed earlier on `L_ArenaRuntime`.
4. **Memory profiling:** Inspect the non-texture VRAM delta with UE 5.9 Memory Insights.
5. **Cleanup after review:** Once `feat/ue59-phaseB` is verified and merged into `main`, remove `stash@{0}` (`git stash drop 'stash@{0}'`) if no longer needed.