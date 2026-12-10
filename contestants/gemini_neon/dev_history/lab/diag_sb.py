import json
import subprocess
from pathlib import Path
from analyze_replay import analyze

maps = ["maps/caldera.txt", "maps/glacier.txt", "maps/pillars.txt", "maps/twin_bridge.txt"]
for idx, mp in enumerate(maps):
    for order in (0, 1):
        sd = 11 + idx if order == 0 else 21 + idx
        bots = ["submission/bot.exe", "bots/sparring_shield_barrage.exe"] if order == 0 else ["bots/sparring_shield_barrage.exe", "submission/bot.exe"]
        r = f"lab/v6_sb_{idx}_{order}.txt"; s = f"lab/v6_sb_{idx}_{order}.json"
        subprocess.run(["./arena.exe", "--mode", "0", "--map", mp, "--seed", str(sd), "--sandbox", "none",
                        "--replay", r, "--stats", s, "--", *bots], check=True, capture_output=True)
        d = json.loads(Path(s).read_text())
        seat = order
        p = d["players"][seat]; q = d["players"][1 - seat]
        print(f"{Path(mp).stem:12s} s={sd} seat={seat} | BOT R={p['rank']} hp={p['hp']:5.1f} dmg={p['damage']:5.1f} lava={p['lava_damage']:5.1f} heal={p['healed']:4.1f} | SB hp={q['hp']:5.1f} dmg={q['damage']:5.1f} lava={q['lava_damage']:5.1f} heal={q['healed']:4.1f}")
        if p["rank"] != 1:
            analyze(r)
