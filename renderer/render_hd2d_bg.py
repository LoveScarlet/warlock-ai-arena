# -*- coding: utf-8 -*-
"""HD-2D Hybrid Match Renderer — Pass 1 (Blender 5.2.4 EEVEE 3D Base + True-Scale Voxel Warlocks).

Renders ONLY the rich 3D world:
- Dark-crust volcanic lava lake (4D animated flow + glowing shrinking shoreline)
- 7 concentric segmented stone rings that crack, glow scorching red-orange, tilt & sink ring-by-ring
- True-scale tactical obsidian rune pillars (1.45m height so they never obscure characters behind them)
- True 1:1 hitbox-proportioned 3D voxel warlocks (scale=1.28, smaller than pillars — zero clumping!)
- Steep tactical high-angle 3D camera (~62° pitch) for maximum spatial readability + 3D depth
- Smooth 30fps sub-tick interpolation between 20Hz replay physics ticks
- Exports exact per-frame 4x4 World->NDC camera matrix so Pass 2 draws 100% crisp 2D viewer.html
  style spell VFX (flames, jagged lightning, teleport warp lines, black hole spirals, clash X bursts,
  flying sparks, screen shake & broadcast HUD) projected accurately into 3D world space!
"""
import argparse
import json
import math
import os
import random
import sys
import time
from pathlib import Path

import bpy
import bmesh
import numpy as np
from mathutils import Vector, Matrix

VOX_SRC = Path(__file__).resolve().parent / "voxlib"
WARLOCK_TOOLS = Path(__file__).resolve().parent / "voxlib"
for p in (str(VOX_SRC), str(WARLOCK_TOOLS)):
    if p not in sys.path:
        sys.path.insert(0, p)

import voxchars  # noqa: E402
import voxkit as VK  # noqa: E402
from geom import MeshBuilder  # noqa: E402
import vox_warlock  # noqa: E402


CHAR_MAP = {
    "astra_v8": ("astra", "#3DD68C", "GPT-6.2 Astra", (0.24, 0.92, 0.56)),
    "astra": ("astra", "#3DD68C", "GPT-6.2 Astra", (0.24, 0.92, 0.56)),
    "neon": ("gemini", "#818CF8", "Gemini 4 Neon", (0.58, 0.52, 1.00)),
    "hydrogen": ("gemini_s", "#38BDF8", "Gemini 4 Hydrogen", (0.22, 0.80, 1.00)),
    "opus": ("opus", "#F59E0B", "Claude Opus 5.5", (1.00, 0.64, 0.14)),
    "sonnet": ("opus", "#FB7185", "Claude Sonnet 5.5", (1.00, 0.44, 0.55)),
    "sol": ("sol", "#38BDF8", "GPT-6.2 Sol", (0.22, 0.86, 1.00)),
    "deepseek": ("deepseek", "#4DA3FF", "DeepSeek", (0.30, 0.66, 1.00)),
    "glm": ("glm", "#A78BFA", "GLM-5.4", (0.68, 0.56, 1.00)),
    "kimi": ("kimi", "#60A5FA", "Kimi K3.1", (0.40, 0.68, 1.00)),
    "doubao": ("doubao", "#34D399", "豆包-2.1 Pro", (0.22, 0.86, 0.62)),
    "minimax4": ("mimo", "#F472B6", "MiniMax-4", (0.98, 0.46, 0.72)),
    "step5": ("grok", "#E2E8F0", "Step-5", (0.88, 0.92, 0.98)),
}


def hex_rgba(h, a=1.0):
    h = h.lstrip("#")
    return (int(h[0:2], 16) / 255.0, int(h[2:4], 16) / 255.0, int(h[4:6], 16) / 255.0, a)


def parse_args():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--replay", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--width", type=int, default=1280)
    ap.add_argument("--height", type=int, default=720)
    ap.add_argument("--samples", type=int, default=8)
    ap.add_argument("--fps", type=int, default=30)
    ap.add_argument("--t0", type=float, default=29.0, help="Start time in seconds")
    ap.add_argument("--t1", type=float, default=45.5, help="End time in seconds")
    ap.add_argument("--fstart", type=int, default=0)
    ap.add_argument("--fend", type=int, default=-1)
    ap.add_argument("--qc", action="store_true")
    return ap.parse_args(argv)


def load_replay(path):
    header = None
    frames = []
    events = []
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            o = json.loads(line)
            if o["type"] == "HEADER":
                header = o
            elif o["type"] == "FRAME":
                frames.append(o)
            else:
                events.append(o)
    return header, frames, events


def clear_scene(width, height, samples):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.engine = "BLENDER_EEVEE"
    sc.render.resolution_x = width
    sc.render.resolution_y = height
    sc.render.resolution_percentage = 100
    sc.render.image_settings.file_format = "JPEG"
    sc.render.image_settings.color_mode = "RGB"
    sc.render.image_settings.quality = 93
    if hasattr(sc.eevee, "taa_render_samples"):
        sc.eevee.taa_render_samples = samples
    if hasattr(sc.eevee, "use_gtao"):
        sc.eevee.use_gtao = False
    sc.view_settings.view_transform = "Standard"
    sc.view_settings.look = "None"
    sc.view_settings.exposure = 0.0
    sc.view_settings.gamma = 1.0


def make_emis_mat(name, rgb, strength=2.0, alpha=1.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    emis = nt.nodes.new("ShaderNodeEmission")
    emis.inputs["Color"].default_value = (*rgb, 1.0)
    emis.inputs["Strength"].default_value = strength
    if alpha >= 0.999:
        nt.links.new(emis.outputs["Emission"], out.inputs["Surface"])
    else:
        mix = nt.nodes.new("ShaderNodeMixShader")
        transp = nt.nodes.new("ShaderNodeBsdfTransparent")
        mix.inputs["Fac"].default_value = alpha
        nt.links.new(transp.outputs["BSDF"], mix.inputs[1])
        nt.links.new(emis.outputs["Emission"], mix.inputs[2])
        nt.links.new(mix.outputs["Shader"], out.inputs["Surface"])
        if hasattr(m, "surface_render_method"):
            m.surface_render_method = "BLENDED"
    return m


def make_authentic_lava_mat():
    m = bpy.data.materials.new("M_AuthenticVolcanicLava")
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")

    geom = nt.nodes.new("ShaderNodeNewGeometry")
    pos = geom.outputs["Position"]

    n1 = nt.nodes.new("ShaderNodeTexNoise")
    n1.noise_dimensions = "4D"
    n1.inputs["Scale"].default_value = 0.16
    n1.inputs["Detail"].default_value = 5.0
    n1.inputs["Roughness"].default_value = 0.62
    n1.inputs["Distortion"].default_value = 0.85
    n1.inputs["W"].default_value = 0.2

    n2 = nt.nodes.new("ShaderNodeTexNoise")
    n2.noise_dimensions = "4D"
    n2.inputs["Scale"].default_value = 0.55
    n2.inputs["Detail"].default_value = 4.0
    n2.inputs["Roughness"].default_value = 0.55
    n2.inputs["Distortion"].default_value = 0.45
    n2.inputs["W"].default_value = 0.4

    nt.links.new(pos, n1.inputs["Vector"])
    nt.links.new(pos, n2.inputs["Vector"])

    m1 = nt.nodes.new("ShaderNodeMath")
    m1.operation = "MULTIPLY"
    m1.inputs[1].default_value = 0.64
    m2 = nt.nodes.new("ShaderNodeMath")
    m2.operation = "MULTIPLY"
    m2.inputs[1].default_value = 0.36
    f_add = nt.nodes.new("ShaderNodeMath")
    f_add.operation = "ADD"
    nt.links.new(n1.outputs["Fac"], m1.inputs[0])
    nt.links.new(n2.outputs["Fac"], m2.inputs[0])
    nt.links.new(m1.outputs[0], f_add.inputs[0])
    nt.links.new(m2.outputs[0], f_add.inputs[1])

    crust = nt.nodes.new("ShaderNodeMapRange")
    crust.interpolation_type = "SMOOTHSTEP"
    crust.inputs["From Min"].default_value = 0.44
    crust.inputs["From Max"].default_value = 0.55
    crust.clamp = True
    nt.links.new(f_add.outputs[0], crust.inputs["Value"])

    sep = nt.nodes.new("ShaderNodeSeparateXYZ")
    nt.links.new(pos, sep.inputs["Vector"])
    comb_xy = nt.nodes.new("ShaderNodeCombineXYZ")
    nt.links.new(sep.outputs["X"], comb_xy.inputs["X"])
    nt.links.new(sep.outputs["Y"], comb_xy.inputs["Y"])
    vlen = nt.nodes.new("ShaderNodeVectorMath")
    vlen.operation = "LENGTH"
    nt.links.new(comb_xy.outputs["Vector"], vlen.inputs[0])

    sub_r = nt.nodes.new("ShaderNodeMath")
    sub_r.operation = "SUBTRACT"
    sub_r.inputs[1].default_value = 21.0
    nt.links.new(vlen.outputs["Value"], sub_r.inputs[0])
    abs_r = nt.nodes.new("ShaderNodeMath")
    abs_r.operation = "ABSOLUTE"
    nt.links.new(sub_r.outputs[0], abs_r.inputs[0])

    shore_glow = nt.nodes.new("ShaderNodeMapRange")
    shore_glow.interpolation_type = "SMOOTHSTEP"
    shore_glow.inputs["From Min"].default_value = 1.10
    shore_glow.inputs["From Max"].default_value = 0.08
    shore_glow.clamp = True
    nt.links.new(abs_r.outputs[0], shore_glow.inputs["Value"])

    shore_melt = nt.nodes.new("ShaderNodeMath")
    shore_melt.operation = "MULTIPLY"
    shore_melt.inputs[1].default_value = 0.72
    nt.links.new(shore_glow.outputs["Result"], shore_melt.inputs[0])
    inv_shore = nt.nodes.new("ShaderNodeMath")
    inv_shore.operation = "SUBTRACT"
    inv_shore.inputs[0].default_value = 1.0
    nt.links.new(shore_melt.outputs[0], inv_shore.inputs[1])
    crust_final = nt.nodes.new("ShaderNodeMath")
    crust_final.operation = "MULTIPLY"
    crust_final.use_clamp = True
    nt.links.new(crust.outputs["Result"], crust_final.inputs[0])
    nt.links.new(inv_shore.outputs[0], crust_final.inputs[1])

    hot_mr = nt.nodes.new("ShaderNodeMapRange")
    hot_mr.interpolation_type = "SMOOTHSTEP"
    hot_mr.inputs["From Min"].default_value = 0.36
    hot_mr.inputs["From Max"].default_value = 0.68
    hot_mr.clamp = True
    nt.links.new(n2.outputs["Fac"], hot_mr.inputs["Value"])

    mix_magma = nt.nodes.new("ShaderNodeMix")
    mix_magma.data_type = "RGBA"
    mix_magma.inputs["A"].default_value = hex_rgba("#B41202")
    mix_magma.inputs["B"].default_value = hex_rgba("#FF5008")
    nt.links.new(hot_mr.outputs["Result"], mix_magma.inputs["Factor"])

    mix_shore = nt.nodes.new("ShaderNodeMix")
    mix_shore.data_type = "RGBA"
    mix_shore.inputs["B"].default_value = hex_rgba("#FF7A14")
    nt.links.new(shore_glow.outputs["Result"], mix_shore.inputs["Factor"])
    nt.links.new(mix_magma.outputs["Result"], mix_shore.inputs["A"])

    vo = nt.nodes.new("ShaderNodeTexVoronoi")
    vo.voronoi_dimensions = "4D"
    vo.inputs["Scale"].default_value = 0.95
    vo.inputs["W"].default_value = 0.3
    nt.links.new(pos, vo.inputs["Vector"])
    bub_r = nt.nodes.new("ShaderNodeMapRange")
    bub_r.interpolation_type = "SMOOTHSTEP"
    bub_r.inputs["From Min"].default_value = 0.13
    bub_r.inputs["From Max"].default_value = 0.03
    bub_r.clamp = True
    nt.links.new(vo.outputs["Distance"], bub_r.inputs["Value"])

    mix_em = nt.nodes.new("ShaderNodeMix")
    mix_em.data_type = "RGBA"
    mix_em.inputs["B"].default_value = hex_rgba("#16080B")
    nt.links.new(crust_final.outputs[0], mix_em.inputs["Factor"])
    nt.links.new(mix_shore.outputs["Result"], mix_em.inputs["A"])

    inv_crust = nt.nodes.new("ShaderNodeMath")
    inv_crust.operation = "SUBTRACT"
    inv_crust.inputs[0].default_value = 1.0
    nt.links.new(crust_final.outputs[0], inv_crust.inputs[1])
    bub_mask = nt.nodes.new("ShaderNodeMath")
    bub_mask.operation = "MULTIPLY"
    nt.links.new(bub_r.outputs["Result"], bub_mask.inputs[0])
    nt.links.new(inv_crust.outputs[0], bub_mask.inputs[1])

    mix_em2 = nt.nodes.new("ShaderNodeMix")
    mix_em2.data_type = "RGBA"
    mix_em2.inputs["B"].default_value = hex_rgba("#FFD060")
    nt.links.new(bub_mask.outputs[0], mix_em2.inputs["Factor"])
    nt.links.new(mix_em.outputs["Result"], mix_em2.inputs["A"])

    es_mul = nt.nodes.new("ShaderNodeMath")
    es_mul.operation = "MULTIPLY"
    es_mul.inputs[1].default_value = 1.55
    es_add = nt.nodes.new("ShaderNodeMath")
    es_add.operation = "ADD"
    es_add.inputs[1].default_value = 0.16
    nt.links.new(inv_crust.outputs[0], es_mul.inputs[0])
    nt.links.new(es_mul.outputs[0], es_add.inputs[0])

    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.inputs["Base Color"].default_value = hex_rgba("#0B0406")
    bsdf.inputs["Roughness"].default_value = 0.72
    if "Specular IOR Level" in bsdf.inputs:
        bsdf.inputs["Specular IOR Level"].default_value = 0.14
    nt.links.new(mix_em2.outputs["Result"], bsdf.inputs["Emission Color"])
    nt.links.new(es_add.outputs[0], bsdf.inputs["Emission Strength"])

    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = 0.25
    nt.links.new(crust_final.outputs[0], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], bsdf.inputs["Normal"])

    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])
    return m, {"n1": n1, "n2": n2, "vo": vo, "sub_r": sub_r}


def make_dynamic_stone_mat():
    m = bpy.data.materials.new("M_DynamicVolcanicStone")
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.inputs["Roughness"].default_value = 0.76
    if "Specular IOR Level" in bsdf.inputs:
        bsdf.inputs["Specular IOR Level"].default_value = 0.20

    tc = nt.nodes.new("ShaderNodeTexCoord")
    vor_s = nt.nodes.new("ShaderNodeTexVoronoi")
    vor_s.feature = "DISTANCE_TO_EDGE"
    vor_s.inputs["Scale"].default_value = 0.55
    noi_s = nt.nodes.new("ShaderNodeTexNoise")
    noi_s.inputs["Scale"].default_value = 1.6
    noi_s.inputs["Detail"].default_value = 4.0
    mix_f = nt.nodes.new("ShaderNodeMix")
    mix_f.data_type = "FLOAT"
    mix_f.inputs["Factor"].default_value = 0.32
    ramp_s = nt.nodes.new("ShaderNodeValToRGB")
    ramp_s.color_ramp.elements[0].position = 0.03
    ramp_s.color_ramp.elements[0].color = (0.028, 0.038, 0.064, 1.0)
    ramp_s.color_ramp.elements[1].position = 0.54
    ramp_s.color_ramp.elements[1].color = (0.080, 0.102, 0.158, 1.0)
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = 0.14

    nt.links.new(tc.outputs["Object"], vor_s.inputs["Vector"])
    nt.links.new(tc.outputs["Object"], noi_s.inputs["Vector"])
    nt.links.new(vor_s.outputs["Distance"], mix_f.inputs["A"])
    nt.links.new(noi_s.outputs["Fac"], mix_f.inputs["B"])
    nt.links.new(mix_f.outputs["Result"], ramp_s.inputs["Fac"])
    nt.links.new(ramp_s.outputs["Color"], bsdf.inputs["Base Color"])
    nt.links.new(mix_f.outputs["Result"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], bsdf.inputs["Normal"])

    geom = nt.nodes.new("ShaderNodeNewGeometry")
    sep_z = nt.nodes.new("ShaderNodeSeparateXYZ")
    nt.links.new(geom.outputs["Position"], sep_z.inputs["Vector"])

    z_heat = nt.nodes.new("ShaderNodeMapRange")
    z_heat.interpolation_type = "SMOOTHSTEP"
    z_heat.inputs["From Min"].default_value = -0.18
    z_heat.inputs["From Max"].default_value = -0.60
    z_heat.clamp = True
    nt.links.new(sep_z.outputs["Z"], z_heat.inputs["Value"])

    z_crack_gate = nt.nodes.new("ShaderNodeMapRange")
    z_crack_gate.interpolation_type = "SMOOTHSTEP"
    z_crack_gate.inputs["From Min"].default_value = -0.04
    z_crack_gate.inputs["From Max"].default_value = -0.32
    z_crack_gate.clamp = True
    nt.links.new(sep_z.outputs["Z"], z_crack_gate.inputs["Value"])

    crack_mr = nt.nodes.new("ShaderNodeMapRange")
    crack_mr.interpolation_type = "SMOOTHSTEP"
    crack_mr.inputs["From Min"].default_value = 0.085
    crack_mr.inputs["From Max"].default_value = 0.015
    crack_mr.clamp = True
    nt.links.new(vor_s.outputs["Distance"], crack_mr.inputs["Value"])

    crack_em = nt.nodes.new("ShaderNodeMath")
    crack_em.operation = "MULTIPLY"
    nt.links.new(crack_mr.outputs["Result"], crack_em.inputs[0])
    nt.links.new(z_crack_gate.outputs["Result"], crack_em.inputs[1])

    z_sc = nt.nodes.new("ShaderNodeMath")
    z_sc.operation = "MULTIPLY"
    z_sc.inputs[1].default_value = 2.0
    nt.links.new(z_heat.outputs["Result"], z_sc.inputs[0])

    crack_sc = nt.nodes.new("ShaderNodeMath")
    crack_sc.operation = "MULTIPLY"
    crack_sc.inputs[1].default_value = 1.15
    nt.links.new(crack_em.outputs[0], crack_sc.inputs[0])

    heat_max = nt.nodes.new("ShaderNodeMath")
    heat_max.operation = "MAXIMUM"
    nt.links.new(z_sc.outputs[0], heat_max.inputs[0])
    nt.links.new(crack_sc.outputs[0], heat_max.inputs[1])

    bsdf.inputs["Emission Color"].default_value = (1.0, 0.22, 0.02, 1.0)
    nt.links.new(heat_max.outputs[0], bsdf.inputs["Emission Strength"])
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])
    return m


def build_ring_sector(name, r_in, r_out, a0, a1, thickness=1.25, sub_segs=4):
    am = 0.5 * (a0 + a1)
    rm = 0.5 * (r_in + r_out)
    cx, cy = math.cos(am) * rm, math.sin(am) * rm

    mesh = bpy.data.meshes.new(name)
    bm = bmesh.new()
    top_in, top_out, bot_in, bot_out = [], [], [], []
    for i in range(sub_segs + 1):
        a = a0 + (a1 - a0) * (i / sub_segs)
        ca, sa = math.cos(a), math.sin(a)
        top_in.append(bm.verts.new((ca * r_in - cx, sa * r_in - cy, 0.0)))
        top_out.append(bm.verts.new((ca * r_out - cx, sa * r_out - cy, 0.0)))
        bot_in.append(bm.verts.new((ca * r_in - cx, sa * r_in - cy, -thickness)))
        bot_out.append(bm.verts.new((ca * r_out - cx, sa * r_out - cy, -thickness)))

    for i in range(sub_segs):
        bm.faces.new((top_in[i], top_out[i], top_out[i + 1], top_in[i + 1]))
        bm.faces.new((bot_in[i + 1], bot_out[i + 1], bot_out[i], bot_in[i]))
        bm.faces.new((top_out[i], bot_out[i], bot_out[i + 1], top_out[i + 1]))
        bm.faces.new((top_in[i + 1], bot_in[i + 1], bot_in[i], top_in[i]))
    bm.faces.new((top_in[0], bot_in[0], bot_out[0], top_out[0]))
    bm.faces.new((top_out[-1], bot_out[-1], bot_in[-1], top_in[-1]))

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()

    ob = bpy.data.objects.new(name, mesh)
    ob.location = (cx, cy, 0.0)
    bpy.context.scene.collection.objects.link(ob)
    mod = ob.modifiers.new("Bevel", "BEVEL")
    mod.width = 0.07
    mod.segments = 1
    return ob, cx, cy, am, rm


def make_vox_mat(name):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    attr = nt.nodes.new("ShaderNodeAttribute")
    attr.attribute_name = "col"
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.inputs["Roughness"].default_value = 0.85
    if "Specular IOR Level" in bsdf.inputs:
        bsdf.inputs["Specular IOR Level"].default_value = 0.08
    bsdf.inputs["Emission Strength"].default_value = 0.24
    nt.links.new(attr.outputs["Color"], bsdf.inputs["Base Color"])
    nt.links.new(attr.outputs["Color"], bsdf.inputs["Emission Color"])
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])
    return m


def make_outline_mat():
    m = bpy.data.materials.new("M_Outline")
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    emis = nt.nodes.new("ShaderNodeEmission")
    emis.inputs["Color"].default_value = (0.02, 0.015, 0.04, 1.0)
    emis.inputs["Strength"].default_value = 1.0
    nt.links.new(emis.outputs["Emission"], out.inputs["Surface"])
    m.use_backface_culling = True
    return m


def set_hidden(ob, hide):
    ob.hide_render = hide
    ob.hide_viewport = hide
    for ch in ob.children:
        set_hidden(ch, hide)


def spawn_warlock_rig(seat_idx, seat_name, m_vox, m_out):
    """TRUE 1:1 hitbox-proportioned voxel warlock (scale=1.32, smaller than pillars!)"""
    coll = bpy.context.scene.collection
    ckey, theme_hex, label, ring_rgb = CHAR_MAP.get(seat_name, ("deepseek", "#4DA3FF", seat_name, (0.4, 0.7, 1.0)))

    root = bpy.data.objects.new(f"P{seat_idx}_{label}_Root", None)
    coll.objects.link(root)

    sub_roots = {}
    for pose in ("idle", "cast"):
        model = voxchars.build(ckey)
        vox_warlock.equip_warlock(model, theme_hex=theme_hex, pose=pose, keep_hat=True)
        sr = bpy.data.objects.new(f"P{seat_idx}_{pose}", None)
        coll.objects.link(sr)
        sr.parent = root
        sr.scale = (1.32, 1.32, 1.32)  # TRUE 1:1 proportion vs pillars & R=21 arena!
        for pname, part in model.parts.items():
            if not part.vox:
                continue
            d = part.mesh(outline_w=(0.015 if part.outline else 0.0))
            mb = MeshBuilder()
            mb.add(d["V"], d["F"], 0, vcolors=d["C"], smooth=False)
            mats = [m_vox]
            if "OV" in d:
                oc = d["OC"] * 0.2 + np.array([0.08, 0.05, 0.12, 1.0]) * 0.8
                oc[:, 3] = 1.0
                mb.add(d["OV"], d["OF"], 1, vcolors=oc, smooth=False)
                mats.append(m_out)
            ob = mb.build(f"P{seat_idx}_{pose}_{pname}", mats, coll)
            ob.location = tuple(np.array(part.pivot) * VK.U)
            ob.parent = sr
        sub_roots[pose] = sr

    # True-scale crisp ground team ring (radius = 0.80m matching real 0.75m hitbox!)
    bpy.ops.mesh.primitive_torus_add(major_segments=36, minor_segments=8, major_radius=0.80, minor_radius=0.075, location=(0, 0, 0.04))
    gr = bpy.context.active_object
    gr.name = f"P{seat_idx}_Ring"
    gr.scale.z = 0.25
    gr.data.materials.append(make_emis_mat(f"M_PRing_{seat_idx}", ring_rgb, strength=1.7, alpha=0.95))
    gr.visible_shadow = False
    gr.parent = root

    return {"root": root, "idle": sub_roots["idle"], "cast": sub_roots["cast"], "label": label, "theme_hex": theme_hex}


def build_arena(header):
    w = bpy.data.worlds.new("VolcanicArenaWorld")
    bpy.context.scene.world = w
    w.use_nodes = True
    bg = w.node_tree.nodes["Background"]
    bg.inputs["Color"].default_value = (0.010, 0.012, 0.022, 1.0)
    bg.inputs["Strength"].default_value = 0.55

    init_r = float(header["initial_radius"])

    bpy.ops.mesh.primitive_plane_add(size=150.0, location=(0, 0, -0.58))
    lava = bpy.context.active_object
    lava.name = "LavaLake"
    lava_mat, lava_ctrl = make_authentic_lava_mat()
    lava.data.materials.append(lava_mat)

    m_stone = make_dynamic_stone_mat()

    ring_edges = [5.2]
    r_cur = 5.2
    step_r = (init_r + 0.25 - 5.2) / 6.0
    for _ in range(6):
        r_cur += step_r
        ring_edges.append(r_cur)

    bpy.ops.mesh.primitive_cylinder_add(vertices=48, radius=ring_edges[0] - 0.06, depth=1.25, location=(0, 0, -0.625))
    c_disc = bpy.context.active_object
    c_disc.modifiers.new("Bevel", "BEVEL").width = 0.08
    c_disc.data.materials.append(m_stone)

    sectors = []
    rng = random.Random(2026)
    for b_idx in range(len(ring_edges) - 1):
        r_in, r_out = ring_edges[b_idx], ring_edges[b_idx + 1]
        n_sec = int(round(12 + b_idx * 3.5))
        gap_a, gap_r = 0.018, 0.06
        for k in range(n_sec):
            a0 = k * math.tau / n_sec + gap_a * 0.5
            a1 = (k + 1) * math.tau / n_sec - gap_a * 0.5
            ob, cx, cy, am, rm = build_ring_sector(f"Ring{b_idx}_S{k}", r_in + gap_r, r_out - gap_r, a0, a1)
            ob.data.materials.append(m_stone)
            sectors.append({
                "ob": ob, "cx": cx, "cy": cy, "am": am, "r_in": r_in, "r_out": r_out, "rm": rm,
                "lag": rng.uniform(-0.35, 0.45), "tilt_mul": rng.uniform(0.75, 1.35),
                "roll_rad": math.radians(rng.uniform(-7.0, 7.0)), "phase": rng.uniform(0.0, math.tau),
            })

    # Glowing safe-zone boundary ring
    m_safe = make_emis_mat("M_SafeBoundary", (0.24, 0.92, 1.0), strength=2.3, alpha=0.95)
    bpy.ops.mesh.primitive_torus_add(major_segments=96, minor_segments=10, major_radius=1.0, minor_radius=0.009, location=(0, 0, 0.05))
    safe_ring = bpy.context.active_object
    safe_ring.scale = (init_r, init_r, 0.45)
    safe_ring.data.materials.append(m_safe)
    safe_ring.visible_shadow = False

    # Tactical low-profile obsidian pillars (height 1.38m: crisp 3D volume & shadows, NEVER hide warlocks behind them!)
    m_pil = make_dynamic_stone_mat()
    m_rune = make_emis_mat("M_PillarRune", (0.32, 0.82, 1.0), strength=2.2)
    pillars = []
    for idx, wall in enumerate(header.get("walls", [])):
        wx, wy = float(wall["pos"][0]), float(wall["pos"][1])
        wr = float(wall["radius"])
        root_p = bpy.data.objects.new(f"Pillar_{idx}", None)
        bpy.context.scene.collection.objects.link(root_p)
        root_p.location = (wx, wy, 0.0)

        bpy.ops.mesh.primitive_cylinder_add(vertices=24, radius=wr * 0.96, depth=1.55, location=(0, 0, 0.62))
        cyl = bpy.context.active_object
        cyl.modifiers.new("Bevel", "BEVEL").width = 0.09
        cyl.data.materials.append(m_pil)
        cyl.parent = root_p

        bpy.ops.mesh.primitive_torus_add(major_segments=28, minor_segments=8, major_radius=wr * 0.97, minor_radius=0.048, location=(0, 0, 1.24))
        rb = bpy.context.active_object
        rb.data.materials.append(m_rune)
        rb.visible_shadow = False
        rb.parent = root_p

        pillars.append({"root": root_p, "x": wx, "y": wy, "dist": math.hypot(wx, wy), "ang": math.atan2(wy, wx)})

    # Crisp volcanic lighting
    bpy.ops.object.light_add(type="SUN", location=(8, -10, 24))
    sun = bpy.context.active_object
    sun.data.energy = 2.35
    sun.data.color = (0.90, 0.95, 1.0)
    sun.data.angle = math.radians(10.0)
    sun.rotation_euler = (math.radians(36), math.radians(14), math.radians(24))

    bpy.ops.object.light_add(type="AREA", location=(0, 18, 4.5))
    rim = bpy.context.active_object
    rim.data.energy = 800
    rim.data.size = 24.0
    rim.data.color = (1.0, 0.26, 0.04)
    rim.data.use_shadow = False
    rim.rotation_euler = (math.radians(-70), 0, 0)

    bpy.ops.object.light_add(type="AREA", location=(-14, -16, 16.0))
    cool = bpy.context.active_object
    cool.data.energy = 420
    cool.data.size = 18.0
    cool.data.color = (0.42, 0.72, 1.0)
    cool.data.use_shadow = False
    cool.rotation_euler = (math.radians(42), 0, math.radians(-35))

    bpy.ops.object.camera_add(location=(0.0, -18.0, 34.0))
    cam = bpy.context.active_object
    bpy.context.scene.camera = cam
    cam.data.lens = 42.0
    cam.data.clip_end = 250.0

    return {"cam": cam, "lava_ctrl": lava_ctrl, "safe_ring": safe_ring, "sectors": sectors, "pillars": pillars}


def get_cam_mvp(scene, cam):
    """Returns exact 4x4 World -> Clip matrix so Pass 2 projects any 3D point (x,y,z) with pixel accuracy!"""
    deps = bpy.context.evaluated_depsgraph_get()
    proj = cam.calc_matrix_camera(
        deps,
        x=scene.render.resolution_x,
        y=scene.render.resolution_y,
        scale_x=scene.render.pixel_aspect_x,
        scale_y=scene.render.pixel_aspect_y,
    )
    view = cam.matrix_world.inverted()
    mvp = proj @ view
    return [[round(float(mvp[r][c]), 7) for c in range(4)] for r in range(4)]


def main():
    args = parse_args()
    os.makedirs(args.out, exist_ok=True)
    frames_dir = os.path.join(args.out, "frames")
    os.makedirs(frames_dir, exist_ok=True)

    header, rframes, events = load_replay(args.replay)
    hz = float(header.get("hz", 20))
    max_t = (len(rframes) - 1) / hz
    t0 = max(0.0, args.t0)
    t1 = min(max_t, args.t1)
    total_vframes = int(round((t1 - t0) * args.fps)) + 1

    fend = (total_vframes - 1) if args.fend < 0 else min(args.fend, total_vframes - 1)
    if args.qc:
        target_vf = [0, total_vframes // 3, (2 * total_vframes) // 3, total_vframes - 12]
    else:
        target_vf = list(range(args.fstart, fend + 1))

    clear_scene(args.width, args.height, args.samples)
    arena = build_arena(header)

    m_vox = make_vox_mat("M_WarlockVox")
    m_out = make_outline_mat()
    seats = header["seats"]
    rigs = [spawn_warlock_rig(i, s, m_vox, m_out) for i, s in enumerate(seats)]

    cast_fire_ticks = {i: set() for i in range(len(seats))}
    for ev in events:
        if ev["type"] == "CAST_FIRE" and 0 <= ev.get("actor", -1) < len(seats):
            tk = int(ev["tick"])
            for dt in range(5):
                cast_fire_ticks[ev["actor"]].add(tk + dt)

    cam_track = {
        "width": args.width,
        "height": args.height,
        "fps": args.fps,
        "t0": t0,
        "t1": t1,
        "total_vframes": total_vframes,
        "hz": hz,
        "map": header.get("map", ""),
        "seats": seats,
        "builds": header.get("builds", []),
        "labels": [r["label"] for r in rigs],
        "colors": [r["theme_hex"] for r in rigs],
        "mvp": {},
    }

    cam = arena["cam"]
    lava_ctrl = arena["lava_ctrl"]
    safe_ring = arena["safe_ring"]
    sectors = arena["sectors"]
    pillars = arena["pillars"]

    t_start = time.time()
    for idx_i, vf in enumerate(target_vf):
        t_sec = t0 + vf / float(args.fps)
        ft = t_sec * hz
        tk0 = min(len(rframes) - 1, int(math.floor(ft)))
        tk1 = min(len(rframes) - 1, tk0 + 1)
        alpha = ft - tk0

        f0, f1 = rframes[tk0], rframes[tk1]
        safe_r = f0["radius"] + alpha * (f1["radius"] - f0["radius"])

        # 1. Lava flow + shoreline
        tw = t_sec * 0.90
        lava_ctrl["n1"].inputs["W"].default_value = tw * 0.25
        lava_ctrl["n2"].inputs["W"].default_value = tw * 0.50
        lava_ctrl["vo"].inputs["W"].default_value = tw * 0.40
        lava_ctrl["sub_r"].inputs[1].default_value = safe_r
        safe_ring.scale = (max(0.5, safe_r), max(0.5, safe_r), 0.45)

        # 2. Concentric sinking stone rings
        for sec in sectors:
            trigger_r = sec["r_out"] - 0.10 + sec["lag"] * 0.45
            if safe_r >= trigger_r:
                sec["ob"].location = (sec["cx"], sec["cy"], 0.0)
                sec["ob"].rotation_euler = (0.0, 0.0, 0.0)
                sec["ob"].hide_render = False
            else:
                s = min(1.0, max(0.0, (trigger_r - safe_r) / 3.2))
                if s >= 0.995:
                    sec["ob"].hide_render = True
                else:
                    sec["ob"].hide_render = False
                    tremor = 0.05 * math.sin(ft * 2.3 + sec["phase"]) if s < 0.18 else 0.0
                    ease = s * s * (3.0 - 2.0 * s)
                    am = sec["am"]
                    sec["ob"].location = (
                        sec["cx"] + math.cos(am) * (ease * 0.82),
                        sec["cy"] + math.sin(am) * (ease * 0.82),
                        -(ease * 1.40) + tremor,
                    )
                    tilt = math.radians(22.0) * ease * sec["tilt_mul"]
                    roll = sec["roll_rad"] * ease
                    sec["ob"].rotation_euler = (
                        -math.sin(am) * tilt + math.cos(am) * roll,
                        math.cos(am) * tilt + math.sin(am) * roll,
                        0.0,
                    )

        # 3. Sinking pillars
        for pil in pillars:
            if safe_r >= pil["dist"] + 0.15:
                pil["root"].location = (pil["x"], pil["y"], 0.0)
                pil["root"].rotation_euler = (0.0, 0.0, 0.0)
                set_hidden(pil["root"], False)
            else:
                ps = min(1.0, max(0.0, (pil["dist"] + 0.15 - safe_r) / 2.6))
                if ps >= 0.995:
                    set_hidden(pil["root"], True)
                else:
                    set_hidden(pil["root"], False)
                    pe = ps * ps
                    pil["root"].location = (pil["x"], pil["y"], -pe * 3.0)
                    ptilt = math.radians(18.0) * pe
                    ang = pil["ang"]
                    pil["root"].rotation_euler = (-math.sin(ang) * ptilt, math.cos(ang) * ptilt, 0.0)

        # 4. Steep High-Angle Tactical 3D Camera (~63° pitch: spacious, readable, zero clumping!)
        zoom = max(12.2, min(22.5, safe_r + 3.2))
        cam_y = -zoom * 1.15
        cam_z = zoom * 2.15
        cam.location = Vector((0.0, cam_y, cam_z))
        direction = Vector((0.0, 0.35, 0.0)) - cam.location
        cam.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
        bpy.context.view_layer.update()

        # 5. Sub-tick smoothly interpolated 3D voxel warlocks
        for si in range(len(seats)):
            p0 = f0["players"][si]
            p1 = f1["players"][si]
            rig = rigs[si]
            if not p0["alive"]:
                set_hidden(rig["root"], True)
                continue
            set_hidden(rig["root"], False)
            cont = p1["alive"] and math.hypot(p1["pos"][0] - p0["pos"][0], p1["pos"][1] - p0["pos"][1]) < 2.2
            px = p0["pos"][0] + (alpha * (p1["pos"][0] - p0["pos"][0]) if cont else 0.0)
            py = p0["pos"][1] + (alpha * (p1["pos"][1] - p0["pos"][1]) if cont else 0.0)
            vx, vy = float(p0["velocity"][0]), float(p0["velocity"][1])
            spd = math.hypot(vx, vy)
            in_lava = bool(p0.get("lava", False))
            base_z = -0.32 if in_lava else 0.02
            hop = abs(math.sin(t_sec * 13.0 + si * 1.7)) * min(0.18, spd * 0.035) if not in_lava else 0.0
            rig["root"].location = (px, py, base_z + hop)

            aimx, aimy = float(p0["aim"][0]), float(p0["aim"][1])
            yaw = math.atan2(aimy, aimx) + math.pi * 0.5
            rig["root"].rotation_euler = (0.0, 0.0, yaw)

            is_cast = (int(p0.get("cast", -1)) >= 0) or (tk0 in cast_fire_ticks[si])
            set_hidden(rig["idle"], is_cast)
            set_hidden(rig["cast"], not is_cast)

        # Save exact camera MVP matrix for Pass 2 2D VFX projection!
        cam_track["mvp"][str(vf)] = get_cam_mvp(bpy.context.scene, cam)

        out_jpg = os.path.join(frames_dir, f"vf_{vf:04d}.jpg")
        bpy.context.scene.render.filepath = out_jpg
        bpy.ops.render.render(write_still=True)

        if (idx_i + 1) % 30 == 0 or args.qc or (idx_i + 1) == len(target_vf):
            dt = time.time() - t_start
            print(f"[BG3D] {idx_i+1}/{len(target_vf)} (vf={vf}, t={t_sec:.2f}s) | {dt:.1f}s | {(idx_i+1)/max(0.01,dt):.2f} fps", flush=True)

    tname = "cam_track_qc.json" if args.qc else f"cam_track_{args.fstart}_{fend}.json"
    with open(os.path.join(args.out, tname), "w", encoding="utf-8") as f:
        json.dump(cam_track, f)
    print(f"DONE {len(target_vf)} BG3D frames in {time.time() - t_start:.1f}s", flush=True)


if __name__ == "__main__":
    main()
