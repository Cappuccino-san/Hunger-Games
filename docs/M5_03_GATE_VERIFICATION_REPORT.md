# `[M5.03]` Milestone 5 Gate Verification Report — Standalone Performance, 10-Seed Telemetry & Determinism Audit

**Baseline Commit:** `6eda715` (`[M5.02]` 48-tribute P0–P2 performance optimizations)  
**Target Engine:** Unreal Engine 5.6.1 (`Win64`, DX12 `PCD3D_SM6`, C++20)  
**Verdict:** **PASS — Milestone 5 Complete** (all Gate 1, Gate 2, Gate 3, headless automation, and repository hygiene checks passed with `0` failures).

---

## 1. Gate 2 — Standalone Unreal Insights Performance Audit (`1920×1080`)

Captured on NVIDIA GeForce GTX 1070 Ti (`8,060 MB` dedicated VRAM, 14-core / 20-thread CPU, Windows 11) via `Scripts/run_perf_profile.ps1 -Mode Both -RenderTier Both -Seed 1001 -UseEditorGame` (`4 s` warmup + `30 s` bloodbath & `GM_Firestorm` at `16 s`, Unreal Insights `.utrace` headless timer export + `nvidia-smi` `500 ms` hardware VRAM polling). No C++ runtime changes were required post-`[M5.02]`.

**Result: `28/28` Gate 2 checks PASS (`7/7` per cell across all 4 cells) — `0` post-load hitches `> 33 ms` across `13,530` sampled frames.**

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
| **GPU Frame Time (Avg / Max)** | `<= 14.5 ms` avg | **PASS** `10.02 ms` / `15.40 ms` | **PASS** `7.11 ms` / `10.97 ms` | **PASS** `9.81 ms` / `14.32 ms` | **PASS** `6.96 ms` / `9.55 ms` |
| **Draw Calls (Avg / Peak)** | `<= 2,500` | **PASS** `1,090` / `1,235` | **PASS** `1,189` / `1,342` | **PASS** `732` / `855` | **PASS** `838` / `953` |
| **Hardware Peak VRAM (`nvidia-smi`)** | `<= 7,168 MB` (`7.0 GB`) | **PASS** `2,291 MB` (`2.24 GB`) | **PASS** `1,580 MB` (`1.54 GB`) | **PASS** `2,290 MB` (`2.24 GB`) | **PASS** `1,562 MB` (`1.53 GB`) |
| **UE Texture Pool VRAM (Peak)** | `<= 2,500 MB` | **PASS** `1,072.2 MB` | **PASS** `345.7 MB` | **PASS** `1,072.2 MB` | **PASS** `345.7 MB` |
| **AI Tiers (Peak T0 / T1 / T2)** | `<= 8` / `<= 10` / `<= 30` | **PASS** `8 / 10 / 30` | **PASS** `8 / 10 / 30` | **PASS** `8 / 10 / 6` | **PASS** `8 / 10 / 6` |
| **Audio Peak Voices / T2 Muted** | `<= 32` / `0` T2 played | **PASS** `15` / `0` | **PASS** `17` / `0` | **PASS** `18` / `0` | **PASS** `18` / `0` |
| **Biome HISM Buckets / Instances** | `<= 350` buckets | **PASS** `16` / `21,053` | **PASS** `16` / `21,053` | **PASS** `15` / `20,089` | **PASS** `15` / `20,089` |

Full before/after `[M5.01]` → `[M5.02]` timer deltas are archived in [docs/M5_02_OPTIMIZATION_REPORT.md](M5_02_OPTIMIZATION_REPORT.md).

---

## 2. Full 10-Seed Uniqueness & Dual-Mode Soak Telemetry Audit (`-NullRHI`)

Executed fresh after `[M5.02]` across **21 headless full-match runs** (`Standard24` Seeds `1001–1010` + duplicate Seed `1001`, plus `-DualModeSoak` across `Standard24` Seeds `2001–2005` and `QuarterQuell48` Seeds `3001–3005`):

```powershell
pwsh -File Scripts/run_soak_test.ps1 -Seeds 1001,1002,1003,1004,1005,1006,1007,1008,1009,1010 -Mode Standard24 -DeterminismVerifySeed 1001
pwsh -File Scripts/run_soak_test.ps1 -DualModeSoak
python Scripts/validate_schemas.py --tables-dir Data/Tables --check-manifest Content/External/MANIFEST.json --telemetry-dir Saved/Telemetry --soak-gate --require-uniqueness 10 --verify-determinism-seed 1001
```

### Aggregate Soak Gate Summary

| Check | Requirement | Observed Result | Status |
| :--- | :--- | :--- | :--- |
| **Crashes / Asserts (`-NullRHI`)** | `0` | `0` across all `21/21` runs | **PASS** |
| **Unnavigable Spawns** | `0` | `0` across all `20/20` primary matches | **PASS** |
| **Stuck NavMesh Agents** | `0` | `0` across all `20/20` primary matches | **PASS** |
| **Match Termination** | `100%` `<= 1080.0 s` | `20/20` (`214.5 s` – `694.8 s`) | **PASS** |
| **Arena Generation Time** | `< 5.0 s` | `0.66 s` – `0.75 s` | **PASS** |
| **Max Loot Ground Gap** | `<= 5.0 cm` | `0.00 cm` – `2.00 cm` | **PASS** |
| **Unique `ArenaLayoutHash`** | `>= 10` | `20/20` (`100%` unique) | **PASS** |
| **Distinct Cornucopia Archetypes** | `>= 3` | `5/5` (`CORN_ClassicHorn`, `CORN_MonolithicRing`, `CORN_RuinedAmphitheater`, `CORN_SplitBridgeClearing`, `CORN_SunkenVault`) | **PASS** |
| **Gamemaker Trigger Rate** | `>= 20%` | `20/20` (`100.0%`, `44` total events) | **PASS** |
| **Early `< 300 s` Autonomous Firestorms** | `0` | `0` (`6` Firestorms, earliest at `300.01 s`) | **PASS** |
| **Token Win-Rate Balance** | No statistically significant `> 1.5x` skew | `0` violations across `600` token appearances / `20` wins (exact one-sided binomial `p >= 0.165` vs `alpha = 0.01`) | **PASS** |

*Validator Hardening:* Updated `Scripts/validate_schemas.py` to replace the inverted `min_significant_wins` heuristic (`4 if total_wins < 20 else 3`) with an exact one-sided binomial tail test (`alpha = 0.01`) and added an explicit `< 300.0 s` autonomous `GM_Firestorm` telemetry check.

### Per-Seed Telemetry Table (`20` Primary Matches)

| Mode | Seed | Archetype | Duration (s) | Elims | Podiums | Loot | Max Gap (cm) | Gen (s) | Unnav / Stuck | GM Events | Winner Token | `ArenaLayoutHash` (12-char) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `Standard24` | `1001` | `CORN_RuinedAmphitheater` | `362.5` | `23` | `24` | `42` | `0.00` | `0.68` | `0 / 0` | `2` | `TOK_DriedHerbSachet` | `32e8a0b38f40` |
| `Standard24` | `1002` | `CORN_ClassicHorn` | `238.8` | `23` | `24` | `42` | `2.00` | `0.66` | `0 / 0` | `1` | `TOK_MockingjayPin` | `448a5a9af44c` |
| `Standard24` | `1003` | `CORN_RuinedAmphitheater` | `362.8` | `23` | `24` | `42` | `2.00` | `0.66` | `0 / 0` | `2` | `TOK_IronRing` | `135b2015af17` |
| `Standard24` | `1004` | `CORN_RuinedAmphitheater` | `255.9` | `23` | `24` | `42` | `2.00` | `0.68` | `0 / 0` | `1` | `TOK_RiverStone` | `042bb123f192` |
| `Standard24` | `1005` | `CORN_MonolithicRing` | `393.6` | `23` | `24` | `42` | `2.00` | `0.67` | `0 / 0` | `2` | `TOK_PineNeedleBrooch` | `39b2041a193e` |
| `Standard24` | `1006` | `CORN_ClassicHorn` | `538.5` | `23` | `24` | `42` | `2.00` | `0.68` | `0 / 0` | `3` | `TOK_WovenCord` | `98591bf88483` |
| `Standard24` | `1007` | `CORN_SunkenVault` | `374.9` | `23` | `24` | `42` | `2.00` | `0.66` | `0 / 0` | `2` | `TOK_PineNeedleBrooch` | `1ab7d65750dc` |
| `Standard24` | `1008` | `CORN_MonolithicRing` | `312.3` | `23` | `24` | `42` | `0.00` | `0.66` | `0 / 0` | `1` | `TOK_WovenCord` | `e29892a61efa` |
| `Standard24` | `1009` | `CORN_RuinedAmphitheater` | `397.6` | `23` | `24` | `42` | `2.00` | `0.67` | `0 / 0` | `2` | `TOK_DriedHerbSachet` | `e498ae1ad5b2` |
| `Standard24` | `1010` | `CORN_RuinedAmphitheater` | `689.8` | `23` | `24` | `42` | `2.00` | `0.67` | `0 / 0` | `4` | `TOK_SilverLocket` | `57dcb350466e` |
| `Standard24` | `2001` | `CORN_SunkenVault` | `214.5` | `23` | `24` | `42` | `2.00` | `0.66` | `0 / 0` | `1` | `TOK_SilverLocket` | `039c823ddf59` |
| `Standard24` | `2002` | `CORN_SplitBridgeClearing` | `599.4` | `23` | `24` | `42` | `2.00` | `0.68` | `0 / 0` | `3` | `TOK_DriedHerbSachet` | `fec9808ad592` |
| `Standard24` | `2003` | `CORN_RuinedAmphitheater` | `694.8` | `23` | `24` | `42` | `2.00` | `0.67` | `0 / 0` | `4` | `TOK_RiverStone` | `124ef4153935` |
| `Standard24` | `2004` | `CORN_ClassicHorn` | `236.9` | `23` | `24` | `42` | `2.00` | `0.68` | `0 / 0` | `1` | `TOK_PineNeedleBrooch` | `6ede8129029b` |
| `Standard24` | `2005` | `CORN_SunkenVault` | `257.2` | `23` | `24` | `42` | `2.00` | `0.67` | `0 / 0` | `1` | `TOK_MockingjayPin` | `171e6f2a1c09` |
| `QuarterQuell48` | `3001` | `CORN_MonolithicRing` | `457.4` | `47` | `48` | `76` | `2.00` | `0.75` | `0 / 0` | `3` | `TOK_WovenCord` | `b38363508c1c` |
| `QuarterQuell48` | `3002` | `CORN_ClassicHorn` | `313.9` | `47` | `48` | `76` | `2.00` | `0.75` | `0 / 0` | `2` | `TOK_PineNeedleBrooch` | `0edc22a46e83` |
| `QuarterQuell48` | `3003` | `CORN_SplitBridgeClearing` | `451.9` | `47` | `48` | `76` | `2.00` | `0.73` | `0 / 0` | `3` | `TOK_RiverStone` | `14270d5bee95` |
| `QuarterQuell48` | `3004` | `CORN_ClassicHorn` | `444.2` | `47` | `48` | `76` | `2.00` | `0.75` | `0 / 0` | `3` | `TOK_RiverStone` | `2f9ae0066bdf` |
| `QuarterQuell48` | `3005` | `CORN_MonolithicRing` | `436.4` | `47` | `48` | `76` | `2.00` | `0.74` | `0 / 0` | `3` | `TOK_WovenCord` | `ab0cbe9a764e` |

---

## 3. Seed `1001` Bit-Identical Determinism Verification (Run A vs. Run B)

| Field | Seed `1001` Run A (`match_Standard24_1001.json`) | Seed `1001` Run B (`match_Standard24_1001_determinism_check.json`) | Match |
| :--- | :--- | :--- | :--- |
| `ArenaLayoutHash` | `32e8a0b38f40ad3b6655752837c72111f51207dc208ffd24afc9769194917136` | `32e8a0b38f40ad3b6655752837c72111f51207dc208ffd24afc9769194917136` | **IDENTICAL** |
| `HeightfieldCRC32` | `2946f894` | `2946f894` | **IDENTICAL** |
| `CornucopiaArchetype` | `CORN_RuinedAmphitheater` | `CORN_RuinedAmphitheater` | **IDENTICAL** |
| `LootManifestHash` | `5bf07cc5f0cea7187a98a56fc583a429b93757a969c95a821e6ae3da050843c5` | `5bf07cc5f0cea7187a98a56fc583a429b93757a969c95a821e6ae3da050843c5` | **IDENTICAL** |
| `SpawnedLootCount` / `DroppedLootSlots` | `42` / `0` | `42` / `0` | **IDENTICAL** |
| `PlacedPodiumCount` / `MaxLootGroundGapCm` | `24` / `0.00 cm` | `24` / `0.00 cm` | **IDENTICAL** |
| `EquippedTokens` (`24` entries, SHA-256[:16]) | `ebc9ad2809d6c7ca` | `ebc9ad2809d6c7ca` | **IDENTICAL** |
| `Eliminations` (`23` entries, SHA-256[:16]) | `f9e82ec753930fdc` | `f9e82ec753930fdc` | **IDENTICAL** |

---

## 4. Automation Suite & Repository Hygiene

- **Headless `-NullRHI` Automation Suite (`UnrealEditor-Cmd.exe`):** **`29/29` tests PASSED (`0` failures, `0` not run, `5.51 s` total)** across `Cornucopia.M2.*` (`6/6`), `Cornucopia.M3.*` (`17/17`), `Cornucopia.M4.*` (`5/5`), and `Cornucopia.M5.*` (`1/1`).
- **C++ Formatting (`clang-format --dry-run --Werror`):** **PASS (`0` violations)** across all `.h`/`.cpp` files under `Source/Cornucopia/`.
- **Configuration & `.gitignore` Cleanliness:** `Config/DefaultEngine.ini` cleanly defines both `[Tier_A_SoftwareLumen]` and `[Tier_B_NonRT]` presets with `MaxChannels=32` and `r.PSOPrecaching=1`; `.gitignore` excludes `Saved/`; `git ls-files "*.utrace" "*.ucache"` confirmed **`0` raw trace binaries tracked in Git**.
