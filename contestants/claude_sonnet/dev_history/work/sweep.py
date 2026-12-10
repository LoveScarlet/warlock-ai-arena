"""Compile several shop builds of submission/bot.cpp and duel each against the sparring bots.
usage: sweep.py out.txt seeds maps  NAME=SKILL,SKILL,SKILL ...
"""
import os
import sys
import time
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(__file__))
import tools  # noqa: E402


def main():
    out, seeds, maps = sys.argv[1], int(sys.argv[2]), sys.argv[3].split(",")
    seed0 = int(os.environ.get("SEED0", "1"))
    specs = [a.split("=") for a in sys.argv[4:]]
    workers = max(4, (os.cpu_count() or 8) - 2)
    lines = [f"workers={workers}"]
    exes = {}
    for name, sk in specs:
        if os.environ.get("NOCOMPILE"):
            exes[name] = tools.ROOT / "work" / "bin" / f"{name}.exe"
        else:
            exes[name] = tools.build_variant(name, sk.split(","), source=os.environ.get("BOT_SRC") or None)
    for name, _ in specs:
        t0 = time.time()
        row = []
        tw = tl = 0
        for opp in (tools.FROST, tools.SHIELD):
            res, faults = tools.duel_batch(exes[name], opp, maps, range(seed0, seed0 + seeds), workers)
            w = sum(v[0] for v in res.values())
            l = sum(v[1] for v in res.values())
            tw += w
            tl += l
            row.append(f"vs {opp.stem[9:]}: W{w} L{l} " + " ".join(f"{m[:4]}:{v[0]}-{v[1]}" for m, v in res.items()) + f" f{faults}")
        lines.append(f"{name:14s} total W{tw} L{tl} | " + " || ".join(row) + f"  ({time.time() - t0:.0f}s)")
        with open(out, "w", encoding="utf-8") as f:
            f.write("\n".join(lines))
    with open(out, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\nDONE")


main()
