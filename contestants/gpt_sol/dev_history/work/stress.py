"""Geometry and protocol stress tests with locally generated maps."""
from collections import Counter
import argparse
import json
import math
from pathlib import Path
import subprocess

import bench

MAPS = {
    "test_ice": """WARLOCK_MAP 1
name test_ice
bounds 36
ice_from 0.37
wall -2.4 -1.1 0.88
wall 2.4 1.1 0.88
wall -4.5 3.6 1.15
wall 4.5 -3.6 1.15
wall 1.8 5.9 .98
wall -1.8 -5.9 .98
ice -3.8 -3.9 2.5
ice 3.8 3.9 2.5
""",
    "test_shards": """WARLOCK_MAP 1
name test_shards
bounds 28
island -6.5 0 4.2
island 6.5 0 4.2
island 0 6.5 4.2
island 0 -6.5 4.2
island 0 0 2.2
bridge 4.9 .85 680
wall -5.2 0.6 0.8
wall 5.2 -0.6 0.8
wall 0.7 4.5 0.7
wall -0.7 -4.5 0.7
ice -6.5 0 3.3
ice 6.5 0 3.3
""",
}


def dense():
    lines = ["WARLOCK_MAP 1", "name test_dense", "bounds 36"]
    for r, radius, offset in [(3.7, .53, .14), (6.8, .63, .0), (9.8, .58, .11), (12.4, .69, .25)]:
        for n in range(12):
            a = n * math.tau / 12 + offset
            lines.append(f"wall {r * math.cos(a):.5f} {r * math.sin(a):.5f} {radius}")
    return "\n".join(lines) + "\n"


def main():
    p = argparse.ArgumentParser()
    p.add_argument("bot")
    p.add_argument("tag")
    p.add_argument("--extra", default="work/foil0.exe")
    p.add_argument("--skip-dense", action="store_true")
    args = p.parse_args()
    scratch = bench.ROOT / "work" / args.tag
    scratch.mkdir(exist_ok=True)
    maps = MAPS.copy()
    if not args.skip_dense:
        maps["test_dense"] = dense()
    totals = []
    for name, content in maps.items():
        map_file = scratch / f"{name}.map"
        map_file.write_text(content, encoding="utf-8")
        for mode in range(2):
            for n in (641, 22781, 88421):
                seat = (n + mode) % (4 if mode else 2)
                bots = [bench.FROST if n != 22781 else args.extra]
                if mode:
                    bots.extend((bench.SHIELD, args.extra))
                bots.insert(seat, args.bot)
                stem = scratch / f"{name}-{mode}-{n}"
                stats = stem.with_suffix(".json")
                replay = stem.with_suffix(".txt")
                command = [str(bench.ROOT / "arena.exe"), "--mode", str(mode), "--map", str(map_file),
                           "--seed", str(n), "--stats", str(stats), "--replay", str(replay), "--sandbox",
                           "appcontainer", "--", *(str(bench.ROOT / b) for b in bots)]
                exit = subprocess.run(command, cwd=bench.ROOT, capture_output=True, text=True,
                                      encoding="utf-8", errors="replace", timeout=90)
                if exit.returncode:
                    raise RuntimeError(exit.stdout + "\n" + exit.stderr)
                st = json.loads(stats.read_text(encoding="utf-8"))
                me = st["players"][seat]
                totals.append({"map": name, "mode": mode, "seed": n, **me})
                replay.unlink(missing_ok=True)
    (scratch / "summary.json").write_text(json.dumps(totals, indent=2), encoding="utf-8")
    for name in maps:
        rows = [r for r in totals if r["map"] == name]
        print(f"{name}: ranks {dict(Counter(r['rank'] for r in rows))}, "
              f"faults/timeouts {sum(bool(r['fault']) + r['timeouts'] for r in rows)}, "
              f"maximum step CPU {max(r['max_step_cpu_ms'] for r in rows):.3f}ms")


if __name__ == "__main__":
    main()

