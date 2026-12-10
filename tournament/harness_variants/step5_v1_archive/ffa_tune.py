import json
import subprocess
from pathlib import Path
from build import find_compiler

ROOT = Path(__file__).resolve().parent
OUT = ROOT / "build" / "ffa_tuning"
OUT.mkdir(parents=True, exist_ok=True)
text = (ROOT / "submission" / "bot.cpp").read_text(encoding="utf-8")
compiler = str(find_compiler())
maps = ["caldera", "pillars", "twin_bridge", "glacier"]
configs = [(w, k, t) for w in [.025, .075] for k in [6.2, 7.4, 8.6] for t in [2.2, 3.2]]
all_rows = []
for weight, kite, threshold in configs:
    tag = f"w{int(weight*1000)}k{int(kite*10)}t{int(threshold*10)}"
    src = text.replace("info.mode == 1 ? .075 : .025", f"info.mode == 1 ? {weight} : .025")
    src = src.replace("const double kite_dist = 6.2;", f"const double kite_dist = info.mode == 1 ? {kite} : 6.2;")
    src = src.replace("obs.radius - 2.2", f"obs.radius - {threshold}")
    cpp = OUT / f"{tag}.cpp"
    exe = OUT / f"{tag}.exe"
    cpp.write_text(src, encoding="utf-8")
    subprocess.run([compiler, "-std=c++17", "-O2", "-ffp-contract=off", "-static", "-I", str(ROOT),
                    "-DBOT_BUILD=3", str(cpp), "-o", str(exe)], check=True, stdout=subprocess.DEVNULL)
    rows = []
    for mp in maps:
        for seed in [11, 12, 13, 14, 15, 16, 17, 18]:
            seat = seed % 4
            pair = [ROOT / "bots" / "sparring_frost_magma.exe",
                    ROOT / "bots" / "sparring_shield_barrage.exe",
                    ROOT / "bots" / "sparring_frost_magma.exe"]
            pair.insert(seat, exe)
            stats = OUT / f"{tag}-{mp}-{seed}.json"
            replay = OUT / f"{tag}-{mp}-{seed}.txt"
            subprocess.run([str(ROOT / "arena.exe"), "--mode", "1", "--map", str(ROOT / "maps" / f"{mp}.txt"),
                            "--seed", str(seed), "--sandbox", "none", "--replay", str(replay),
                            "--stats", str(stats), "--", *map(str, pair)], check=True,
                           stdout=subprocess.DEVNULL, timeout=30)
            j = json.loads(stats.read_text(encoding="utf-8"))
            p = j["players"][seat]
            row = {"weight": weight, "kite": kite, "threshold": threshold, "map": mp, "seed": seed,
                   "rank": p["rank"], "hp": p["hp"], "damage": p["damage"], "lava": p["lava_damage"],
                   "fault": p["fault"], "timeouts": p["timeouts"]}
            rows.append(row)
            all_rows.append(row)
    print(tag, "wins", sum(r["rank"] == 1 for r in rows), "top2", sum(r["rank"] <= 2 for r in rows),
          "damage", round(sum(r["damage"] for r in rows)/len(rows),1),
          "hp", round(sum(r["hp"] for r in rows)/len(rows),1),
          "lava", round(sum(r["lava"] for r in rows)/len(rows),1), flush=True)
(OUT / "results.json").write_text(json.dumps(all_rows, indent=2), encoding="utf-8")
