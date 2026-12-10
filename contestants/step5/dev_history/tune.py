import json
import random
import subprocess
from pathlib import Path

from build import WORKSPACE, compile_cpp

ROOT = WORKSPACE
SOURCE = ROOT / "submission" / "bot.cpp"
MAPS = ["caldera", "glacier", "pillars", "twin_bridge"]
SPARRING = [
    ROOT / "bots" / "sparring_frost_magma.exe",
    ROOT / "bots" / "sparring_shield_barrage.exe",
]
BASE = {
    "BOT_DUEL_RANGE": 6.5,
    "BOT_FFA_RANGE": 12.0,
    "BOT_ORBIT": .45,
    "BOT_FFA_ORBIT": .85,
    "BOT_THREAT_DUEL": 42.0,
    "BOT_THREAT_FFA": 36.0,
    "BOT_SHIELD_SOON": .42,
    "BOT_RUSH_THREAT": 65.0,
    "BOT_FFA_RUSH_THREAT": 40.0,
    "BOT_SEPARATE": 6.0,
    "BOT_SEPARATE_W": 2.8,
    "BOT_CROSSFIRE_W": 6.0,
}
CHOICES = {
    "BOT_DUEL_RANGE": [5.5, 7.5],
    "BOT_FFA_RANGE": [10.5, 13.5],
    "BOT_ORBIT": [.30, .65],
    "BOT_FFA_ORBIT": [.65, 1.05],
    "BOT_THREAT_DUEL": [34.0, 50.0],
    "BOT_THREAT_FFA": [28.0, 44.0],
    "BOT_SHIELD_SOON": [.30, .54],
    "BOT_RUSH_THREAT": [52.0, 78.0],
    "BOT_FFA_RUSH_THREAT": [30.0, 50.0],
    "BOT_SEPARATE": [5.0, 7.0],
    "BOT_SEPARATE_W": [1.6, 4.0],
    "BOT_CROSSFIRE_W": [3.0, 9.0],
}

variants = [("base", dict(BASE))]
for key, values in CHOICES.items():
    for value in values:
        p = dict(BASE); p[key] = value
        variants.append((f"{key.lower()}={value}", p))
rng = random.Random(20261208)
for i in range(6):
    p = {k: rng.choice(v) for k, v in CHOICES.items()}
    variants.append((f"random{i}", p))

def run(exe, mode, map_name, seed, tag):
    stats = ROOT / "build" / f"tune-{tag}.json"
    replay = ROOT / "build" / f"tune-{tag}.txt"
    cmd = [str(ROOT / "arena.exe"), "--mode", str(mode), "--map", str(ROOT / "maps" / f"{map_name}.txt"),
           "--seed", str(seed), "--sandbox", "none", "--replay", str(replay), "--stats", str(stats),
           "--", *map(str, [exe] if mode == 0 else [exe, SPARRING[0], SPARRING[1], exe])]
    if mode == 0:
        cmd = [str(ROOT / "arena.exe"), "--mode", "0", "--map", str(ROOT / "maps" / f"{map_name}.txt"),
               "--seed", str(seed), "--sandbox", "none", "--replay", str(replay), "--stats", str(stats),
               "--", str(exe), str(SPARRING[0])]
    subprocess.run(cmd, cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
    return json.loads(stats.read_text(encoding="utf-8"))

results = []
for index, (name, params) in enumerate(variants):
    exe = ROOT / "build" / f"tune-{index}.exe"
    flags = [f"-D{k}={v}" for k, v in params.items() if v != BASE[k]]
    compile_cpp(SOURCE, exe, extra_flags=flags)
    duel_wins = duel_n = 0
    duel_rank = 0
    ffa_wins = ffa_n = 0
    ffa_rank = 0
    ticks = 0
    for map_name in MAPS:
        for spar in SPARRING:
            for seat in (0, 1):
                stats = ROOT / "build" / f"tune-{index}-d-{map_name}-{spar.stem}-{seat}.json"
                replay = ROOT / "build" / f"tune-{index}-d-{map_name}-{spar.stem}-{seat}.txt"
                bots = [exe, spar] if seat == 0 else [spar, exe]
                cmd = [str(ROOT / "arena.exe"), "--mode", "0", "--map", str(ROOT / "maps" / f"{map_name}.txt"),
                       "--seed", "1", "--sandbox", "none", "--replay", str(replay), "--stats", str(stats),
                       "--", *map(str, bots)]
                subprocess.run(cmd, cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
                data = json.loads(stats.read_text(encoding="utf-8"))
                me = data["players"][seat]
                duel_wins += int(me["rank"] == 1); duel_n += 1; duel_rank += me["rank"]; ticks += data["ticks"]
        stats = ROOT / "build" / f"tune-{index}-f-{map_name}.json"
        replay = ROOT / "build" / f"tune-{index}-f-{map_name}.txt"
        cmd = [str(ROOT / "arena.exe"), "--mode", "1", "--map", str(ROOT / "maps" / f"{map_name}.txt"),
               "--seed", "1", "--sandbox", "none", "--replay", str(replay), "--stats", str(stats),
               "--", str(exe), str(SPARRING[0]), str(SPARRING[1]), str(exe)]
        subprocess.run(cmd, cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
        data = json.loads(stats.read_text(encoding="utf-8"))
        for seat in (0, 3):
            me = data["players"][seat]
            ffa_wins += int(me["rank"] == 1); ffa_n += 1; ffa_rank += me["rank"]; ticks += data["ticks"]
    duel_avg = duel_rank / duel_n
    ffa_avg = ffa_rank / ffa_n
    score = duel_wins * 3 + ffa_wins * 4 - (duel_avg - 1) * 2 - (ffa_avg - 1) * 1.5 + ticks / (duel_n + ffa_n) / 2000
    row = (score, name, duel_wins, duel_n, duel_avg, ffa_wins, ffa_n, ffa_avg, ticks / (duel_n + ffa_n), params)
    results.append(row)
    print(f"{index:02d} {name:32s} score={score:.3f} duel={duel_wins}/{duel_n} avg={duel_avg:.3f} "
          f"ffa={ffa_wins}/{ffa_n} avg={ffa_avg:.3f} ticks={ticks/(duel_n+ffa_n):.1f}", flush=True)

print("\nTOP")
for row in sorted(results, reverse=True)[:10]:
    print(row)
