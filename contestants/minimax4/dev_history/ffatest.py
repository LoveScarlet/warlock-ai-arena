"""FFA evaluation: my bot + 3 sparring bots (2 distinct builds)."""
import os
from pathlib import Path

from arena import run

WS = Path(__file__).resolve().parent
ME = WS / "work" / "bot.exe"
FM = WS / "bots" / "sparring_frost_magma.exe"
SB = WS / "bots" / "sparring_shield_barrage.exe"
MAPS = ["caldera", "glacier", "pillars", "twin_bridge"]


def main():
    build = os.environ.get("BUILD", "12,6,2")
    seeds = int(os.environ.get("SEEDS", "2"))
    env = {"WARLOCK_BUILD": build}
    first = 0
    total = 0
    ranks = []
    for m in MAPS:
        for seed in range(1, seeds + 1):
            for line in ([ME, FM, SB, FM], [ME, SB, FM, SB]):
                s = run(line, 1, m, seed, env)
                if s is None:
                    continue
                total += 1
                me = next(p for p in s["players"] if p["seat"] == 0)
                first += me["rank"] == 1
                ranks.append(me["rank"])
    avg = sum(ranks) / max(len(ranks), 1)
    print(f"FFA build={build} first={first}/{total} = {100.0*first/max(total,1):.1f}%  avgRank={avg:.2f}")


if __name__ == "__main__":
    main()
