import json
import subprocess
from pathlib import Path
from analyze_replay import analyze
from inspect_match import inspect

cases = [
    ("v5_swlr_cal", 0, "maps/caldera.txt", ["submission/bot.exe", "lab/builds_v2/v2_sw_light_rush.exe"], 34),
    ("v5_swlr_gla", 0, "maps/glacier.txt", ["lab/builds_v2/v2_sw_light_rush.exe", "submission/bot.exe"], 44),
    ("v5_sb_gla",   0, "maps/glacier.txt", ["bots/sparring_shield_barrage.exe", "submission/bot.exe"], 22),
    ("v5_mir_gla",  0, "maps/glacier.txt", ["lab/builds_v2/v2_grav_lance_wind.exe", "submission/bot.exe"], 46),
    ("v5_cal_ffa1", 1, "maps/caldera.txt", ["submission/bot.exe", "bots/sparring_frost_magma.exe", "bots/sparring_shield_barrage.exe", "lab/builds_v2/v2_grav_magma_rush.exe"], 201),
    ("v5_cal_ffa2", 1, "maps/caldera.txt", ["bots/sparring_shield_barrage.exe", "submission/bot.exe", "lab/builds_v2/v2_sw_light_rush.exe", "bots/sparring_frost_magma.exe"], 202),
]

for tag, mode, mp, bots, sd in cases:
    r = f"lab/{tag}.txt"; s = f"lab/{tag}.json"
    subprocess.run(["./arena.exe", "--mode", str(mode), "--map", mp, "--seed", str(sd), "--sandbox", "none",
                    "--replay", r, "--stats", s, "--", *bots], check=True, capture_output=True)
    d = json.loads(Path(s).read_text())
    seat = [Path(b).stem for b in bots].index("bot")
    p = d["players"][seat]
    print(f"\n>>> {tag:12s} | t={d['ticks']:4d} | BOT(seat {seat}) rank={p['rank']} hp={p['hp']:5.1f} dmg={p['damage']:5.1f} lava={p['lava_damage']:5.1f} heal={p['healed']:4.1f}")
    if p["rank"] != 1:
        analyze(r)
        inspect(r, seat)
