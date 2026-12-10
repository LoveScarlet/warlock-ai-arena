# -*- coding: utf-8 -*-
"""Warlock outfit upgrade layer for meow-ai-arena voxchars (pure Python, no Blender).

Supports two poses:
  - pose="idle": standing with wizard hat, flowing cloak, and vertical glowing arcane staff.
  - pose="cast": dynamic staff-swing casting pose! Staff thrust forward & diagonally raised
                 with an enlarged radiant magic flare at the crystal tip, cloak billowing back.
"""
import sys
from pathlib import Path

VOX_SRC = Path(__file__).resolve().parent.parent / "renderer" / "voxlib"
if str(VOX_SRC) not in sys.path:
    sys.path.insert(0, str(VOX_SRC))

import voxkit  # noqa: E402


def _darken(hex_col, factor=0.42):
    h = hex_col.lstrip("#")
    r = max(12, int(int(h[0:2], 16) * factor))
    g = max(12, int(int(h[2:4], 16) * factor))
    b = max(16, int(int(h[4:6], 16) * factor))
    return f"#{r:02X}{g:02X}{b:02X}"


def _brighten(hex_col, mix=0.45):
    h = hex_col.lstrip("#")
    r = min(255, int(int(h[0:2], 16) + (255 - int(h[0:2], 16)) * mix))
    g = min(255, int(int(h[2:4], 16) + (255 - int(h[2:4], 16)) * mix))
    b = min(255, int(int(h[4:6], 16) + (255 - int(h[4:6], 16)) * mix))
    return f"#{r:02X}{g:02X}{b:02X}"


def equip_warlock(model, theme_hex="#E8459B", pose="idle", keep_hat=False):
    """Equip wizard hat (unless keep_hat=True), cloak, and arcane staff (idle or forward staff-swing cast pose)."""
    hz = model.hz
    hat_dark = _darken(theme_hex, 0.30)
    hat_mid = _darken(theme_hex, 0.48)
    cloak_dark = _darken(theme_hex, 0.34)
    gold = "#F6C945"
    gem_hi = _brighten(theme_hex, 0.55)
    wood_dark = "#4A2E1B"
    wood_mid = "#6B4226"

    head_part = model.parts.get("head")
    top_z = hz + 7
    if head_part and head_part.vox:
        center_zs = [z for (x, y, z) in head_part.vox if -2 <= x <= 2 and -2 <= y <= 2]
        if center_zs:
            top_z = max(center_zs) + 1

    # 1. Pointed Warlock Wizard Hat (disabled per user request)
    if False and not keep_hat:
        hat = model.part("warlock_hat", (0, 0, top_z))
        hat.box(-4, 4, -3, 5, top_z, top_z + 1, hat_dark)
        hat.chamfer(-4, 4, -3, 5, top_z, top_z + 1)
        hat.box(-3, 3, -2, 4, top_z + 1, top_z + 2, theme_hex)
        hat.chamfer(-3, 3, -2, 4, top_z + 1, top_z + 2)
        hat.box(-1, 1, -2, -1, top_z + 1, top_z + 2, gold)
        hat.box(-2, 2, -1, 3, top_z + 2, top_z + 4, hat_mid)
        hat.box(-1, 2, 0, 3, top_z + 4, top_z + 6, hat_dark)
        hat.box(0, 2, 1, 3, top_z + 6, top_z + 7, hat_mid)
        hat.put(1, 2, top_z + 7, gold)

    # 2. Flowing Warlock Cloak (billows back further during cast!)
    cloak = model.part("warlock_cloak", (0, 2, hz))
    cloak.box(-3, 3, 2, 4, hz - 1, hz + 1, cloak_dark)
    cloak.faces(-3, 3, 2, 4, hz - 1, hz + 1, voxkit.TOP, gold)
    if pose == "cast":
        cloak.box(-3, 3, 3, 5, 3, hz - 1, cloak_dark)
        cloak.box(-4, 4, 5, 7, 2, 5, hat_mid)
        cloak.chamfer(-4, 4, 5, 7, 2, 5)
        cloak.box(-3, 3, 6, 7, 2, 3, theme_hex)
        cloak.put(-3, 6, 2, gold).put(2, 6, 2, gold)
    else:
        cloak.box(-3, 3, 3, 4, 2, hz - 1, cloak_dark)
        cloak.box(-4, 4, 4, 5, 1, 4, hat_mid)
        cloak.chamfer(-4, 4, 4, 5, 1, 4)
        cloak.box(-3, 3, 4, 5, 1, 2, theme_hex)
        cloak.put(-3, 4, 1, gold).put(2, 4, 1, gold)

    # 3. Arcane Staff (idle = held vertically; cast = swung forward & raised toward -Y facing!)
    staff = model.part("warlock_staff", (4, -1, 4))
    if pose == "cast":
        # Raise right arm forward too if present
        arm_a = model.parts.get("armA")
        if arm_a and arm_a.vox:
            old_arm = list(arm_a.vox.items())
            arm_a.vox.clear()
            arm_a.paint.clear()
            for (ax, ay, az), ac in old_arm:
                # Shift arm forward (-Y) and slightly up (+Z) to thrust staff
                arm_a.vox[(ax, ay - 2, az + 2)] = ac

        # Diagonal forward-pointing staff thrust toward -Y (front of character!)
        # Runs from grip (x=4, y=-2, z=5) forward-upward to tip (x=4, y=-9, z=top_z-1)
        steps = 9
        for i in range(steps):
            t = i / (steps - 1)
            sx = 4
            sy = round(-1 - t * 8)
            sz = round(5 + t * (top_z - 5))
            staff.put(sx, sy, sz, wood_mid if i % 2 == 0 else wood_dark)
        tip_x, tip_y, tip_z = 4, -9, top_z
        # Gold prong collar
        staff.put(tip_x - 1, tip_y + 1, tip_z, gold)
        staff.put(tip_x + 1, tip_y + 1, tip_z, gold)
        staff.put(tip_x, tip_y + 1, tip_z - 1, gold)
        # Radiant enlarged casting crystal + magic flare!
        staff.box(tip_x - 1, tip_x + 2, tip_y - 1, tip_y + 1, tip_z, tip_z + 2, theme_hex)
        staff.put(tip_x, tip_y - 2, tip_z + 1, "#FFFFFF")
        staff.put(tip_x, tip_y - 1, tip_z + 2, gem_hi)
        staff.put(tip_x, tip_y - 1, tip_z - 1, gem_hi)
        staff.put(tip_x - 2, tip_y - 1, tip_z + 1, gem_hi)
        staff.put(tip_x + 2, tip_y - 1, tip_z + 1, gem_hi)
    else:
        sx, sy = 4, -2
        for z in range(1, top_z + 2):
            staff.put(sx, sy, z, wood_mid if z % 2 == 0 else wood_dark)
        staff.put(sx, sy, top_z + 1, gold)
        staff.put(sx - 1, sy, top_z + 2, gold)
        staff.put(sx + 1, sy, top_z + 2, gold)
        staff.box(sx, sx + 1, sy - 1, sy + 1, top_z + 2, top_z + 4, theme_hex)
        staff.put(sx, sy - 1, top_z + 3, gem_hi)
        staff.put(sx, sy, top_z + 4, "#FFFFFF")

    return model


def build_minimax4():
    """Build official MiniMax M4 voxel character: orange-pink hair, white beret with red octopus, coral-red octopus trench coat."""
    from voxkit import Model, head, face, legs, arms, FRONT
    M = Model("minimax4", hz=7)
    hz = M.hz
    c = dict(
        hair="#F48A5C", hair_hi="#FF5B84",
        coat="#EE5566", coat_dark="#C7384B", cuff="#4D6872",
        shirt="#F4F1EE", badge="#E24B5B",
        skirt="#566973", skirt_hi="#788C96",
        shoe="#F5ECEA", shoe_pink="#EA607A",
        beret="#F6EFEA", beret_band="#3B4952",
        octo="#E63946", octo_eye="#1C191C", ribbon="#F26B8A",
    )
    B = M.part("body")
    B.box(-3, 3, -2, 3, 3, 4, c["skirt"])
    B.put(-2, -2, 3, c["skirt_hi"]).put(1, -2, 3, c["skirt_hi"]).put(0, -2, 4, c["skirt_hi"])
    B.box(-3, -3, -1, 2, 2, 5, c["coat"])
    B.box(3, 3, -1, 2, 2, 5, c["coat"])
    B.box(-3, 3, 2, 2, 2, 6, c["coat_dark"])
    B.box(-2, 2, -1, 2, 4, 7, c["coat"])
    B.faces(-1, 1, -1, 0, 5, 7, FRONT, c["shirt"])
    B.face(0, 0, 5, FRONT, c["badge"])
    legs(M, c["shoe"], M.skin, h=3, shoe_h=2)
    arms(M, c["coat"], x=2)
    if "arms" in M.parts:
        M.parts["arms"].tint(-3, 3, -1, 1, 4, 5, c["cuff"])
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -2, -1, 2))
    H.tint(-3, 3, -2, 3, hz, hz + 1, c["hair_hi"])
    face(M, eye="#A8324A")
    H.box(-3, 3, -2, 3, hz + 7, hz + 8, c["beret_band"])
    H.box(-4, 4, -3, 4, hz + 8, hz + 9, c["beret"])
    H.chamfer(-4, 4, -3, 4, hz + 8, hz + 9)
    H.put(-3, -3, hz + 7, c["ribbon"]).put(-3, -2, hz + 8, c["ribbon"])
    H.box(-1, 1, -1, 1, hz + 10, hz + 11, c["octo"])
    H.put(-1, -2, hz + 10, c["octo"]).put(1, -2, hz + 10, c["octo"])
    H.put(-1, -1, hz + 11, c["octo_eye"]).put(1, -1, hz + 11, c["octo_eye"])
    M.pal = c
    return M
