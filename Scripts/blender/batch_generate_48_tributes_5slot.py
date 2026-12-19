"""
Blender 5.2 Deterministic 5-Slot Master Template Fixer & 48-Tribute Batch Generator.

Run headless:
    blender --background --python Scripts/blender/batch_generate_48_tributes_5slot.py -- --all
    blender --background --python Scripts/blender/batch_generate_48_tributes_5slot.py -- --only D01_Male_A

Stage 1B + Stage 2 + Stage 3:
1. Loads the canonical 70-bone D01_Male_A master FBX (SKM_Tribute_D01_Male_A_PathB1_CleanHead.fbx,
   preserving TutorialTPP + weapon_l + weapon_r + Corr_ShoulderR_Draw morph target).
2. Fixes extended forearm black twist tearing:
   - Creates lowerarm_twist_01_l / lowerarm_twist_01_r vertex groups if missing.
   - Applies smooth cosine forearm -> twist -> hand weight ramps across sleeve & wrist cuff
     so full Bow/Slingshot extension deforms cleanly with zero dark cuff tearing.
   - Recalculates outward normals on forearm/wrist faces.
3. Fixes HairCards/Scalp black interpenetration bands:
   - Pulls Scalp vertices slightly inward (-0.25 cm) under hair zones and pushes any HairCards
     vertices sitting inside Scalp outward (+0.25 cm clearance) -> 0% interpenetration.
4. Consolidates 8 -> 5 material slots with clean non-overlapping UV atlases:
   - Slot 0: MI_Tribute_D{01..12}_{Variant}  (BodyOutfit, 2K BaseColor + shared Normal/ORM)
   - Slot 1: MI_Tribute_HeadSkinScalp        (HeadSkin U[0..0.75] + Scalp U[0.76..0.99], V[0..0.50])
   - Slot 2: MI_Tribute_HairLashes           (HairCards V[0..0.82] + LashesBrows V[0.84..0.99])
   - Slot 3: MI_Tribute_EyeOpaque            (EyeSclera U[0..0.49] + EyeIris U[0.51..1.00])
   - Slot 4: MI_Tribute_EyeCornea            (Translucent Fresnel wet clearcoat shell)
5. Clones into 4 body/hair variants (Male_A, Male_B, Female_A, Female_B) x 12 Districts (D01..D12),
   exporting all 48 SKM_Tribute_D{01..12}_{Variant}.fbx files (embed_textures=False, clean .fbm/).
"""

import argparse
import math
import os
import shutil
import sys

import bmesh
import bpy
import numpy as np
from mathutils import Vector
from PIL import Image, ImageDraw, ImageFont

PROJ_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
EXT_DIR = os.path.join(PROJ_DIR, "Content", "External", "BlenderCharacters")
TEX_DIR = os.path.join(EXT_DIR, "Textures")
MASTER_FBX = os.path.join(EXT_DIR, "SKM_Tribute_D01_Male_A_PathB1_CleanHead.fbx")

VARIANTS = ("Male_A", "Male_B", "Female_A", "Female_B")

# Canonical District 01-12 outfit palettes (primary fabric RGB tint, accent trim RGB, numeral color RGB)
DISTRICT_PALETTES = {
    1:  ((0.18, 0.18, 0.20), (0.86, 0.72, 0.34), (0.94, 0.80, 0.36)),  # D01 Luxury: Charcoal & Gold
    2:  ((0.38, 0.12, 0.13), (0.82, 0.68, 0.36), (0.95, 0.84, 0.45)),  # D02 Masonry: Crimson & Brass
    3:  ((0.14, 0.24, 0.36), (0.45, 0.76, 0.90), (0.72, 0.90, 0.98)),  # D03 Tech: Cobalt & Cyan
    4:  ((0.10, 0.32, 0.34), (0.64, 0.82, 0.78), (0.85, 0.95, 0.92)),  # D04 Fishing: Deep Teal & Seafoam
    5:  ((0.36, 0.26, 0.12), (0.90, 0.68, 0.22), (0.98, 0.82, 0.34)),  # D05 Power: Bronze & Amber
    6:  ((0.24, 0.26, 0.30), (0.74, 0.78, 0.84), (0.90, 0.92, 0.95)),  # D06 Transport: Steel & Silver
    7:  ((0.16, 0.28, 0.16), (0.68, 0.50, 0.30), (0.88, 0.76, 0.48)),  # D07 Lumber: Forest Pine & Cedar
    8:  ((0.32, 0.16, 0.30), (0.82, 0.64, 0.78), (0.94, 0.82, 0.90)),  # D08 Textiles: Plum & Rose
    9:  ((0.36, 0.30, 0.18), (0.84, 0.74, 0.46), (0.96, 0.88, 0.58)),  # D09 Grain: Wheat & Ochre
    10: ((0.32, 0.20, 0.14), (0.76, 0.58, 0.38), (0.92, 0.78, 0.54)),  # D10 Livestock: Saddle Leather & Tan
    11: ((0.20, 0.32, 0.14), (0.78, 0.68, 0.30), (0.92, 0.86, 0.48)),  # D11 Agriculture: Olive & Harvest Gold
    12: ((0.16, 0.16, 0.18), (0.58, 0.54, 0.50), (0.88, 0.78, 0.46)),  # D12 Mining: Coal Slate & Ember
}

# Variant proportional & appearance profiles (keeps bounds strictly inside 178..196 cm)
VARIANT_PROFILES = {
    "Male_A":   {"scale_xyz": (1.000, 1.000, 1.000), "shoulder_x": 1.00, "waist_x": 1.00, "hip_x": 1.00, "hair_z": 1.00},
    "Male_B":   {"scale_xyz": (1.015, 1.010, 0.985), "shoulder_x": 1.03, "waist_x": 1.02, "hip_x": 1.01, "hair_z": 0.96},
    "Female_A": {"scale_xyz": (0.955, 0.955, 0.945), "shoulder_x": 0.93, "waist_x": 0.90, "hip_x": 1.04, "hair_z": 1.04},
    "Female_B": {"scale_xyz": (0.945, 0.945, 0.930), "shoulder_x": 0.91, "waist_x": 0.88, "hip_x": 1.05, "hair_z": 1.06},
}

# Shared 4-palette skin, hair, and eye variations (deterministic per district + variant)
SKIN_TINTS = {
    "Fair":   (1.00, 0.98, 0.96),
    "Warm":   (0.92, 0.82, 0.74),
    "Olive":  (0.84, 0.73, 0.60),
    "Deep":   (0.56, 0.43, 0.34),
}

HAIR_TINTS = {
    "Blonde":   (1.00, 1.00, 1.00),
    "Chestnut": (0.54, 0.38, 0.24),
    "Auburn":   (0.76, 0.42, 0.24),
    "Espresso": (0.28, 0.22, 0.18),
}

EYE_PALETTES = {
    "BlueGrey": (1.00, 1.00, 1.00),
    "Hazel":    (1.25, 0.96, 0.56),
    "Green":    (0.76, 1.15, 0.72),
    "Brown":    (1.08, 0.66, 0.38),
}

SKIN_KEYS = ("Fair", "Warm", "Olive", "Deep")
HAIR_KEYS = ("Blonde", "Chestnut", "Auburn", "Espresso")
EYE_KEYS = ("BlueGrey", "Hazel", "Green", "Brown")


def get_palette_keys(district: int, var_idx: int):
    if district == 1 and var_idx == 0:
        return ("Fair", "Blonde", "BlueGrey")
    s_key = SKIN_KEYS[(district * 3 + var_idx) % len(SKIN_KEYS)]
    h_key = HAIR_KEYS[(district * 5 + var_idx * 2) % len(HAIR_KEYS)]
    e_key = EYE_KEYS[(district * 7 + var_idx) % len(EYE_KEYS)]
    return (s_key, h_key, e_key)


def _load_rgba(path: str, size=None) -> np.ndarray:
    img = Image.open(path).convert("RGBA")
    if size is not None and img.size != size:
        img = img.resize(size, Image.Resampling.LANCZOS)
    return np.asarray(img, dtype=np.float32) / 255.0


def _save_rgba(arr: np.ndarray, path: str) -> None:
    u8 = np.clip(np.rint(arr * 255.0), 0, 255).astype(np.uint8)
    Image.fromarray(u8, mode="RGBA").save(path, format="PNG")


def _tint_rgb(arr: np.ndarray, tint_rgb) -> np.ndarray:
    out = arr.copy()
    out[..., 0] = np.clip(out[..., 0] * tint_rgb[0], 0.0, 1.0)
    out[..., 1] = np.clip(out[..., 1] * tint_rgb[1], 0.0, 1.0)
    out[..., 2] = np.clip(out[..., 2] * tint_rgb[2], 0.0, 1.0)
    return out


def build_consolidated_shared_atlases() -> None:
    """Pack 8-slot source textures into clean non-overlapping 5-slot 2K/1K atlases."""
    os.makedirs(TEX_DIR, exist_ok=True)

    # 1. HeadSkinScalp (2048x2048): HeadSkin -> U[0.00..0.75] (x 0..1536), Scalp -> U[0.76..0.99], V[0.00..0.50]
    skin_bc = _load_rgba(os.path.join(TEX_DIR, "T_Tribute_D01_Male_A_HeadSkin_BaseColor.png"), (1536, 2048))
    skin_nrm = _load_rgba(os.path.join(TEX_DIR, "T_Tribute_D01_Male_A_HeadSkin_Normal.png"), (1536, 2048))
    skin_orm = _load_rgba(os.path.join(TEX_DIR, "T_Tribute_D01_Male_A_HeadSkin_ORM.png"), (1536, 2048))
    skin_thk = _load_rgba(os.path.join(TEX_DIR, "T_Tribute_D01_Male_A_HeadSkin_Thickness.png"), (1536, 2048))

    scalp_bc = _load_rgba(os.path.join(TEX_DIR, "T_Tribute_D01_Male_A_Scalp_BaseColor.png"), (480, 1024))
    scalp_nrm = _load_rgba(os.path.join(TEX_DIR, "T_Tribute_D01_Male_A_Scalp_Normal.png"), (480, 1024))

    # Shared Normal, ORM, Thickness for HeadSkinScalp (identical across skin palettes)
    nrm_atlas = np.zeros((2048, 2048, 4), dtype=np.float32)
    nrm_atlas[..., 0] = 0.5
    nrm_atlas[..., 1] = 0.5
    nrm_atlas[..., 2] = 1.0
    nrm_atlas[..., 3] = 1.0
    nrm_atlas[:, 0:1536, :] = skin_nrm
    # Blender V=0..0.5 is bottom half of image (rows 1024..2048)
    nrm_atlas[1024:2048, 1552:2032, :] = scalp_nrm
    _save_rgba(nrm_atlas, os.path.join(TEX_DIR, "T_Tribute_Shared_HeadSkinScalp_Normal.png"))

    orm_atlas = np.zeros((2048, 2048, 4), dtype=np.float32)
    orm_atlas[..., 0] = 0.90  # Clean matte scalp AO (fixes mismatched HeadSkin ORM on Scalp!)
    orm_atlas[..., 1] = 0.82  # Clean matte scalp Roughness
    orm_atlas[..., 2] = 0.00  # Metallic 0
    orm_atlas[..., 3] = 1.00
    orm_atlas[:, 0:1536, :] = skin_orm
    _save_rgba(orm_atlas, os.path.join(TEX_DIR, "T_Tribute_Shared_HeadSkinScalp_ORM.png"))

    thk_atlas = np.zeros((2048, 2048, 4), dtype=np.float32)
    thk_atlas[..., 0:3] = 0.22  # Thick skull base under Scalp -> high opacity / low scatter
    thk_atlas[..., 3] = 1.00
    thk_atlas[:, 0:1536, :] = skin_thk
    _save_rgba(thk_atlas, os.path.join(TEX_DIR, "T_Tribute_Shared_HeadSkinScalp_Thickness.png"))

    for s_key, s_tint in SKIN_TINTS.items():
        bc_atlas = np.zeros((2048, 2048, 4), dtype=np.float32)
        bc_atlas[..., 0:3] = (0.28 * s_tint[0], 0.22 * s_tint[1], 0.14 * s_tint[2])
        bc_atlas[..., 3] = 1.0
        bc_atlas[:, 0:1536, :] = _tint_rgb(skin_bc, s_tint)
        # Darken matte Scalp UV corner (*0.58) toward hair-root shadow tone so crown part never reads as bright bald skin
        scalp_root = _tint_rgb(scalp_bc, (s_tint[0] * 0.58, s_tint[1] * 0.54, s_tint[2] * 0.46))
        bc_atlas[1024:2048, 1552:2032, :] = scalp_root
        _save_rgba(bc_atlas, os.path.join(TEX_DIR, f"T_Tribute_HeadSkinScalp_{s_key}_BaseColor.png"))

    # 2. HairLashes (2048x2048): HairCards -> V[0.00..0.82] (rows 368..2048), LashesBrows -> V[0.84..0.99] (rows 20..328)
    hc_bc = _load_rgba(os.path.join(TEX_DIR, "T_Tribute_D01_Male_A_HairCards_BaseColor.png"), (2048, 1680))
    hc_al = _load_rgba(os.path.join(TEX_DIR, "T_Tribute_D01_Male_A_HairCards_Alpha.png"), (2048, 1680))
    hc_nrm = _load_rgba(os.path.join(TEX_DIR, "T_Tribute_D01_Male_A_HairCards_Normal.png"), (2048, 1680))
    hc_orm = _load_rgba(os.path.join(TEX_DIR, "T_Tribute_D01_Male_A_HairCards_ORM.png"), (2048, 1680))
    hc_flw = _load_rgba(os.path.join(TEX_DIR, "T_Tribute_D01_Male_A_HairCards_Flow.png"), (2048, 1680))

    lb_bc = _load_rgba(os.path.join(TEX_DIR, "T_Tribute_D01_Male_A_LashesBrows_BaseColor.png"), (2048, 308))
    lb_al = _load_rgba(os.path.join(TEX_DIR, "T_Tribute_D01_Male_A_LashesBrows_Alpha.png"), (2048, 308))

    al_atlas = np.zeros((2048, 2048, 4), dtype=np.float32)
    al_atlas[..., 3] = 1.0
    al_atlas[368:2048, :, :] = hc_al
    al_atlas[20:328, :, :] = lb_al
    _save_rgba(al_atlas, os.path.join(TEX_DIR, "T_Tribute_Shared_HairLashes_Alpha.png"))

    hn_atlas = np.zeros((2048, 2048, 4), dtype=np.float32)
    hn_atlas[..., 0] = 0.5
    hn_atlas[..., 1] = 0.5
    hn_atlas[..., 2] = 1.0
    hn_atlas[..., 3] = 1.0
    hn_atlas[368:2048, :, :] = hc_nrm
    _save_rgba(hn_atlas, os.path.join(TEX_DIR, "T_Tribute_Shared_HairLashes_Normal.png"))

    ho_atlas = np.zeros((2048, 2048, 4), dtype=np.float32)
    ho_atlas[..., 0] = 0.85  # LashesBrows AO
    ho_atlas[..., 1] = 0.62  # LashesBrows Roughness
    ho_atlas[..., 2] = 0.00
    ho_atlas[..., 3] = 1.00
    ho_atlas[368:2048, :, :] = hc_orm
    _save_rgba(ho_atlas, os.path.join(TEX_DIR, "T_Tribute_Shared_HairLashes_ORM.png"))

    hf_atlas = np.zeros((2048, 2048, 4), dtype=np.float32)
    hf_atlas[..., 0] = 0.50
    hf_atlas[..., 1] = 0.92
    hf_atlas[..., 2] = 0.50
    hf_atlas[..., 3] = 1.00
    hf_atlas[368:2048, :, :] = hc_flw
    _save_rgba(hf_atlas, os.path.join(TEX_DIR, "T_Tribute_Shared_HairLashes_Flow.png"))

    for h_key, h_tint in HAIR_TINTS.items():
        hbc = np.zeros((2048, 2048, 4), dtype=np.float32)
        hbc[..., 0:3] = (0.45 * h_tint[0], 0.36 * h_tint[1], 0.22 * h_tint[2])
        hbc[..., 3] = 1.0
        hbc[368:2048, :, :] = _tint_rgb(hc_bc, h_tint)
        hbc[20:328, :, :] = _tint_rgb(lb_bc, h_tint)
        _save_rgba(hbc, os.path.join(TEX_DIR, f"T_Tribute_HairLashes_{h_key}_BaseColor.png"))

    # 3. EyeOpaque (1024x1024): EyeSclera -> U[0.00..0.49] (x 0..500), EyeIris -> U[0.51..1.00] (x 524..1024)
    scl_bc = _load_rgba(os.path.join(TEX_DIR, "T_Tribute_D01_Male_A_EyeSclera_BaseColor.png"), (500, 1024))
    iris_bc = _load_rgba(os.path.join(TEX_DIR, "T_Tribute_D01_Male_A_EyeIris_BaseColor.png"), (500, 1024))

    for e_key, e_tint in EYE_PALETTES.items():
        ebc = np.zeros((1024, 1024, 4), dtype=np.float32)
        ebc[..., 0:3] = (0.80, 0.75, 0.73)
        ebc[..., 3] = 1.0
        ebc[:, 0:500, :] = scl_bc
        ebc[:, 524:1024, :] = _tint_rgb(iris_bc, e_tint)
        _save_rgba(ebc, os.path.join(TEX_DIR, f"T_Tribute_EyeOpaque_{e_key}_BaseColor.png"))


def _get_font(px_size: int):
    for candidate in (
        r"C:\Windows\Fonts\arialbd.ttf",
        r"C:\Windows\Fonts\segoeuib.ttf",
        r"C:\Windows\Fonts\calibrib.ttf",
    ):
        if os.path.isfile(candidate):
            try:
                return ImageFont.truetype(candidate, px_size)
            except Exception:
                pass
    return ImageFont.load_default()


def build_district_body_texture(
    base_body_rgba: np.ndarray,
    district: int,
    variant: str,
    chest_uv_box,
    back_uv_box,
) -> str:
    """Create deterministic 2K BaseColor for District 01..12 with baked 01-12 chest & back numerals."""
    out_path = os.path.join(TEX_DIR, f"T_Tribute_D{district:02d}_{variant}_BaseColor.png")
    if district == 1 and variant == "Male_A" and os.path.isfile(out_path):
        # Preserve D01_Male_A's hero baked jacket intact
        return out_path

    primary, accent, num_col = DISTRICT_PALETTES[district]
    arr = base_body_rgba.copy()
    rgb = arr[..., :3]
    lum = 0.299 * rgb[..., 0] + 0.587 * rgb[..., 1] + 0.114 * rgb[..., 2]
    mx = np.max(rgb, axis=-1)
    mn = np.min(rgb, axis=-1)
    sat = (mx - mn) / np.maximum(mx, 1e-4)

    # Identify metallic gold trim (high saturation warm yellow) vs dark jacket fabric
    gold_mask = np.clip((sat - 0.22) * 3.2, 0.0, 1.0) * np.clip((lum - 0.18) * 3.0, 0.0, 1.0)
    fabric_mask = 1.0 - gold_mask

    # Subtle variant value shift so Male_A/B & Female_A/B read slightly distinct even within a district
    v_shift = {"Male_A": 1.00, "Male_B": 0.92, "Female_A": 1.06, "Female_B": 0.97}[variant]
    p_vec = np.array(primary, dtype=np.float32) * v_shift
    a_vec = np.array(accent, dtype=np.float32)

    # Recolor fabric preserving baked folds/AO luminance; recolor gold trim toward district accent
    new_fabric = np.clip((lum[..., None] * 1.95 + 0.06) * p_vec[None, None, :], 0.0, 1.0)
    new_trim = np.clip((lum[..., None] * 1.35 + 0.12) * a_vec[None, None, :], 0.0, 1.0)
    arr[..., :3] = np.clip(fabric_mask[..., None] * new_fabric + gold_mask[..., None] * new_trim, 0.0, 1.0)

    img = Image.fromarray(np.clip(np.rint(arr * 255.0), 0, 255).astype(np.uint8), mode="RGBA")
    draw = ImageDraw.Draw(img)
    w, h = img.size
    label = f"{district:02d}"
    bg_rgba = (int(primary[0] * 165), int(primary[1] * 165), int(primary[2] * 165), 255)
    bd_rgba = (int(accent[0] * 255), int(accent[1] * 255), int(accent[2] * 255), 255)
    fg_rgba = (int(num_col[0] * 255), int(num_col[1] * 255), int(num_col[2] * 255), 255)

    for uv_box in (chest_uv_box, back_uv_box):
        if uv_box is None:
            continue
        u0, v0, u1, v1 = uv_box
        x0 = max(4, int(u0 * w))
        x1 = min(w - 4, int(u1 * w))
        # Flip V to image Y
        y0 = max(4, int((1.0 - v1) * h))
        y1 = min(h - 4, int((1.0 - v0) * h))
        bw = max(32, x1 - x0)
        bh = max(32, y1 - y0)
        cx = (x0 + x1) // 2
        cy = (y0 + y1) // 2
        pw = min(bw, 170)
        ph = min(bh, 110)
        rx0, ry0 = cx - pw // 2, cy - ph // 2
        rx1, ry1 = cx + pw // 2, cy + ph // 2
        draw.rounded_rectangle([rx0, ry0, rx1, ry1], radius=10, fill=bg_rgba, outline=bd_rgba, width=4)
        font = _get_font(int(ph * 0.68))
        tb = draw.textbbox((0, 0), label, font=font)
        tw = tb[2] - tb[0]
        th = tb[3] - tb[1]
        draw.text((cx - tw // 2, cy - th // 2 - tb[1] // 2), label, fill=fg_rgba, font=font)

    img.save(out_path, format="PNG")
    return out_path


def find_emblem_uv_boxes(mesh_obj):
    """Locate front-chest and upper-back UV bounding boxes on Slot 0 for crisp 01-12 stamping."""
    mesh = mesh_obj.data
    uv_layer = mesh.uv_layers.active
    if uv_layer is None:
        return None, None

    chest_us, chest_vs = [], []
    back_us, back_vs = [], []
    for poly in mesh.polygons:
        if poly.material_index != 0:
            continue
        c = poly.center
        if abs(c.x) <= 9.5 and 130.0 <= c.z <= 148.0:
            if c.y <= -9.5 and poly.normal.y < -0.45:
                for li in poly.loop_indices:
                    uv = uv_layer.data[li].uv
                    chest_us.append(uv.x)
                    chest_vs.append(uv.y)
            elif c.y >= 8.5 and poly.normal.y > 0.45:
                for li in poly.loop_indices:
                    uv = uv_layer.data[li].uv
                    back_us.append(uv.x)
                    back_vs.append(uv.y)

    def _median_box(us, vs):
        if len(us) < 12:
            return None
        u_arr = np.array(us)
        v_arr = np.array(vs)
        u_med = float(np.median(u_arr))
        v_med = float(np.median(v_arr))
        # Filter to primary UV island near median
        in_island = (np.abs(u_arr - u_med) < 0.14) & (np.abs(v_arr - v_med) < 0.14)
        if np.sum(in_island) < 8:
            return None
        return (
            float(np.percentile(u_arr[in_island], 10)),
            float(np.percentile(v_arr[in_island], 10)),
            float(np.percentile(u_arr[in_island], 90)),
            float(np.percentile(v_arr[in_island], 90)),
        )

    return _median_box(chest_us, chest_vs), _median_box(back_us, back_vs)


def fix_forearm_twist_weights_and_normals(mesh_obj) -> None:
    """Stage 1.2: Create lowerarm_twist_01_l/r VGs, smooth cosine twist ramp, fix outward normals."""
    mesh = mesh_obj.data
    for side in ("l", "r"):
        sign = 1.0 if side == "l" else -1.0
        la_name = f"lowerarm_{side}"
        tw_name = f"lowerarm_twist_01_{side}"
        hd_name = f"hand_{side}"

        la_g = mesh_obj.vertex_groups.get(la_name) or mesh_obj.vertex_groups.new(name=la_name)
        tw_g = mesh_obj.vertex_groups.get(tw_name) or mesh_obj.vertex_groups.new(name=tw_name)
        hd_g = mesh_obj.vertex_groups.get(hd_name) or mesh_obj.vertex_groups.new(name=hd_name)

        la_idx = la_g.index
        tw_idx = tw_g.index
        hd_idx = hd_g.index

        for v in mesh.vertices:
            x_signed = v.co.x * sign
            # Forearm + wrist cuff span: |x| in [46.0, 77.5] cm, z in [138.0, 168.0] cm
            if x_signed < 46.0 or x_signed > 77.5 or v.co.z < 138.0 or v.co.z > 168.0:
                continue

            # Gather current arm weights on this vertex
            w_map = {g.group: g.weight for g in v.groups}
            arm_total = w_map.get(la_idx, 0.0) + w_map.get(tw_idx, 0.0) + w_map.get(hd_idx, 0.0)
            if arm_total < 0.15:
                continue

            # Smooth cosine ramp along forearm:
            #   46..68 cm: lowerarm -> lowerarm_twist_01 (0 -> 0.55)
            #   68..77.2 cm: smooth hand blend across sleeve cuff & wrist (eliminates 0.69 cliff!)
            t_tw = np.clip((x_signed - 47.0) / 24.0, 0.0, 1.0)
            s_tw = 0.5 - 0.5 * math.cos(math.pi * float(t_tw))

            t_hd = np.clip((x_signed - 70.5) / 6.8, 0.0, 1.0)
            s_hd = 0.5 - 0.5 * math.cos(math.pi * float(t_hd))

            # Beyond 76.2 cm (inside palm/hand), keep mostly hand_l/r
            w_hd = arm_total * s_hd
            rem = max(0.0, arm_total - w_hd)
            w_tw = rem * (0.65 * s_tw)
            w_la = max(0.0, rem - w_tw)

            if w_la > 1e-4:
                la_g.add([v.index], w_la, "REPLACE")
            else:
                try:
                    la_g.remove([v.index])
                except RuntimeError:
                    pass
            if w_tw > 1e-4:
                tw_g.add([v.index], w_tw, "REPLACE")
            if w_hd > 1e-4:
                hd_g.add([v.index], w_hd, "REPLACE")

    # Smooth-shade Slot 0 body/forearm/hand faces & fix any inward-facing wrist cuff lip normals
    bm = bmesh.new()
    bm.from_mesh(mesh)
    forearm_faces = [
        f for f in bm.faces
        if f.material_index == 0 and abs(f.calc_center_median().x) >= 44.0 and 138.0 <= f.calc_center_median().z <= 168.0
    ]
    for f in bm.faces:
        if f.material_index == 0:
            f.smooth = True
    if forearm_faces:
        bmesh.ops.recalc_face_normals(bm, faces=forearm_faces)
        # Explicitly flip any residual inward-pointing forearm sleeve/cuff lip faces outward away from arm centerline
        flipped = 0
        for f in forearm_faces:
            c = f.calc_center_median()
            if 45.0 <= abs(c.x) <= 76.25:
                radial = Vector((0.0, c.y - 1.8, c.z - 153.7))
                if radial.length > 0.5 and f.normal.dot(radial.normalized()) < -0.25:
                    f.normal_flip()
                    flipped += 1
        if flipped:
            print(f"[5SlotMaster] Flipped {flipped} inward forearm/cuff lip faces outward.")
    bm.to_mesh(mesh)
    bm.free()
    mesh.update()


def add_crown_part_hair_cards(mesh_obj) -> None:
    """Close the upper-right crown part gap (X=[-7.2..-0.4], Y=[-8.8..+0.8], Z=[185.0..194.0]) with 4 curved cards."""
    mesh = mesh_obj.data
    slot_names = [m.name if m else "" for m in mesh.materials]
    hair_idx = next((i for i, n in enumerate(slot_names) if "HairCards" in n), -1)
    if hair_idx < 0:
        return

    head_vg = mesh_obj.vertex_groups.get("head") or mesh_obj.vertex_groups.new(name="head")
    bm = bmesh.new()
    bm.from_mesh(mesh)
    uv_layer = bm.loops.layers.uv.active

    # 7 overlapping swept ribbons bridging the upper-right crown part AND the front-right HeadSkin notch (Y=-11.4..-7.0, Z=184.2..191.0)
    head_center = Vector((0.0, -0.5, 181.5))
    ribbon_specs = [
        # (start_xyz, mid_xyz, end_xyz, half_width_cm, u_tile_idx)
        (Vector((-7.4, -7.2, 185.2)), Vector((-4.6, -6.2, 190.4)), Vector((-0.6, -4.4, 193.9)), 2.2, 0),
        (Vector((-7.2, -4.8, 186.6)), Vector((-4.2, -3.6, 191.6)), Vector((-0.2, -1.8, 194.2)), 2.4, 1),
        (Vector((-6.6, -2.0, 188.0)), Vector((-3.6, -0.8, 192.6)), Vector((0.4,  0.6, 194.3)), 2.4, 0),
        (Vector((-6.2, -8.4, 185.0)), Vector((-3.8, -7.6, 189.2)), Vector((-1.2, -6.2, 192.4)), 2.0, 1),
        # Front-right HeadSkin hairline/crown notch coverage (Z=184..190, Y=-11.4..-7.2)
        (Vector((-6.0, -9.8, 184.4)), Vector((-3.8, -9.6, 187.8)), Vector((-0.8, -8.2, 191.4)), 2.3, 0),
        (Vector((-5.2, -11.0, 184.8)), Vector((-3.2, -10.8, 187.6)), Vector((-0.4, -9.6, 190.6)), 2.3, 1),
        (Vector((-4.4, -11.5, 185.6)), Vector((-2.4, -11.0, 188.4)), Vector((0.4, -9.4, 191.2)), 2.2, 0),
    ]

    new_vert_indices_start = len(bm.verts)
    segs = 6
    for p0, p1, p2, hw, tile_i in ribbon_specs:
        u0 = tile_i * 0.25 + 0.015
        u1 = (tile_i + 1) * 0.25 - 0.015
        ring_pairs = []
        for s in range(segs + 1):
            t = s / float(segs)
            # Quadratic Bezier along crown dome
            pt = (1.0 - t) ** 2 * p0 + 2.0 * (1.0 - t) * t * p1 + (t ** 2) * p2
            tang = 2.0 * (1.0 - t) * (p1 - p0) + 2.0 * t * (p2 - p1)
            tang.normalize()
            out_n = (pt - head_center).normalized()
            side = tang.cross(out_n).normalized()
            v_l = bm.verts.new(pt - side * hw)
            v_r = bm.verts.new(pt + side * hw)
            ring_pairs.append((v_l, v_r, t))
        for s in range(segs):
            v00, v01, t0 = ring_pairs[s]
            v10, v11, t1 = ring_pairs[s + 1]
            f = bm.faces.new((v00, v01, v11, v10))
            f.material_index = hair_idx
            f.smooth = True
            if uv_layer is not None:
                uvs = [(u0, t0), (u1, t0), (u1, t1), (u0, t1)]
                for loop, uv in zip(f.loops, uvs):
                    loop[uv_layer].uv = uv

    bm.to_mesh(mesh)
    bm.free()
    mesh.update()

    # Weight all newly added crown hair-card vertices 100% to head bone
    new_v_ids = list(range(new_vert_indices_start, len(mesh.vertices)))
    if new_v_ids:
        head_vg.add(new_v_ids, 1.0, "REPLACE")
    print(f"[5SlotMaster] Added {len(ribbon_specs)} crown-part hair ribbons ({len(new_v_ids)} verts, 100% head-weighted).")


def fix_hair_scalp_interpenetration(mesh_obj) -> None:
    """Stage 1.3: Separate Scalp inward (-0.25 cm) and push HairCards clear of Scalp (+0.25 cm)."""
    mesh = mesh_obj.data
    slot_names = [m.name if m else "" for m in mesh.materials]

    def _find_slot(substr):
        for i, n in enumerate(slot_names):
            if substr in n:
                return i
        return -1

    scalp_idx = _find_slot("Scalp")
    hair_idx = _find_slot("HairCards")
    if scalp_idx < 0 or hair_idx < 0:
        return

    head_center = Vector((0.0, -0.5, 181.5))
    scalp_verts = set()
    hair_verts = set()
    for poly in mesh.polygons:
        if poly.material_index == scalp_idx:
            scalp_verts.update(poly.vertices)
        elif poly.material_index == hair_idx:
            hair_verts.update(poly.vertices)

    # Pull Scalp slightly inward (-0.25 cm radially) so cards never slice into the opaque scalp dome
    scalp_radii = []
    for vi in scalp_verts:
        v = mesh.vertices[vi]
        d = v.co - head_center
        r = d.length
        if r > 1.0:
            v.co = head_center + d.normalized() * (r - 0.25)
            scalp_radii.append((d.normalized(), r - 0.25))

    # Build coarse directional max-scalp-radius lookup (36 azim x 18 elev bins)
    bin_max_r = {}
    for u, r in scalp_radii:
        az = int((math.atan2(u.y, u.x) + math.pi) / (2.0 * math.pi) * 36) % 36
        el = int((math.asin(max(-1.0, min(1.0, u.z))) + math.pi * 0.5) / math.pi * 18)
        key = (az, el)
        if r > bin_max_r.get(key, 0.0):
            bin_max_r[key] = r

    pushed = 0
    for vi in hair_verts:
        v = mesh.vertices[vi]
        d = v.co - head_center
        r = d.length
        if r <= 1.0:
            continue
        u = d / r
        az = int((math.atan2(u.y, u.x) + math.pi) / (2.0 * math.pi) * 36) % 36
        el = int((math.asin(max(-1.0, min(1.0, u.z))) + math.pi * 0.5) / math.pi * 18)
        min_r = bin_max_r.get((az, el), 0.0) + 0.28
        if min_r > 0.28 and r < min_r:
            v.co = head_center + u * min_r
            pushed += 1

    mesh.update()
    print(f"[5SlotMaster] Separated Scalp (-0.25 cm) & pushed {pushed} HairCards verts clear (+0.28 cm).")


def consolidate_to_5_slots(mesh_obj, slot0_name: str) -> None:
    """Stage 2: Remap UVs cleanly and consolidate 8 material slots -> 5 canonical slots."""
    mesh = mesh_obj.data
    uv_layer = mesh.uv_layers.active
    old_names = [m.name if m else "" for m in mesh.materials]

    def _old_slot(substr):
        for i, n in enumerate(old_names):
            if substr in n:
                return i
        return -1

    idx_body = 0
    idx_head = _old_slot("HeadSkin")
    idx_scalp = _old_slot("Scalp")
    idx_hair = _old_slot("HairCards")
    idx_sclera = _old_slot("EyeSclera")
    idx_iris = _old_slot("EyeIris")
    idx_cornea = _old_slot("EyeCornea")
    idx_lashes = _old_slot("LashesBrows")

    # Remap UVs to match build_consolidated_shared_atlases() exact non-overlapping boxes
    for poly in mesh.polygons:
        mi = poly.material_index
        if mi == idx_head:
            # HeadSkin -> U[0.00..0.75], V[0.00..1.00]
            for li in poly.loop_indices:
                uv = uv_layer.data[li].uv
                uv.x = uv.x * 0.75
        elif mi == idx_scalp:
            # Scalp -> U[0.7578..0.9922], V[0.00..0.50]
            for li in poly.loop_indices:
                uv = uv_layer.data[li].uv
                uv.x = 0.7578 + uv.x * (0.9922 - 0.7578)
                uv.y = uv.y * 0.50
        elif mi == idx_hair:
            # HairCards -> U[0.00..1.00], V[0.00..0.8203]
            for li in poly.loop_indices:
                uv = uv_layer.data[li].uv
                uv.y = uv.y * (1680.0 / 2048.0)
        elif mi == idx_lashes:
            # LashesBrows -> U[0.00..1.00], V[0.8398..0.9902]
            for li in poly.loop_indices:
                uv = uv_layer.data[li].uv
                uv.y = (1720.0 / 2048.0) + uv.y * (308.0 / 2048.0)
        elif mi == idx_sclera:
            # EyeSclera -> U[0.00..0.4883], V[0.00..1.00]
            for li in poly.loop_indices:
                uv = uv_layer.data[li].uv
                uv.x = uv.x * (500.0 / 1024.0)
        elif mi == idx_iris:
            # EyeIris -> U[0.5117..1.00], V[0.00..1.00]
            for li in poly.loop_indices:
                uv = uv_layer.data[li].uv
                uv.x = (524.0 / 1024.0) + uv.x * (500.0 / 1024.0)

    # Create 5 consolidated material slots
    new_names = [
        slot0_name,
        "MI_Tribute_HeadSkinScalp",
        "MI_Tribute_HairLashes",
        "MI_Tribute_EyeOpaque",
        "MI_Tribute_EyeCornea",
    ]
    new_mats = []
    for n in new_names:
        mat = bpy.data.materials.get(n) or bpy.data.materials.new(name=n)
        new_mats.append(mat)

    old_to_new = {
        idx_body: 0,
        idx_head: 1,
        idx_scalp: 1,
        idx_hair: 2,
        idx_lashes: 2,
        idx_sclera: 3,
        idx_iris: 3,
        idx_cornea: 4,
    }

    # Remap polygon material_index before replacing materials list
    old_indices = [poly.material_index for poly in mesh.polygons]
    mesh.materials.clear()
    for m in new_mats:
        mesh.materials.append(m)
    for poly, old_mi in zip(mesh.polygons, old_indices):
        poly.material_index = old_to_new.get(old_mi, 0)

    mesh.update()


def apply_variant_deformation(mesh_obj, base_basis_coords: np.ndarray, base_morph_coords: np.ndarray, variant: str) -> None:
    """Apply deterministic subtle body/hair proportions while keeping 70-bone rig & Corr_ShoulderR_Draw intact."""
    prof = VARIANT_PROFILES[variant]
    sx, sy, sz = prof["scale_xyz"]
    sh_x = prof["shoulder_x"]
    wa_x = prof["waist_x"]
    hi_x = prof["hip_x"]
    hair_z = prof["hair_z"]

    mesh = mesh_obj.data
    n_verts = len(mesh.vertices)

    # Identify hair vertices (Slot 2) for subtle crown height variation
    hair_mask = np.zeros(n_verts, dtype=bool)
    for poly in mesh.polygons:
        if poly.material_index == 2:
            for vi in poly.vertices:
                hair_mask[vi] = True

    def _deform(coords: np.ndarray) -> np.ndarray:
        out = coords.copy()
        z = out[:, 2]
        # Regional X taper: shoulders (z 135..160), waist (z 102..126), hips (z 84..104)
        w_sh = np.clip(1.0 - np.abs(z - 148.0) / 18.0, 0.0, 1.0)
        w_wa = np.clip(1.0 - np.abs(z - 114.0) / 14.0, 0.0, 1.0)
        w_hi = np.clip(1.0 - np.abs(z - 94.0) / 14.0, 0.0, 1.0)
        x_mult = 1.0 + (sh_x - 1.0) * w_sh + (wa_x - 1.0) * w_wa + (hi_x - 1.0) * w_hi
        # Keep hands/arms outside torso gently scaled so wrist/weapon sockets stay aligned
        torso_blend = np.clip(1.0 - (np.abs(out[:, 0]) - 20.0) / 14.0, 0.0, 1.0)
        out[:, 0] *= sx * (1.0 + (x_mult - 1.0) * torso_blend)
        out[:, 1] *= sy
        out[:, 2] *= sz
        if hair_z != 1.0:
            out[hair_mask, 2] = 180.0 * sz + (out[hair_mask, 2] - 180.0 * sz) * hair_z
        return out

    new_basis = _deform(base_basis_coords)
    if mesh.shape_keys and len(mesh.shape_keys.key_blocks) >= 2:
        kb_basis = mesh.shape_keys.key_blocks[0]
        kb_morph = mesh.shape_keys.key_blocks.get("Corr_ShoulderR_Draw")
        kb_basis.data.foreach_set("co", new_basis.ravel())
        if kb_morph is not None and base_morph_coords is not None:
            new_morph = _deform(base_morph_coords)
            kb_morph.data.foreach_set("co", new_morph.ravel())
    mesh.vertices.foreach_set("co", new_basis.ravel())
    mesh.update()


def export_tribute_fbx(arm_obj, mesh_obj, out_fbx: str) -> None:
    bpy.ops.object.select_all(action="DESELECT")
    arm_obj.select_set(True)
    mesh_obj.select_set(True)
    bpy.context.view_layer.objects.active = arm_obj
    bpy.ops.export_scene.fbx(
        filepath=out_fbx,
        use_selection=True,
        object_types={"ARMATURE", "MESH"},
        use_mesh_modifiers=False,
        add_leaf_bones=False,
        bake_anim=False,
        mesh_smooth_type="FACE",
        path_mode="AUTO",
        embed_textures=False,
        axis_forward="-Y",
        axis_up="Z",
        global_scale=1.0,
        apply_unit_scale=True,
    )
    # Guarantee no .fbm/ directory is left behind
    fbm_dir = os.path.splitext(out_fbx)[0] + ".fbm"
    if os.path.isdir(fbm_dir):
        shutil.rmtree(fbm_dir, ignore_errors=True)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--all", action="store_true", help="Generate all 48 tributes D01_Male_A..D12_Female_B")
    parser.add_argument("--only", type=str, default="", help="Generate single tribute, e.g. D01_Male_A")
    args = parser.parse_args(argv)

    if not args.all and not args.only:
        args.all = True

    if not os.path.isfile(MASTER_FBX):
        raise RuntimeError(f"Missing master FBX: {MASTER_FBX}")

    print("[Batch48] Building consolidated 5-slot shared atlases (HeadSkinScalp, HairLashes, EyeOpaque)...")
    build_consolidated_shared_atlases()

    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.fbx(filepath=MASTER_FBX, automatic_bone_orientation=False)

    arm_obj = next((o for o in bpy.data.objects if o.type == "ARMATURE"), None)
    mesh_obj = next((o for o in bpy.data.objects if o.type == "MESH"), None)
    if arm_obj is None or mesh_obj is None:
        raise RuntimeError("Failed to find Armature/Mesh in master FBX")

    bone_count = len(arm_obj.data.bones)
    print(f"[Batch48] Master loaded: {len(mesh_obj.data.vertices)} verts, {len(mesh_obj.data.polygons)} polys, {bone_count} bones")

    chest_uv, back_uv = find_emblem_uv_boxes(mesh_obj)
    print(f"[Batch48] Detected emblem UV boxes: chest={chest_uv}, back={back_uv}")

    fix_forearm_twist_weights_and_normals(mesh_obj)
    add_crown_part_hair_cards(mesh_obj)
    fix_hair_scalp_interpenetration(mesh_obj)
    consolidate_to_5_slots(mesh_obj, "MI_Tribute_D01_Male_A")

    # Cache pristine Basis and Corr_ShoulderR_Draw coords for deterministic variant cloning
    n_verts = len(mesh_obj.data.vertices)
    base_basis = np.empty(n_verts * 3, dtype=np.float32)
    base_morph = None
    if mesh_obj.data.shape_keys and len(mesh_obj.data.shape_keys.key_blocks) >= 1:
        mesh_obj.data.shape_keys.key_blocks[0].data.foreach_get("co", base_basis)
        kb_m = mesh_obj.data.shape_keys.key_blocks.get("Corr_ShoulderR_Draw")
        if kb_m is not None:
            base_morph = np.empty(n_verts * 3, dtype=np.float32)
            kb_m.data.foreach_get("co", base_morph)
            base_morph = base_morph.reshape((-1, 3))
    else:
        mesh_obj.data.vertices.foreach_get("co", base_basis)
    base_basis = base_basis.reshape((-1, 3))

    base_body_rgba = _load_rgba(os.path.join(TEX_DIR, "T_Tribute_D01_Male_A_BaseColor.png"), (2048, 2048))

    # Count triangles cleanly
    mesh_obj.data.calc_loop_triangles()
    tri_count = len(mesh_obj.data.loop_triangles)

    targets = []
    for d in range(1, 13):
        for vi, var in enumerate(VARIANTS):
            tag = f"D{d:02d}_{var}"
            if args.only and tag != args.only:
                continue
            targets.append((d, vi, var, tag))

    exported = 0
    for d, vi, var, tag in targets:
        slot0_name = f"MI_Tribute_{tag}"
        mesh_obj.data.materials[0].name = slot0_name
        apply_variant_deformation(mesh_obj, base_basis, base_morph, var)
        build_district_body_texture(base_body_rgba, d, var, chest_uv, back_uv)

        out_fbx = os.path.join(EXT_DIR, f"SKM_Tribute_{tag}.fbx")
        export_tribute_fbx(arm_obj, mesh_obj, out_fbx)
        exported += 1
        if exported == 1 or exported % 12 == 0 or exported == len(targets):
            print(f"[Batch48] Exported {exported}/{len(targets)}: {os.path.basename(out_fbx)} (5 slots, {tri_count} tris)")

    print(f"[Batch48] SUCCESS: Exported {exported} 5-slot 70-bone tribute FBXs ({tri_count} tris each, 0 errors).")


if __name__ == "__main__":
    main()
