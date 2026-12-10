import json
import os
import subprocess
import sys
from pathlib import Path
from build import find_compiler

ROOT = Path(__file__).resolve().parent
OUT = ROOT / "build" / "ffa"
OUT.mkdir(parents=True, exist_ok=True)
text = (ROOT / "submission" / "bot.cpp").read_text(encoding="utf-8")
compiler = str(find_compiler())
builds = [int(x) for x in sys.argv[1:]] or [0, 3, 9]
maps = ["caldera", "pillars", "twin_bridge", "glacier"]
all_rows = []
for build in builds:
    cpp = OUT / f"b{build}.cpp"
    exe = OUT / f"b{build}.exe"
    cpp.write_text(text, encoding="utf-8")
    subprocess.run([compiler, "-std=c++17", "-O2", "-ffp-contract=off", "-static", "-I", str(ROOT),
                    f"-DBOT_BUILD={build}", str(cpp), "-o", str(exe)], check=True, stdout=subprocess.DEVNULL)
    rows = []
    for mp in maps:
        for seed in [21, 22, 23, 24, 25, 26, 27, 28]:
            seat = seed % 4
            mix = os.environ.get("FFA_MIX", "default")
            if mix == "shield":
                pair = [ROOT / "bots" / "sparring_shield_barrage.exe",
                        ROOT / "bots" / "sparring_shield_barrage.exe",
                        ROOT / "bots" / "sparring_frost_magma.exe"]
            elif mix == "frost":
                pair = [ROOT / "bots" / "sparring_frost_magma.exe"] * 3
            else:
                pair = [ROOT / "bots" / "sparring_frost_magma.exe",
                        ROOT / "bots" / "sparring_shield_barrage.exe",
                        ROOT / "bots" / "sparring_frost_magma.exe"]
            pair.insert(seat, exe)
            stats = OUT / f"b{build}-{mp}-{seed}.json"
            replay = OUT / f"b{build}-{mp}-{seed}.txt"
            subprocess.run([str(ROOT / "arena.exe"), "--mode", "1", "--map", str(ROOT / "maps" / f"{mp}.txt"),
                            "--seed", str(seed), "--sandbox", "none", "--replay", str(replay),
                            "--stats", str(stats), "--", *map(str, pair)], check=True,
                           stdout=subprocess.DEVNULL, timeout=30)
            j = json.loads(stats.read_text(encoding="utf-8"))
            p = j["players"][seat]
            row = {"build": build, "map": mp, "seed": seed, "seat": seat, "rank": p["rank"],
                   "hp": p["hp"], "damage": p["damage"], "lava": p["lava_damage"],
                   "spell": p["spell_kills"], "lava_kills": p["lava_kills"],
                   "fault": p["fault"], "timeouts": p["timeouts"], "ticks": j["ticks"]}
            rows.append(row)
            all_rows.append(row)
    print(build, "wins", sum(r["rank"] == 1 for r in rows), "top2", sum(r["rank"] <= 2 for r in rows),
          "damage", round(sum(r["damage"] for r in rows)/len(rows),1),
          "hp", round(sum(r["hp"] for r in rows)/len(rows),1),
          "lava", round(sum(r["lava"] for r in rows)/len(rows),1), flush=True)
(OUT / "results.json").write_text(json.dumps(all_rows, indent=2), encoding="utf-8")
