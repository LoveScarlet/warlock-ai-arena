"""Sweep builds: for each build run N duels per (map, opponent) and report win rate."""
import os
import sys
from pathlib import Path

from arena import run

WS = Path(__file__).resolve().parent
ME = WS / "work" / "bot.exe"
FM = WS / "bots" / "sparring_frost_magma.exe"
SB = WS / "bots" / "sparring_shield_barrage.exe"
MAPS = ["caldera", "glacier", "pillars", "twin_bridge"]

NAMES = {1: "frostbolt", 2: "fire_mine", 3: "drain", 4: "shockwave", 5: "rush", 6: "lightning",
         7: "magma_orb", 8: "meteor", 9: "gravity", 10: "swap", 11: "shield", 12: "teleport",
         13: "fire_barrage", 14: "hook", 15: "boomerang", 16: "wind_step", 17: "arcane_lance"}


def score(build, seeds=2, maps=MAPS):
    w = g = 0
    lava = dmg = 0.0
    for m in maps:
        for opp in (FM, SB):
            for seed in range(1, seeds + 1):
                s = run([ME, opp], 0, m, seed, {"WARLOCK_BUILD": build})
                if s is None:
                    continue
                a = s["players"][0]
                w += a["rank"] == 1
                g += 1
                lava += a["lava_damage"]
                dmg += a["damage"]
    return w, g, dmg / max(g, 1), lava / max(g, 1)


if __name__ == "__main__":
    builds = (os.environ.get("BUILDS") or "12,6,2").split()
    seeds = int(os.environ.get("SEEDS", "3"))
    for b in builds:
        w, g, d, l = score(b, seeds)
        label = "+".join(NAMES.get(int(x), x) for x in b.split(","))
        print(f"{b:12s} {label:42s} {w}/{g} = {100.0*w/max(g,1):5.1f}%  dmg={d:5.1f} lava={l:5.1f}", flush=True)
