"""Phase 3: Add unweighted weapon_r and weapon_l socket bones to the UE5 Root skeleton
for all 16 D01-D04 tributes, aligned 1:1 with WeaponGripManifest.json (+X forward/barrel,
+Y edge/radial, +Z up/thumb-web).

Usage:
  blender --background --python Scripts/blender/add_weapon_sockets.py
"""
import os
import bpy
from mathutils import Vector

REPO = r"D:\SN850X\Home\Documents\Projects\Hunger-Games"
TRIBUTE_BLEND_DIR = os.path.join(REPO, "Tools", "BlenderSources", "Tributes")
TRIBUTE_FBX_DIR = os.path.join(REPO, "Content", "External", "BlenderCharacters")

TRIBUTES = [
    f"D0{d}_{g}_{v}"
    for d in (1, 2, 3, 4)
    for g in ("Male", "Female")
    for v in ("A", "B")
]


def ensure_weapon_sockets(arm):
    """Create or update unweighted weapon_r (parent hand_r) and weapon_l (parent hand_l) bones.

    Axes match WeaponGripManifest.json 1:1 with zero per-weapon rotation hacks:
      - weapon_r (melee / polearms / blowgun / sling):
          origin = cupped palm pocket (~72% from wrist to knuckles, -2.6 cm into palm)
          +X = fist-tunnel / barrel / blade-tip axis (out thumb-index side: world -Y in T-pose)
          +Y = cutting-edge / knuckle-forward axis (out knuckles: world -X in T-pose)
          +Z = X x Y (palm normal: world -Z in T-pose)
      - weapon_l (Z-vertical bow / slingshot):
          origin = cupped palm pocket (~72% from wrist to knuckles, -2.6 cm into palm)
          +X = forward toward target along extended arm (world +X in T-pose)
          +Z = up through thumb-index web along bow riser (world -Y in T-pose)
          +Y = Z x X (back of hand normal: world +Z in T-pose)
    """
    bpy.ops.object.select_all(action='DESELECT')
    arm.select_set(True)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='EDIT')

    ebones = arm.data.edit_bones
    results = {}

    for side in ("r", "l"):
        sname = f"weapon_{side}"
        hname = f"hand_{side}"
        hb = ebones.get(hname)
        if not hb:
            continue

        # Measure true palm pocket from wrist + knuckle bones
        idx_b = ebones.get(f"index_01_{side}")
        mid_b = ebones.get(f"middle_01_{side}")
        pnk_b = ebones.get(f"pinky_01_{side}")
        if idx_b and mid_b and pnk_b:
            wrist = hb.head.copy()
            knuckle_mid = (idx_b.head + mid_b.head + pnk_b.head) / 3.0
            pocket = wrist.lerp(knuckle_mid, 0.72) + Vector((0.0, 0.0, -2.6))
        else:
            sx = -1.0 if side == "r" else 1.0
            pocket = hb.head + Vector((sx * 9.2, -0.5, -2.6))

        if side == "r":
            x_ax = Vector((0.0, -1.0, 0.0))
            y_ax = Vector((-1.0, 0.0, 0.0))
            z_ax = x_ax.cross(y_ax).normalized()  # (0, 0, -1)
        else:
            x_ax = Vector((1.0, 0.0, 0.0))
            z_ax = Vector((0.0, -1.0, 0.0))
            y_ax = z_ax.cross(x_ax).normalized()  # (0, 0, +1)

        wb = ebones.get(sname)
        if wb is None:
            wb = ebones.new(sname)
        wb.parent = hb
        wb.use_connect = False
        wb.use_deform = False
        wb.head = pocket
        wb.tail = pocket + y_ax * 8.0
        wb.align_roll(z_ax)
        results[sname] = (pocket.copy(), x_ax, y_ax, z_ax)

    bpy.ops.object.mode_set(mode='OBJECT')
    return results


def main():
    ok = 0
    for tid in TRIBUTES:
        blend_p = os.path.join(TRIBUTE_BLEND_DIR, f"SKM_Tribute_{tid}.blend")
        fbx_out = os.path.join(TRIBUTE_FBX_DIR, f"SKM_Tribute_{tid}.fbx")
        if not os.path.exists(blend_p):
            print(f"MISSING: {blend_p}", flush=True)
            continue

        bpy.ops.wm.open_mainfile(filepath=blend_p)
        arm = next((o for o in bpy.data.objects if o.type == 'ARMATURE'), None)
        mesh = next((o for o in bpy.data.objects if o.type == 'MESH'), None)
        if not (arm and mesh):
            continue

        res = ensure_weapon_sockets(arm)
        bpy.ops.wm.save_as_mainfile(filepath=blend_p)

        bpy.ops.object.select_all(action='DESELECT')
        mesh.select_set(True)
        arm.select_set(True)
        bpy.context.view_layer.objects.active = arm
        bpy.ops.export_scene.fbx(
            filepath=fbx_out,
            use_selection=True,
            object_types={'ARMATURE', 'MESH'},
            add_leaf_bones=False,
            bake_anim=False,
            path_mode='COPY',
            embed_textures=True,
            mesh_smooth_type='FACE',
        )
        ok += 1
        if tid == "D02_Male_A":
            for sn in ("weapon_r", "weapon_l"):
                b = arm.data.bones.get(sn)
                m = b.matrix_local.to_3x3()
                print(
                    f"  VERIFY {sn:8s} deform={b.use_deform} head=({b.head_local.x:6.2f},{b.head_local.y:5.2f},{b.head_local.z:6.2f}) "
                    f"X=({m[0][0]:5.2f},{m[1][0]:5.2f},{m[2][0]:5.2f}) Y=({m[0][1]:5.2f},{m[1][1]:5.2f},{m[2][1]:5.2f}) Z=({m[0][2]:5.2f},{m[1][2]:5.2f},{m[2][2]:5.2f})",
                    flush=True,
                )
    print(f"DONE: Added unweighted weapon_r/weapon_l sockets to {ok}/{len(TRIBUTES)} D01-D04 tributes!", flush=True)


if __name__ == "__main__":
    main()
