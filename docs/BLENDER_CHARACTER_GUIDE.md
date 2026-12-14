# Blender Character Authoring & Drop-In Guide (UE 5.6)

Sculpt custom Male & Female Hunger Games tribute characters in Blender and drop them directly into **Project Cornucopia** with zero manual retargeting. Every imported character shares `/Game/Cornucopia/Character/TutorialTPP_Skeleton` and `/Game/Cornucopia/Character/TutorialTPP_PhysicsAsset`, so existing locomotion/combat animations (`UTributeAnimInstance`), hand weapon sockets (`hand_r`, `hand_l`), sculpted 3D tribute tokens, District `01`–`12` back/front jerseys (`spine_03`), and Chaos death ragdolls work automatically.

---

## 1. Export the Exact UE 5.6 Rig & Scale Template

Generate the untracked local FBX template from `/Game/Cornucopia/Character/TutorialTPP` (already gitignored under `Tools/`):

```powershell
& "D:\SN850X\UE_5.6\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" `
  "$PWD\Cornucopia.uproject" `
  "-ExecutePythonScript=$PWD\Scripts\ue_editor\export_blender_template.py" `
  -RenderOffscreen -unattended -nop4 -nosplash
```

This writes:
- `Tools/BlenderTemplate/TutorialTPP_RigTemplate.fbx` — Exact `TutorialTPP` skeletal mesh, 68-bone `TutorialTPP_Skeleton`, skin weights, and bind pose (`~192.1 cm` total height).
- `Tools/BlenderTemplate/Tutorial_Idle_RefPose.fbx` — `Tutorial_Idle` reference pose animation on the same skeleton for proportion & posture checks.
- `Tools/BlenderTemplate/TutorialTPP_Skeleton_Info.json` — Verified bone list and bounding box metadata.

---

## 2. Blender Scene & FBX Import Settings

Before importing `TutorialTPP_RigTemplate.fbx` into Blender (3.6+ / 4.x):

1. **Scene Units (Exact 1.0 cm UE Metric Scale):**
   - `Scene Properties -> Units -> Unit System`: **Metric**
   - `Unit Scale`: **0.01**
   - `Length`: **Centimeters**
   - Viewport Clip End: set to `10000 cm` (or `100 m`) so the character does not clip.
2. **Import FBX (`File -> Import -> FBX (.fbx)`):**
   - Select `Tools/BlenderTemplate/TutorialTPP_RigTemplate.fbx`.
   - `Transform -> Scale`: **1.00**
   - `Transform -> Apply Transform`: **Unchecked**
   - `Armature -> Ignore Leaf Bones`: **Checked** (recommended)
   - `Armature -> Automatic Bone Orientation`: **Checked** (visual display only; bone hierarchy & names stay exact)
   - Confirm the imported character height is ~`192 cm` (`1.92 m`) standing on `Z = 0`.

---

## 3. Armature & Bone Name Requirements

- Keep the root armature object named **`TutorialTPP_Skeleton`** (or parented cleanly to `Root` — do **not** rename or delete bones).
- All **68 bone names** must match `TutorialTPP_Skeleton` verbatim. Key structural & attachment bones used by gameplay:
  - **Root / Torso:** `Root`, `pelvis`, `spine_01`, `spine_02`, `spine_03`, `neck_01`, `head`
    - *Note:* `spine_03` mounts the Back & Front **District Jersey (`01`–`12`)** plates and chest lapel tokens. Keep upper-torso thickness close to the `TutorialTPP` reference silhouette so jerseys sit cleanly outside the shirt without z-fighting.
  - **Arms / Weapons / Wrist Tokens:** `clavicle_l/r`, `upperarm_l/r`, `lowerarm_l/r`, `hand_l/r` (+ `upperarm_twist_01_l/r`, `lowerarm_twist_01_l/r`, and finger chains `thumb/index/middle/ring/pinky_01..03_l/r`).
  - **Legs:** `thigh_l/r`, `calf_l/r`, `foot_l/r`, `ball_l/r` (+ `thigh_twist_01_l/r`, `calf_twist_01_l/r`).
  - **IK Roots:** `ik_foot_root`, `ik_foot_l`, `ik_foot_r`, `ik_hand_root`, `ik_hand_gun`, `ik_hand_l`, `ik_hand_r`.
- Bind your sculpted Male or Female mesh to the template armature (Transfer Weights from the reference `TutorialTPP` mesh, then refine weights around shoulders/hips/elbows) and delete the reference mannequin mesh before exporting.

---

## 4. Required Multi-Slot Material Names

Assign up to **5 named material slots** on your Blender mesh so the importer and `ATributeCharacter` bind cooked PBR materials and apply runtime per-tribute variation automatically:

| Blender Material Slot Name | UE Cooked Material Asset | Runtime Appearance Behavior |
| :--- | :--- | :--- |
| `Mat_Skin` | `/Game/Cornucopia/Character/Mat_Skin` | Deterministic per-tribute natural skin tone variation (never overridden by Ally/Enemy tint). |
| `Mat_Hair` | `/Game/Cornucopia/Character/Mat_Hair` | Deterministic per-tribute hair color variation (never overridden by Ally/Enemy tint). |
| `Mat_Shirt` | `/Game/Cornucopia/Character/Mat_Shirt` | Primary arena jersey/jacket: Neutral District slate for Player, **Green** for Allies, **Red** for Enemies, **Grey** when eliminated. |
| `Mat_PantsBoots` | `/Game/Cornucopia/Character/Mat_PantsBoots` | Dark tactical trousers & combat boots (constant matte charcoal for visual grounding). |
| `Mat_Trim` | `/Game/Cornucopia/Character/Mat_Trim` | District/alliance shoulder piping, zippers, & collar trim (tracks Player District / Ally Green / Enemy Red). |

Any unrecognized material slot falls back safely to `/Game/Cornucopia/Character/M_TributeCharacter`.

---

## 5. Blender FBX Export Settings

Select **both** the Armature and the sculpted Tribute Mesh, then `File -> Export -> FBX (.fbx)`:

- **Include:**
  - `Limit to -> Selected Objects`: **Checked**
  - `Object Types`: **Armature** + **Mesh** (only)
- **Transform:**
  - `Scale`: **1.00**
  - `Apply Scalings`: **All Local** (or **FBX All** when Scene Unit Scale = `0.01`)
  - `Forward`: **-Y Forward** (matches `TutorialTPP` facing)
  - `Up`: **Z Up**
  - `Apply Unit`: **Checked**
  - `Use Space Transform`: **Checked**
- **Geometry:**
  - `Smoothing`: **Face** (prevents UE smoothing-group warnings)
  - `Tangent Space`: **Checked**
  - `Apply Modifiers`: **Checked** (ensure the Armature modifier is left intact by Blender's FBX exporter)
- **Armature:**
  - `Primary Bone Axis`: **Y Axis**, `Secondary Bone Axis`: **X Axis**
  - `Add Leaf Bones`: **Unchecked**
  - `Only Deform Bones`: **Unchecked** (preserve IK root bones!)
- **Bake Animation:** **Unchecked** (mesh + rig only; animations come from `TutorialTPP_Skeleton`).

---

## 6. Drop-In Filenames & Mesh Resolution Priority

Place exported `.fbx` files inside **`Content/External/BlenderCharacters/`** (gitignored for raw FBX sources):

1. **Per-Tribute Overrides (Highest Priority):**
   - `SKM_Tribute_00.fbx` .. `SKM_Tribute_47.fbx`
   - Imported to `/Game/Cornucopia/Character/Tributes/SKM_Tribute_00` .. `SKM_Tribute_47`.
   - Use `SKM_Tribute_00.fbx` to give the Player (`TributeId = 0`) a bespoke hero model!
2. **Gender & Body Variants (Standard Roster):**
   - `SKM_Tribute_Male_A.fbx`
   - `SKM_Tribute_Male_B.fbx`
   - `SKM_Tribute_Female_A.fbx`
   - `SKM_Tribute_Female_B.fbx`
   - Imported to `/Game/Cornucopia/Character/Tributes/SKM_Tribute_{VariantName}`.
   - Deterministic roster balance: `Standard24` assigns `1 Male + 1 Female` per District `01`–`12`; `QuarterQuell48` assigns `2 Males + 2 Females` (one of each of the 4 variants) per District `01`–`12`.
3. **Cooked Fallback (Always Available):**
   - `/Game/Cornucopia/Character/TutorialTPP` (used automatically whenever no custom mesh exists for a tribute).

---

## 7. One-Command Import into UE 5.6

Run the idempotent importer to convert all `.fbx` files in `Content/External/BlenderCharacters/` into cooked-ready `.uasset` skeletal meshes under `/Game/Cornucopia/Character/Tributes/`:

```powershell
& "D:\SN850X\UE_5.6\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" `
  "$PWD\Cornucopia.uproject" `
  "-run=pythonscript" `
  "-script=$PWD\Scripts\ue_editor\import_blender_tributes.py" `
  -unattended -nop4 -nosplash -NullRHI
```

The script automatically:
- Imports each `.fbx` as a `USkeletalMesh` bound to `/Game/Cornucopia/Character/TutorialTPP_Skeleton`.
- Assigns `/Game/Cornucopia/Character/TutorialTPP_PhysicsAsset` for Chaos ragdolls.
- Binds `Mat_Skin`, `Mat_Hair`, `Mat_Shirt`, `Mat_PantsBoots`, and `Mat_Trim` by material slot name.
- Saves every `.uasset` under `/Game/Cornucopia/Character/Tributes/` (already covered by `DirectoriesToAlwaysCook=(Path="/Game/Cornucopia/Character")` in `Config/DefaultGame.ini`).
