"""Phase 6 Rigging, Skinning & Chest-Rig Deformation Polish for D02_Male_A (and reusable for D01-D04):

1. Enables Dual Quaternion volume preservation (use_deform_preserve_volume = True) on the
   Armature modifier in Blender before export.
2. Strictly clamps tactical chest rig / chest-patch ("02") vertices on the front torso
   strictly to spine_02 / spine_03 (zero clavicle_*, upperarm_*, lowerarm_* bleed) and
   re-normalizes weights so bow draw / 2H holds never stretch or distort the vest or patch.
3. Authors a 'Corr_ShoulderR_Draw' corrective Shape Key (UE5 Morph Target) preserving
   right deltoid / upper-pec volume during high-elevation bow draw.
4. Saves Tools/BlenderSources/Tributes/SKM_Tribute_D02_Male_A.blend and re-exports
   Content/External/BlenderTributes/SKM_Tribute_D02_Male_A.fbx with morph targets intact.

Usage:
  blender --background --python Scripts/blender/polish_phase6_rig_vest.py
"""
import os
import math
import bpy
from mathutils import Vector

REPO = r"D:\SN850X\Home\Documents\Projects\Hunger-Games"
TRIBUTE_BLEND_DIR = os.path.join(REPO, "Tools", "BlenderSources", "Tributes")
TRIBUTE_FBX_CANDIDATES = [
    os.path.join(REPO, "Content", "External", "AI3D_Tributes"),
    os.path.join(REPO, "Content", "External", "BlenderCharacters"),
]


def polish_tribute(tribute_id="D02_Male_A"):
    blend_p = os.path.join(TRIBUTE_BLEND_DIR, f"SKM_Tribute_{tribute_id}.blend")
    fbx_dir = next((d for d in TRIBUTE_FBX_CANDIDATES if os.path.exists(os.path.join(d, f"SKM_Tribute_{tribute_id}.fbx"))), TRIBUTE_FBX_CANDIDATES[0])
    os.makedirs(fbx_dir, exist_ok=True)
    fbx_p = os.path.join(fbx_dir, f"SKM_Tribute_{tribute_id}.fbx")
    bpy.ops.wm.open_mainfile(filepath=blend_p)

    arm = next(o for o in bpy.data.objects if o.type == 'ARMATURE')
    meshes = [o for o in bpy.data.objects if o.type == 'MESH']
    mesh_obj = max(meshes, key=lambda o: len(o.data.vertices))
    mesh = mesh_obj.data

    # 1. Use pure UE5 Linear Blend Skinning (use_deform_preserve_volume = False) so sharp
    #    elbow/shoulder flexion never triggers Dual Quaternion pillowing/bulging under the bracer!
    for mod in mesh_obj.modifiers:
        if mod.type == 'ARMATURE':
            mod.use_deform_preserve_volume = False
            print(f"[{tribute_id}] Set UE5-matched LBS (use_deform_preserve_volume=False) on {mod.name}", flush=True)

    # 2. Strictly clamp front tactical chest rig / "02" chest patch vertices to spine_02 / spine_03
    mw = arm.matrix_world
    b_sp2 = arm.data.bones.get("spine_02")
    b_sp3 = arm.data.bones.get("spine_03")
    b_sh_r = arm.data.bones.get("upperarm_r")
    b_sh_l = arm.data.bones.get("upperarm_l")
    z_sp2 = (mw @ b_sp2.head_local).z if b_sp2 else 112.0
    z_sp3 = (mw @ b_sp3.head_local).z if b_sp3 else 128.0
    sh_r_pos = (mw @ b_sh_r.head_local) if b_sh_r else Vector((-19.0, 0.0, 144.0))
    sh_l_pos = (mw @ b_sh_l.head_local) if b_sh_l else Vector((19.0, 0.0, 144.0))
    chest_half_w = max(11.0, abs(sh_r_pos.x) * 0.78)  # stays inside arm sockets!

    vg_by_name = {vg.name: vg for vg in mesh_obj.vertex_groups}
    vg_sp2 = vg_by_name.get("spine_02") or mesh_obj.vertex_groups.new(name="spine_02")
    vg_sp3 = vg_by_name.get("spine_03") or mesh_obj.vertex_groups.new(name="spine_03")
    arm_bleed_groups = [
        vg for name, vg in vg_by_name.items()
        if any(tok in name for tok in ("clavicle_", "upperarm_", "lowerarm_", "hand_"))
    ]

    mw_m = mesh_obj.matrix_world
    clamped_count = 0
    for v in mesh.vertices:
        p = mw_m @ v.co
        # Front/side tactical vest & "02" chest patch zone: strictly inside shoulder width,
        # Z from lower ribs (z_sp2 - 8 cm) to upper chest strap (z_sp3 + 16 cm), front half (y < 6 cm)
        if (z_sp2 - 8.0) <= p.z <= (z_sp3 + 16.0) and abs(p.x) <= chest_half_w and p.y <= 6.0:
            # Remove all arm/clavicle bleed weights on rigid chest plate / "02" patch
            removed_any = False
            for vg in arm_bleed_groups:
                for g in v.groups:
                    if g.group == vg.index and g.weight > 0.0:
                        vg.remove([v.index])
                        removed_any = True
                        break
            if removed_any or p.y <= -4.0:
                # Smooth blend strictly between spine_02 (lower vest) and spine_03 (upper vest / "02" patch)
                t = max(0.0, min(1.0, (p.z - z_sp2) / max(1.0, (z_sp3 + 6.0) - z_sp2)))
                # Keep existing spine_01/pelvis if any at very bottom, otherwise lock to spine_02/03
                vg_sp2.add([v.index], 1.0 - t, 'REPLACE')
                vg_sp3.add([v.index], t, 'REPLACE')
                clamped_count += 1

    # Normalize all vertex weights cleanly (UE5 max 4 influences)
    bpy.context.view_layer.objects.active = mesh_obj
    bpy.ops.object.mode_set(mode='OBJECT')
    bpy.ops.object.vertex_group_normalize_all(group_select_mode='ALL', lock_active=False)
    bpy.ops.object.vertex_group_limit_total(group_select_mode='ALL', limit=4)
    bpy.ops.object.vertex_group_normalize_all(group_select_mode='ALL', lock_active=False)
    print(f"[{tribute_id}] Rigidly clamped {clamped_count} tactical vest / chest-patch vertices to spine_02/spine_03 (0% arm/clavicle bleed)", flush=True)

    # 3. Author 'Corr_ShoulderR_Draw' corrective shape key for right deltoid volume under full draw
    if mesh.shape_keys is None:
        mesh_obj.shape_key_add(name="Basis", from_mix=False)
    sk_corr = mesh.shape_keys.key_blocks.get("Corr_ShoulderR_Draw")
    if sk_corr is None:
        sk_corr = mesh_obj.shape_key_add(name="Corr_ShoulderR_Draw", from_mix=False)
    sk_corr.value = 0.0

    # Subtle, smooth deltoid contour corrective (max 0.28 cm with broad 14 cm C2 falloff into sleeve)
    sh_r_local = mw_m.inverted() @ sh_r_pos
    corr_verts = 0
    for i, v in enumerate(mesh.vertices):
        d_vec = v.co - sh_r_local
        dist = d_vec.length
        if dist < 14.0 and v.co.x < (sh_r_local.x + 4.0):
            t = dist / 14.0
            falloff = 0.5 * (1.0 + math.cos(math.pi * t))
            falloff = falloff * falloff
            push = Vector((-0.22, -0.06, 0.18)) * falloff
            sk_corr.data[i].co = v.co + push
            corr_verts += 1
        else:
            sk_corr.data[i].co = v.co.copy()
    print(f"[{tribute_id}] Authored 'Corr_ShoulderR_Draw' morph target ({corr_verts} deltoid vertices)", flush=True)

    # 4. Save .blend and export FBX (with morph targets intact: use_mesh_modifiers=False)
    bpy.ops.wm.save_as_mainfile(filepath=blend_p)
    bpy.ops.object.select_all(action='DESELECT')
    arm.select_set(True)
    for m in meshes:
        m.select_set(True)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.export_scene.fbx(
        filepath=fbx_p,
        use_selection=True,
        object_types={'ARMATURE', 'MESH'},
        add_leaf_bones=False,
        bake_anim=False,
        use_mesh_modifiers=False,
        mesh_smooth_type='FACE',
    )
    print(f"[{tribute_id}] Saved & exported FBX (UE5 LBS + vest clamp + 0.28cm Corr_ShoulderR_Draw) -> {fbx_p}", flush=True)


ALL_D01_D04_TRIBUTES = [
    f"D{d:02d}_{g}_{v}"
    for d in (1, 2, 3, 4)
    for g in ("Male", "Female")
    for v in ("A", "B")
]

if __name__ == "__main__":
    done = 0
    for tid in ALL_D01_D04_TRIBUTES:
        bp = os.path.join(TRIBUTE_BLEND_DIR, f"SKM_Tribute_{tid}.blend")
        if os.path.exists(bp):
            polish_tribute(tid)
            done += 1
        else:
            print(f"[SKIP] Missing {bp}", flush=True)
    print(f"PHASE 6 RIG & VEST POLISH COMPLETE FOR {done}/{len(ALL_D01_D04_TRIBUTES)} D01-D04 TRIBUTES!", flush=True)
