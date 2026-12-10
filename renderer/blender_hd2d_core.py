# -*- coding: utf-8 -*-
"""Shared Master HD-2D Volcanic Arena & Articulated Voxel Warlock Core for Blender 5.2.4 EEVEE.

Used across:
- Act 1 Animated 3D Rules Diagrams (6 scenes)
- Act 1 18-Skill HD-2D Objective Demos
- Official Tournament Match HD-2D Renders

Includes full 10-joint voxel character articulation (footA/B, armA/B, head, hairback, tail,
warlock_cloak, warlock_staff) with walking stride, cloak/tail flutter, casting lunge, rush pitch,
and dramatic knockback backward lean & aerial lift!
"""
import math
import random
import sys
from pathlib import Path

import bpy
import bmesh
import numpy as np
from mathutils import Vector

VOX_SRC = Path(__file__).resolve().parent / "voxlib"
WARLOCK_TOOLS = Path(__file__).resolve().parent / "voxlib"
for p in (str(VOX_SRC), str(WARLOCK_TOOLS)):
    if p not in sys.path:
        sys.path.insert(0, p)

import voxchars  # noqa: E402
import voxkit as VK  # noqa: E402
from geom import MeshBuilder  # noqa: E402
import vox_warlock  # noqa: E402


def hex_rgba(h, a=1.0):
    h = h.lstrip("#")
    return (int(h[0:2], 16) / 255.0, int(h[2:4], 16) / 255.0, int(h[4:6], 16) / 255.0, a)


def init_eevee_scene(width=1280, height=720, samples=8, jpg_quality=93):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.engine = "BLENDER_EEVEE"
    sc.render.resolution_x = width
    sc.render.resolution_y = height
    sc.render.resolution_percentage = 100
    sc.render.image_settings.file_format = "JPEG"
    sc.render.image_settings.color_mode = "RGB"
    sc.render.image_settings.quality = jpg_quality
    if hasattr(sc.eevee, "taa_render_samples"):
        sc.eevee.taa_render_samples = samples
    if hasattr(sc.eevee, "use_gtao"):
        sc.eevee.use_gtao = False
    sc.view_settings.view_transform = "Standard"
    sc.view_settings.look = "None"
    sc.view_settings.exposure = 0.0
    sc.view_settings.gamma = 1.0
    return sc


def set_hidden(ob, hide):
    ob.hide_render = hide
    ob.hide_viewport = hide
    for ch in ob.children:
        set_hidden(ch, hide)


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


def make_authentic_lava_mat(shore_radius=14.0):
    m = bpy.data.materials.new("M_AuthenticVolcanicLava")
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")

    geom = nt.nodes.new("ShaderNodeNewGeometry")
    pos = geom.outputs["Position"]

    n1 = nt.nodes.new("ShaderNodeTexNoise")
    n1.noise_dimensions = "4D"
    n1.inputs["Scale"].default_value = 0.18
    n1.inputs["Detail"].default_value = 5.0
    n1.inputs["Roughness"].default_value = 0.62
    n1.inputs["Distortion"].default_value = 0.85
    n1.inputs["W"].default_value = 0.2

    n2 = nt.nodes.new("ShaderNodeTexNoise")
    n2.noise_dimensions = "4D"
    n2.inputs["Scale"].default_value = 0.62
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
    sub_r.inputs[1].default_value = shore_radius
    nt.links.new(vlen.outputs["Value"], sub_r.inputs[0])
    abs_r = nt.nodes.new("ShaderNodeMath")
    abs_r.operation = "ABSOLUTE"
    nt.links.new(sub_r.outputs[0], abs_r.inputs[0])

    shore_glow = nt.nodes.new("ShaderNodeMapRange")
    shore_glow.interpolation_type = "SMOOTHSTEP"
    shore_glow.inputs["From Min"].default_value = 0.85
    shore_glow.inputs["From Max"].default_value = 0.06
    shore_glow.clamp = True
    nt.links.new(abs_r.outputs[0], shore_glow.inputs["Value"])

    shore_melt = nt.nodes.new("ShaderNodeMath")
    shore_melt.operation = "MULTIPLY"
    shore_melt.inputs[1].default_value = 0.70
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
    vo.inputs["Scale"].default_value = 1.05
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


def make_dynamic_stone_mat(name="M_DynamicVolcanicStone"):
    m = bpy.data.materials.new(name)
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
    vor_s.inputs["Scale"].default_value = 0.62
    noi_s = nt.nodes.new("ShaderNodeTexNoise")
    noi_s.inputs["Scale"].default_value = 1.8
    noi_s.inputs["Detail"].default_value = 4.0
    mix_f = nt.nodes.new("ShaderNodeMix")
    mix_f.data_type = "FLOAT"
    mix_f.inputs["Factor"].default_value = 0.32
    ramp_s = nt.nodes.new("ShaderNodeValToRGB")
    ramp_s.color_ramp.elements[0].position = 0.03
    ramp_s.color_ramp.elements[0].color = (0.028, 0.038, 0.064, 1.0)
    ramp_s.color_ramp.elements[1].position = 0.54
    ramp_s.color_ramp.elements[1].color = (0.082, 0.104, 0.162, 1.0)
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
    z_heat.inputs["From Max"].default_value = -0.58
    z_heat.clamp = True
    nt.links.new(sep_z.outputs["Z"], z_heat.inputs["Value"])

    z_crack_gate = nt.nodes.new("ShaderNodeMapRange")
    z_crack_gate.interpolation_type = "SMOOTHSTEP"
    z_crack_gate.inputs["From Min"].default_value = -0.04
    z_crack_gate.inputs["From Max"].default_value = -0.30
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


def make_ice_mat(name="M_GlacierIce"):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.inputs["Base Color"].default_value = (0.28, 0.72, 0.96, 1.0)
    bsdf.inputs["Roughness"].default_value = 0.14
    if "Specular IOR Level" in bsdf.inputs:
        bsdf.inputs["Specular IOR Level"].default_value = 0.65
    bsdf.inputs["Emission Color"].default_value = (0.22, 0.78, 1.0, 1.0)
    bsdf.inputs["Emission Strength"].default_value = 0.35
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])
    return m


def make_vox_mat(name="M_WarlockVox", ghost=False, ghost_col=(0.20, 0.86, 1.0)):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    if not ghost:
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
    else:
        mix = nt.nodes.new("ShaderNodeMixShader")
        transp = nt.nodes.new("ShaderNodeBsdfTransparent")
        emis = nt.nodes.new("ShaderNodeEmission")
        emis.inputs["Color"].default_value = (*ghost_col, 1.0)
        emis.inputs["Strength"].default_value = 1.65
        lw = nt.nodes.new("ShaderNodeLayerWeight")
        lw.inputs["Blend"].default_value = 0.42
        math_add = nt.nodes.new("ShaderNodeMath")
        math_add.operation = "MULTIPLY_ADD"
        math_add.inputs[1].default_value = 0.48
        math_add.inputs[2].default_value = 0.26
        nt.links.new(lw.outputs["Facing"], math_add.inputs[0])
        nt.links.new(math_add.outputs[0], mix.inputs["Fac"])
        nt.links.new(transp.outputs["BSDF"], mix.inputs[1])
        nt.links.new(emis.outputs["Emission"], mix.inputs[2])
        nt.links.new(mix.outputs["Shader"], out.inputs["Surface"])
        if hasattr(m, "surface_render_method"):
            m.surface_render_method = "BLENDED"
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


def build_ring_sector(name, r_in, r_out, a0, a1, thickness=1.15, sub_segs=4):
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
    mod.width = 0.06
    mod.segments = 1
    return ob, cx, cy, am, rm


def build_volcanic_world_and_arena(radius=10.0, n_rings=4, pillars=None, add_ice=False, add_bridge=False):
    """Builds complete dark volcanic world + lava + concentric sinking rings + pillars + lighting + camera."""
    w = bpy.data.worlds.new("VolcanicWorld")
    bpy.context.scene.world = w
    w.use_nodes = True
    bg = w.node_tree.nodes["Background"]
    bg.inputs["Color"].default_value = (0.010, 0.012, 0.022, 1.0)
    bg.inputs["Strength"].default_value = 0.55

    bpy.ops.mesh.primitive_plane_add(size=120.0, location=(0, 0, -0.55))
    lava = bpy.context.active_object
    lava.name = "LavaLake"
    lava_mat, lava_ctrl = make_authentic_lava_mat(shore_radius=radius)
    lava.data.materials.append(lava_mat)

    m_stone = make_dynamic_stone_mat()

    sectors = []
    if add_bridge:
        # Twin islands + central collapsible stone bridge planks!
        for sx, nm in ((-5.6, "IslandL"), (5.6, "IslandR")):
            bpy.ops.mesh.primitive_cylinder_add(vertices=48, radius=3.8, depth=1.15, location=(sx, 0.0, -0.575))
            isl = bpy.context.active_object
            isl.name = nm
            isl.modifiers.new("Bevel", "BEVEL").width = 0.08
            isl.data.materials.append(m_stone)
        # 5 bridge planks across the magma gap
        for k in range(5):
            bx = -2.0 + k * 1.0
            bpy.ops.mesh.primitive_cube_add(size=1.0, location=(bx, 0.0, -0.45))
            pl = bpy.context.active_object
            pl.name = f"BridgePlank_{k}"
            pl.scale = (0.90, 2.2, 0.90)
            pl.modifiers.new("Bevel", "BEVEL").width = 0.05
            pl.data.materials.append(m_stone)
            sectors.append({"ob": pl, "cx": bx, "cy": 0.0, "am": 0.0, "r_in": 0.0, "r_out": 99.0, "rm": abs(bx), "bridge": True, "idx": k})
    else:
        c_r = max(2.8, radius * 0.34)
        bpy.ops.mesh.primitive_cylinder_add(vertices=48, radius=c_r - 0.05, depth=1.15, location=(0, 0, -0.575))
        c_disc = bpy.context.active_object
        c_disc.modifiers.new("Bevel", "BEVEL").width = 0.07
        c_disc.data.materials.append(m_stone)

        ring_edges = [c_r]
        step_r = (radius + 0.15 - c_r) / float(n_rings)
        for i in range(n_rings):
            ring_edges.append(c_r + (i + 1) * step_r)

        rng = random.Random(2026)
        for b_idx in range(n_rings):
            r_in, r_out = ring_edges[b_idx], ring_edges[b_idx + 1]
            n_sec = int(round(10 + b_idx * 3.5))
            for k in range(n_sec):
                a0 = k * math.tau / n_sec + 0.010
                a1 = (k + 1) * math.tau / n_sec - 0.010
                ob, cx, cy, am, rm = build_ring_sector(f"Ring{b_idx}_S{k}", r_in + 0.045, r_out - 0.045, a0, a1)
                ob.data.materials.append(m_stone)
                sectors.append({
                    "ob": ob, "cx": cx, "cy": cy, "am": am, "r_in": r_in, "r_out": r_out, "rm": rm,
                    "lag": rng.uniform(-0.28, 0.36), "tilt_mul": rng.uniform(0.75, 1.32),
                    "roll_rad": math.radians(rng.uniform(-7.0, 7.0)), "phase": rng.uniform(0.0, math.tau),
                    "bridge": False,
                })

    if add_ice:
        bpy.ops.mesh.primitive_cylinder_add(vertices=40, radius=radius * 0.56, depth=0.06, location=(0, 0, 0.02))
        ice_ob = bpy.context.active_object
        ice_ob.name = "IcePatch"
        ice_ob.data.materials.append(make_ice_mat())

    # Safe boundary ring
    m_safe = make_emis_mat("M_SafeBoundary", (0.24, 0.92, 1.0), strength=2.3, alpha=0.95)
    bpy.ops.mesh.primitive_torus_add(major_segments=88, minor_segments=10, major_radius=1.0, minor_radius=0.010, location=(0, 0, 0.05))
    safe_ring = bpy.context.active_object
    safe_ring.scale = (radius, radius, 0.42)
    safe_ring.data.materials.append(m_safe)
    safe_ring.visible_shadow = False
    if add_bridge:
        set_hidden(safe_ring, True)

    # Low-profile obsidian rune pillars
    m_pil = make_dynamic_stone_mat("M_PillarStone")
    m_rune = make_emis_mat("M_PillarRune", (0.32, 0.82, 1.0), strength=2.2)
    pil_objs = []
    for idx, (px, py, pr) in enumerate(pillars or []):
        root_p = bpy.data.objects.new(f"Pillar_{idx}", None)
        bpy.context.scene.collection.objects.link(root_p)
        root_p.location = (px, py, 0.0)
        bpy.ops.mesh.primitive_cylinder_add(vertices=24, radius=pr, depth=1.50, location=(0, 0, 0.60))
        cyl = bpy.context.active_object
        cyl.modifiers.new("Bevel", "BEVEL").width = 0.07
        cyl.data.materials.append(m_pil)
        cyl.parent = root_p
        bpy.ops.mesh.primitive_torus_add(major_segments=26, minor_segments=8, major_radius=pr + 0.015, minor_radius=0.042, location=(0, 0, 1.20))
        rb = bpy.context.active_object
        rb.data.materials.append(m_rune)
        rb.visible_shadow = False
        rb.parent = root_p
        pil_objs.append({"root": root_p, "x": px, "y": py, "dist": math.hypot(px, py), "ang": math.atan2(py, px)})

    # Dramatic volcanic lighting
    bpy.ops.object.light_add(type="SUN", location=(6, -8, 18))
    sun = bpy.context.active_object
    sun.data.energy = 2.35
    sun.data.color = (0.90, 0.95, 1.0)
    sun.data.angle = math.radians(10.0)
    sun.rotation_euler = (math.radians(38), math.radians(14), math.radians(24))

    bpy.ops.object.light_add(type="AREA", location=(0, 14, 4.0))
    rim = bpy.context.active_object
    rim.data.energy = 680
    rim.data.size = 18.0
    rim.data.color = (1.0, 0.25, 0.04)
    rim.data.use_shadow = False
    rim.rotation_euler = (math.radians(-70), 0, 0)

    bpy.ops.object.light_add(type="AREA", location=(-10, -12, 12.0))
    cool = bpy.context.active_object
    cool.data.energy = 320
    cool.data.size = 14.0
    cool.data.color = (0.42, 0.72, 1.0)
    cool.data.use_shadow = False
    cool.rotation_euler = (math.radians(44), 0, math.radians(-35))

    bpy.ops.object.camera_add(location=(0.0, -14.0, 22.0))
    cam = bpy.context.active_object
    bpy.context.scene.camera = cam
    cam.data.lens = 42.0
    cam.data.clip_end = 220.0

    return {"cam": cam, "lava_ctrl": lava_ctrl, "safe_ring": safe_ring, "sectors": sectors, "pillars": pil_objs}


def update_sinking_rings(arena, safe_r, t_sec):
    """Updates lava flow, shoreline seam, ring-by-ring sector collapse, and pillar collapse."""
    lava_ctrl = arena["lava_ctrl"]
    tw = t_sec * 0.95
    lava_ctrl["n1"].inputs["W"].default_value = tw * 0.25
    lava_ctrl["n2"].inputs["W"].default_value = tw * 0.50
    lava_ctrl["vo"].inputs["W"].default_value = tw * 0.40
    lava_ctrl["sub_r"].inputs[1].default_value = safe_r

    if not arena["safe_ring"].hide_render:
        arena["safe_ring"].scale = (max(0.5, safe_r), max(0.5, safe_r), 0.42)

    for sec in arena["sectors"]:
        if sec.get("bridge"):
            continue
        trigger_r = sec["r_out"] - 0.08 + sec["lag"] * 0.40
        if safe_r >= trigger_r:
            sec["ob"].location = (sec["cx"], sec["cy"], 0.0)
            sec["ob"].rotation_euler = (0.0, 0.0, 0.0)
            sec["ob"].hide_render = False
        else:
            s = min(1.0, max(0.0, (trigger_r - safe_r) / 2.6))
            if s >= 0.995:
                sec["ob"].hide_render = True
            else:
                sec["ob"].hide_render = False
                tremor = 0.04 * math.sin(t_sec * 36.0 + sec["phase"]) if s < 0.18 else 0.0
                ease = s * s * (3.0 - 2.0 * s)
                am = sec["am"]
                sec["ob"].location = (
                    sec["cx"] + math.cos(am) * (ease * 0.65),
                    sec["cy"] + math.sin(am) * (ease * 0.65),
                    -(ease * 1.25) + tremor,
                )
                tilt = math.radians(22.0) * ease * sec["tilt_mul"]
                roll = sec["roll_rad"] * ease
                sec["ob"].rotation_euler = (
                    -math.sin(am) * tilt + math.cos(am) * roll,
                    math.cos(am) * tilt + math.sin(am) * roll,
                    0.0,
                )

    for pil in arena["pillars"]:
        if safe_r >= pil["dist"] + 0.12:
            pil["root"].location = (pil["x"], pil["y"], 0.0)
            pil["root"].rotation_euler = (0.0, 0.0, 0.0)
            set_hidden(pil["root"], False)
        else:
            ps = min(1.0, max(0.0, (pil["dist"] + 0.12 - safe_r) / 2.2))
            if ps >= 0.995:
                set_hidden(pil["root"], True)
            else:
                set_hidden(pil["root"], False)
                pe = ps * ps
                pil["root"].location = (pil["x"], pil["y"], -pe * 2.8)
                ptilt = math.radians(18.0) * pe
                ang = pil["ang"]
                pil["root"].rotation_euler = (-math.sin(ang) * ptilt, math.cos(ang) * ptilt, 0.0)


def spawn_articulated_warlock(name_prefix, char_key, theme_hex, ring_rgb, m_vox, m_out, scale=1.42, ghost=False):
    """Spawns a fully articulated voxel warlock with independent joints for walking, casting, rush & knockback!"""
    coll = bpy.context.scene.collection
    model = voxchars.build(char_key)
    vox_warlock.equip_warlock(model, theme_hex=theme_hex, pose="idle", keep_hat=True)

    root = bpy.data.objects.new(f"{name_prefix}_Root", None)
    coll.objects.link(root)

    # Inner tilt pivot so body leans cleanly without rotating the flat ground ring!
    tilt_pivot = bpy.data.objects.new(f"{name_prefix}_Tilt", None)
    coll.objects.link(tilt_pivot)
    tilt_pivot.parent = root
    tilt_pivot.scale = (scale, scale, scale)

    parts = {}
    base_locs = {}
    for pname, part in model.parts.items():
        if not part.vox:
            continue
        d = part.mesh(outline_w=(0.0 if ghost else (0.015 if part.outline else 0.0)))
        mb = MeshBuilder()
        mb.add(d["V"], d["F"], 0, vcolors=d["C"], smooth=False)
        mats = [m_vox]
        if (not ghost) and ("OV" in d):
            oc = d["OC"] * 0.2 + np.array([0.08, 0.05, 0.12, 1.0]) * 0.8
            oc[:, 3] = 1.0
            mb.add(d["OV"], d["OF"], 1, vcolors=oc, smooth=False)
            mats.append(m_out)
        ob = mb.build(f"{name_prefix}_{pname}", mats, coll)
        loc = tuple(np.array(part.pivot) * VK.U)
        ob.location = loc
        ob.parent = tilt_pivot
        if ghost:
            ob.visible_shadow = False
        parts[pname] = ob
        base_locs[pname] = loc

    # Crisp ground team ring
    bpy.ops.mesh.primitive_torus_add(major_segments=36, minor_segments=8, major_radius=0.82 * (scale / 1.32), minor_radius=0.072, location=(0, 0, 0.04))
    gr = bpy.context.active_object
    gr.name = f"{name_prefix}_Ring"
    gr.scale.z = 0.25
    gr.data.materials.append(make_emis_mat(f"M_Ring_{name_prefix}", ring_rgb, strength=1.75, alpha=0.92))
    gr.visible_shadow = False
    gr.parent = root

    return {"root": root, "tilt": tilt_pivot, "parts": parts, "base_locs": base_locs, "ring": gr, "scale": scale}


def pose_articulated_warlock(
    rig, x, y, z, vx, vy, aim_x, aim_y, t_sec,
    kb_x=0.0, kb_y=0.0, cast_amt=0.0, is_rush=False, in_lava=False, phase_off=0.0
):
    """Animates all 10 joints organically:
    - Walking stride (footA/B + armA/B counter-swing + cloak/hair/tail flutter + rhythmic hop)
    - Knockback reaction (backward lean along kb vector, aerial lift, flailing arms, cloak forward whip!)
    - Casting lunge (forward lean + staff swing thrust forward & up!)
    - Rush sprint (steep forward aerodynamic pitch + rapid legs!)
    """
    spd = math.hypot(vx, vy)
    kb_mag = math.hypot(kb_x, kb_y)
    yaw = math.atan2(aim_y, aim_x) + math.pi * 0.5  # voxchars front is -Y

    # Ground hop & knockback aerial lift
    stride_freq = 16.0 if is_rush else 13.5
    phase = t_sec * stride_freq + phase_off
    walk_amp = min(1.0, spd / 5.5)
    hop = abs(math.sin(phase)) * 0.17 * walk_amp if (not in_lava and kb_mag < 2.2) else 0.0
    kb_lift = min(0.45, max(0.0, (kb_mag - 2.0) * 0.032)) if not in_lava else 0.0
    base_z = (-0.30 if in_lava else 0.02) + z

    rig["root"].location = (x, y, base_z)
    rig["root"].rotation_euler = (0.0, 0.0, yaw)

    # Local forward/backward pitch & roll on tilt_pivot (local -Y is character front!)
    pitch = 0.0
    roll = 0.0
    if kb_mag > 2.2:
        # Lean dramatically BACKWARD relative to knockback travel direction (in character local frame)
        kb_ang = math.atan2(kb_y, kb_x)
        rel_ang = kb_ang - (yaw - math.pi * 0.5)
        kb_s = min(1.0, (kb_mag - 2.0) / 14.0)
        # Positive pitch tips head toward +Y (backward) when knocked backward; general 2D lean:
        lean = math.radians(34.0) * kb_s
        pitch = -math.cos(rel_ang) * lean
        roll = -math.sin(rel_ang) * lean
    elif is_rush:
        pitch = math.radians(-26.0)  # steep forward dash lean!
    elif cast_amt > 0.01:
        pitch = math.radians(-14.0) * cast_amt  # forward lunge when casting!
    elif walk_amp > 0.05:
        pitch = math.radians(-8.5) * walk_amp
        roll = math.sin(phase) * math.radians(4.5) * walk_amp

    rig["tilt"].location = (0.0, -0.14 * cast_amt, hop + kb_lift)
    rig["tilt"].rotation_euler = (pitch, roll, 0.0)
    # Subtle squash & stretch on cast/knockback
    sc = rig["scale"]
    if kb_mag > 4.0:
        rig["tilt"].scale = (sc * 1.07, sc * 1.07, sc * 0.90)
    elif cast_amt > 0.2:
        rig["tilt"].scale = (sc * 0.96, sc * 0.96, sc * 1.05)
    else:
        rig["tilt"].scale = (sc, sc, sc)

    parts = rig["parts"]
    s_leg = math.sin(phase) * (0.85 if is_rush else 0.68) * walk_amp

    # Legs (footA / footB)
    if "footA" in parts:
        parts["footA"].rotation_euler = (-0.55 if kb_mag > 2.5 else s_leg, 0.0, 0.0)
    if "footB" in parts:
        parts["footB"].rotation_euler = (0.45 if kb_mag > 2.5 else -s_leg, 0.0, 0.0)

    # Arms (armA holds staff, armB free arm)
    if "armA" in parts:
        if kb_mag > 2.5:
            parts["armA"].rotation_euler = (-0.85, -0.45, 0.0)
        elif cast_amt > 0.01:
            parts["armA"].rotation_euler = (math.radians(-62.0) * cast_amt, 0.0, 0.0)
        else:
            parts["armA"].rotation_euler = (-s_leg * 0.65, 0.0, 0.0)

    if "armB" in parts:
        if kb_mag > 2.5:
            parts["armB"].rotation_euler = (-0.95, 0.55, 0.0)
        elif is_rush:
            parts["armB"].rotation_euler = (0.75, 0.18, 0.0)
        elif cast_amt > 0.01:
            parts["armB"].rotation_euler = (math.radians(28.0) * cast_amt, 0.15, 0.0)
        else:
            parts["armB"].rotation_euler = (s_leg * 0.72, 0.0, 0.0)

    # Staff swing forward & upward on cast!
    if "warlock_staff" in parts:
        if cast_amt > 0.01:
            parts["warlock_staff"].rotation_euler = (math.radians(-58.0) * cast_amt, math.radians(-12.0) * cast_amt, 0.0)
        elif kb_mag > 2.5:
            parts["warlock_staff"].rotation_euler = (math.radians(32.0), math.radians(-22.0), 0.0)
        elif is_rush:
            parts["warlock_staff"].rotation_euler = (math.radians(42.0), 0.0, 0.0)
        else:
            parts["warlock_staff"].rotation_euler = (-s_leg * 0.45, 0.0, 0.0)

    # Flowing cloak, hairback & cat tail!
    flutter = math.sin(t_sec * 11.0 + phase_off) * 0.12
    cloak_ang = (-0.38 if kb_mag > 2.5 else (0.52 if is_rush else 0.34 * walk_amp + 0.08)) + flutter
    if "warlock_cloak" in parts:
        parts["warlock_cloak"].rotation_euler = (cloak_ang, 0.0, 0.0)
    if "hairback" in parts:
        parts["hairback"].rotation_euler = (cloak_ang * 0.75, 0.0, 0.0)
    if "tail" in parts:
        parts["tail"].rotation_euler = (0.20 + 0.25 * walk_amp, 0.0, math.sin(t_sec * 7.5 + phase_off) * 0.35)


def get_cam_mvp(scene, cam):
    deps = bpy.context.evaluated_depsgraph_get()
    proj = cam.calc_matrix_camera(
        deps,
        x=scene.render.resolution_x,
        y=scene.render.resolution_y,
        scale_x=scene.render.pixel_aspect_x,
        scale_y=scene.render.pixel_aspect_y,
    )
    mvp = proj @ cam.matrix_world.inverted()
    return [[round(float(mvp[r][c]), 7) for c in range(4)] for r in range(4)]
