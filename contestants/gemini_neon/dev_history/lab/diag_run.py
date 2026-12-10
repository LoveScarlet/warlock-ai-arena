import json
import subprocess
from pathlib import Path
from analyze_replay import analyze

cases = [
    ("d_glw_fm_cal", "maps/caldera.txt", "lab/builds_v2/v2_grav_lance_wind.exe", "bots/sparring_frost_magma.exe", 1),
    ("d_glw_sb_cal", "maps/caldera.txt", "lab/builds_v2/v2_grav_lance_wind.exe", "bots/sparring_shield_barrage.exe", 1),
    ("d_glw_sb_cal2", "maps/caldera.txt", "lab/builds_v2/v2_grav_lance_wind.exe", "bots/sparring_shield_barrage.exe", 2),
    ("d_glw_fm_for", "lab/maps/syn_fortress.txt", "lab/builds_v2/v2_grav_lance_wind.exe", "bots/sparring_frost_magma.exe", 1),
    ("d_glw_fm_gla", "maps/glacier.txt", "lab/builds_v2/v2_grav_lance_wind.exe", "bots/sparring_frost_magma.exe", 1),
    ("d_mir_cal", "maps/caldera.txt", "lab/builds_v2/v2_tp_magma_frost.exe", "bots/sparring_frost_magma.exe", 1),
    ("d_mir_gla", "maps/glacier.txt", "lab/builds_v2/v2_tp_magma_frost.exe", "bots/sparring_frost_magma.exe", 1),
]
for tag, mp, b0, b1, sd in cases:
    r = f"lab/{tag}.txt"
    s = f"lab/{tag}.json"
    subprocess.run(["./arena.exe", "--mode", "0", "--map", mp, "--seed", str(sd), "--sandbox", "none",
                    "--replay", r, "--stats", s, "--", b0, b1], check=True, capture_output=True)
    d = json.loads(Path(s).read_text())
    p0, p1 = d["players"][0], d["players"][1]
    print(f"{tag:14s} | t={d['ticks']:4d} | P0({p0['name']:20s}) R={p0['rank']} hp={p0['hp']:5.1f} dmg={p0['damage']:5.1f} lava={p0['lava_damage']:5.1f} heal={p0['healed']:4.1f} | P1 R={p1['rank']} hp={p1['hp']:5.1f} dmg={p1['damage']:5.1f} lava={p1['lava_damage']:5.1f} heal={p1['healed']:4.1f}")
    if p0["rank"] != 1:
        analyze(r)
        print()
