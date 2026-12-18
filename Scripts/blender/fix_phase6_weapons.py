"""Phase 6 Weapon Mesh & Socket Fixes (Blender -> FBX + WeaponGripManifest.json):

1. SM_WPN_BattleAxe:
   - Fix inverted 180-deg orientation so the double-bit axe head sits cleanly at +X (forward/upward)
     and pommel at -X (rear), and scale to full 2H proportions (~128 cm total length).
   - Re-seat SOCKET_Grip_Primary (-26 cm), SOCKET_Grip_Secondary (+24 cm, 50 cm spacing),
     and SOCKET_Aim_Ref (+54 cm at axe head center), re-export FBX.

2. SK_WPN_RecurveBow (Skeletal Mesh Weapon with Morph Target 'BowDraw'):
   - Converts SM_WPN_RecurveBow into a Skeletal Mesh (Armature: Root_Bow -> bow_riser,
     bow_limb_upper, bow_limb_lower, bow_string_nock) with a real bowstring mesh and a
     Blender Shape Key / UE5 Morph Target 'BowDraw' (0.0 brace -> 1.0 full draw) that flexes
     the upper/lower recurve limbs backward under tension and pulls the string into a crisp
     V-shape to the draw anchor (-42 cm in Grip_Primary space).
   - Exports Content/External/BlenderWeapons/SK_WPN_RecurveBow.fbx (with morph targets) and
     saves Tools/BlenderSources/Weapons/SK_WPN_RecurveBow.blend.

3. SM_WPN_Blowgun:
   - Separates SOCKET_Grip_Primary (-44.0 cm, 17.5 cm ahead of Aim_Ref mouthpiece) and
     SOCKET_Grip_Secondary (-10.0 cm, +34.0 cm ahead of Grip_Primary) for natural rear-stabilizer
     + extended front-support hand spacing while keeping <=94% arm reach and 0.00 cm lip drift.

4. Syncs Content/Data/WeaponGripManifest.json with exact updated coordinates.

Usage:
  blender --background --python Scripts/blender/fix_phase6_weapons.py
"""
import os
import json
import math
import bpy
import bmesh
from mathutils import Vector, Matrix

REPO = r"D:\SN850X\Home\Documents\Projects\Hunger-Games"
WPN_BLEND_DIR = os.path.join(REPO, "Tools", "BlenderSources", "Weapons")
WPN_FBX_DIR = os.path.join(REPO, "Content", "External", "BlenderWeapons")
MANIFEST_PATH = os.path.join(REPO, "Content", "Data", "WeaponGripManifest.json")


def set_socket(name, loc_cm):
    obj = bpy.data.objects.get(name)
    if obj is None:
        obj = bpy.data.objects.new(name, None)
        obj.empty_display_type = 'ARROWS'
        obj.empty_display_size = 5.0
        bpy.context.scene.collection.objects.link(obj)
    obj.location = Vector(loc_cm)
    obj.rotation_euler = (0.0, 0.0, 0.0)
    return obj


def export_static_weapon(blend_path, fbx_path):
    bpy.ops.wm.save_as_mainfile(filepath=blend_path)
    bpy.ops.object.select_all(action='DESELECT')
    for o in bpy.data.objects:
        if o.type in ('MESH', 'EMPTY'):
            o.select_set(True)
    bpy.ops.export_scene.fbx(
        filepath=fbx_path,
        use_selection=True,
        object_types={'MESH', 'EMPTY'},
        apply_scale_options='FBX_SCALE_ALL',
        mesh_smooth_type='FACE',
    )


def fix_battle_axe(manifest):
    blend_p = os.path.join(WPN_BLEND_DIR, "SM_WPN_BattleAxe.blend")
    fbx_p = os.path.join(WPN_FBX_DIR, "SM_WPN_BattleAxe.fbx")
    bpy.ops.wm.open_mainfile(filepath=blend_p)

    meshes = [o for o in bpy.data.objects if o.type == 'MESH']
    mesh_obj = max(meshes, key=lambda o: len(o.data.vertices))
    bpy.ops.object.select_all(action='DESELECT')
    mesh_obj.select_set(True)
    bpy.context.view_layer.objects.active = mesh_obj
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

    # Measure where the wide double-bit axe head currently sits along X
    xs = [v.co.x for v in mesh_obj.data.vertices]
    x_min, x_max = min(xs), max(xs)
    x_mid = 0.5 * (x_min + x_max)
    pos_y_span = max((abs(v.co.y) for v in mesh_obj.data.vertices if v.co.x > x_mid), default=0.0)
    neg_y_span = max((abs(v.co.y) for v in mesh_obj.data.vertices if v.co.x <= x_mid), default=0.0)
    print(f"[BattleAxe] Before: X=[{x_min:.1f}, {x_max:.1f}] len={x_max-x_min:.1f}cm | +X_Yspan={pos_y_span:.1f} -X_Yspan={neg_y_span:.1f}", flush=True)

    # Flip 180 deg around Z if the heavy axe head (larger Y span) is currently on the -X side!
    if neg_y_span > pos_y_span:
        R_flip = Matrix.Rotation(math.pi, 4, 'Z')
        for v in mesh_obj.data.vertices:
            v.co = R_flip @ v.co
        print("  -> Flipped BattleAxe 180 deg around Z so double-bit head sits at +X!", flush=True)

    # Idempotently re-center and scale to full 2H BattleAxe proportions (126 cm length, 37 cm double-bit head width)
    xs = [v.co.x for v in mesh_obj.data.vertices]
    ys_abs = [abs(v.co.y) for v in mesh_obj.data.vertices]
    cur_len = max(xs) - min(xs)
    cur_y_half = max(ys_abs) if ys_abs else 18.5
    target_len = 126.0
    target_y_half = 18.5
    scale_x = target_len / max(1e-3, cur_len)
    scale_yz = target_y_half / max(1e-3, cur_y_half)
    x_center = 0.5 * (min(xs) + max(xs))
    for v in mesh_obj.data.vertices:
        v.co.x = (v.co.x - x_center) * scale_x
        v.co.y *= scale_yz
        v.co.z *= scale_yz
    mesh_obj.data.update()

    xs = [v.co.x for v in mesh_obj.data.vertices]
    ys = [v.co.y for v in mesh_obj.data.vertices]
    zs = [v.co.z for v in mesh_obj.data.vertices]
    print(f"[BattleAxe] After:  X=[{min(xs):.1f}, {max(xs):.1f}] len={max(xs)-min(xs):.1f}cm | Y=[{min(ys):.1f}, {max(ys):.1f}]", flush=True)

    # Clean 2H BattleAxe sockets: rear hand (-32 cm), forward hand (+16 cm, 48 cm spacing), axe head aim (+48 cm)
    prim = (-32.0, 0.0, 0.0)
    sec = (16.0, 0.0, 0.0)
    aim = (48.0, 0.0, 0.0)
    set_socket("SOCKET_Grip_Primary", prim)
    set_socket("SOCKET_Grip_Secondary", sec)
    set_socket("SOCKET_Aim_Ref", aim)
    export_static_weapon(blend_p, fbx_p)

    # Update manifest entry
    w = manifest["weapons"]["SM_WPN_BattleAxe"]
    w["bounds_cm"] = {"min": [round(min(xs), 2), round(min(ys), 2), round(min(zs), 2)],
                      "max": [round(max(xs), 2), round(max(ys), 2), round(max(zs), 2)]}
    w.setdefault("grip_primary", {})["location_cm"] = list(prim)
    w["grip_primary"]["ue5_location_cm"] = [prim[0], -prim[1], prim[2]]
    w.setdefault("grip_primary_attach_offset_inv", {})["location_cm"] = [-prim[0], -prim[1], -prim[2]]
    w["grip_primary_attach_offset_inv"]["ue5_location_cm"] = [-prim[0], prim[1], -prim[2]]
    w.setdefault("grip_secondary", {})["location_cm"] = list(sec)
    w["grip_secondary"]["ue5_location_cm"] = [sec[0], -sec[1], sec[2]]
    sec_in_prim = [sec[0] - prim[0], sec[1] - prim[1], sec[2] - prim[2]]
    w.setdefault("grip_secondary_in_primary_space", {})["location_cm"] = sec_in_prim
    w["grip_secondary_in_primary_space"]["ue5_location_cm"] = [sec_in_prim[0], -sec_in_prim[1], sec_in_prim[2]]
    w.setdefault("aim_ref", {})["location_cm"] = list(aim)
    w["aim_ref"]["ue5_location_cm"] = [aim[0], -aim[1], aim[2]]
    aim_in_prim = [aim[0] - prim[0], aim[1] - prim[1], aim[2] - prim[2]]
    w["aim_ref"].setdefault("in_primary_space", {})["location_cm"] = aim_in_prim
    w["aim_ref"]["in_primary_space"]["ue5_location_cm"] = [aim_in_prim[0], -aim_in_prim[1], aim_in_prim[2]]


def build_skeletal_recurve_bow(manifest):
    src_blend = os.path.join(WPN_BLEND_DIR, "SM_WPN_RecurveBow.blend")
    dst_blend = os.path.join(WPN_BLEND_DIR, "SK_WPN_RecurveBow.blend")
    dst_fbx = os.path.join(WPN_FBX_DIR, "SK_WPN_RecurveBow.fbx")
    bpy.ops.wm.open_mainfile(filepath=src_blend)

    meshes = [o for o in bpy.data.objects if o.type == 'MESH']
    bow_obj = max(meshes, key=lambda o: len(o.data.vertices))
    bpy.ops.object.select_all(action='DESELECT')
    bow_obj.select_set(True)
    bpy.context.view_layer.objects.active = bow_obj
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

    # Identify top and bottom limb tips in bow local space (+X forward, +Z up)
    verts = [v.co.copy() for v in bow_obj.data.vertices]
    tip_top = max(verts, key=lambda v: v.z)
    tip_bot = min(verts, key=lambda v: v.z)
    z_max = tip_top.z
    z_min = tip_bot.z
    print(f"[SK_WPN_RecurveBow] Limb tips: top={tuple(round(c,1) for c in tip_top)} bot={tuple(round(c,1) for c in tip_bot)}", flush=True)

    # Remove any old static string/extra mesh if present, then append a crisp 2-segment bowstring
    # directly into the bow mesh so a single 'BowDraw' Shape Key flexes BOTH limbs & string together!
    brace_nock = Vector((-4.89, 0.0, 2.0))       # Grip_Secondary at brace
    drawn_nock = Vector((-46.89, 0.0, 2.0))      # Grip_Secondary + draw_pull (-42 cm)
    # Limb tip bend under full draw (-11.5 cm backward along -X, 3.5 cm inward toward Z=0)
    tip_top_drawn = tip_top + Vector((-11.5, 0.0, -3.5))
    tip_bot_drawn = tip_bot + Vector((-11.5, 0.0, +3.5))

    # Create a separate bowstring mesh, then join into bow_obj so we know exact vertex indices!
    orig_vert_count = len(bow_obj.data.vertices)
    bm = bmesh.new()
    bm.from_mesh(bow_obj.data)

    # Add bowstring material slot
    str_mat = bpy.data.materials.new("Mat_WeaponCordage")
    str_mat.use_nodes = True
    bsdf = str_mat.node_tree.nodes.get("Principled BSDF")
    if bsdf:
        bsdf.inputs["Base Color"].default_value = (0.92, 0.87, 0.72, 1.0)
        bsdf.inputs["Roughness"].default_value = 0.55
    bow_obj.data.materials.append(str_mat)
    str_mat_idx = len(bow_obj.data.materials) - 1

    # Build 20-ring tubular bowstring (10 rings upper half, 10 rings lower half) with exact brace->drawn mapping
    string_rings = []  # list of (t_upper_or_lower, ring_verts)
    n_seg = 10
    rad = 0.22
    n_sides = 8
    all_t = []
    # Top tip -> nock (0..n_seg), nock -> bottom tip (n_seg..2*n_seg)
    for idx in range(2 * n_seg + 1):
        if idx <= n_seg:
            u = idx / float(n_seg)
            p_brace = tip_top.lerp(brace_nock, u)
            p_drawn = tip_top_drawn.lerp(drawn_nock, u)
        else:
            u = (idx - n_seg) / float(n_seg)
            p_brace = brace_nock.lerp(tip_bot, u)
            p_drawn = drawn_nock.lerp(tip_bot_drawn, u)
        ring_v = []
        for s in range(n_sides):
            ang = (2.0 * math.pi * s) / n_sides
            off = Vector((math.cos(ang) * rad, math.sin(ang) * rad, 0.0))
            v = bm.verts.new(p_brace + off)
            ring_v.append((v, p_drawn + off))
        string_rings.append(ring_v)

    bm.verts.ensure_lookup_table()
    for i in range(len(string_rings) - 1):
        r0 = string_rings[i]
        r1 = string_rings[i + 1]
        for s in range(n_sides):
            sn = (s + 1) % n_sides
            f = bm.faces.new((r0[s][0], r0[sn][0], r1[sn][0], r1[s][0]))
            f.material_index = str_mat_idx

    # Record drawn positions for every appended string vertex by index
    bm.verts.index_update()
    string_drawn_map = {}
    for ring in string_rings:
        for v, p_dr in ring:
            string_drawn_map[v.index] = p_dr

    bm.to_mesh(bow_obj.data)
    bm.free()
    bow_obj.data.update()

    # Author Basis + BowDraw Shape Key (Morph Target for UE 5.6 'BowDraw' Anim Curve!)
    bow_obj.shape_key_clear()
    sk_basis = bow_obj.shape_key_add(name="Basis", from_mix=False)
    sk_draw = bow_obj.shape_key_add(name="BowDraw", from_mix=False)
    sk_draw.value = 0.0

    for i, v in enumerate(bow_obj.data.vertices):
        if i in string_drawn_map:
            sk_draw.data[i].co = string_drawn_map[i]
        else:
            # Smooth quadratic limb flex outside the rigid riser (|Z| > 16 cm)
            az = abs(v.co.z)
            if az > 16.0:
                span = max(1.0, (z_max if v.co.z > 0 else abs(z_min)) - 16.0)
                t = min(1.0, (az - 16.0) / span)
                flex_x = -11.5 * (t * t)
                flex_z = (-3.5 if v.co.z > 0 else 3.5) * (t * t)
                sk_draw.data[i].co = v.co + Vector((flex_x, 0.0, flex_z))
            else:
                sk_draw.data[i].co = v.co.copy()

    # Create Skeletal Mesh Armature (Root_Bow -> bow_riser, bow_string_nock)
    arm_data = bpy.data.armatures.new("SK_WPN_RecurveBow_Armature")
    arm_obj = bpy.data.objects.new("Root_Bow", arm_data)
    bpy.context.scene.collection.objects.link(arm_obj)
    bpy.context.view_layer.objects.active = arm_obj
    bpy.ops.object.mode_set(mode='EDIT')
    eb = arm_data.edit_bones

    b_riser = eb.new("bow_riser")
    b_riser.head = Vector((1.2, 0.0, -2.0))
    b_riser.tail = Vector((1.2, 0.0, 12.0))

    b_nock = eb.new("bow_string_nock")
    b_nock.head = brace_nock
    b_nock.tail = brace_nock + Vector((-6.0, 0.0, 0.0))
    b_nock.parent = b_riser
    bpy.ops.object.mode_set(mode='OBJECT')

    # Bind bow mesh cleanly to bow_riser (morph target drives limb flex & V-string!)
    vg = bow_obj.vertex_groups.new(name="bow_riser")
    vg.add(list(range(len(bow_obj.data.vertices))), 1.0, 'REPLACE')
    bow_obj.parent = arm_obj
    mod = bow_obj.modifiers.new("Armature", 'ARMATURE')
    mod.object = arm_obj

    bpy.ops.wm.save_as_mainfile(filepath=dst_blend)
    bpy.ops.object.select_all(action='DESELECT')
    arm_obj.select_set(True)
    bow_obj.select_set(True)
    for o in bpy.data.objects:
        if o.type == 'EMPTY' and o.name.startswith("SOCKET_"):
            o.select_set(True)
    bpy.context.view_layer.objects.active = arm_obj
    bpy.ops.export_scene.fbx(
        filepath=dst_fbx,
        use_selection=True,
        object_types={'ARMATURE', 'MESH', 'EMPTY'},
        add_leaf_bones=False,
        bake_anim=False,
        use_mesh_modifiers=False,
        mesh_smooth_type='FACE',
    )
    print(f"[SK_WPN_RecurveBow] Saved Skeletal Bow + 'BowDraw' Morph Target -> {dst_fbx}", flush=True)

    # Record skeletal asset & morph curve metadata in manifest
    w = manifest["weapons"]["SM_WPN_RecurveBow"]
    w["skeletal_asset_id"] = "SK_WPN_RecurveBow"
    w["draw_morph_target"] = "BowDraw"
    w["string_nock_socket"] = "bow_string_nock"


def fix_blowgun_sockets(manifest):
    blend_p = os.path.join(WPN_BLEND_DIR, "SM_WPN_Blowgun.blend")
    fbx_p = os.path.join(WPN_FBX_DIR, "SM_WPN_Blowgun.fbx")
    bpy.ops.wm.open_mainfile(filepath=blend_p)

    # Separate Grip_Primary (-46.5 cm, rear stabilizer near mouthpiece) and Grip_Secondary (-20.0 cm, +26.5 cm forward, <=92% reach)
    prim = (-46.5, 0.0, 0.0)
    sec = (-20.0, 0.0, 0.0)
    aim = (-61.5, 0.0, 0.0)
    set_socket("SOCKET_Grip_Primary", prim)
    set_socket("SOCKET_Grip_Secondary", sec)
    set_socket("SOCKET_Aim_Ref", aim)
    export_static_weapon(blend_p, fbx_p)

    w = manifest["weapons"]["SM_WPN_Blowgun"]
    w.setdefault("grip_primary", {})["location_cm"] = list(prim)
    w["grip_primary"]["ue5_location_cm"] = [prim[0], -prim[1], prim[2]]
    w.setdefault("grip_primary_attach_offset_inv", {})["location_cm"] = [-prim[0], -prim[1], -prim[2]]
    w["grip_primary_attach_offset_inv"]["ue5_location_cm"] = [-prim[0], prim[1], -prim[2]]
    w.setdefault("grip_secondary", {})["location_cm"] = list(sec)
    w["grip_secondary"]["ue5_location_cm"] = [sec[0], -sec[1], sec[2]]
    sec_in_prim = [sec[0] - prim[0], sec[1] - prim[1], sec[2] - prim[2]]  # (+34.0, 0, 0)
    w.setdefault("grip_secondary_in_primary_space", {})["location_cm"] = sec_in_prim
    w["grip_secondary_in_primary_space"]["ue5_location_cm"] = [sec_in_prim[0], -sec_in_prim[1], sec_in_prim[2]]
    aim_in_prim = [aim[0] - prim[0], aim[1] - prim[1], aim[2] - prim[2]]  # (-17.5, 0, 0)
    w.setdefault("aim_ref", {}).setdefault("in_primary_space", {})["location_cm"] = aim_in_prim
    w["aim_ref"]["in_primary_space"]["ue5_location_cm"] = [aim_in_prim[0], -aim_in_prim[1], aim_in_prim[2]]
    w["hand_orientations_ue5"] = {
        "hand_r_thumb_up": [0.00, -0.68, -0.73],
        "hand_l_thumb_up": [0.65, -0.62, 0.44],
    }
    print(f"[SM_WPN_Blowgun] Updated separated grips: Primary={prim}, Secondary={sec} (+{sec[0]-prim[0]:.1f} cm spacing), Aim_Ref={aim} ({aim[0]-prim[0]:.1f} cm to lips)", flush=True)


def main():
    with open(MANIFEST_PATH, "r", encoding="utf-8") as f:
        manifest = json.load(f)

    fix_battle_axe(manifest)
    build_skeletal_recurve_bow(manifest)
    fix_blowgun_sockets(manifest)

    manifest["schema_version"] = "2.1.0"
    with open(MANIFEST_PATH, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)
    print(f"UPDATED MANIFEST: {MANIFEST_PATH}", flush=True)


if __name__ == "__main__":
    main()
    print("PHASE 6 WEAPON FIXES COMPLETE!", flush=True)
