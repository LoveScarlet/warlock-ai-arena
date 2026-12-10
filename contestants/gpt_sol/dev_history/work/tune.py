"""Compile fixed-build trials and compare them on the same black-box games."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import argparse
import json
import os
import sys
import time

import bench
sys.path.insert(0, str(bench.ROOT))
from build import compile_cpp

FOILS = {
    "artillery": "work/foil0.exe",
    "bruiser": "work/foil1.exe",
    "counter": "work/foil2.exe",
    "lance": "work/foil3.exe",
    "swap": "work/foil4.exe",
    "general": "work/ref-v2.exe",
}
PRESETS = {
    "magma": ("7,9,5", "1,1,1,1,1,1,1,1"),
    "magma-lite": ("7,9,5", "1,1,1,1,1,0,1,1"),
    "magma-guard": ("7,9,5", "1.13,1.12,1.16,1.10,.88,0,1.28,1.02"),
    "magma-fast": ("7,9,5", ".87,1.06,1.04,1.03,1.15,0,.94,.82"),
    "boom": ("4,15,5", "1,1,1,1,1,1,1,1"),
    "boom-lite": ("4,15,5", "1,1,1,1,1,0,1,1"),
    "boom-press": ("4,15,5", ".92,1.06,1.04,1.03,1.12,0,.92,.86"),
    "boom-guard": ("4,15,5", "1.08,1.13,1.14,1.08,.90,0,1.20,1.04"),
    "magma-brawl": ("4,7,5", "1,1,1,1,1,0,1,1"),
    "frost-brawl": ("4,1,5", "1,1,1,1,1,0,1,1"),
    "barrage-brawl": ("4,13,5", "1,1,1,1,1,0,1,1"),
    "boom-shield": ("11,15,5", "1,1,1,1,1,0,1,1"),
    "hook": ("4,14,5", "1,1,1,1,1,0,1,1"),
    "barrage-wind": ("11,13,16", "1,1,1,1,1,0,1,1"),
    "swap-grav": ("10,9,5", "1,1,1,1,1,0,1,1"),
    "shield-guard": ("1,7,11", "1.05,1.08,1.12,1.08,.95,0,1.15,1"),
    "shockwind": ("4,9,16", "1,1,1,1,1,0,1,1"),
}


def scenario(bot, mode):
    if mode == "league":
        return list(bench.tasks(bot, {"frost": bench.FROST, "shield": bench.SHIELD, **FOILS}, bench.MAPS,
                    (bench.SEEDS[4], bench.SEEDS[6]), "all", False))
    tasks = list(bench.tasks(bot, {"frost": bench.FROST, "shield": bench.SHIELD},
                             bench.MAPS, (bench.SEEDS[4], bench.SEEDS[5]), "all", False))
    if mode == "spar":
        return tasks
    own = list(FOILS.items())
    for j, m in enumerate(bench.MAPS):
        for k in range(2):
            label, opponent = own[(2 * j + k) % len(own)]
            seat = (j + k) % 2
            field = [bot, opponent] if seat == 0 else [opponent, bot]
            tasks.append((m, bench.SEEDS[5 + k], seat, label, field))
        seat = j
        a, b, c = [own[(j * 2 + k) % len(own)][1] for k in range(3)]
        field = [a, b, c]
        field.insert(seat, bot)
        tasks.append((m, bench.SEEDS[5], seat, "all-own", field))
    return tasks


def main():
    p = argparse.ArgumentParser()
    p.add_argument("source")
    p.add_argument("tag")
    p.add_argument("variants", nargs="+")
    p.add_argument("--jobs", type=int, default=3)
    p.add_argument("--cases", choices=("league", "cut", "spar"), default="cut")
    p.add_argument("--compile-only", action="store_true")
    args = p.parse_args()
    os.environ["TEMP"] = os.environ["TMP"] = str(bench.ROOT / "work")
    out = {}
    def compile_variant(name):
        if "=" in name:
            return tuple(name.split("=", 1))
        build, profile = PRESETS[name]
        output = f"work/{args.tag}-{name}.exe"
        flags = [f"-DTRIAL_BUILD={build}", f"-DTRIAL_CONFIG={profile}"]
        compile_cpp(bench.ROOT / args.source, bench.ROOT / output, flags)
        return name, output
    with ThreadPoolExecutor(min(args.jobs, 3)) as pool:
        out.update(pool.map(compile_variant, args.variants))
    if args.compile_only:
        return
    for name, bot in out.items():
        start = time.perf_counter()
        folder = bench.ROOT / "work" / f"{args.tag}-{name}"
        folder.mkdir(exist_ok=True)
        with ThreadPoolExecutor(args.jobs) as pool:
            data = list(pool.map(lambda t: bench.run(t, folder, "appcontainer", False), scenario(bot, args.cases)))
        (folder / "summary.json").write_text(json.dumps(data, indent=2), encoding="utf-8")
        print(f"\n{name} ({len(data)} in {time.perf_counter() - start:.1f}s)", flush=True)
        bench.summarize(data)
        cpu = sorted(r["max_step_cpu_ms"] for r in data)
        print(f"Max-step CPU among matches median {cpu[len(cpu)//2]:.3f} ms, max {cpu[-1]:.3f} ms.", flush=True)


if __name__ == "__main__":
    main()

