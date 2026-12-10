import json
import os
import re
import subprocess
import sys
from pathlib import Path
from build import find_compiler

ROOT = Path(__file__).resolve().parent
SRC = ROOT / "submission" / "bot.cpp"
OUT = ROOT / "build" / "experiments"
OUT.mkdir(parents=True, exist_ok=True)
MAPS = ["caldera", "pillars", "twin_bridge", "glacier"]
BOTS = ["sparring_frost_magma.exe", "sparring_shield_barrage.exe"]
BUILDS = [int(x) for x in sys.argv[1:]] if len(sys.argv) > 1 else list(range(10))
SEEDS = [int(x) for x in os.environ.get("SEEDS", "1,2,3").split(",")]

text = SRC.read_text(encoding="utf-8")
compiler = str(find_compiler())
results = []
for build in BUILDS:
    cpp = OUT / f"b{build}.cpp"
    exe = OUT / f"b{build}.exe"
    cpp.write_text(text, encoding="utf-8")
    cmd = [compiler, "-std=c++17", "-O2", "-ffp-contract=off", "-static", "-I", str(ROOT),
           f"-DBOT_BUILD={build}", str(cpp), "-o", str(exe)]
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
    for bot in BOTS:
        for mp in MAPS:
            for seed in SEEDS:
                reverse = (seed % 2 == 0)
                bots = [ROOT / "bots" / bot, exe] if reverse else [exe, ROOT / "bots" / bot]
                seat = 1 if reverse else 0
                stats = OUT / f"b{build}-{bot[:-4]}-{mp}-{seed}.json"
                replay = OUT / f"b{build}-{bot[:-4]}-{mp}-{seed}.txt"
                run = [str(ROOT / "arena.exe"), "--mode", "0", "--map", str(ROOT / "maps" / f"{mp}.txt"),
                       "--seed", str(seed), "--sandbox", "none", "--replay", str(replay),
                       "--stats", str(stats), "--", *map(str, bots)]
                subprocess.run(run, check=True, stdout=subprocess.DEVNULL, timeout=30)
                j = json.loads(stats.read_text(encoding="utf-8"))
                p = j["players"][seat]
                row = {"build": build, "bot": bot, "map": mp, "seed": seed, "seat": seat,
                       "rank": p["rank"], "hp": p["hp"], "damage": p["damage"],
                       "lava": p["lava_damage"], "spell": p["spell_kills"], "lava_kills": p["lava_kills"],
                       "fault": p["fault"], "timeouts": p["timeouts"], "ticks": j["ticks"]}
                results.append(row)
                print(json.dumps(row), flush=True)

print("\nSUMMARY")
for build in BUILDS:
    rows = [r for r in results if r["build"] == build]
    wins = sum(r["rank"] == 1 for r in rows)
    print(build, "wins", wins, "/", len(rows), "damage", round(sum(r["damage"] for r in rows)/len(rows), 1),
          "hp", round(sum(r["hp"] for r in rows)/len(rows), 1), "lava", round(sum(r["lava"] for r in rows)/len(rows), 1),
          "faults", sum(bool(r["fault"]) + r["timeouts"] for r in rows))
(OUT / "results.json").write_text(json.dumps(results, indent=2), encoding="utf-8")
