import json
import subprocess
import sys
from pathlib import Path

from build import WORKSPACE

ROOT = WORKSPACE
EXE = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT / "submission" / "bot.exe"
SEEDS = [int(x) for x in sys.argv[2].split(",")] if len(sys.argv) > 2 else [1, 2, 3]
MAPS = ["caldera", "glacier", "pillars", "twin_bridge"]
SPARRING = [
    ("frost", ROOT / "bots" / "sparring_frost_magma.exe"),
    ("shield", ROOT / "bots" / "sparring_shield_barrage.exe"),
]

def run(bots, mode, map_name, seed, tag):
    stats = ROOT / "build" / f"eval-{tag}.json"
    replay = ROOT / "build" / f"eval-{tag}.txt"
    cmd = [str(ROOT / "arena.exe"), "--mode", str(mode), "--map", str(ROOT / "maps" / f"{map_name}.txt"),
           "--seed", str(seed), "--sandbox", "none", "--replay", str(replay), "--stats", str(stats),
           "--", *map(str, bots)]
    subprocess.run(cmd, cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
    return json.loads(stats.read_text(encoding="utf-8"))

wins = matches = 0
ranks = []
ticks = []
spell = lava = 0
rows = []
for seed in SEEDS:
    for map_name in MAPS:
        for spar_name, spar in SPARRING:
            for seat in (0, 1):
                bots = [EXE, spar] if seat == 0 else [spar, EXE]
                data = run(bots, 0, map_name, seed, f"duel-{seed}-{map_name}-{spar_name}-{seat}")
                me = data["players"][seat]
                won = me["rank"] == 1
                wins += int(won); matches += 1
                ranks.append(me["rank"]); ticks.append(data["ticks"])
                spell += me["spell_kills"]; lava += me["lava_kills"]
                rows.append((won, seed, map_name, spar_name, seat, me["rank"], data["ticks"], me["hp"]))

print(f"DUEL wins={wins}/{matches} avg_rank={sum(ranks)/len(ranks):.3f} avg_ticks={sum(ticks)/len(ticks):.1f} spell={spell} lava={lava}")
for row in rows:
    if row[0]:
        print("WIN", row)

ffa_wins = ffa_matches = 0
ffa_ranks = []
for seed in SEEDS:
    for map_name in MAPS:
        bots = [EXE, SPARRING[0][1], SPARRING[1][1], EXE]
        data = run(bots, 1, map_name, seed, f"ffa-{seed}-{map_name}")
        for seat in (0, 3):
            me = data["players"][seat]
            ffa_wins += int(me["rank"] == 1); ffa_matches += 1
            ffa_ranks.append(me["rank"])
        print("FFA", seed, map_name, [(p["seat"], p["rank"], round(p["hp"], 1)) for p in data["players"]])
print(f"FFA wins={ffa_wins}/{ffa_matches} avg_rank={sum(ffa_ranks)/len(ffa_ranks):.3f}")
