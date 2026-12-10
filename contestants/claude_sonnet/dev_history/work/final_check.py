"""Assemble submission/bot.cpp from work/bot_next.cpp, compile bot.exe, then run duel + FFA smoke tests."""
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
import tools  # noqa: E402
from build import compile_cpp  # noqa: E402

ROOT = tools.ROOT
out = ROOT / "work" / "final.txt"
lines = []


def log(msg):
    lines.append(msg)
    out.write_text("\n".join(lines), encoding="utf-8")


shutil.copyfile(ROOT / "work" / "bot_next.cpp", ROOT / "submission" / "bot.cpp")
exe = ROOT / "submission" / "bot.exe"
for attempt in range(3):
    try:
        compile_cpp(ROOT / "submission" / "bot.cpp", exe)
        break
    except BaseException as exc:  # noqa: BLE001
        log(f"compile attempt {attempt} failed: {exc!r}")
        time.sleep(2)
else:
    log("COMPILE FAILED")
    sys.exit(1)
log(f"compiled {exe} at {time.strftime('%H:%M:%S')}")

maps = tools.ALL_MAPS
for opp in (tools.FROST, tools.SHIELD):
    t0 = time.time()
    res, faults = tools.duel_batch(str(exe), str(opp), maps, range(11, 13), 6)
    w = sum(v[0] for v in res.values())
    l = sum(v[1] for v in res.values())
    d = sum(v[2] for v in res.values())
    log(f"duel vs {opp.stem}: W{w} L{l} D{d} faults={faults} " +
        " ".join(f"{m[:4]}:{v[0]}-{v[1]}" for m, v in res.items()) + f" ({time.time() - t0:.0f}s)")

t0 = time.time()
first, games, ranksum, wins, faults = tools.ffa_batch(
    [str(exe), str(tools.FROST), str(tools.SHIELD), str(tools.FROST)], maps, range(11, 13), 6)
log("ffa [mine, frost, shield, frost]: " +
    " ".join(f"{m[:4]} {first[m]}/{games[m]} avgrank {ranksum[m] / max(1, games[m]):.2f}" for m in maps) +
    f" | wins by bot {wins} faults={faults} ({time.time() - t0:.0f}s)")
log("DONE")
