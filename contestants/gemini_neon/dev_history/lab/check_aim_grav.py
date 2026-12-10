import json
import math
import sys

def check(path, seat=0):
    with open(path) as f:
        hdr = json.loads(next(f))
        frames = {}
        evs = []
        for line in f:
            r = json.loads(line)
            if r["type"] == "FRAME":
                frames[r["tick"]] = r
            else:
                evs.append(r)

    print(f"=== AIM CHECK {path} (seat {seat}) ===")
    behind = ahead = hits = 0
    for e in evs:
        if e["type"] == "CAST_FIRE" and e["actor"] == seat and e["skill"] == 0:
            t0 = e["tick"]
            pid = e["id"]
            # find closest pass to any enemy
            best_d = 99.0; best_t = -1; best_e = -1; best_pr = None
            hit_ev = any(x["type"] == "HIT" and x["id"] == pid for x in evs)
            if hit_ev:
                hits += 1
                continue
            for dt in range(1, 35):
                fr = frames.get(t0 + dt)
                if not fr: break
                pr = next((x for x in fr.get("projectiles", []) if x["id"] == pid), None)
                if not pr: break
                for p in fr["players"]:
                    if p["seat"] == seat or not p["alive"]: continue
                    d = math.hypot(pr["pos"][0] - p["pos"][0], pr["pos"][1] - p["pos"][1])
                    if d < best_d:
                        best_d = d; best_t = t0 + dt; best_e = p["seat"]; best_pr = pr
            if best_pr and best_d < 5.0:
                p = frames[best_t]["players"][best_e]
                # vector from enemy to projectile, dot enemy velocity -> >0 means shot passed AHEAD of enemy, <0 means BEHIND!
                rx = best_pr["pos"][0] - p["pos"][0]
                ry = best_pr["pos"][1] - p["pos"][1]
                vx, vy = p["velocity"]
                sign = rx * vx + ry * vy
                lbl = "AHEAD" if sign > 0 else "BEHIND"
                if sign > 0: ahead += 1
                else: behind += 1
                print(f"  t={t0:4d} miss={best_d:.2f}m {lbl:6s} | e_vel=({vx:+.1f},{vy:+.1f}) rel=({rx:+.2f},{ry:+.2f})")
    print(f"Summary: hits={hits}, behind(under-led)={behind}, ahead(over-led)={ahead}\n")

    # Also check Gravity casts: how long did enemies stay inside, how far from core at end?
    print("=== GRAVITY CHECK ===")
    for e in evs:
        if e["type"] == "BLAST" and e["actor"] == seat and e["skill"] == 9 and e["detail"] == "deploy":
            t0 = e["tick"]
            gx, gy = e["pos"]
            in_ticks = 0
            min_end_d = 99.0
            for dt in range(0, 43):
                fr = frames.get(t0 + dt)
                if not fr: break
                for p in fr["players"]:
                    if p["seat"] == seat or not p["alive"]: continue
                    d = math.hypot(p["pos"][0] - gx, p["pos"][1] - gy)
                    if d <= 3.95: in_ticks += 1
                    if dt == 41: min_end_d = min(min_end_d, d)
            print(f"  t={t0:4d} pos=({gx:+.1f},{gy:+.1f}) enemy_in_ticks={in_ticks:2d} end_dist_to_core={min_end_d:.2f}m (need<=1.65)")

if __name__ == "__main__":
    for p in sys.argv[1:]:
        check(p, 0)
