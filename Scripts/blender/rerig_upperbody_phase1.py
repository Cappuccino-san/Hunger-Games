"""Phase 1: Anatomical upper-body, shoulder, elbow, clavicle, and twist-bone weight rebuild.

Activates UE5 twist bones (`upperarm_twist_01_l/r` and `lowerarm_twist_01_l/r`) with smooth
deltoid/elbow/wrist falloffs while preserving existing 16/16 hand/finger weights and lower-body weights.
Sets Armature modifier `use_deform_preserve_volume = False` (pure LBS, matching UE 5.6 1:1).
"""
import os
import math
import bpy
from mathutils import Vector

REPO = r"D:\SN850X\Home\Documents\Projects\Hunger-Games"
BLEND_DIR = os.path.join(REPO, "Tools", "BlenderSources", "Tributes")
FBX_DIR = os.path.join(REPO, "Content", "External", "BlenderCharacters")

PILOT_TARGETS = [
    "SKM_Tribute_D02_Male_A",
    "SKM_Tribute_D04_Female_B",
]


def smoothstep(e0, e1, x):
    if e1 == e0:
        return 1.0 if x >= e1 else 0.0
    t = max(0.0, min(1.0, (x - e0) / (e1 - e0)))
    return t * t * (3.0 - 2.0 * t)


def ensure_vg(mesh, name):
    vg = mesh.vertex_groups.get(name)
    if vg is None:
        vg = mesh.vertex_groups.new(name=name)
    return vg


def rebuild_arm_and_shoulder_side(arm, mesh, side):
    """Rebuild clavicle, upperarm, upperarm_twist_01, lowerarm, lowerarm_twist_01 weights for one side."""
    mw = arm.matrix_world
    mmw = mesh.matrix_world
    bones = arm.data.bones

    p_clav = mw @ bones[f"clavicle_{side}"].head_local
    p_shldr = mw @ bones[f"upperarm_{side}"].head_local
    p_elbow = mw @ bones[f"lowerarm_{side}"].head_local
    p_wrist = mw @ bones[f"hand_{side}"].head_local
    p_sp3 = mw @ bones["spine_03"].head_local

    # Side sign: right = -1 (-X), left = +1 (+X)
    sx = -1.0 if side == "r" else 1.0

    # Arm-region bones we redistribute (NEVER touch fingers/legs/head; preserve wrist seam weight!)
    arm_bone_names = [
        f"clavicle_{side}",
        f"upperarm_{side}",
        f"upperarm_twist_01_{side}",
        f"lowerarm_{side}",
        f"lowerarm_twist_01_{side}",
    ]
    hand_name = f"hand_{side}"
    spine3_name = "spine_03"

    vg_map = {n: ensure_vg(mesh, n) for n in arm_bone_names + [hand_name, spine3_name]}
    arm_vg_indices = {vg_map[n].index for n in arm_bone_names}
    hand_vg_idx = vg_map[hand_name].index
    sp3_vg_idx = vg_map[spine3_name].index

    # Also detect finger vertex groups so we NEVER disturb fingers
    finger_vg_indices = {
        g.index for g in mesh.vertex_groups
        if g.name.endswith(f"_{side}") and any(k in g.name for k in ("thumb_", "index_", "middle_", "ring_", "pinky_"))
    }

    # Measure true X coordinates of shoulder, elbow, wrist along side axis
    x_clav = p_clav.x * sx
    x_shldr = p_shldr.x * sx
    x_elbow = p_elbow.x * sx
    x_wrist = p_wrist.x * sx
    upper_len = max(1.0, x_elbow - x_shldr)
    lower_len = max(1.0, x_wrist - x_elbow)

    # Identify vertices in the shoulder/arm/wrist zone on this side
    # Criteria: has weight on arm_bone_names, OR is in the arm/deltoid/wrist spatial zone on this side
    counts = {n: 0 for n in arm_bone_names}

    for v in mesh.data.vertices:
        p = mmw @ v.co
        px = p.x * sx

        # Skip opposite side completely
        if px < 2.0:
            continue

        # Gather existing weights
        w_arm = 0.0
        w_hand = 0.0
        w_sp3 = 0.0
        w_finger = 0.0
        w_other = 0.0
        for g in v.groups:
            if g.group in arm_vg_indices:
                w_arm += g.weight
            elif g.group == hand_vg_idx:
                w_hand += g.weight
            elif g.group == sp3_vg_idx:
                w_sp3 += g.weight
            elif g.group in finger_vg_indices:
                w_finger += g.weight
            else:
                w_other += g.weight

        # Never touch pure finger vertices
        if w_finger > 0.05:
            continue

        # Only touch vertices that already have arm weight OR are clearly on the deltoid/arm/wrist
        in_arm_tube = (px > x_shldr - 5.5) and (p.z > p_shldr.z - 14.0) and (p.z < p_shldr.z + 15.0)
        if w_arm < 1e-4 and not in_arm_tube:
            continue

        # Budget to redistribute:
        # - On the torso/collar/armpit (px < x_shldr - 2.0), keep spine/other weights intact unless part of w_arm
        # - On the arm tube beyond the shoulder (px >= x_shldr - 1.5), include any leaked spine_03 weight
        # - Near the wrist (px >= x_wrist - 3.5), smoothly share with hand_side for a clean wrist seam!
        redistrib_sp3 = (px > x_shldr - 1.5) and (p.z > p_shldr.z - 10.5)
        redistrib_wrist = (px > x_wrist - 4.5) and (px < x_wrist + 1.5) and (w_hand > 0.0)

        w_budget = w_arm
        if redistrib_sp3:
            w_budget += w_sp3
        if redistrib_wrist:
            w_budget += w_hand

        if w_budget < 1e-4:
            continue

        # Remove old weights from the redistributed groups
        for n in arm_bone_names:
            vg_map[n].remove([v.index])
        if redistrib_sp3:
            vg_map[spine3_name].remove([v.index])
        if redistrib_wrist:
            vg_map[hand_name].remove([v.index])

        # Compute clean anatomical weights along px (from clavicle -> shoulder -> elbow -> wrist):
        new_w = {}

        if px < x_shldr - 1.5:
            # Collar / upper chest / armpit zone: smooth transition spine_03 -> clavicle -> upperarm_twist_01
            # Armpit (below shoulder center z) blends faster to spine_03/clavicle so ribcage doesn't tear!
            t_clav = smoothstep(x_clav + 2.0, x_shldr - 2.0, px)
            z_deltoid = smoothstep(p_shldr.z - 9.0, p_shldr.z + 2.0, p.z)
            t_shldr_cap = smoothstep(x_shldr - 6.0, x_shldr - 1.0, px) * z_deltoid

            w_ua_tw = t_shldr_cap * 0.45
            w_cl = (1.0 - w_ua_tw) * (0.25 + 0.75 * t_clav)
            w_s3 = max(0.0, 1.0 - w_ua_tw - w_cl)

            new_w[f"upperarm_twist_01_{side}"] = w_ua_tw
            new_w[f"clavicle_{side}"] = w_cl
            if redistrib_sp3:
                new_w[spine3_name] = w_s3
            else:
                # Put remainder on clavicle if spine_03 wasn't in budget
                new_w[f"clavicle_{side}"] += w_s3

        elif px < x_elbow:
            # Upper arm zone (shoulder -> elbow):
            # Proximal deltoid (t_u = 0.0 -> 0.55): upperarm_twist_01 (counter-twists -50% to stabilize deltoid!)
            # Distal bicep/tricep (t_u = 0.35 -> 1.0): upperarm
            # Shoulder cap blend (px near x_shldr): small clavicle hold so deltoid blends seamlessly into shoulder
            # Elbow crease blend (px within 4.5 cm of elbow): smoothstep into lowerarm
            t_u = (px - x_shldr) / upper_len
            w_clav_hold = (1.0 - smoothstep(0.0, 0.24, t_u)) * 0.32
            w_elbow_in = smoothstep(x_elbow - 4.8, x_elbow + 4.8, px)  # 0..0.5 at elbow center

            rem = max(0.0, 1.0 - w_clav_hold - w_elbow_in)
            # Smooth split between upperarm_twist_01 (proximal) and upperarm (distal)
            t_distal = smoothstep(0.22, 0.72, t_u)
            new_w[f"clavicle_{side}"] = w_clav_hold
            new_w[f"upperarm_twist_01_{side}"] = rem * (1.0 - t_distal)
            new_w[f"upperarm_{side}"] = rem * t_distal
            new_w[f"lowerarm_{side}"] = w_elbow_in

        else:
            # Forearm zone (elbow -> wrist):
            # Proximal forearm (t_l = 0.0 -> 0.35): lowerarm (no wrist twist near elbow!)
            # Distal forearm (t_l = 0.25 -> 1.0): lowerarm_twist_01 (carries 60% of wrist pronation/supination!)
            # Elbow crease blend (within 4.8 cm past elbow): smoothstep from upperarm
            # Wrist seam blend (within 3.5 cm of wrist): smoothstep into hand
            t_l = (px - x_elbow) / lower_len
            w_elbow_out = 1.0 - smoothstep(x_elbow - 4.8, x_elbow + 4.8, px)  # 0.5..0 past elbow
            w_hand_seam = smoothstep(x_wrist - 3.2, x_wrist + 1.2, px) if redistrib_wrist else 0.0

            rem = max(0.0, 1.0 - w_elbow_out - w_hand_seam)
            t_twist = smoothstep(0.18, 0.85, t_l)
            new_w[f"upperarm_{side}"] = w_elbow_out
            new_w[f"lowerarm_{side}"] = rem * (1.0 - t_twist)
            new_w[f"lowerarm_twist_01_{side}"] = rem * t_twist
            if redistrib_wrist and w_hand_seam > 1e-4:
                new_w[hand_name] = w_hand_seam

        # Normalize to exact w_budget and assign
        s = sum(new_w.values())
        if s > 1e-8:
            for bname, w_rel in new_w.items():
                w_final = w_budget * (w_rel / s)
                if w_final > 0.005:
                    vg_map[bname].add([v.index], w_final, 'ADD')
                    if bname in counts and w_final > 0.15:
                        counts[bname] += 1

    return counts


def run_on_targets(targets):
    for name in targets:
        blend_path = os.path.join(BLEND_DIR, f"{name}.blend")
        fbx_path = os.path.join(FBX_DIR, f"{name}.fbx")
        if not os.path.exists(blend_path):
            print(f"MISSING: {blend_path}")
            continue

        bpy.ops.wm.open_mainfile(filepath=blend_path)
        arm = next((o for o in bpy.data.objects if o.type == 'ARMATURE'), None)
        mesh = next((o for o in bpy.data.objects if o.type == 'MESH'), None)
        if not (arm and mesh):
            continue

        # Force pure Linear Blend Skinning (matching UE 5.6 1:1!)
        for mod in mesh.modifiers:
            if mod.type == 'ARMATURE':
                mod.use_deform_preserve_volume = False

        c_r = rebuild_arm_and_shoulder_side(arm, mesh, "r")
        c_l = rebuild_arm_and_shoulder_side(arm, mesh, "l")

        bpy.ops.wm.save_as_mainfile(filepath=blend_path)

        bpy.ops.object.select_all(action='DESELECT')
        arm.select_set(True)
        mesh.select_set(True)
        bpy.context.view_layer.objects.active = arm
        bpy.ops.export_scene.fbx(
            filepath=fbx_path,
            use_selection=True,
            path_mode='COPY',
            embed_textures=True,
            add_leaf_bones=False,
            axis_forward='-Y',
            axis_up='Z',
        )
        print(
            f"PHASE1 RERIGGED {name} | "
            f"R: clav={c_r['clavicle_r']} ua={c_r['upperarm_r']} ua_tw={c_r['upperarm_twist_01_r']} la={c_r['lowerarm_r']} la_tw={c_r['lowerarm_twist_01_r']} | "
            f"L: clav={c_l['clavicle_l']} ua={c_l['upperarm_l']} ua_tw={c_l['upperarm_twist_01_l']} la={c_l['lowerarm_l']} la_tw={c_l['lowerarm_twist_01_l']}"
        )


if __name__ == "__main__":
    run_on_targets(PILOT_TARGETS)
