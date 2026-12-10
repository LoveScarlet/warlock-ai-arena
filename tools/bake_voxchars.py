# -*- coding: utf-8 -*-
"""Bake Warlock-edition 2-row pixel sprite sheets (Row 0 = idle, Row 1 = staff-swing cast)
plus exact per-angle staff-tip screen offsets so spells always emit directly from the staff crystal!
"""
import base64
import io
import json
import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

VOX_SRC = Path(__file__).resolve().parent.parent / "renderer" / "voxlib"
ROOT = Path(__file__).resolve().parent.parent
OUT_DIR = ROOT / "workspace" / "assets" / "sprites"
OUT_JS = ROOT / "workspace" / "assets" / "sprites_data.js"

sys.path.insert(0, str(VOX_SRC))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import voxkit  # noqa: E402
import voxchars  # noqa: E402
from vox_warlock import equip_warlock, build_minimax4  # noqa: E402

FRAME_SIZE = 76
ANGLES_DEG = [0, 45, 90, 135, 180, 225, 270, 315]
ELEV_DEG = 32.0
SCALE_DIV = 31.0  # Extra margin so forward-thrust staff never clips!
FACE_NORMALS = np.array([
    [1, 0, 0], [-1, 0, 0],
    [0, 1, 0], [0, -1, 0],
    [0, 0, 1], [0, 0, -1],
], dtype=float)
LIGHT_DIR = np.array([0.40, -0.50, 0.77], dtype=float)
LIGHT_DIR /= np.linalg.norm(LIGHT_DIR)


def hex_to_rgb(h):
    h = h.lstrip("#")
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16))


def project_point(vx, vy, vz, yaw_deg, elev_deg=ELEV_DEG, size=FRAME_SIZE):
    yaw = math.radians(yaw_deg)
    elev = math.radians(elev_deg)
    cy, sy = math.cos(yaw), math.sin(yaw)
    ce, se = math.cos(elev), math.sin(elev)
    scale = size / SCALE_DIV
    cx = size * 0.50
    cy_base = size * 0.84
    rx = vx * cy - vy * sy
    ry = vx * sy + vy * cy
    sx = cx + rx * scale
    sy_2d = cy_base - (vz * ce + ry * se) * scale
    return sx, sy_2d


def extract_quads(model):
    quads = []
    skip_parts = {"face_tight", "face_happy"}
    for name, part in model.parts.items():
        if name in skip_parts:
            continue
        vox = part.vox
        is_staff = (name == "warlock_staff")
        for (x, y, z), c in vox.items():
            for d, (dx, dy, dz) in enumerate(voxkit.DIRS):
                if (x + dx, y + dy, z + dz) in vox:
                    continue
                col_hex = part.paint.get((x, y, z, d), c)
                rgb = hex_to_rgb(col_hex)
                corners = np.array(
                    [[x + a, y + b, z + e] for (a, b, e) in voxkit._QUAD[d]],
                    dtype=float,
                )
                quads.append((corners, FACE_NORMALS[d], rgb, False, is_staff and (z >= 14 or y <= -8)))
        for (x0, x1, y0, y1, z0, z1, c) in part.slabs:
            rgb = hex_to_rgb(c)
            is_face = name.startswith("face_")
            for d in range(6):
                corners = np.array(
                    [[x1 if a else x0, y1 if b else y0, z1 if e else z0] for (a, b, e) in voxkit._QUAD[d]],
                    dtype=float,
                )
                quads.append((corners, FACE_NORMALS[d], rgb, is_face, False))
    return quads


def render_angle(quads, yaw_deg, elev_deg=ELEV_DEG, size=FRAME_SIZE):
    yaw = math.radians(yaw_deg)
    elev = math.radians(elev_deg)
    cy, sy = math.cos(yaw), math.sin(yaw)
    ce, se = math.cos(elev), math.sin(elev)

    cam_fwd = np.array([0.0, ce, -se])
    scale = size / SCALE_DIV
    cx = size * 0.50
    cy_base = size * 0.84

    draw_list = []
    for corners, normal, rgb, is_face, is_emissive in quads:
        rx = corners[:, 0] * cy - corners[:, 1] * sy
        ry = corners[:, 0] * sy + corners[:, 1] * cy
        rz = corners[:, 2]

        nx = normal[0] * cy - normal[1] * sy
        ny = normal[0] * sy + normal[1] * cy
        nz = normal[2]
        facing = nx * cam_fwd[0] + ny * cam_fwd[1] + nz * cam_fwd[2]
        if facing >= 0.001:
            continue

        sx = cx + rx * scale
        sy_2d = cy_base - (rz * ce + ry * se) * scale
        depth = float(np.mean(ry * ce - rz * se))
        if is_face:
            depth -= 0.20

        if is_emissive:
            r = min(255, int(rgb[0] * 1.18))
            g = min(255, int(rgb[1] * 1.18))
            b = min(255, int(rgb[2] * 1.18))
        else:
            ndotl = max(0.0, nx * LIGHT_DIR[0] + ny * LIGHT_DIR[1] + nz * LIGHT_DIR[2])
            shade = 0.62 + 0.44 * ndotl
            if nz > 0.5:
                shade *= 1.05
            elif nz < -0.5:
                shade *= 0.80
            r = min(255, int(rgb[0] * shade))
            g = min(255, int(rgb[1] * shade))
            b = min(255, int(rgb[2] * shade))
        pts = [(float(sx[i]), float(sy_2d[i])) for i in range(4)]
        draw_list.append((depth, pts, (r, g, b, 255)))

    draw_list.sort(key=lambda item: -item[0])

    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    dr = ImageDraw.Draw(img)
    for _, pts, col in draw_list:
        dr.polygon(pts, fill=col)

    arr = np.array(img)
    alpha = arr[:, :, 3] > 120
    arr[:, :, 3] = np.where(alpha, 255, 0)
    arr[~alpha, :3] = 0

    pad = np.pad(alpha, 1, mode="constant", constant_values=False)
    dilated = pad[:-2, 1:-1] | pad[2:, 1:-1] | pad[1:-1, :-2] | pad[1:-1, 2:]
    outline = dilated & (~alpha)
    arr[outline] = [18, 12, 26, 255]
    return Image.fromarray(arr, "RGBA")


def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    bundle = {}

    # Compute normalized staff-tip offsets (relative to feet center (0.50, 0.84) in frame coords)
    cast_tip_offsets = []
    for deg in ANGLES_DEG:
        sx, sy = project_point(4.0, -9.5, 14.5, deg, ELEV_DEG, FRAME_SIZE)
        cast_tip_offsets.append([
            round((sx - FRAME_SIZE * 0.50) / FRAME_SIZE, 4),
            round((sy - FRAME_SIZE * 0.84) / FRAME_SIZE, 4),
        ])

    all_keys = list(voxchars.ALL) + ["minimax4"]
    for key in all_keys:
        if key == "minimax4":
            theme_col = "#EE5566"
            label_name = "MiniMax 4"
            m_idle = equip_warlock(build_minimax4(), theme_hex=theme_col, pose="idle", keep_hat=True)
            m_cast = equip_warlock(build_minimax4(), theme_hex=theme_col, pose="cast", keep_hat=True)
        else:
            mod = voxchars.mod(key)
            theme_col = getattr(mod, "COLOR", "#ff8844")
            label_name = getattr(mod, "LABEL", key)
            m_idle = equip_warlock(mod.build(team=None), theme_hex=theme_col, pose="idle")
            m_cast = equip_warlock(mod.build(team=None), theme_hex=theme_col, pose="cast")
        q_idle = extract_quads(m_idle)
        q_cast = extract_quads(m_cast)

        # 2-row sprite sheet: row 0 = idle, row 1 = staff-swing cast!
        sheet = Image.new("RGBA", (FRAME_SIZE * len(ANGLES_DEG), FRAME_SIZE * 2), (0, 0, 0, 0))
        for idx, deg in enumerate(ANGLES_DEG):
            sheet.paste(render_angle(q_idle, deg), (idx * FRAME_SIZE, 0))
            sheet.paste(render_angle(q_cast, deg), (idx * FRAME_SIZE, FRAME_SIZE))

        sheet_path = OUT_DIR / f"{key}.png"
        sheet.save(sheet_path)

        card = render_angle(q_cast, -28.0, elev_deg=20.0, size=FRAME_SIZE)
        card.save(OUT_DIR / f"{key}_card.png")

        buf = io.BytesIO()
        sheet.save(buf, format="PNG", optimize=True)
        b64 = base64.b64encode(buf.getvalue()).decode("ascii")

        buf_c = io.BytesIO()
        card.save(buf_c, format="PNG", optimize=True)
        b64_c = base64.b64encode(buf_c.getvalue()).decode("ascii")

        bundle[key] = {
            "label": label_name,
            "color": theme_col,
            "frameSize": FRAME_SIZE,
            "rows": 2,
            "angles": ANGLES_DEG,
            "castTips": cast_tip_offsets,
            "sheet": "data:image/png;base64," + b64,
            "card": "data:image/png;base64," + b64_c,
        }
        print(f"Baked 2-row Warlock {key:10s} ({bundle[key]['label']})")

    OUT_JS.write_text(
        "// Auto-generated 2-row Warlock pixel sprites (row0=idle, row1=staff-swing cast) + exact staffTip offsets\n"
        "window.WARLOCK_VOX_SPRITES = " + json.dumps(bundle, ensure_ascii=False) + ";\n",
        encoding="utf-8",
    )
    print(f"Wrote JS bundle: {OUT_JS} ({OUT_JS.stat().st_size // 1024} KB)")


if __name__ == "__main__":
    main()
