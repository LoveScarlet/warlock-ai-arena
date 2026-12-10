import json
import subprocess
from pathlib import Path
from analyze_replay import analyze
from inspect_match import inspect

cases = [
    ("ffa_cal", "maps/caldera.txt", 1201, ["submission/bot.exe", "bots/sparring_frost_magma.exe", "bots/sparring_shield_barrage.exe", "bots/sparring_shield_barrage.exe"]),
    ("ffa_twb", "maps/twin_bridge.txt", 1261, ["submission/bot.exe", "bots/sparring_frost_magma.exe", "bots/sparring_shield_barrage.exe", "bots/sparring_shield_barrage.exe"]),
    ("ffa_gla", "maps/glacier.txt", 1221, ["submission/bot.exe", "bots/sparring_frost_magma.exe", "bots/sparring_shield_barrage.exe", "bots/sparring_shield_barrage.exe"]),
]
for tag, mp, sd, bots in cases:
    r = f"lab/{tag}.txt"; s = f"lab/{tag}.json"
    subprocess.run(["./arena.exe", "--mode", "1", "--map", mp, "--seed", str(sd), "--sandbox", "none",
                    "--replay", r, "--stats", s, "--", *bots], check=True, capture_output=True)
    d = json.loads(Path(s).read_text())
    p = d["players"][0]
    print(f"\n>>> {tag} t={d['ticks']} BOT rank={p['rank']} hp={p['hp']:.1f} dmg={p['damage']:.1f} lava={p['lava_damage']:.1f} heal={p['healed']:.1f}")
    analyze(r)
    if p["rank"] != 1:
        inspect(r, 0)
