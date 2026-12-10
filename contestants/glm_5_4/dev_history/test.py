"""Batch-run local matches: python test.py [seeds...]"""
import json
import subprocess
import sys
from pathlib import Path

from build import WORKSPACE, compile_cpp

MAPS = ["caldera", "glacier", "pillars", "twin_bridge"]
BOTS = ["sparring_frost_magma", "sparring_shield_barrage"]


def run(*bots, mode=0, map_name="caldera", seed=1, sandbox="none"):
    stem = WORKSPACE / "build" / f"t-{Path(bots[0]).stem}-{Path(bots[-1]).stem}-{map_name}-{mode}-{seed}"
    replay, stats = stem.with_suffix(".txt"), stem.with_suffix(".json")
    command = [str(WORKSPACE / "arena.exe"), "--mode", str(mode), "--map",
               str(WORKSPACE / "maps" / f"{map_name}.txt"), "--seed", str(seed),
               "--sandbox", sandbox, "--replay", str(replay), "--stats", str(stats), "--",
               *map(str, bots)]
    subprocess.run(command, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    with stats.open(encoding="utf-8") as stream:
        return json.load(stream)


def main():
    seeds = [int(s) for s in sys.argv[1:] if not s.startswith("--")] or [1, 2, 3]
    mine = str(WORKSPACE / "submission" / "bot.exe")
    ffa = "--ffa" in sys.argv
    for map_name in MAPS:
        for seed in seeds:
            if ffa:
                bots = [mine, str(WORKSPACE / "bots" / f"{BOTS[0]}.exe"),
                        str(WORKSPACE / "bots" / f"{BOTS[1]}.exe"), str(WORKSPACE / "bots" / f"{BOTS[1]}.exe")]
                s = run(*bots, mode=1, map_name=map_name, seed=seed)
                me = next(p for p in s["players"] if p["seat"] == 0)
                print(f"FFA {map_name:12s} seed={seed} rank={me['rank']} hp={me['hp']:.0f} "
                      f"kills={me['spell_kills'] + me['lava_kills']} ticks={s['ticks']} "
                      f"bad={me['bad_lines']} timeouts={me['timeouts']}", flush=True)
            else:
                line = f"DUEL {map_name:12s} seed={seed}: "
                for name in BOTS:
                    s = run(mine, str(WORKSPACE / "bots" / f"{name}.exe"), mode=0, map_name=map_name, seed=seed)
                    me = next(p for p in s["players"] if p["seat"] == 0)
                    foe = next(p for p in s["players"] if p["seat"] == 1)
                    line += (f"{name[9:15]}={'W' if me['rank'] == 1 else 'L'} me={me['hp']:.0f} "
                             f"foe={foe['hp']:.0f} t={s['ticks']} bad={me['bad_lines']} | ")
                print(line, flush=True)


if __name__ == "__main__":
    main()
