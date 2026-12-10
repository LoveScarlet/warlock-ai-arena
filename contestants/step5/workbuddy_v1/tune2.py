import json
import subprocess
from pathlib import Path
from build import find_compiler

ROOT = Path(__file__).resolve().parent
OUT = ROOT / "build" / "tuning2"
OUT.mkdir(parents=True, exist_ok=True)
text = (ROOT / "submission" / "bot.cpp").read_text(encoding="utf-8")
compiler = str(find_compiler())
maps = ["caldera", "pillars", "twin_bridge", "glacier"]
bots = ["sparring_frost_magma.exe", "sparring_shield_barrage.exe"]
configs = [(t, h) for t in [1.2, 2.2, 3.2, 4.2] for h in [.40, .55, .70]]
all_rows = []
for threshold, horizon in configs:
    tag = f"t{int(threshold*10)}h{int(horizon*100)}"
    src = text.replace("obs.radius - 2.2", f"obs.radius - {threshold}")
    src = src.replace("std::clamp(-dot(rel, rv) / vv, 0.0, .55)", f"std::clamp(-dot(rel, rv) / vv, 0.0, {horizon})")
    src = src.replace("t < .52", f"t < {horizon - .03}")
    cpp = OUT / f"{tag}.cpp"
    exe = OUT / f"{tag}.exe"
    cpp.write_text(src, encoding="utf-8")
    subprocess.run([compiler, "-std=c++17", "-O2", "-ffp-contract=off", "-static", "-I", str(ROOT),
                    "-DBOT_BUILD=3", str(cpp), "-o", str(exe)], check=True, stdout=subprocess.DEVNULL)
    rows = []
    for bot in bots:
        for mp in maps:
            for seed in [1, 2, 3]:
                reverse = seed == 2
                pair = [ROOT / "bots" / bot, exe] if reverse else [exe, ROOT / "bots" / bot]
                seat = 1 if reverse else 0
                stats = OUT / f"{tag}-{bot[:-4]}-{mp}-{seed}.json"
                replay = OUT / f"{tag}-{bot[:-4]}-{mp}-{seed}.txt"
                subprocess.run([str(ROOT / "arena.exe"), "--mode", "0", "--map", str(ROOT / "maps" / f"{mp}.txt"),
                                "--seed", str(seed), "--sandbox", "none", "--replay", str(replay),
                                "--stats", str(stats), "--", *map(str, pair)], check=True,
                               stdout=subprocess.DEVNULL, timeout=30)
                j = json.loads(stats.read_text(encoding="utf-8"))
                p = j["players"][seat]
                row = {"threshold": threshold, "horizon": horizon, "bot": bot, "map": mp, "seed": seed,
                       "rank": p["rank"], "hp": p["hp"], "damage": p["damage"], "lava": p["lava_damage"],
                       "fault": p["fault"], "timeouts": p["timeouts"]}
                rows.append(row)
                all_rows.append(row)
    print(tag, "wins", sum(r["rank"] == 1 for r in rows), "damage", round(sum(r["damage"] for r in rows)/len(rows),1),
          "hp", round(sum(r["hp"] for r in rows)/len(rows),1), "lava", round(sum(r["lava"] for r in rows)/len(rows),1), flush=True)
(OUT / "results.json").write_text(json.dumps(all_rows, indent=2), encoding="utf-8")
