import json
import subprocess
from pathlib import Path
from analyze_replay import analyze

cases = [
    ("v4_vs_glr", "maps/caldera.txt", "submission/bot.exe", "lab/builds_v2/v2_grav_light_rush.exe", 32),
    ("v4_vs_sb",  "maps/caldera.txt", "submission/bot.exe", "bots/sparring_shield_barrage.exe", 11),
    ("v4_vs_glw", "maps/caldera.txt", "submission/bot.exe", "lab/builds_v2/v2_grav_lance_wind.exe", 36),
    ("v4_arch",   "lab/maps/syn_archipelago.txt", "submission/bot.exe", "bots/sparring_frost_magma.exe", 16),
    ("v4_twb_ffa","maps/twin_bridge.txt", "submission/bot.exe", "bots/sparring_frost_magma.exe", 200),
]
for tag, mp, b0, b1, sd in cases[:4]:
    r = f"lab/{tag}.txt"; s = f"lab/{tag}.json"
    subprocess.run(["./arena.exe", "--mode", "0", "--map", mp, "--seed", str(sd), "--sandbox", "none",
                    "--replay", r, "--stats", s, "--", b0, b1], check=True, capture_output=True)
    d = json.loads(Path(s).read_text())
    p0, p1 = d["players"][0], d["players"][1]
    print(f"{tag:12s} | t={d['ticks']:4d} | P0 R={p0['rank']} hp={p0['hp']:5.1f} dmg={p0['damage']:5.1f} lava={p0['lava_damage']:5.1f} heal={p0['healed']:4.1f} | P1({p1['name']}) R={p1['rank']} hp={p1['hp']:5.1f} dmg={p1['damage']:5.1f} lava={p1['lava_damage']:5.1f} heal={p1['healed']:4.1f}")
    analyze(r)
    print()
