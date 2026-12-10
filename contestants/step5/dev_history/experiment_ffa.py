import json
import re
import subprocess
from pathlib import Path

from build import WORKSPACE, compile_cpp

ROOT = WORKSPACE
SOURCE = ROOT / "submission" / "bot.cpp"
BUILDS = [
    ("rush_shield_frost", "RUSH, SHIELD, FROSTBOLT"),
    ("frost_magma_tp", "FROSTBOLT, MAGMA_ORB, TELEPORT"),
    ("frost_lightning_tp", "FROSTBOLT, LIGHTNING, TELEPORT"),
    ("shield_barrage_boom", "SHIELD, FIRE_BARRAGE, BOOMERANG"),
    ("gravity_lightning_hook", "GRAVITY, LIGHTNING, HOOK"),
    ("frost_meteor_hook", "FROSTBOLT, METEOR, HOOK"),
    ("tp_hook_frost", "TELEPORT, HOOK, FROSTBOLT"),
    ("gravity_hook_frost", "GRAVITY, HOOK, FROSTBOLT"),
    ("gravity_swap_frost", "GRAVITY, SWAP, FROSTBOLT"),
    ("wind_shield_lightning", "WIND_STEP, SHIELD, LIGHTNING"),
    ("shock_meteor_frost", "SHOCKWAVE, METEOR, FROSTBOLT"),
    ("shield_lightning_frost", "SHIELD, LIGHTNING, FROSTBOLT"),
    ("frost_lightning_hook_mine", "FROSTBOLT, LIGHTNING, HOOK, FIRE_MINE"),
    ("tp_swap_frost", "TELEPORT, SWAP, FROSTBOLT"),
    ("drain_swap_hook_boom", "DRAIN, SWAP, HOOK, BOOMERANG"),
    ("shield_teleport", "SHIELD, TELEPORT"),
]
MAPS = ["caldera", "glacier", "pillars", "twin_bridge"]
SEEDS = [1, 2, 3]
SPARRING = [ROOT / "bots" / "sparring_frost_magma.exe", ROOT / "bots" / "sparring_shield_barrage.exe"]

base = SOURCE.read_text(encoding="utf-8")
m = re.search(r"return \{([^}]*)\};", base[base.index("Build choose_build"):])
old = m.group(0)
print("variant,wins,entries,avg_rank,avg_ticks,details", flush=True)
for name, skills in BUILDS:
    src = ROOT / "build" / f"ffaexp-{name}.cpp"
    exe = ROOT / "build" / f"ffaexp-{name}.exe"
    src.write_text(base.replace(old, f"return {{{skills}}};", 1), encoding="utf-8")
    compile_cpp(src, exe)
    wins = entries = 0
    ranks = []
    ticks = []
    details = []
    for seed in SEEDS:
        for map_name in MAPS:
            stats = ROOT / "build" / f"ffaexp-{name}-{seed}-{map_name}.json"
            replay = ROOT / "build" / f"ffaexp-{name}-{seed}-{map_name}.txt"
            cmd = [str(ROOT / "arena.exe"), "--mode", "1", "--map", str(ROOT / "maps" / f"{map_name}.txt"),
                   "--seed", str(seed), "--sandbox", "none", "--replay", str(replay), "--stats", str(stats),
                   "--", str(exe), str(SPARRING[0]), str(SPARRING[1]), str(exe)]
            subprocess.run(cmd, cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
            data = json.loads(stats.read_text(encoding="utf-8"))
            pair = []
            for seat in (0, 3):
                me = data["players"][seat]
                wins += int(me["rank"] == 1); entries += 1
                ranks.append(me["rank"]); ticks.append(data["ticks"])
                pair.append(me["rank"])
            details.append(f"{seed}-{map_name[:3]}:{pair[0]}/{pair[1]}")
    print(f"{name},{wins},{entries},{sum(ranks)/len(ranks):.3f},{sum(ticks)/len(ticks):.1f},{' '.join(details)}", flush=True)
