import json
import re
import subprocess
import sys
from pathlib import Path

from build import WORKSPACE, compile_cpp

ROOT = WORKSPACE
SOURCE = ROOT / "submission" / "bot.cpp"
BUILDS = [
    ("frost_magma_tp", "FROSTBOLT, MAGMA_ORB, TELEPORT"),
    ("frost_lightning_tp", "FROSTBOLT, LIGHTNING, TELEPORT"),
    ("shield_barrage_boom", "SHIELD, FIRE_BARRAGE, BOOMERANG"),
    ("gravity_lightning_hook", "GRAVITY, LIGHTNING, HOOK"),
    ("frost_meteor_hook", "FROSTBOLT, METEOR, HOOK"),
    ("tp_hook_frost", "TELEPORT, HOOK, FROSTBOLT"),
    ("gravity_hook_frost", "GRAVITY, HOOK, FROSTBOLT"),
    ("gravity_swap_frost", "GRAVITY, SWAP, FROSTBOLT"),
    ("wind_shield_lightning", "WIND_STEP, SHIELD, LIGHTNING"),
    ("rush_shield_frost", "RUSH, SHIELD, FROSTBOLT"),
    ("shock_meteor_frost", "SHOCKWAVE, METEOR, FROSTBOLT"),
    ("shield_lightning_frost", "SHIELD, LIGHTNING, FROSTBOLT"),
    ("frost_lightning_hook_mine", "FROSTBOLT, LIGHTNING, HOOK, FIRE_MINE"),
    ("tp_swap_frost", "TELEPORT, SWAP, FROSTBOLT"),
    ("drain_swap_hook_boom", "DRAIN, SWAP, HOOK, BOOMERANG"),
    ("shield_teleport", "SHIELD, TELEPORT"),
]
MAPS = ["caldera", "glacier", "pillars", "twin_bridge"]
SPARRING = [
    ("frost", ROOT / "bots" / "sparring_frost_magma.exe"),
    ("shield", ROOT / "bots" / "sparring_shield_barrage.exe"),
]

base = SOURCE.read_text(encoding="utf-8")
m = re.search(r"return \{([^}]*)\};", base[base.index("Build choose_build"):])
if not m:
    raise SystemExit("choose_build return not found")
old = m.group(0)
print("variant,wins,matches,avg_rank,avg_ticks,spell_kills,lava_kills,details", flush=True)
for name, skills in BUILDS:
    src = ROOT / "build" / f"exp-{name}.cpp"
    exe = ROOT / "build" / f"exp-{name}.exe"
    src.write_text(base.replace(old, f"return {{{skills}}};", 1), encoding="utf-8")
    compile_cpp(src, exe)
    wins = 0
    ranks = []
    ticks = []
    spells = lavas = 0
    details = []
    for map_name in MAPS:
        for spar_name, spar in SPARRING:
            stats = ROOT / "build" / f"exp-{name}-{map_name}-{spar_name}.json"
            replay = ROOT / "build" / f"exp-{name}-{map_name}-{spar_name}.txt"
            cmd = [str(ROOT / "arena.exe"), "--mode", "0", "--map", str(ROOT / "maps" / f"{map_name}.txt"),
                   "--seed", "1", "--sandbox", "none", "--replay", str(replay), "--stats", str(stats),
                   "--", str(exe), str(spar)]
            subprocess.run(cmd, cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
            data = json.loads(stats.read_text(encoding="utf-8"))
            me = data["players"][0]
            won = me["rank"] == 1
            wins += int(won)
            ranks.append(me["rank"])
            ticks.append(data["ticks"])
            spells += me["spell_kills"]
            lavas += me["lava_kills"]
            details.append(f"{map_name[:3]}-{spar_name[:2]}:{me['rank']}")
    print(f"{name},{wins},8,{sum(ranks)/len(ranks):.3f},{sum(ticks)/len(ticks):.1f},{spells},{lavas},{' '.join(details)}", flush=True)
