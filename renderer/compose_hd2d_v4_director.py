# -*- coding: utf-8 -*-
"""HD-2D Hybrid Match Renderer — Pass 2 V3 (Fine-Grained Optical Bloom + Curved Motion Ribbons + Hand-Crafted 18-Skill VFX).

Upgrades over V2:
- Half-resolution Additive Bloom layer (Gaussian glow composited onto dark volcanic stone)
- Real-time colored ground illumination pools beneath every active projectile / blast / rune
- True multi-frame curved motion ribbons (shows curved S-arcs for 奥术追踪弹 & sharp V-bounces for 小火球)
- Bespoke silhouettes & shedding particles for ALL 18 skills (flame teardrops, rotating arcane stars,
  faceted ice spears, cracked magma boulders, curved crescent boomerang blades, curved wind waves,
  helical swap orbs, chained spectral hooks, branching lightning sub-arcs, accretion black holes)
- Velocity-stretched spark streaks & crisp hit-flash / screen-shake / broadcast HUD.
"""
import glob
import json
import math
import os
import random
import shutil
import subprocess
import sys
import wave

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

FONT_BOLD = r"C:\Windows\Fonts\msyhbd.ttc"
FONT_REG = r"C:\Windows\Fonts\msyh.ttc"

SKILL_CN = {
    0: "小火球", 1: "寒冰箭", 2: "爆裂魔雷", 3: "圣光霸体", 4: "烈风推波", 5: "疾风冲锋",
    6: "闪电链", 7: "熔岩重球", 8: "天降陨石", 9: "引力黑洞", 10: "移形换位", 11: "反射护盾",
    12: "闪现", 13: "连发火球", 14: "幽冥钩爪", 15: "回旋飞刃", 16: "御风微步", 17: "奥术追踪弹",
}
SKILL_COLS = {
    0: (255, 112, 30), 1: (72, 226, 255), 2: (255, 86, 48), 3: (255, 224, 92),
    4: (94, 242, 220), 5: (255, 136, 62), 6: (255, 236, 86), 7: (255, 82, 28),
    8: (255, 92, 34), 9: (196, 122, 255), 10: (255, 108, 224), 11: (72, 206, 255),
    12: (96, 245, 255), 13: (255, 178, 52), 14: (56, 239, 125), 15: (163, 255, 38),
    16: (116, 252, 230), 17: (232, 121, 249),
}


def short_name(label):
    for kw in ("Astra", "Sol", "Neon", "Hydrogen", "Opus", "Sonnet", "DeepSeek", "GLM", "Kimi", "豆包", "MiniMax", "Step"):
        if kw in label:
            return kw
    return label.split()[-1]


def font(sz, bold=True):
    return ImageFont.truetype(FONT_BOLD if bold else FONT_REG, sz)


def hex_rgb(h):
    h = h.lstrip("#")
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16))


def project_pt(mvp, x, y, z, W, H):
    cx = mvp[0][0] * x + mvp[0][1] * y + mvp[0][2] * z + mvp[0][3]
    cy = mvp[1][0] * x + mvp[1][1] * y + mvp[1][2] * z + mvp[1][3]
    cw = mvp[3][0] * x + mvp[3][1] * y + mvp[3][2] * z + mvp[3][3]
    if abs(cw) < 1e-6:
        cw = 1e-6
    sx = (cx / cw * 0.5 + 0.5) * W
    sy = (0.5 - cy / cw * 0.5) * H
    return sx, sy


def world_circle_pts(mvp, cx, cy, z, radius, W, H, n=40):
    pts = []
    for i in range(n + 1):
        a = i * math.tau / n
        pts.append(project_pt(mvp, cx + math.cos(a) * radius, cy + math.sin(a) * radius, z, W, H))
    return pts


def draw_dashed_poly(draw, pts, col, width=2, dash_every=2):
    for i in range(0, len(pts) - 1, dash_every):
        draw.line((pts[i], pts[i + 1]), fill=col, width=width)


def load_replay(path):
    header, frames, events = None, [], []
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


def load_cam_tracks(out_dir, qc=False):
    if qc:
        return json.load(open(os.path.join(out_dir, "cam_track_qc.json"), encoding="utf-8"))
    files = sorted(glob.glob(os.path.join(out_dir, "cam_track_*.json")))
    files = [f for f in files if not f.endswith("_qc.json")]
    merged = None
    for fp in files:
        d = json.load(open(fp, encoding="utf-8"))
        if merged is None:
            merged = d
        else:
            merged["mvp"].update(d["mvp"])
    return merged


def synth_sfx_wav(events, wav_path, t0, t1, hold_sec=1.0, hz=20.0, sr=48000):
    dur = (t1 - t0) + hold_sec
    n = int(dur * sr)
    buf = np.zeros((n, 2), dtype=np.float32)
    rng = np.random.default_rng(77)

    noise = rng.standard_normal(n).astype(np.float32)
    k = 180
    rumble = np.convolve(noise, np.ones(k, dtype=np.float32) / k, mode="same")
    rumble = np.convolve(rumble, np.ones(k, dtype=np.float32) / k, mode="same")
    rumble = rumble / (np.max(np.abs(rumble)) + 1e-6) * 0.048
    buf[:, 0] += rumble
    buf[:, 1] += rumble * 0.96

    def add_tone(t_rel, samples, pan=0.0, gain=1.0):
        idx = int(t_rel * sr)
        if idx < 0 or idx >= n:
            return
        m = min(len(samples), n - idx)
        gl = gain * math.sqrt(max(0.0, 0.5 - 0.35 * pan))
        gr = gain * math.sqrt(max(0.0, 0.5 + 0.35 * pan))
        buf[idx:idx + m, 0] += samples[:m] * gl
        buf[idx:idx + m, 1] += samples[:m] * gr

    def mk_whoosh():
        t = np.linspace(0, 0.13, int(0.13 * sr), endpoint=False)
        env = np.sin(np.pi * t / 0.13) ** 1.4
        f = 420.0 + 360.0 * (1.0 - t / 0.13)
        w = np.sin(2 * np.pi * np.cumsum(f) / sr) * 0.45 + rng.standard_normal(len(t)) * 0.22
        return (w * env * 0.14).astype(np.float32)

    def mk_hit():
        t = np.linspace(0, 0.14, int(0.14 * sr), endpoint=False)
        env = np.exp(-t * 25.0)
        f = 240.0 * np.exp(-t * 14.0) + 62.0
        w = np.sin(2 * np.pi * np.cumsum(f) / sr) + rng.standard_normal(len(t)) * 0.40 * np.exp(-t * 42.0)
        return (w * env * 0.42).astype(np.float32)

    def mk_blast():
        t = np.linspace(0, 0.38, int(0.38 * sr), endpoint=False)
        env = np.exp(-t * 8.8)
        f = 150.0 * np.exp(-t * 6.5) + 36.0
        sub = np.sin(2 * np.pi * np.cumsum(f) / sr)
        crackle = np.convolve(rng.standard_normal(len(t)), np.ones(16) / 16.0, mode="same")
        return ((sub * 0.72 + crackle * 0.70) * env * 0.48).astype(np.float32)

    def mk_clash():
        t = np.linspace(0, 0.16, int(0.16 * sr), endpoint=False)
        env = np.exp(-t * 24.0)
        w = np.sin(2 * np.pi * 1240 * t) * 0.55 + np.sin(2 * np.pi * 1880 * t) * 0.45 + np.sin(2 * np.pi * 2600 * t) * 0.25
        return (w * env * 0.32).astype(np.float32)

    def mk_reflect():
        t = np.linspace(0, 0.10, int(0.10 * sr), endpoint=False)
        env = np.exp(-t * 36.0)
        w = np.sin(2 * np.pi * 1580 * t) * 0.55 + np.sin(2 * np.pi * 2380 * t) * 0.35
        return (w * env * 0.18).astype(np.float32)

    def mk_tp():
        t = np.linspace(0, 0.20, int(0.20 * sr), endpoint=False)
        env = np.sin(np.pi * t / 0.20) ** 1.15
        f = 360.0 + 1350.0 * (t / 0.20) ** 1.4
        w = np.sin(2 * np.pi * np.cumsum(f) / sr)
        return (w * env * 0.30).astype(np.float32)

    def mk_pickup():
        t = np.linspace(0, 0.34, int(0.34 * sr), endpoint=False)
        env = np.exp(-t * 8.5)
        w = (
            np.sin(2 * np.pi * 659.25 * t) * (t < 0.12)
            + np.sin(2 * np.pi * 880.0 * t) * ((t >= 0.06) & (t < 0.22))
            + np.sin(2 * np.pi * 1318.5 * t) * (t >= 0.12)
        )
        return (w * env * 0.30).astype(np.float32)

    def mk_kill():
        t = np.linspace(0, 0.62, int(0.62 * sr), endpoint=False)
        env = np.exp(-t * 4.5)
        f = 190.0 * np.exp(-t * 5.0) + 40.0
        sub = np.sin(2 * np.pi * np.cumsum(f) / sr) * 0.88
        bell = (np.sin(2 * np.pi * 523.25 * t) + 0.6 * np.sin(2 * np.pi * 783.99 * t)) * np.exp(-t * 6.5) * 0.48
        return ((sub + bell) * env * 0.55).astype(np.float32)

    sfx = {
        "CAST_FIRE": mk_whoosh(), "HIT": mk_hit(), "BLAST": mk_blast(), "CLASH": mk_clash(),
        "REFLECT": mk_reflect(), "TELEPORT": mk_tp(), "PICKUP": mk_pickup(),
        "KILL_SPELL": mk_kill(), "KILL_LAVA": mk_kill(), "INTERRUPT": mk_clash(),
    }

    for ev in events:
        et = ev["type"]
        if et not in sfx:
            continue
        if et == "BLAST" and ev.get("detail", "") != "impact":
            continue
        t_ev = (int(ev.get("tick", 0)) + float(ev.get("phase", 0.0))) / hz
        if t0 <= t_ev <= t1:
            pos = ev.get("pos", [0, 0])
            pan = max(-0.85, min(0.85, float(pos[0]) / 16.0))
            add_tone(t_ev - t0, sfx[et], pan=pan)

    buf = np.tanh(buf * 1.15)
    pk = float(np.max(np.abs(buf)))
    if pk > 1e-6:
        buf = buf / pk * 0.86
    pcm = (buf * 32767.0).astype(np.int16)
    with wave.open(wav_path, "wb") as wf:
        wf.setnchannels(2)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        wf.writeframes(pcm.tobytes())


# ---------------------------------------------------------------------------
# Fine-Grained Procedural Spell Drawing Helpers
# ---------------------------------------------------------------------------

def draw_tapered_ribbon(d_sharp, d_bloom, pts, w_head, col_outer, col_mid, col_core, bloom_scale=0.5, alpha_mul=1.0, bloom_w_mul=0.95, bloom_alpha=105):
    """Draw a smooth multi-layer tapered glowing ribbon along 2D screen polyline `pts` (tail -> head)."""
    n = len(pts)
    if n < 2:
        return
    # Compute smooth per-vertex normals
    norms = []
    for i in range(n):
        if i == 0:
            dx, dy = pts[1][0] - pts[0][0], pts[1][1] - pts[0][1]
        elif i == n - 1:
            dx, dy = pts[-1][0] - pts[-2][0], pts[-1][1] - pts[-2][1]
        else:
            dx, dy = pts[i + 1][0] - pts[i - 1][0], pts[i + 1][1] - pts[i - 1][1]
        ln = math.hypot(dx, dy) or 1.0
        norms.append((-dy / ln, dx / ln))

    # Draw segment-by-segment quads for true alpha + width ramp!
    for i in range(n - 1):
        u0 = i / float(n - 1)
        u1 = (i + 1) / float(n - 1)
        um = 0.5 * (u0 + u1)
        x0, y0 = pts[i]
        x1, y1 = pts[i + 1]
        nx0, ny0 = norms[i]
        nx1, ny1 = norms[i + 1]

        # 1. Soft bloom wake (half-res)
        w0b = max(1.0, w_head * bloom_w_mul * (u0 ** 1.05)) * bloom_scale
        w1b = max(1.0, w_head * bloom_w_mul * (u1 ** 1.05)) * bloom_scale
        ab = int(bloom_alpha * (um ** 1.25) * alpha_mul)
        if ab > 4:
            poly_b = [
                (x0 * bloom_scale + nx0 * w0b, y0 * bloom_scale + ny0 * w0b),
                (x1 * bloom_scale + nx1 * w1b, y1 * bloom_scale + ny1 * w1b),
                (x1 * bloom_scale - nx1 * w1b, y1 * bloom_scale - ny1 * w1b),
                (x0 * bloom_scale - nx0 * w0b, y0 * bloom_scale - ny0 * w0b),
            ]
            d_bloom.polygon(poly_b, fill=(*col_outer, ab))

        # 2. Sharp outer colored ribbon
        w0o = max(0.8, w_head * (u0 ** 1.15))
        w1o = max(0.8, w_head * (u1 ** 1.15))
        ao = int(215 * (um ** 1.2) * alpha_mul)
        if ao > 5:
            poly_o = [
                (x0 + nx0 * w0o, y0 + ny0 * w0o),
                (x1 + nx1 * w1o, y1 + ny1 * w1o),
                (x1 - nx1 * w1o, y1 - ny1 * w1o),
                (x0 - nx0 * w0o, y0 - ny0 * w0o),
            ]
            d_sharp.polygon(poly_o, fill=(*col_outer, ao))

        # 3. Mid bright ribbon
        w0m = max(0.6, w_head * 0.56 * (u0 ** 1.2))
        w1m = max(0.6, w_head * 0.56 * (u1 ** 1.2))
        am = int(245 * (um ** 1.35) * alpha_mul)
        if am > 6:
            poly_m = [
                (x0 + nx0 * w0m, y0 + ny0 * w0m),
                (x1 + nx1 * w1m, y1 + ny1 * w1m),
                (x1 - nx1 * w1m, y1 - ny1 * w1m),
                (x0 - nx0 * w0m, y0 - ny0 * w0m),
            ]
            d_sharp.polygon(poly_m, fill=(*col_mid, am))

        # 4. White-hot inner core filament on front 70%
        if um > 0.25:
            uc = (um - 0.25) / 0.75
            w0c = max(0.5, w_head * 0.24 * (u0 ** 1.3))
            w1c = max(0.5, w_head * 0.24 * (u1 ** 1.3))
            ac = int(255 * (uc ** 1.1) * alpha_mul)
            poly_c = [
                (x0 + nx0 * w0c, y0 + ny0 * w0c),
                (x1 + nx1 * w1c, y1 + ny1 * w1c),
                (x1 - nx1 * w1c, y1 - ny1 * w1c),
                (x0 - nx0 * w0c, y0 - ny0 * w0c),
            ]
            d_sharp.polygon(poly_c, fill=(*col_core, ac))


def draw_ground_light(d_bloom, mvp, wx, wy, radius, rgb, alpha, W, H, bs=0.5):
    pts = world_circle_pts(mvp, wx, wy, 0.05, radius, W, H, 20)
    pts_b = [(p[0] * bs, p[1] * bs) for p in pts]
    d_bloom.polygon(pts_b, fill=(*rgb, alpha))


def draw_star4(draw, cx, cy, r_out, r_in, angle, fill, outline=None):
    pts = []
    for i in range(8):
        a = angle + i * (math.pi / 4.0)
        r = r_out if (i % 2 == 0) else r_in
        pts.append((cx + math.cos(a) * r, cy + math.sin(a) * r))
    draw.polygon(pts, fill=fill, outline=outline)


def draw_flame_teardrop(draw, cx, cy, ux, uy, r_head, tail_len, wobble, fill):
    """Organic flickering flame teardrop oriented along screen velocity (ux, uy)."""
    nx, ny = -uy, ux
    pts = []
    # Front rounded nose (5 verts) -> billowing sides -> flickering flame tip behind
    for a_deg in (-65, -35, 0, 35, 65):
        a = math.radians(a_deg)
        ca, sa = math.cos(a), math.sin(a)
        px = cx + (ux * ca + nx * sa) * r_head
        py = cy + (uy * ca + ny * sa) * r_head
        pts.append((px, py))
    # Rear flame shoulders + flickering tongue tail
    pts.append((cx - ux * (r_head * 0.85) + nx * (r_head * 0.72 + wobble * 1.4),
                cy - uy * (r_head * 0.85) + ny * (r_head * 0.72 + wobble * 1.4)))
    pts.append((cx - ux * tail_len + nx * (wobble * 2.6),
                cy - uy * tail_len + ny * (wobble * 2.6)))
    pts.append((cx - ux * (r_head * 0.85) - nx * (r_head * 0.72 - wobble * 1.4),
                cy - uy * (r_head * 0.85) - ny * (r_head * 0.72 - wobble * 1.4)))
    draw.polygon(pts, fill=fill)


def build_projectile_history(rframes, events):
    """Map each projectile id -> sorted list of (tick_float, x, y, vx, vy, skill, owner) including exact bounce corners."""
    hist = {}
    for tk, fr in enumerate(rframes):
        for pr in fr.get("projectiles", []):
            pid = pr["id"]
            hist.setdefault(pid, []).append((
                float(tk),
                float(pr["pos"][0]), float(pr["pos"][1]),
                float(pr["velocity"][0]), float(pr["velocity"][1]),
                int(pr["skill"]), int(pr.get("owner", -1)),
            ))
    # Inject exact REFLECT bounce corner vertices so bounced fireball ribbons bend sharply on the stone face!
    reflects = [ev for ev in events if ev["type"] == "REFLECT"]
    for ev in reflects:
        t_rf = float(ev.get("tick", 0)) + float(ev.get("phase", 0.5))
        rx, ry = float(ev["pos"][0]), float(ev["pos"][1])
        # Find nearest projectile at floor(t_rf)
        best_pid, best_d = None, 2.5
        for pid, pts in hist.items():
            for rec in pts:
                if abs(rec[0] - t_rf) <= 1.2:
                    dd = math.hypot(rec[1] - rx, rec[2] - ry)
                    if dd < best_d:
                        best_d = dd
                        best_pid = pid
        if best_pid is not None:
            hist[best_pid].append((t_rf, rx, ry, 0.0, 0.0, hist[best_pid][0][5], hist[best_pid][0][6]))
    for pid in hist:
        hist[pid].sort(key=lambda r: r[0])
    return hist


def sample_prj_trail(hist_pts, ft, cur_x, cur_y, max_ticks_back=7.5):
    """Extract ordered world polyline [(x,y), ...] from `ft - max_ticks_back` up to current interpolated `(cur_x, cur_y)`."""
    t_min = ft - max_ticks_back
    out = []
    # Find interpolated start point at t_min if trajectory existed before t_min
    prev = None
    for rec in hist_pts:
        rt = rec[0]
        if rt > ft:
            break
        if rt < t_min:
            prev = rec
            continue
        if prev is not None and not out:
            dt = max(1e-5, rt - prev[0])
            u = (t_min - prev[0]) / dt
            out.append((prev[1] + (rec[1] - prev[1]) * u, prev[2] + (rec[2] - prev[2]) * u))
        out.append((rec[1], rec[2]))
        prev = rec
    if not out or math.hypot(cur_x - out[-1][0], cur_y - out[-1][1]) > 0.03:
        out.append((cur_x, cur_y))
    return out


# ---------------------------------------------------------------------------
# Main V3 Composer
# ---------------------------------------------------------------------------

def render_vfx_and_compose(replay_path, out_dir, out_mp4, qc=False, hold_sec=1.0, follow_seat=-1):
    header, rframes, events = load_replay(replay_path)
    cam_track = load_cam_tracks(out_dir, qc=qc)
    W, H = int(cam_track["width"]), int(cam_track["height"])
    BW, BH = W // 2, H // 2
    BS = 0.5
    fps = int(cam_track["fps"])
    hz = float(cam_track["hz"])
    t0, t1 = float(cam_track["t0"]), float(cam_track["t1"])
    labels = cam_track["labels"]
    colors = [hex_rgb(c) for c in cam_track["colors"]]
    builds = cam_track["builds"]
    mvp_map = cam_track["mvp"]

    vf_list = sorted(int(k) for k in mvp_map.keys())
    frames_dir = os.path.join(out_dir, "frames")

    prj_hist = build_projectile_history(rframes, events)

    # Pre-process events
    rich_events = []
    last_clash_t = -9.0
    for ev in events:
        tk = int(ev.get("tick", 0))
        ph = float(ev.get("phase", 0.0))
        t_ev = (tk + ph) / hz
        et = ev["type"]
        item = dict(ev)
        item["t_ev"] = t_ev
        if et in ("TELEPORT", "SWAP"):
            p_a = list(ev.get("pos", [0, 0]))
            d_v = ev.get("direction", [0, 0])
            item["start_pos"] = p_a
            item["end_pos"] = [p_a[0] + d_v[0], p_a[1] + d_v[1]]
        elif et == "CLASH":
            if abs(t_ev - last_clash_t) < 0.06:
                continue
            last_clash_t = t_ev
        elif et == "BLAST" and int(ev.get("skill", -1)) == 6 and ev.get("detail", "") == "impact":
            p0 = list(ev.get("pos", [0, 0]))
            d_v = ev.get("direction", [1, 0])
            ln = math.hypot(d_v[0], d_v[1]) or 1.0
            ux, uy = d_v[0] / ln, d_v[1] / ln
            # Ray-clip 16m lightning beam against walls/pillars so bolt terminates cleanly on pillar hit
            max_r = 16.0
            for w_obj in header.get("walls", []):
                wx, wy = w_obj["pos"]
                wr = float(w_obj["radius"]) + 0.375
                ox, oy = wx - p0[0], wy - p0[1]
                proj = ox * ux + oy * uy
                if proj > 0:
                    perp2 = (ox * ox + oy * oy) - proj * proj
                    if perp2 < wr * wr:
                        t_hit = proj - math.sqrt(max(0.0, wr * wr - perp2))
                        if 0.0 < t_hit < max_r:
                            max_r = t_hit
            item["start_pos"] = p0
            item["end_pos"] = [p0[0] + ux * max_r, p0[1] + uy * max_r]
        elif et == "HIT" and int(ev.get("skill", -1)) == 6:
            actor = int(ev.get("actor", -1))
            if 0 <= actor < len(labels) and 0 <= tk < len(rframes):
                item["start_pos"] = list(rframes[tk]["players"][actor]["pos"])
                item["end_pos"] = list(ev.get("pos", [0, 0]))
        rich_events.append(item)

    rng = random.Random(1337)
    sparks = []  # (t_start, life, x, y, z, vx, vy, vz, rgb, size, streak)
    shakes = []
    hit_flashes = []
    float_txts = []
    kill_feed = []

    for ev in rich_events:
        t_ev = ev["t_ev"]
        et = ev["type"]
        pos = ev.get("pos", [0, 0])
        sk = int(ev.get("skill", -1))
        if et == "CLASH":
            shakes.append((t_ev, 0.18, 5.5))
            float_txts.append((t_ev, 0.78, "对波消弹!", (255, 240, 102), pos[0], pos[1], 1.75, True))
            for _ in range(26):
                a = rng.uniform(0, math.tau)
                sp = rng.uniform(4.0, 13.0)
                col = rng.choice([(255, 255, 255), (255, 238, 96), (255, 148, 38), (110, 238, 255)])
                sparks.append((t_ev, rng.uniform(0.22, 0.46), pos[0], pos[1], 0.85, math.cos(a) * sp, math.sin(a) * sp, rng.uniform(2.5, 7.5), col, rng.choice([2.5, 3.5, 4.5]), True))
        elif et == "INTERRUPT":
            shakes.append((t_ev, 0.14, 3.5))
            float_txts.append((t_ev, 0.75, "打断!", (255, 168, 48), pos[0], pos[1], 1.9, True))
            for _ in range(14):
                a = rng.uniform(0, math.tau)
                sp = rng.uniform(2.5, 8.5)
                sparks.append((t_ev, 0.30, pos[0], pos[1], 1.0, math.cos(a) * sp, math.sin(a) * sp, rng.uniform(2.0, 5.5), (255, 210, 82), 3.0, True))
        elif et == "HIT":
            val = int(round(float(ev.get("value", 0))))
            shakes.append((t_ev, 0.15, 5.0 if val >= 20 else 3.0))
            if 0 <= int(ev.get("target", -1)) < len(labels):
                hit_flashes.append((t_ev, 0.14, int(ev["target"])))
            if val > 0:
                float_txts.append((t_ev, 0.75, f"-{val}", (255, 230, 82), pos[0], pos[1], 1.7, False))
            scol = SKILL_COLS.get(sk, (255, 180, 60))
            for _ in range(16):
                a = rng.uniform(0, math.tau)
                sp = rng.uniform(3.0, 10.5)
                sparks.append((t_ev, rng.uniform(0.20, 0.40), pos[0], pos[1], 0.85, math.cos(a) * sp, math.sin(a) * sp, rng.uniform(2.0, 6.5), rng.choice([scol, (255, 255, 255)]), rng.choice([2.5, 3.5]), True))
        elif et == "BLAST":
            if ev.get("detail", "") == "impact":
                r_val = float(ev.get("value", 2.4))
                is_meteor = (sk == 8)
                is_small = (sk in (2, 6, 9))
                if sk != 6:  # Lightning beam has its own crisp bolt; don't double-blast
                    shakes.append((t_ev, 0.32 if is_meteor else 0.16, min(9.5, r_val * (3.0 if is_meteor else 1.5))))
                    scol = SKILL_COLS.get(sk, (255, 118, 34))
                    n_sp = 36 if is_meteor else (14 if is_small else 20)
                    for _ in range(n_sp):
                        a = rng.uniform(0, math.tau)
                        sp = rng.uniform(3.5, 14.0 if is_meteor else 8.5)
                        col = rng.choice([(255, 255, 220), (255, 198, 56), scol, (255, 68, 22)])
                        sparks.append((t_ev, rng.uniform(0.24, 0.62 if is_meteor else 0.38), pos[0], pos[1], 0.45, math.cos(a) * sp, math.sin(a) * sp, rng.uniform(2.8, 9.8 if is_meteor else 6.0), col, rng.choice([2.5, 3.5, 4.0] if is_meteor else [2.0, 3.0]), True))
        elif et == "REFLECT":
            is_wall = (ev.get("detail", "") == "wall")
            float_txts.append((t_ev, 0.52, "弹墙!" if is_wall else "反弹!", (102, 232, 255) if not is_wall else (255, 186, 86), pos[0], pos[1], 1.3, not is_wall))
            for _ in range(14):
                a = rng.uniform(0, math.tau)
                sp = rng.uniform(2.5, 8.5)
                sparks.append((t_ev, 0.28, pos[0], pos[1], 0.85, math.cos(a) * sp, math.sin(a) * sp, rng.uniform(1.5, 5.2), (120, 240, 255) if not is_wall else (255, 186, 86), 3.0, True))
        elif et in ("TELEPORT", "SWAP"):
            p_a = ev.get("start_pos", pos)
            p_b = ev.get("end_pos", pos)
            scol = (255, 108, 224) if et == "SWAP" else ((116, 252, 230) if sk == 16 else (96, 245, 255))
            float_txts.append((t_ev, 0.62, "移形换位!" if et == "SWAP" else (SKILL_CN.get(sk, "闪现") + "!"), scol, p_b[0], p_b[1], 1.65, False))
            for k in range(20):
                u = k / 19.0
                px = p_a[0] + (p_b[0] - p_a[0]) * u
                py = p_a[1] + (p_b[1] - p_a[1]) * u
                sparks.append((t_ev, rng.uniform(0.24, 0.46), px, py, 0.85, rng.uniform(-2.2, 2.2), rng.uniform(-2.2, 2.2), rng.uniform(1.2, 4.4), scol, rng.choice([2.5, 3.5]), False))
        elif et == "PICKUP":
            float_txts.append((t_ev, 0.90, "+30 符文!", (78, 255, 162), pos[0], pos[1], 1.7, True))
            for _ in range(20):
                a = rng.uniform(0, math.tau)
                sp = rng.uniform(2.2, 7.2)
                sparks.append((t_ev, 0.48, pos[0], pos[1], 0.6, math.cos(a) * sp, math.sin(a) * sp, rng.uniform(3.0, 7.5), (88, 255, 172), 3.5, True))
        elif et in ("KILL_SPELL", "KILL_LAVA"):
            shakes.append((t_ev, 0.34, 10.5))
            act, tgt = int(ev.get("actor", -1)), int(ev.get("target", -1))
            an = short_name(labels[act]) if 0 <= act < len(labels) else "岩浆"
            tn = short_name(labels[tgt]) if 0 <= tgt < len(labels) else "?"
            sk_n = "岩浆灼烧" if et == "KILL_LAVA" else SKILL_CN.get(sk, "法术")
            kcol = colors[act] if 0 <= act < len(colors) else (255, 96, 48)
            kill_feed.append((t_ev, f"{an} [{sk_n}] 击杀 {tn}", kcol))
            float_txts.append((t_ev, 1.15, f"击杀 {tn}!", (255, 92, 72), pos[0], pos[1], 2.1, True))
            for _ in range(34):
                a = rng.uniform(0, math.tau)
                sp = rng.uniform(3.5, 13.5)
                sparks.append((t_ev, rng.uniform(0.35, 0.72), pos[0], pos[1], 0.9, math.cos(a) * sp, math.sin(a) * sp, rng.uniform(3.5, 9.5), rng.choice([(255, 255, 255), kcol, (255, 118, 42)]), rng.choice([3.0, 4.0, 5.0]), True))

    f_title = font(16, True)
    f_stat = font(14, True)
    f_name = font(13, True)
    f_tiny = font(11, False)
    f_pop_s = font(18, True)
    f_pop_b = font(23, True)
    f_kf = font(15, True)
    f_badge = font(13, True)

    cam_state = {"zoom": 1.0, "cx": W / 2.0, "cy": H / 2.0}

    def draw_single_frame(vf, is_hold=False, hold_i=0):
        t_sec = t0 + vf / float(fps)
        ft = t_sec * hz
        tk0 = min(len(rframes) - 1, int(math.floor(ft)))
        tk1 = min(len(rframes) - 1, tk0 + 1)
        alpha = ft - tk0
        f0, f1 = rframes[tk0], rframes[tk1]
        mvp = mvp_map[str(vf)]

        base = Image.open(os.path.join(frames_dir, f"vf_{vf:04d}.jpg")).convert("RGB")
        # 1. Screen Shake
        sh_amp = 0.0
        for st, dur, amp in shakes:
            if st <= t_sec < st + dur:
                u = (t_sec - st) / dur
                sh_amp = max(sh_amp, amp * (1.0 - u))
        if sh_amp > 0.35 and not is_hold:
            sx_sh = int(round(math.sin(t_sec * 97.0) * sh_amp))
            sy_sh = int(round(math.cos(t_sec * 123.0) * sh_amp))
            shifted = Image.new("RGB", (W, H), (14, 8, 12))
            shifted.paste(base, (sx_sh, sy_sh))
            base = shifted

        vfx_sharp = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        vfx_bloom = Image.new("RGBA", (BW, BH), (0, 0, 0, 0))
        vfx_bloom_wide = Image.new("RGBA", (BW, BH), (0, 0, 0, 0))
        d = ImageDraw.Draw(vfx_sharp)
        db = ImageDraw.Draw(vfx_bloom)
        dbw = ImageDraw.Draw(vfx_bloom_wide)

        def P(x, y, z=0.0):
            return project_pt(mvp, x, y, z, W, H)

        def Pb(x, y, z=0.0):
            sx, sy = project_pt(mvp, x, y, z, W, H)
            return sx * BS, sy * BS

        def interp_player_pos(seat_idx):
            if seat_idx < 0 or seat_idx >= len(f0["players"]):
                return None
            p0 = f0["players"][seat_idx]
            p1 = f1["players"][seat_idx]
            cont = p0["alive"] and p1["alive"] and math.hypot(p1["pos"][0] - p0["pos"][0], p1["pos"][1] - p0["pos"][1]) < 2.2
            px = p0["pos"][0] + (alpha * (p1["pos"][0] - p0["pos"][0]) if cont else 0.0)
            py = p0["pos"][1] + (alpha * (p1["pos"][1] - p0["pos"][1]) if cont else 0.0)
            return px, py, bool(p0["alive"])

        def draw_caster_tether(owner_seat, tx, ty, tz=0.12, alpha_mul=0.92, pulse_u=None, tip_col=(255, 252, 235), width=2):
            pos_info = interp_player_pos(owner_seat)
            if not pos_info:
                return
            ox, oy, alive = pos_info
            if not alive:
                return
            dist = math.hypot(tx - ox, ty - oy)
            if dist < 0.65:
                return
            ocol = colors[owner_seat] if 0 <= owner_seat < len(colors) else (255, 210, 96)
            arc_h = min(4.2, max(1.35, dist * 0.24))
            segs = 22
            pts = []
            for s_i in range(segs + 1):
                u = s_i / float(segs)
                wx = ox + (tx - ox) * u
                wy = oy + (ty - oy) * u
                wz = 1.08 * (1.0 - u) + tz * u + arc_h * 4.0 * u * (1.0 - u)
                pts.append(P(wx, wy, wz))
            # Tight soft bloom along the 3D parabolic arc
            db.line([(p[0] * BS, p[1] * BS) for p in pts], fill=(*ocol, int(105 * alpha_mul)), width=4)
            # Crisp owner-color -> white-tipped gradient curve (matches 2D clarity in 3D!)
            for s_i in range(segs):
                u = (s_i + 0.5) / float(segs)
                blend = u ** 1.4
                rc = int(ocol[0] * (1.0 - blend) + tip_col[0] * blend)
                gc = int(ocol[1] * (1.0 - blend) + tip_col[1] * blend)
                bc = int(ocol[2] * (1.0 - blend) + tip_col[2] * blend)
                ac = int((215 + 35 * math.sin(u * math.pi)) * alpha_mul)
                d.line((pts[s_i], pts[s_i + 1]), fill=(rc, gc, bc, ac), width=width)
            # Glowing anchor bead at caster wand & target center
            d.ellipse((pts[0][0] - 4.0, pts[0][1] - 4.0, pts[0][0] + 4.0, pts[0][1] + 4.0), fill=(*ocol, int(245 * alpha_mul)), outline=(255, 255, 255, int(230 * alpha_mul)), width=1)
            d.ellipse((pts[-1][0] - 3.0, pts[-1][1] - 3.0, pts[-1][0] + 3.0, pts[-1][1] + 3.0), fill=(*tip_col, int(235 * alpha_mul)))
            # Traveling energy bead along the arc so viewers instantaneously track WHO cast it
            if pulse_u is not None and 0.0 <= pulse_u <= 1.0:
                wx = ox + (tx - ox) * pulse_u
                wy = oy + (ty - oy) * pulse_u
                wz = 1.08 * (1.0 - pulse_u) + tz * pulse_u + arc_h * 4.0 * pulse_u * (1.0 - pulse_u)
                bx, by = P(wx, wy, wz)
                db.ellipse(((bx - 8) * BS, (by - 8) * BS, (bx + 8) * BS, (by + 8) * BS), fill=(*ocol, int(165 * alpha_mul)))
                d.ellipse((bx - 4.5, by - 4.5, bx + 4.5, by + 4.5), fill=(*ocol, int(250 * alpha_mul)))
                d.ellipse((bx - 2.2, by - 2.2, bx + 2.2, by + 2.2), fill=(255, 255, 255, int(255 * alpha_mul)))

        # 1b. Active Windup Parabolic Aim Arcs for Point-Targeted Skills (爆裂魔雷 / 天降陨石 / 引力黑洞)
        for si, pl in enumerate(f0["players"]):
            if not pl.get("alive", False):
                continue
            csk = int(pl.get("cast", -1))
            if csk in (2, 8, 9):
                tgt = pl.get("target", None)
                if tgt and len(tgt) == 2:
                    c_end = float(pl.get("cast_end", tk0 + 3))
                    w_len = 7.0 if csk == 9 else 3.0
                    prog_c = min(1.0, max(0.0, 1.0 - (c_end - ft) / w_len))
                    tip_c = (238, 212, 255) if csk == 9 else (255, 248, 220)
                    draw_caster_tether(si, float(tgt[0]), float(tgt[1]), tz=0.14, alpha_mul=0.95, pulse_u=prog_c, tip_col=tip_c, width=3)
                    # Subtle target preview ring during windup
                    tr_prev = 3.5 if csk == 9 else (2.5 if csk == 8 else 1.1)
                    ocol_w = colors[si] if si < len(colors) else (255, 220, 120)
                    poly_pv = world_circle_pts(mvp, float(tgt[0]), float(tgt[1]), 0.06, tr_prev * (0.4 + 0.6 * prog_c), W, H, 32)
                    draw_dashed_poly(d, poly_pv, (*ocol_w, int(175 * (0.4 + 0.6 * prog_c))), width=2, dash_every=2)

        # 2. Ground Fields — Gravity Black Hole (accretion halo + 4 logarithmic spirals + subtle owner ring; brief launch fade only!)
        for fl in f0.get("fields", []):
            fx, fy = fl["pos"]
            frad = float(fl.get("radius", 3.8))
            f_owner = int(fl.get("owner", -1))
            f_end = float(fl.get("end_tick", fl.get("end_at", tk0 + 42)))
            f_age = ft - (f_end - 42.0)
            draw_ground_light(db, mvp, fx, fy, frad * 0.88, (148, 56, 255), 45, W, H, BS)
            poly_out = world_circle_pts(mvp, fx, fy, 0.06, frad, W, H, 48)
            d.polygon(poly_out, fill=(96, 24, 178, 48))
            d.line(poly_out, fill=(212, 146, 255, 235), width=3)
            if 0 <= f_owner < len(colors):
                ocol_f = colors[f_owner]
                poly_own = world_circle_pts(mvp, fx, fy, 0.07, frad + 0.14, W, H, 48)
                draw_dashed_poly(d, poly_own, (*ocol_f, 195), width=2, dash_every=2)
                # Brief release afterimage (0.35s fade-out), NOT permanently tethered!
                if 0.0 <= f_age < 7.0:
                    fade_f = max(0.0, 1.0 - f_age / 7.0)
                    draw_caster_tether(f_owner, fx, fy, tz=0.16, alpha_mul=0.88 * fade_f, pulse_u=min(1.0, 0.75 + 0.25 * (f_age / 7.0)), tip_col=(236, 206, 255), width=2)
            db.line([(p[0] * BS, p[1] * BS) for p in poly_out], fill=(192, 92, 255, 130), width=3)

            poly_mid = world_circle_pts(mvp, fx, fy, 0.08, frad * 0.64, W, H, 32)
            draw_dashed_poly(d, poly_mid, (226, 176, 255, 195), width=2, dash_every=2)

            # Event horizon dark singularity + incandescent purple accretion ring
            poly_core = world_circle_pts(mvp, fx, fy, 0.12, frad * 0.25, W, H, 24)
            d.polygon(poly_core, fill=(10, 4, 24, 245))
            d.line(poly_core, fill=(238, 196, 255, 250), width=3)
            db.line([(p[0] * BS, p[1] * BS) for p in poly_core], fill=(224, 140, 255, 155), width=3)

            # 4 smooth rotating spiral pull arms
            for a_i in range(4):
                ang = t_sec * 5.2 + a_i * (math.tau / 4.0)
                arm_pts = []
                for step in range(10):
                    u = step / 9.0
                    rr = frad * (0.90 * (1.0 - u) + 0.18 * u)
                    aa = ang + u * 1.65
                    arm_pts.append(P(fx + math.cos(aa) * rr, fy + math.sin(aa) * rr, 0.14))
                d.line(arm_pts, fill=(228, 182, 255, 225), width=3)
                db.line([(p[0] * BS, p[1] * BS) for p in arm_pts], fill=(182, 96, 255, 110), width=2)

            # Inward-spiraling violet stardust motes
            for m_i in range(12):
                u_m = (t_sec * 0.85 + m_i * 0.19) % 1.0
                rr = frad * (0.95 * (1.0 - u_m) + 0.22 * u_m)
                aa = m_i * 1.9 + u_m * 3.6 + t_sec * 2.2
                mx_s, my_s = P(fx + math.cos(aa) * rr, fy + math.sin(aa) * rr, 0.18 + 0.25 * (1.0 - u_m))
                am = int(240 * math.sin(u_m * math.pi))
                d.ellipse((mx_s - 2.5, my_s - 2.5, mx_s + 2.5, my_s + 2.5), fill=(246, 212, 255, am))

        # 3. Mines (upgraded rotating arcane rune ring + pulsing magma core + throw/trigger caster arc!)
        for mn in f0.get("mines", []):
            mx, my = mn["pos"]
            m_owner = int(mn.get("owner", -1))
            arm_tick = float(mn.get("arm_tick", -999))
            triggered = int(mn.get("detonate_at", -1)) >= 0
            cx, cy = P(mx, my, 0.15)
            pulse = 0.5 + 0.5 * math.sin(t_sec * (24.0 if triggered else 6.0))
            ring_r = 2.4 if triggered else 1.0
            poly_m = world_circle_pts(mvp, mx, my, 0.06, ring_r, W, H, 32)
            # Brief throwing parabolic arc ONLY during initial toss/arming (no permanent line afterward!)
            if 0 <= m_owner < len(colors) and ft <= arm_tick:
                throw_u = min(1.0, max(0.0, 1.0 - (arm_tick - ft) / 9.0))
                fade_m = max(0.0, 1.0 - max(0.0, throw_u - 0.65) / 0.35)
                draw_caster_tether(m_owner, mx, my, tz=0.15, alpha_mul=0.90 * fade_m, pulse_u=throw_u, tip_col=(255, 235, 185), width=2)
            if triggered:
                draw_ground_light(db, mvp, mx, my, 1.55, (255, 48, 48), int(55 + 32 * pulse), W, H, BS)
                d.polygon(poly_m, fill=(255, 36, 48, int(44 + 34 * pulse)))
                d.line(poly_m, fill=(255, 118, 124, 245), width=3)
                # 6 rotating danger rune ticks
                for k in range(6):
                    a = t_sec * 5.0 + k * (math.tau / 6.0)
                    p_in = P(mx + math.cos(a) * (ring_r * 0.82), my + math.sin(a) * (ring_r * 0.82), 0.08)
                    p_out = P(mx + math.cos(a) * (ring_r * 1.08), my + math.sin(a) * (ring_r * 1.08), 0.08)
                    d.line((p_in, p_out), fill=(255, 224, 150, 240), width=2)
                d.ellipse((cx - 8, cy - 8, cx + 8, cy + 8), fill=(255, 48, 62, 255), outline=(255, 242, 200, 255), width=2)
                d.ellipse((cx - 3, cy - 3, cx + 3, cy + 3), fill=(255, 255, 235, 255))
            else:
                draw_ground_light(db, mvp, mx, my, 0.85, (255, 110, 32), int(32 + 18 * pulse), W, H, BS)
                m_ring_col = (*colors[m_owner], 195) if 0 <= m_owner < len(colors) else (255, 168, 86, 175)
                draw_dashed_poly(d, poly_m, m_ring_col, width=2, dash_every=2)
                d.ellipse((cx - 6, cy - 6, cx + 6, cy + 6), fill=(255, 122, 36, 230), outline=(255, 225, 150, 225), width=1)
                d.ellipse((cx - 2.5, cy - 2.5, cx + 2.5, cy + 2.5), fill=(255, 246, 188, 240))

        # 4. Warnings (Meteor + Lightning telegraph + Meteor caster parabolic arc!)
        for wn in f0.get("warnings", []):
            wx, wy = wn["pos"]
            wsk = int(wn.get("skill", -1))
            w_owner = int(wn.get("owner", -1))
            left = max(0.0, float(wn.get("fire_tick", tk0)) - ft)
            if wsk == 8:
                wrad = float(wn.get("radius", 2.65))
                prog = 1.0 - min(1.0, left / 22.0)
                if prog < 0.45:
                    fade_met = max(0.0, 1.0 - prog / 0.45)
                    draw_caster_tether(w_owner, wx, wy, tz=0.10, alpha_mul=0.92 * fade_met, pulse_u=min(1.0, prog / 0.45), tip_col=(255, 248, 225), width=3)
                draw_ground_light(db, mvp, wx, wy, wrad * 0.88, (255, 68, 18), int(38 + 42 * prog), W, H, BS)
                poly_w = world_circle_pts(mvp, wx, wy, 0.06, wrad, W, H, 44)
                d.polygon(poly_w, fill=(255, 42, 14, int(42 + 44 * prog)))
                d.line(poly_w, fill=(255, 102, 42, 248), width=3)
                for k in range(12):
                    a = t_sec * 1.6 + k * (math.tau / 12.0)
                    p_in = P(wx + math.cos(a) * (wrad * 0.88), wy + math.sin(a) * (wrad * 0.88), 0.08)
                    p_out = P(wx + math.cos(a) * (wrad * 1.07), wy + math.sin(a) * (wrad * 1.07), 0.08)
                    d.line((p_in, p_out), fill=(255, 202, 82, 230), width=2)
                in_r = max(0.22, wrad * (1.0 - prog * 0.90))
                poly_in = world_circle_pts(mvp, wx, wy, 0.09, in_r, W, H, 32)
                draw_dashed_poly(d, poly_in, (255, 232, 128, 250), width=3, dash_every=2)
                sh_r = max(0.35, wrad * (0.20 + 0.52 * prog))
                poly_sh = world_circle_pts(mvp, wx, wy, 0.07, sh_r, W, H, 24)
                d.polygon(poly_sh, fill=(10, 4, 6, int(75 + 135 * prog)))

                if left < 16.0:
                    mz = left * 1.12 + 0.55
                    mx_w = wx + left * 0.34
                    my_w = wy - left * 0.18
                    tx, ty = P(mx_w, my_w, mz)
                    tx_far, ty_far = P(mx_w + 2.5, my_w - 1.3, mz + 6.4)
                    tx_mid, ty_mid = P(mx_w + 1.5, my_w - 0.78, mz + 3.9)
                    dx_f, dy_f = tx_far - tx, ty_far - ty
                    ln_f = math.hypot(dx_f, dy_f) or 1.0
                    nx_f, ny_f = -dy_f / ln_f, dx_f / ln_f

                    # Tight blazing bloom around meteor comet wake!
                    db.polygon([
                        ((tx + nx_f * 20) * BS, (ty + ny_f * 20) * BS),
                        ((tx - nx_f * 20) * BS, (ty - ny_f * 20) * BS),
                        (tx_far * BS, ty_far * BS),
                    ], fill=(255, 92, 18, 145))
                    db.ellipse(((tx - 22) * BS, (ty - 22) * BS, (tx + 22) * BS, (ty + 22) * BS), fill=(255, 138, 32, 175))

                    d.polygon([(tx + nx_f * 26, ty + ny_f * 26), (tx - nx_f * 26, ty - ny_f * 26), (tx_far, ty_far)], fill=(255, 58, 12, 145))
                    d.polygon([(tx + nx_f * 17, ty + ny_f * 17), (tx - nx_f * 17, ty - ny_f * 17), (tx_mid, ty_mid)], fill=(255, 152, 28, 215))
                    d.line((tx, ty, tx_mid, ty_mid), fill=(255, 246, 178, 245), width=7)

                    rm_e = random.Random(int(wn.get("id", 7)) + int(t_sec * 30))
                    for _ in range(14):
                        u_e = rm_e.uniform(0.12, 1.08)
                        off_e = rm_e.uniform(-18, 18) * (1.1 - u_e * 0.45)
                        ex = tx + dx_f * u_e + nx_f * off_e
                        ey = ty + dy_f * u_e + ny_f * off_e
                        sz_e = rm_e.choice([2.5, 3.5, 4.5])
                        ec = rm_e.choice([(255, 232, 112, 240), (255, 116, 26, 230), (36, 16, 14, 195)])
                        d.line((ex, ey, ex + dx_f * 0.04, ey + dy_f * 0.04), fill=ec, width=int(sz_e))

                    d.ellipse((tx - 24, ty - 24, tx + 24, ty + 24), fill=(255, 92, 20, 155))
                    d.ellipse((tx - 20, ty - 20, tx + 20, ty + 20), fill=(255, 168, 36, 225))
                    rock_pts = []
                    r_base = 17.5 + 3.5 * prog
                    radii_mul = [1.06, 0.82, 1.12, 0.90, 1.08, 0.78, 1.10, 0.88, 1.02, 0.84]
                    rot_r = t_sec * 3.8
                    for k_v, rmul in enumerate(radii_mul):
                        av = rot_r + k_v * (math.tau / len(radii_mul))
                        rock_pts.append((tx + math.cos(av) * r_base * rmul, ty + math.sin(av) * r_base * rmul))
                    d.polygon(rock_pts, fill=(32, 12, 10, 255), outline=(255, 148, 34, 255))
                    for k_c in (0, 3, 6):
                        p_edge = rock_pts[k_c]
                        p_mid = (tx + (p_edge[0] - tx) * 0.45 + 3, ty + (p_edge[1] - ty) * 0.45 - 2)
                        d.line([(tx, ty), p_mid, p_edge], fill=(255, 120, 18, 255), width=4)
                        d.line([(tx, ty), p_mid, p_edge], fill=(255, 244, 160, 255), width=2)
                    d.ellipse((tx - 5, ty - 4, tx + 5, ty + 6), fill=(255, 238, 145, 240))
            elif wsk == 6:
                rng_l = float(wn.get("range", 16.0))
                dd = wn.get("direction", [1, 0])
                ln_l = math.hypot(dd[0], dd[1]) or 1.0
                ux, uy = dd[0] / ln_l, dd[1] / ln_l
                # Clip warning telegraph to walls too
                for w_obj in header.get("walls", []):
                    wwx, wwy = w_obj["pos"]
                    wwr = float(w_obj["radius"]) + 0.375
                    ox, oy = wwx - wx, wwy - wy
                    pr = ox * ux + oy * uy
                    if pr > 0:
                        p2 = (ox * ox + oy * oy) - pr * pr
                        if p2 < wwr * wwr:
                            th = pr - math.sqrt(max(0.0, wwr * wwr - p2))
                            if 0.0 < th < rng_l:
                                rng_l = th
                prog_l = 1.0 - min(1.0, left / 6.0)
                p0 = P(wx, wy, 0.90)
                p1 = P(wx + ux * rng_l, wy + uy * rng_l, 0.90)
                # Crackling golden-cyan pre-charge sightline + caster static sparks
                db.line(((p0[0] * BS, p0[1] * BS), (p1[0] * BS, p1[1] * BS)), fill=(110, 228, 255, int(115 + 95 * prog_l)), width=6)
                d.line((p0, p1), fill=(255, 236, 128, int(145 + 95 * prog_l)), width=2)
                d.ellipse((p0[0] - 8, p0[1] - 8, p0[0] + 8, p0[1] + 8), fill=(255, 248, 175, int(160 + 85 * prog_l)))

        # 5. Dynamic Healing Runes (bobbing emerald crystal + tight halo)
        for rn in f0.get("runes", []):
            rx, ry = rn["pos"]
            bob = 0.78 + 0.22 * math.sin(t_sec * 6.0)
            gx, gy = P(rx, ry, bob)
            draw_ground_light(db, mvp, rx, ry, 1.05, (64, 255, 170), 58, W, H, BS)
            poly_r = world_circle_pts(mvp, rx, ry, 0.08, 0.96, W, H, 28)
            d.polygon(poly_r, fill=(70, 255, 180, 56))
            d.line(poly_r, fill=(116, 255, 206, 235), width=2)
            db.ellipse(((gx - 11) * BS, (gy - 11) * BS, (gx + 11) * BS, (gy + 11) * BS), fill=(72, 255, 180, 145))
            # Faceted emerald crystal
            d.polygon([(gx, gy - 14), (gx + 9, gy), (gx, gy + 14), (gx - 9, gy)], fill=(62, 245, 168, 255), outline=(235, 255, 248, 245))
            d.polygon([(gx, gy - 14), (gx + 9, gy), (gx, gy + 2)], fill=(156, 255, 216, 220))
            d.ellipse((gx - 3, gy - 3, gx + 3, gy + 3), fill=(255, 255, 255, 255))

        # 6. Player Hit-Flash, Cast Glow, Lava Ring, Shield/Drain Auras
        player_pos = {}
        for si in range(len(labels)):
            p0 = f0["players"][si]
            p1 = f1["players"][si]
            if not p0["alive"]:
                continue
            cont = p1["alive"] and math.hypot(p1["pos"][0] - p0["pos"][0], p1["pos"][1] - p0["pos"][1]) < 2.2
            wx = p0["pos"][0] + (alpha * (p1["pos"][0] - p0["pos"][0]) if cont else 0.0)
            wy = p0["pos"][1] + (alpha * (p1["pos"][1] - p0["pos"][1]) if cont else 0.0)
            player_pos[si] = (wx, wy)

            for st, dur, seat_h in hit_flashes:
                if seat_h == si and st <= t_sec < st + dur:
                    u = 1.0 - (t_sec - st) / dur
                    cx, cy = P(wx, wy, 0.9)
                    rr = int(14 + 6 * u)
                    db.ellipse(((cx - rr) * BS, (cy - rr) * BS, (cx + rr) * BS, (cy + rr) * BS), fill=(255, 240, 210, int(140 * u)))
                    d.ellipse((cx - rr * 0.72, cy - rr * 0.72, cx + rr * 0.72, cy + rr * 0.72), fill=(255, 255, 255, int(170 * u)))

            if p0.get("lava", False):
                poly_lv = world_circle_pts(mvp, wx, wy, -0.25, 1.08 + 0.14 * math.sin(t_sec * 18), W, H, 24)
                d.line(poly_lv, fill=(255, 82, 32, 240), width=3)
                db.line([(p[0] * BS, p[1] * BS) for p in poly_lv], fill=(255, 72, 18, 125), width=3)

            if int(p0.get("cast", -1)) >= 0:
                ax_a, ay_a = p0["aim"]
                tx, ty = P(wx + ax_a * 0.78, wy + ay_a * 0.78, 1.15)
                scol = SKILL_COLS.get(int(p0["cast"]), (255, 224, 102))
                db.ellipse(((tx - 10) * BS, (ty - 10) * BS, (tx + 10) * BS, (ty + 10) * BS), fill=(*scol, 155))
                draw_star4(d, tx, ty, 10, 3.2, t_sec * 9.0, (*scol, 235))
                d.ellipse((tx - 3.5, ty - 3.5, tx + 3.5, ty + 3.5), fill=(255, 255, 255, 255))

            # Shield / Drain bubble visual if active
            if p0.get("shield", 0) > 0:
                cx, cy = P(wx, wy, 0.95)
                rr = 28
                db.ellipse(((cx - rr) * BS, (cy - rr) * BS, (cx + rr) * BS, (cy + rr) * BS), outline=(72, 226, 255, 230), width=4)
                d.ellipse((cx - rr, cy - rr, cx + rr, cy + rr), fill=(72, 206, 255, 58), outline=(185, 248, 255, 245), width=3)
            if p0.get("armor", 0) > 0:
                cx, cy = P(wx, wy, 0.95)
                rr = 26
                db.ellipse(((cx - rr) * BS, (cy - rr) * BS, (cx + rr) * BS, (cy + rr) * BS), outline=(255, 218, 86, 210), width=4)
                d.ellipse((cx - rr, cy - rr, cx + rr, cy + rr), fill=(255, 224, 92, 46), outline=(255, 240, 160, 235), width=2)

        # 7. FINE-GRAINED BESPOKE PROJECTILES (Real Curved Ribbons + Bloom + Ground Light + Shedding Particles!)
        for prj in f0.get("projectiles", []):
            pid = prj["id"]
            nprj = next((q for q in f1.get("projectiles", []) if q["id"] == pid), None)
            wx = prj["pos"][0] + (alpha * (nprj["pos"][0] - prj["pos"][0]) if nprj else 0.0)
            wy = prj["pos"][1] + (alpha * (nprj["pos"][1] - prj["pos"][1]) if nprj else 0.0)
            vx, vy = prj["velocity"][0], prj["velocity"][1]
            spd = math.hypot(vx, vy) or 1.0
            ux, uy = vx / spd, vy / spd
            sk = int(prj["skill"])
            owner = int(prj.get("owner", -1))

            # Ground drop shadow
            sx_g, sy_g = P(wx, wy, 0.05)
            d.ellipse((sx_g - 9, sy_g - 5, sx_g + 9, sy_g + 5), fill=(0, 0, 0, 125))

            ax, ay = P(wx, wy, 0.94)
            # Screen-space unit velocity vector for exact silhouette alignment!
            fx_s, fy_s = P(wx + ux * 0.8, wy + uy * 0.8, 0.94)
            svx, svy = fx_s - ax, fy_s - ay
            sln = math.hypot(svx, svy) or 1.0
            sux, suy = svx / sln, svy / sln
            snx, sny = -suy, sux

            # Real curved trajectory history in 2D screen space!
            hist_w = sample_prj_trail(
                prj_hist.get(pid, []), ft, wx, wy,
                max_ticks_back=12.0 if sk == 17 else (7.5 if sk in (0, 7, 15) else 5.5),
            )
            trail_2d = [P(px, py, 0.94) for (px, py) in hist_w]
            if len(trail_2d) < 2:
                trail_2d = [P(wx - ux * 1.1, wy - uy * 1.1, 0.94), (ax, ay)]

            if sk == 0:
                # === 小火球 (0费普攻): Clean restrained fiery teardrop + crisp bounce ribbon (zero oversized glow!) ===
                draw_ground_light(db, mvp, wx, wy, 0.40, (255, 102, 24), 14, W, H, BS)
                draw_tapered_ribbon(d, db, trail_2d, 7.6, (255, 62, 16), (255, 182, 46), (255, 250, 210), BS, 0.85)
                db.ellipse(((ax - 6) * BS, (ay - 6) * BS, (ax + 6) * BS, (ay + 6) * BS), fill=(255, 112, 22, 55))
                wob = math.sin(t_sec * 42.0 + pid * 3.1)
                draw_flame_teardrop(d, ax, ay, sux, suy, 9.2, 18.0 + wob * 2.5, wob, (255, 62, 16, 240))
                draw_flame_teardrop(d, ax + sux * 1.2, ay + suy * 1.2, sux, suy, 6.2, 12.0 + wob * 1.6, -wob * 0.6, (255, 196, 56, 255))
                draw_flame_teardrop(d, ax + sux * 2.2, ay + suy * 2.2, sux, suy, 3.2, 6.4, 0.0, (255, 255, 238, 255))
                re = random.Random(pid * 97 + int(t_sec * 30))
                for k_e in range(5):
                    idx_t = max(0, len(trail_2d) - 1 - re.randint(0, min(len(trail_2d) - 1, 5)))
                    ex, ey = trail_2d[idx_t]
                    ex2, ey2 = ex + re.uniform(-8, 8), ey + re.uniform(-8, 5)
                    ec = re.choice([(255, 240, 130, 225), (255, 148, 36, 205), (255, 72, 18, 185)])
                    d.line((ex2, ey2, ex2 - sux * 4.2, ey2 - suy * 4.2), fill=ec, width=2)

            elif sk == 17:
                # === 奥术追踪弹 (4费大招): EXACT V3-v1 silky violet-magenta wide bloom + ground radiance + curved ribbon + arcane star! ===
                draw_ground_light(dbw, mvp, wx, wy, 1.80, (216, 70, 239), 110, W, H, BS)
                draw_tapered_ribbon(d, dbw, trail_2d, 8.8, (147, 51, 234), (232, 121, 249), (255, 245, 255), BS, 0.98, bloom_w_mul=1.45, bloom_alpha=175)
                dbw.ellipse(((ax - 21) * BS, (ay - 21) * BS, (ax + 21) * BS, (ay + 21) * BS), fill=(232, 102, 255, 235))
                r_halo = 11.5 + 1.5 * math.sin(t_sec * 16.0 + pid)
                d.ellipse((ax - r_halo, ay - r_halo, ax + r_halo, ay + r_halo), outline=(245, 190, 255, 185), width=2)
                ang_s = t_sec * 9.5 + pid * 1.7
                draw_star4(d, ax, ay, 13.5, 4.2, ang_s, (217, 70, 239, 245), outline=(255, 224, 255, 220))
                draw_star4(d, ax, ay, 8.8, 3.0, -ang_s * 1.3 + 0.4, (255, 220, 255, 255))
                d.ellipse((ax - 3.5, ay - 3.5, ax + 3.5, ay + 3.5), fill=(255, 255, 255, 255))
                for o_i in range(2):
                    oa = t_sec * 13.0 + o_i * math.pi + pid
                    ox_s = ax + math.cos(oa) * 13.5
                    oy_s = ay + math.sin(oa) * 10.0
                    d.ellipse((ox_s - 2.2, oy_s - 2.2, ox_s + 2.2, oy_s + 2.2), fill=(255, 235, 255, 240))
                rs = random.Random(pid * 131 + int(t_sec * 24))
                for _ in range(8):
                    idx_t = rs.randint(0, len(trail_2d) - 1)
                    sx_d, sy_d = trail_2d[idx_t]
                    sx_d += rs.uniform(-10, 10)
                    sy_d += rs.uniform(-10, 10)
                    dsz = rs.choice([2.2, 3.2, 4.0])
                    dc = rs.choice([(255, 255, 255, 235), (245, 180, 255, 225), (192, 132, 252, 210)])
                    draw_star4(d, sx_d, sy_d, dsz, dsz * 0.35, 0.0, dc)

            elif sk == 1:
                # === 寒冰箭: Faceted crystalline ice spear + frosty cyan mist ribbon + ice flecks ===
                draw_ground_light(db, mvp, wx, wy, 0.45, (56, 216, 255), 18, W, H, BS)
                draw_tapered_ribbon(d, db, trail_2d, 7.0, (0, 150, 199), (120, 232, 255), (245, 255, 255), BS, 0.95)
                db.ellipse(((ax - 7) * BS, (ay - 7) * BS, (ax + 7) * BS, (ay + 7) * BS), fill=(72, 226, 255, 65))
                # Sharp faceted spear polygon
                tip = (ax + sux * 16.0, ay + suy * 16.0)
                sh_l = (ax - sux * 3.0 + snx * 6.5, ay - suy * 3.0 + sny * 6.5)
                sh_r = (ax - sux * 3.0 - snx * 6.5, ay - suy * 3.0 - sny * 6.5)
                butt = (ax - sux * 12.0, ay - suy * 12.0)
                d.polygon([tip, sh_l, butt, sh_r], fill=(14, 165, 233, 245), outline=(224, 248, 255, 250))
                d.polygon([tip, sh_l, (ax, ay)], fill=(186, 245, 255, 240))
                d.line((tip, butt), fill=(255, 255, 255, 255), width=2)

            elif sk == 7:
                # === 熔岩重球 (V4 MASSIVE UPGRADE): Giant molten obsidian boulder with fiery corona, cracks & orbiting embers ===
                draw_ground_light(db, mvp, wx, wy, 1.8, (255, 72, 14), 65, W, H, BS)
                draw_tapered_ribbon(d, db, trail_2d, 22.0, (215, 36, 8), (255, 126, 22), (255, 232, 145), BS, 0.85, bloom_w_mul=0.55, bloom_alpha=70)
                # Huge blazing bloom halo + outer molten corona
                db.ellipse(((ax - 35) * BS, (ay - 35) * BS, (ax + 35) * BS, (ay + 35) * BS), fill=(255, 78, 14, 95))
                db.ellipse(((ax - 31) * BS, (ay - 31) * BS, (ax + 31) * BS, (ay + 31) * BS), fill=(255, 168, 42, 110))
                d.ellipse((ax - 36, ay - 36, ax + 36, ay + 36), fill=(255, 86, 18, 175))
                d.ellipse((ax - 31, ay - 31, ax + 31, ay + 31), fill=(255, 148, 32, 220))
                # Heavy 12-vertex jagged obsidian rock shell (~2.2x larger radius = 29px!)
                b_pts = []
                rot_b = t_sec * 4.2 + pid
                radii_m = [1.06, 0.88, 1.10, 0.90, 1.05, 0.84, 1.09, 0.89, 1.04, 0.86, 1.08, 0.91]
                for kv, rm in enumerate(radii_m):
                    av = rot_b + kv * (math.tau / 12.0)
                    b_pts.append((ax + math.cos(av) * 28.5 * rm, ay + math.sin(av) * 28.5 * rm))
                d.polygon(b_pts, fill=(36, 11, 9, 255), outline=(255, 162, 42, 255))
                # Inner jagged molten rock crust plate
                inner_pts = [(ax + (px_b - ax) * 0.62, ay + (py_b - ay) * 0.62) for px_b, py_b in b_pts]
                d.polygon(inner_pts, fill=(58, 18, 12, 240))
                # Deep glowing lava fissures radiating from core
                for kc in (0, 2, 5, 7, 9, 11):
                    d.line([(ax, ay), b_pts[kc]], fill=(255, 198, 62, 255), width=4)
                    d.line([(ax, ay), b_pts[kc]], fill=(255, 248, 196, 255), width=2)
                # Blazing incandescent core
                d.ellipse((ax - 11, ay - 11, ax + 11, ay + 11), fill=(255, 196, 56, 255))
                d.ellipse((ax - 6, ay - 6, ax + 6, ay + 6), fill=(255, 252, 224, 255))
                # Orbiting molten magma chunks / sparks shedding off the boulder
                for ko in range(6):
                    oa = rot_b * 1.9 + ko * (math.tau / 6.0)
                    orad = 35.0 + 7.0 * math.sin(t_sec * 9.0 + ko * 1.7)
                    ox = ax + math.cos(oa) * orad
                    oy = ay + math.sin(oa) * orad
                    d.ellipse((ox - 3.5, oy - 3.5, ox + 3.5, oy + 3.5), fill=(255, 220, 105, 245))

            elif sk == 15:
                # === 回旋飞刃: Curved neon crescent twin blades + spinning blur ring ===
                draw_ground_light(db, mvp, wx, wy, 0.55, (148, 255, 36), 24, W, H, BS)
                draw_tapered_ribbon(d, db, trail_2d, 6.5, (101, 210, 18), (185, 255, 68), (245, 255, 220), BS, 0.82)
                db.ellipse(((ax - 10) * BS, (ay - 10) * BS, (ax + 10) * BS, (ay + 10) * BS), fill=(154, 255, 42, 65))
                # Motion-blur spinning ring
                d.ellipse((ax - 15, ay - 11, ax + 15, ay + 11), outline=(185, 255, 88, 145), width=2)
                ang = t_sec * 24.0 + pid
                for off in (0.0, math.pi):
                    a0 = ang + off
                    blade_pts = []
                    for st_b in range(6):
                        u_b = st_b / 5.0
                        aa = a0 + u_b * 1.45
                        r_out = 15.5 * math.sin(u_b * math.pi * 0.85 + 0.15)
                        blade_pts.append((ax + math.cos(aa) * r_out, ay + math.sin(aa) * r_out * 0.78))
                    for st_b in range(5, -1, -1):
                        u_b = st_b / 5.0
                        aa = a0 + u_b * 1.30
                        r_in = 8.5 * math.sin(u_b * math.pi * 0.85 + 0.15)
                        blade_pts.append((ax + math.cos(aa) * r_in, ay + math.sin(aa) * r_in * 0.78))
                    d.polygon(blade_pts, fill=(163, 255, 38, 250), outline=(240, 255, 205, 255))
                d.ellipse((ax - 4, ay - 4, ax + 4, ay + 4), fill=(255, 255, 255, 255))

            elif sk == 4:
                # === 烈风推波: True curved 3-layer glowing cyan wind crescent arc! ===
                draw_ground_light(db, mvp, wx, wy, 2.0, (94, 242, 220), 105, W, H, BS)
                arc_outer, arc_inner = [], []
                for k_w in range(9):
                    u_w = (k_w / 8.0) * 2.0 - 1.0  # -1..1
                    bow = (1.0 - u_w * u_w) * 14.0
                    lat = u_w * 28.0
                    arc_outer.append((ax + sux * bow + snx * lat, ay + suy * bow + sny * lat))
                    arc_inner.append((ax + sux * (bow - 9.0) + snx * (lat * 0.88), ay + suy * (bow - 9.0) + sny * (lat * 0.88)))
                db.line([(p[0] * BS, p[1] * BS) for p in arc_outer], fill=(72, 245, 225, 220), width=8)
                d.polygon(arc_outer + list(reversed(arc_inner)), fill=(94, 242, 220, 175))
                d.line(arc_outer, fill=(235, 255, 255, 250), width=4)

            elif sk == 13:
                # === 连发火球: Sleek rapid-fire golden-orange darts ===
                draw_ground_light(db, mvp, wx, wy, 0.50, (255, 165, 38), 22, W, H, BS)
                draw_tapered_ribbon(d, db, trail_2d, 6.2, (255, 120, 24), (255, 212, 72), (255, 255, 230), BS, 0.95)
                db.ellipse(((ax - 8) * BS, (ay - 8) * BS, (ax + 8) * BS, (ay + 8) * BS), fill=(255, 176, 42, 70))
                draw_flame_teardrop(d, ax, ay, sux, suy, 6.5, 14.0, math.sin(t_sec * 48 + pid), (255, 148, 32, 250))
                d.ellipse((ax - 3.2, ay - 3.2, ax + 3.2, ay + 3.2), fill=(255, 255, 235, 255))

            elif sk == 10:
                # === 移形换位: High-speed violet-pink double-helix orb ===
                draw_ground_light(db, mvp, wx, wy, 0.65, (255, 108, 224), 30, W, H, BS)
                draw_tapered_ribbon(d, db, trail_2d, 7.5, (236, 72, 153), (255, 160, 236), (255, 255, 255), BS, 0.95)
                db.ellipse(((ax - 10) * BS, (ay - 10) * BS, (ax + 10) * BS, (ay + 10) * BS), fill=(255, 108, 224, 75))
                d.ellipse((ax - 9, ay - 9, ax + 9, ay + 9), fill=(255, 108, 224, 245), outline=(255, 240, 255, 255), width=2)
                d.ellipse((ax - 4, ay - 4, ax + 4, ay + 4), fill=(255, 255, 255, 255))

            elif sk == 14:
                # === 幽冥钩爪: Luminous spectral chain from caster + 3-prong claw ===
                draw_ground_light(db, mvp, wx, wy, 1.5, (56, 239, 125), 95, W, H, BS)
                if owner in player_pos:
                    ox_w, oy_w = player_pos[owner]
                    oq = P(ox_w, oy_w, 0.94)
                    db.line(((oq[0] * BS, oq[1] * BS), (ax * BS, ay * BS)), fill=(56, 239, 125, 175), width=4)
                    d.line((oq, (ax, ay)), fill=(56, 239, 125, 225), width=3)
                    d.line((oq, (ax, ay)), fill=(220, 255, 235, 220), width=1)
                # 3-prong claw head
                tip = (ax + sux * 13, ay + suy * 13)
                pl = (ax - sux * 5 + snx * 9, ay - suy * 5 + sny * 9)
                pr_p = (ax - sux * 5 - snx * 9, ay - suy * 5 - sny * 9)
                d.line((pl, tip, pr_p), fill=(120, 255, 172, 255), width=4)
                d.ellipse((ax - 4, ay - 4, ax + 4, ay + 4), fill=(255, 255, 255, 255))

            else:
                draw_tapered_ribbon(d, db, trail_2d, 7.0, (255, 196, 62), (255, 232, 130), (255, 255, 255), BS, 0.90)
                db.ellipse(((ax - 9) * BS, (ay - 9) * BS, (ax + 9) * BS, (ay + 9) * BS), fill=(255, 224, 102, 65))
                d.ellipse((ax - 7, ay - 7, ax + 7, ay + 7), fill=(255, 224, 102, 255))
                d.ellipse((ax - 3, ay - 3, ax + 3, ay + 3), fill=(255, 255, 255, 255))

        # 8. Transient High-Impact Event Flashes (Bloom-Enhanced!)
        for ev in rich_events:
            t_ev = ev["t_ev"]
            et = ev["type"]
            age = t_sec - t_ev
            if age < 0:
                continue

            if et in ("TELEPORT", "SWAP") and age < 0.46:
                u = age / 0.46
                a_line = int(255 * (1.0 - u) ** 1.1)
                sk = int(ev.get("skill", 12))
                col = (255, 108, 224) if et == "SWAP" else ((116, 252, 230) if sk == 16 else (96, 245, 255))
                p_a = ev.get("start_pos", ev["pos"])
                p_b = ev.get("end_pos", ev["pos"])
                qa = P(p_a[0], p_a[1], 0.90)
                qb = P(p_b[0], p_b[1], 0.90)
                db.line(((qa[0] * BS, qa[1] * BS), (qb[0] * BS, qb[1] * BS)), fill=(*col, int(a_line * 0.9)), width=12)
                d.line((qa, qb), fill=(*col, int(a_line * 0.55)), width=12)
                d.line((qa, qb), fill=(*col, a_line), width=5)
                d.line((qa, qb), fill=(255, 255, 255, a_line), width=2)
                r_dep = max(0.15, 1.45 * (1.0 - u))
                r_arr = 0.35 + 1.85 * u
                draw_dashed_poly(d, world_circle_pts(mvp, p_a[0], p_a[1], 0.12, r_dep, W, H, 24), (*col, a_line), width=3, dash_every=2)
                d.line(world_circle_pts(mvp, p_b[0], p_b[1], 0.12, r_arr, W, H, 28), fill=(*col, a_line), width=3)

            elif et in ("BLAST", "HIT") and int(ev.get("skill", -1)) == 6 and (et == "HIT" or ev.get("detail", "") == "impact") and age < 0.34:
                # HIGH-IMPACT 16-segment Jagged Golden-Cyan Thunderbolt + Double Helix Arc + 4 Fork Sub-Arcs + Wide Electric Bloom!
                u = age / 0.34
                a_l = int(255 * (1.0 - u ** 1.6))
                p_a = ev.get("start_pos", ev["pos"])
                p_b = ev.get("end_pos", ev["pos"])
                qa = P(p_a[0], p_a[1], 0.95)
                qb = P(p_b[0], p_b[1], 0.95)
                dx_b, dy_b = qb[0] - qa[0], qb[1] - qa[1]
                blen = math.hypot(dx_b, dy_b) or 1.0
                nx_b, ny_b = -dy_b / blen, dx_b / blen
                segs = 16
                pts = [qa]
                pts2 = [qa]
                rl = random.Random(int(ev.get("id", 1)) * 31 + int(t_sec * 45))
                for i in range(1, segs):
                    frac = i / float(segs)
                    env = math.sin(frac * math.pi)
                    jit1 = rl.uniform(-22, 22) * (0.45 + 0.55 * env)
                    jit2 = rl.uniform(-16, 16) * (0.45 + 0.55 * env)
                    pts.append((qa[0] + dx_b * frac + nx_b * jit1, qa[1] + dy_b * frac + ny_b * jit1))
                    pts2.append((qa[0] + dx_b * frac + nx_b * jit2, qa[1] + dy_b * frac + ny_b * jit2))
                pts.append(qb)
                pts2.append(qb)
                # Dual-channel electric bloom (cyan outer wide halo + golden intense core glow)
                dbw.line([(p[0] * BS, p[1] * BS) for p in pts], fill=(72, 215, 255, int(a_l * 0.72)), width=14)
                db.line([(p[0] * BS, p[1] * BS) for p in pts], fill=(255, 228, 72, int(a_l * 0.98)), width=13)
                # Secondary intertwining cyan arc
                d.line(pts2, fill=(112, 238, 255, int(a_l * 0.85)), width=4)
                # Primary blinding gold-white thunderbolt
                d.line(pts, fill=(255, 206, 38, int(a_l * 0.82)), width=11)
                d.line(pts, fill=(255, 246, 128, a_l), width=6)
                d.line(pts, fill=(255, 255, 255, a_l), width=3)
                # 4 crackling branching fork sub-arcs
                for b_idx in (3, 6, 10, 13):
                    bx0, by0 = pts[b_idx]
                    bpts = [(bx0, by0)]
                    for _ in range(3):
                        bx0 += rl.uniform(-28, 28)
                        by0 += rl.uniform(-28, 28)
                        bpts.append((bx0, by0))
                    db.line([(p[0] * BS, p[1] * BS) for p in bpts], fill=(120, 235, 255, int(a_l * 0.65)), width=4)
                    d.line(bpts, fill=(255, 248, 185, int(a_l * 0.92)), width=2)
                # Impact & muzzle electric star bursts
                if u < 0.55:
                    st_sz = 26 * (1.0 - u / 0.55) + 8
                    draw_star4(d, qa[0], qa[1], st_sz * 0.75, 4.5, t_sec * 14.0, (255, 252, 210, a_l))
                    draw_star4(d, qb[0], qb[1], st_sz * 1.15, 5.5, -t_sec * 16.0, (255, 255, 255, a_l))
                    db.ellipse(((qb[0] - 24) * BS, (qb[1] - 24) * BS, (qb[0] + 24) * BS, (qb[1] + 24) * BS), fill=(255, 238, 110, int(a_l * 0.85)))

            elif et == "CAST_FIRE" and int(ev.get("skill", -1)) != 6 and age < 0.16:
                u = age / 0.16
                a_s = int(235 * (1.0 - u))
                scol = SKILL_COLS.get(int(ev.get("skill", 0)), (255, 210, 96))
                dd = ev.get("direction", [1, 0])
                ang = math.atan2(dd[1], dd[0])
                wx, wy = ev["pos"]
                arc_pts = []
                for k_a in range(9):
                    aa = ang - 0.85 + 1.70 * (k_a / 8.0) * min(1.0, u * 1.4 + 0.3)
                    arc_pts.append(P(wx + math.cos(aa) * 1.28, wy + math.sin(aa) * 1.28, 1.0))
                if len(arc_pts) >= 2:
                    db.line([(p[0] * BS, p[1] * BS) for p in arc_pts], fill=(*scol, int(a_s * 0.8)), width=5)
                    d.line(arc_pts, fill=(*scol, a_s), width=4)
                tx, ty = P(wx + math.cos(ang) * 1.15, wy + math.sin(ang) * 1.15, 1.05)
                draw_star4(d, tx, ty, 12 * (1.0 - u * 0.5), 3.0, ang, (255, 255, 255, a_s))

            elif et == "CLASH" and age < 0.34:
                u = age / 0.34
                a_c = int(255 * (1.0 - u ** 1.3))
                cx, cy = P(ev["pos"][0], ev["pos"][1], 0.95)
                db.ellipse(((cx - 26) * BS, (cy - 26) * BS, (cx + 26) * BS, (cy + 26) * BS), fill=(255, 210, 82, int(a_c * 0.72)))
                if u < 0.35:
                    rf = int(24 * (1.0 - u / 0.35) + 8)
                    d.ellipse((cx - rf, cy - rf, cx + rf, cy + rf), fill=(255, 252, 210, int(195 * (1.0 - u / 0.35))))
                ln = int(38 * (1.0 - u * 0.30))
                ln2 = int(25 * (1.0 - u * 0.35))
                d.line((cx - ln, cy - ln, cx + ln, cy + ln), fill=(255, 178, 36, int(a_c * 0.72)), width=10)
                d.line((cx - ln, cy + ln, cx + ln, cy - ln), fill=(255, 178, 36, int(a_c * 0.72)), width=10)
                d.line((cx - ln, cy - ln, cx + ln, cy + ln), fill=(255, 255, 255, a_c), width=5)
                d.line((cx - ln, cy + ln, cx + ln, cy - ln), fill=(255, 244, 112, a_c), width=5)
                d.line((cx - ln2, cy, cx + ln2, cy), fill=(255, 255, 255, a_c), width=3)
                d.line((cx, cy - ln2, cx, cy + ln2), fill=(255, 255, 255, a_c), width=3)
                rr = int(12 + u * 44)
                rr2 = int(6 + u * 30)
                d.ellipse((cx - rr, cy - rr, cx + rr, cy + rr), outline=(255, 176, 42, a_c), width=4)
                d.ellipse((cx - rr2, cy - rr2, cx + rr2, cy + rr2), outline=(255, 255, 255, a_c), width=2)

            elif et == "BLAST" and ev.get("detail", "") == "impact":
                sk = int(ev.get("skill", 0))
                if sk == 6:
                    # Lightning strike already has its own 14-seg bolt; draw only a tiny crisp spark ring!
                    if age < 0.22:
                        u = age / 0.22
                        a_b = int(220 * (1.0 - u))
                        bx, by = ev["pos"]
                        p_out = world_circle_pts(mvp, bx, by, 0.16, 0.35 + u * 0.65, W, H, 20)
                        d.line(p_out, fill=(255, 240, 110, a_b), width=3)
                    continue
                is_meteor = (sk == 8)
                is_mine = (sk == 2)
                # Strict true physical blast radius (NEVER inflate fuse ticks or small skills!)
                r_max = min(4.2, max(0.9, float(ev.get("value", 2.4))))
                bx, by = ev["pos"]
                if is_meteor and age < 1.85:
                    uc = age / 1.85
                    ac = int(165 * (1.0 - uc ** 1.3))
                    p_cr = world_circle_pts(mvp, bx, by, 0.05, r_max * 0.85, W, H, 32)
                    d.polygon(p_cr, fill=(28, 8, 6, ac))
                    p_cr2 = world_circle_pts(mvp, bx, by, 0.06, r_max * 0.52, W, H, 24)
                    d.polygon(p_cr2, fill=(255, 86, 18, int(ac * 0.72)))
                    draw_ground_light(db, mvp, bx, by, r_max * 0.62, (255, 76, 16), int(ac * 0.40), W, H, BS)
                dur_b = 0.48 if is_meteor else (0.28 if is_mine else 0.32)
                if age < dur_b:
                    u = age / dur_b
                    a_b = int(255 * (1.0 - u))
                    col = SKILL_COLS.get(sk, (255, 132, 34))
                    # Ground light strictly inside real blast radius!
                    draw_ground_light(db, mvp, bx, by, r_max * (0.45 + u * 0.42), col, int(a_b * (0.42 if is_meteor else 0.28)), W, H, BS)
                    if u < 0.38:
                        p_fill = world_circle_pts(mvp, bx, by, 0.14, r_max * (0.35 + u * 1.15), W, H, 28)
                        d.polygon(p_fill, fill=(255, 232, 148, int((185 if is_meteor else 110) * (1.0 - u / 0.38))))
                    p_out = world_circle_pts(mvp, bx, by, 0.16, r_max * (0.30 + u * 0.70), W, H, 32)
                    p_in = world_circle_pts(mvp, bx, by, 0.18, r_max * (0.18 + u * 0.52), W, H, 24)
                    db.line([(p[0] * BS, p[1] * BS) for p in p_out], fill=(*col, int(a_b * (0.75 if is_meteor else 0.50))), width=5 if is_meteor else 3)
                    d.line(p_out, fill=(*col, a_b), width=5 if is_meteor else 3)
                    draw_dashed_poly(d, p_in, (255, 255, 255, a_b), width=2, dash_every=2)

            elif et in ("KILL_SPELL", "KILL_LAVA") and age < 0.55:
                u = age / 0.55
                a_k = int(255 * (1.0 - u))
                bx, by = ev["pos"]
                p_k = world_circle_pts(mvp, bx, by, 0.18, 0.6 + u * 4.5, W, H, 40)
                db.line([(p[0] * BS, p[1] * BS) for p in p_k], fill=(255, 76, 42, a_k), width=6)
                d.line(p_k, fill=(255, 112, 72, a_k), width=5)

        # 9. Velocity-Stretched Glowing Impact Spark Streaks!
        for st, life, x0, y0, z0, vx, vy, vz, col, sz, is_streak in sparks:
            age = t_sec - st
            if 0.0 <= age < life:
                u = age / life
                px_w = x0 + vx * age
                py_w = y0 + vy * age
                pz_w = max(0.05, z0 + vz * age - 9.8 * age * age)
                sx, sy = P(px_w, py_w, pz_w)
                a_p = int(255 * (1.0 - u ** 1.45))
                if is_streak:
                    dt_t = 0.028
                    px_prev = x0 + vx * max(0.0, age - dt_t)
                    py_prev = y0 + vy * max(0.0, age - dt_t)
                    pz_prev = max(0.05, z0 + vz * max(0.0, age - dt_t) - 9.8 * max(0.0, age - dt_t) ** 2)
                    sx0, sy0 = P(px_prev, py_prev, pz_prev)
                    d.line((sx0, sy0, sx, sy), fill=(*col, a_p), width=max(2, int(sz)))
                    if sz >= 3.5:
                        db.ellipse(((sx - 4) * BS, (sy - 4) * BS, (sx + 4) * BS, (sy + 4) * BS), fill=(*col, int(a_p * 0.75)))
                else:
                    d.ellipse((sx - sz, sy - sz, sx + sz, sy + sz), fill=(*col, a_p))

        # --- COMPOSITE DUAL-CHANNEL ADDITIVE BLOOM (Tight for standard skills + Dreamy V3-v1 wide glow for 奥术追踪弹!) ---
        bloom_tight = vfx_bloom.filter(ImageFilter.GaussianBlur(radius=3.2)).resize((W, H), Image.BILINEAR)
        bloom_wide = vfx_bloom_wide.filter(ImageFilter.GaussianBlur(radius=6.5)).resize((W, H), Image.BILINEAR)
        b_arr = np.asarray(base, dtype=np.float32)
        bt_arr = np.asarray(bloom_tight, dtype=np.float32)
        bw_arr = np.asarray(bloom_wide, dtype=np.float32)
        bt_a = bt_arr[:, :, 3:4] / 255.0
        bw_a = bw_arr[:, :, 3:4] / 255.0
        lit_rgb = np.clip(
            b_arr + bt_arr[:, :, :3] * bt_a * 0.55 + bw_arr[:, :, :3] * bw_a * 0.92,
            0, 255,
        ).astype(np.uint8)
        comp = Image.fromarray(lit_rgb, mode="RGB").convert("RGBA")
        comp = Image.alpha_composite(comp, vfx_sharp)

        # Draw crisp HUD + floating bars + combat texts cleanly on top (NO bloom bleed on text!)
        hud = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        dh = ImageDraw.Draw(hud)

        # 10. Floating Name + HP Bar
        for si in range(len(labels)):
            p0 = f0["players"][si]
            p1 = f1["players"][si]
            if not p0["alive"]:
                continue
            wx, wy = player_pos[si]
            hx, hy = P(wx, wy, 2.35)
            hp = max(0.0, float(p0["hp"]))
            hp_r = min(1.0, hp / 160.0)
            sn = short_name(labels[si])
            col = colors[si]
            bw, bh = 58, 7
            bx, by = int(hx - bw // 2), max(84, int(hy - 8))
            tw = dh.textlength(sn, font=f_name)
            dh.text((hx - tw / 2 + 1, by - 17), sn, font=f_name, fill=(0, 0, 0, 230))
            dh.text((hx - tw / 2, by - 18), sn, font=f_name, fill=(*col, 255))
            dh.rectangle((bx - 1, by - 1, bx + bw + 1, by + bh + 1), fill=(10, 12, 20, 235))
            bar_col = (76, 236, 134) if hp_r > 0.45 else ((255, 192, 56) if hp_r > 0.22 else (255, 68, 72))
            dh.rectangle((bx, by, bx + max(2, int(bw * hp_r)), by + bh), fill=(*bar_col, 255))

        # 11. Floating Combat Texts
        for st, dur, txt, col, wx, wy, wz, big in float_txts:
            age = t_sec - st
            if 0.0 <= age < dur:
                u = age / dur
                fx, fy = P(wx, wy, wz)
                fy -= u * 44.0
                a_t = int(255 * (1.0 - u ** 1.7))
                ft_use = f_pop_b if big else f_pop_s
                tw = dh.textlength(txt, font=ft_use)
                for ox, oy in ((-2, 0), (2, 0), (0, -2), (0, 2), (2, 2)):
                    dh.text((fx - tw / 2 + ox, fy + oy), txt, font=ft_use, fill=(10, 8, 18, a_t))
                dh.text((fx - tw / 2, fy), txt, font=ft_use, fill=(*col, a_t))

        # Composite world-space overlays (names + combat popups) onto arena before Director Camera zoom!
        comp = Image.alpha_composite(comp, hud)

        # === DIRECTOR PROTAGONIST CAMERA (smooth zoom & pan when protagonist is knocked near edge/lava!) ===
        safe_r = f0["radius"] + alpha * (f1["radius"] - f0["radius"])
        if follow_seat >= 0 and follow_seat < len(labels):
            pl_f = f0["players"][follow_seat]
            pl_f1 = f1["players"][follow_seat]
            fx_w = pl_f["pos"][0] + alpha * (pl_f1["pos"][0] - pl_f["pos"][0])
            fy_w = pl_f["pos"][1] + alpha * (pl_f1["pos"][1] - pl_f["pos"][1])
            dist_r = math.hypot(fx_w, fy_w) / max(1.0, safe_r)
            in_lava = bool(pl_f.get("lava", False)) or (not pl_f.get("alive", True))
            px_s, py_s = P(fx_w, fy_w, 0.5)

            # Target zoom ramps up smoothly when protagonist nears edge, gets knocked out, or is in lava
            if in_lava:
                tz = 1.56
            elif dist_r > 0.55:
                tz = 1.0 + min(0.54, (dist_r - 0.55) * 1.10)
            else:
                tz = 1.0

            # Blend focal point toward protagonist (stronger when zoomed in)
            w_focus = min(0.86, max(0.0, (tz - 1.0) / 0.45) * 0.86)
            tcx = (W / 2.0) * (1.0 - w_focus) + px_s * w_focus
            tcy = (H / 2.0) * (1.0 - w_focus) + py_s * w_focus

            # Smooth exponential follow (butter-smooth, zero camera jitter!)
            cam_state["zoom"] += (tz - cam_state["zoom"]) * 0.14
            cam_state["cx"] += (tcx - cam_state["cx"]) * 0.16
            cam_state["cy"] += (tcy - cam_state["cy"]) * 0.16

            z = cam_state["zoom"]
            if z > 1.005:
                cw = W / z
                ch = H / z
                # Clamp crop box inside [0..W, 0..H] so zero black borders appear; keep space below top HUD
                x0 = max(0.0, min(W - cw, cam_state["cx"] - cw / 2.0))
                y0 = max(0.0, min(H - ch, cam_state["cy"] - ch / 2.0))
                comp = comp.crop((x0, y0, x0 + cw, y0 + ch)).resize((W, H), Image.BICUBIC)

        # 12. Sleek Dark Top Broadcast HUD (always screen-locked on top, never zoomed/cropped!)
        hud = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        dh = ImageDraw.Draw(hud)
        dh.rectangle((0, 0, W, 62), fill=(11, 14, 24, 218))
        dh.line((0, 62, W, 62), fill=(72, 210, 255, 110), width=2)

        MAP_CN = {
            "caldera": "火山口", "glacier": "冰川", "pillars": "石柱阵",
            "twin_bridge": "双桥", "frost_citadel": "霜寒堡垒", "shattered_cross": "碎岛十字",
        }
        map_cn = MAP_CN.get(header.get("map", "pillars"), header.get("map", "竞技场"))
        dh.rounded_rectangle((14, 8, 224, 54), radius=8, fill=(20, 26, 42, 235), outline=(92, 130, 178, 160), width=1)
        dh.text((26, 11), f"{map_cn} · {t_sec:04.1f}s", font=f_title, fill=(242, 248, 255, 255))
        dh.text((26, 33), f"安全圈 {safe_r:.1f}m", font=f_tiny, fill=(138, 218, 255, 255))

        card_w = 248
        gap = 8
        n_cards = len(labels)
        sx0 = W - 14 - n_cards * card_w - max(0, n_cards - 1) * gap
        for si in range(len(labels)):
            pl = f0["players"][si]
            cx = sx0 + si * (card_w + gap)
            alive = pl["alive"]
            hp = max(0.0, float(pl["hp"]))
            hp_r = min(1.0, hp / 160.0)
            col = colors[si] if alive else (110, 118, 134)
            dh.rounded_rectangle((cx, 6, cx + card_w, 56), radius=7, fill=(18, 22, 36, 230 if alive else 170), outline=(*col, 200 if alive else 80), width=2 if alive else 1)
            dh.ellipse((cx + 8, 12, cx + 18, 22), fill=(*col, 255))
            dh.text((cx + 24, 9), labels[si], font=f_stat, fill=(245, 248, 255, 255) if alive else (128, 134, 148, 210))
            hp_s = f"{hp:.1f}/160" if alive else "阵亡"
            hw = dh.textlength(hp_s, font=f_tiny)
            dh.text((cx + card_w - hw - 8, 11), hp_s, font=f_tiny, fill=(255, 230, 120, 255) if alive else (255, 92, 82, 220))
            bx, by, bw, bh = cx + 8, 29, card_w - 16, 7
            dh.rounded_rectangle((bx, by, bx + bw, by + bh), radius=3, fill=(32, 38, 54, 230))
            if alive:
                dh.rounded_rectangle((bx, by, bx + max(2, int(bw * hp_r)), by + bh), radius=3, fill=(*col, 255))
            sk_line = "  ".join(SKILL_CN.get(s, "") for s in builds[si])
            dh.text((cx + 8, 39), sk_line, font=f_tiny, fill=(182, 198, 224, 230) if alive else (96, 102, 116, 170))

        # 13. Kill Feed
        kf_y = 74
        for k_t, k_txt, k_col in kill_feed:
            if k_t <= t_sec < k_t + 5.0:
                kw = dh.textlength(k_txt, font=f_kf)
                kx = W - int(kw) - 34
                dh.rounded_rectangle((kx, kf_y, W - 14, kf_y + 30), radius=7, fill=(14, 14, 24, 220), outline=(*k_col, 225), width=2)
                dh.text((kx + 11, kf_y + 5), k_txt, font=f_kf, fill=(255, 242, 225, 255))
                kf_y += 36

        return Image.alpha_composite(comp, hud).convert("RGB")

    if qc:
        for vf in vf_list:
            im_out = draw_single_frame(vf)
            qp = os.path.join(out_dir, f"qc_v3_{vf:04d}.jpg")
            im_out.save(qp, quality=94)
            print("Saved QC ->", qp)
        return

    wav_path = os.path.join(out_dir, "hd2d_v3_sfx.wav")
    synth_sfx_wav(rich_events, wav_path, t0, t1, hold_sec=hold_sec, hz=hz)

    ffmpeg_exe = shutil.which("ffmpeg")
    if not ffmpeg_exe:
        import imageio_ffmpeg
        ffmpeg_exe = imageio_ffmpeg.get_ffmpeg_exe()

    cmd = [
        ffmpeg_exe, "-y",
        "-f", "rawvideo", "-vcodec", "rawvideo",
        "-pix_fmt", "rgb24", "-s", f"{W}x{H}", "-r", str(fps),
        "-i", "-",
        "-i", wav_path,
        "-c:v", "libx264", "-preset", "medium", "-crf", "17", "-pix_fmt", "yuv420p",
        "-c:a", "aac", "-b:a", "192k",
        "-af", "loudnorm=I=-15:TP=-1.5:LRA=11",
        "-movflags", "+faststart",
        "-shortest",
        out_mp4,
    ]
    proc = subprocess.Popen(cmd, stdin=subprocess.PIPE)

    hold_n = int(round(hold_sec * fps))
    total_out = len(vf_list) + hold_n
    for i, vf in enumerate(vf_list):
        im_out = draw_single_frame(vf, is_hold=False)
        proc.stdin.write(im_out.tobytes())
        if (i + 1) % 60 == 0 or (i + 1) == len(vf_list):
            print(f"[HD2D-V3] {i+1}/{total_out}", flush=True)

    last_vf = vf_list[-1]
    for hi in range(hold_n):
        im_out = draw_single_frame(last_vf, is_hold=True, hold_i=hi)
        proc.stdin.write(im_out.tobytes())

    proc.stdin.close()
    ret = proc.wait()
    if ret != 0:
        raise RuntimeError(f"ffmpeg failed with code {ret}")
    print(f"DONE HD-2D V3 30fps -> {out_mp4} ({os.path.getsize(out_mp4)/1024/1024:.2f} MB)")


if __name__ == "__main__":
    qc_mode = "--qc" in sys.argv
    follow_seat = -1
    clean_args = []
    i = 1
    while i < len(sys.argv):
        if sys.argv[i] == "--qc":
            i += 1
        elif sys.argv[i] == "--follow-seat" and i + 1 < len(sys.argv):
            follow_seat = int(sys.argv[i + 1])
            i += 2
        else:
            clean_args.append(sys.argv[i])
            i += 1
    render_vfx_and_compose(clean_args[0], clean_args[1], clean_args[2] if len(clean_args) > 2 else "", qc=qc_mode, follow_seat=follow_seat)
