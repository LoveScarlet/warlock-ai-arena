"""Compile strategy candidates and evaluate them using the supplied referee."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import subprocess
import sys

import bench
sys.path.insert(0, str(bench.ROOT))
from build import compile_cpp

BUILDS = {
    "frost-tp": "1,7,12",
    "frost-rush": "1,7,5",
    "frost-wind": "1,7,16",
    "magma-wind": "7,6,16",
    "grav-rush": "1,9,5",
    "grav-wind": "1,9,16",
    "grav-lance": "1,9,17",
    "bolt-shield": "1,6,11",
    "shock-rush": "4,6,5",
    "shock-wind": "4,9,16",
    "barrage-wind": "11,13,16",
    "hook-bolt": "14,6,5",
    "shield-wind": "7,11,16",
    "magma-grav-rush": "7,9,5",
    "lance-rush": "17,7,5",
    "bolt-frost-tp": "1,6,12",
    "hook-shock-rush": "14,4,5",
    "shock-boom-rush": "4,15,5",
    "magma-bolt-rush": "7,6,5",
    "magma-bolt-boom": "7,6,15",
    "shadow": "6,10,16",
}


def main():
    p = argparse.ArgumentParser()
    p.add_argument("source")
    p.add_argument("tag")
    p.add_argument("candidate", nargs="+", choices=BUILDS)
    p.add_argument("--seeds", type=int, default=2)
    p.add_argument("--mode", default="all")
    p.add_argument("--maps", nargs="+", choices=bench.MAPS, default=bench.MAPS)
    p.add_argument("--offset", type=int, default=0)
    p.add_argument("--jobs", type=int, default=3)
    p.add_argument("--compile-only", action="store_true")
    args = p.parse_args()
    os.environ["TEMP"] = os.environ["TMP"] = str(bench.ROOT / "work")
    source = bench.ROOT / args.source

    def compile_candidate(name):
        output = Path("work") / f"{args.tag}-{name}.exe"
        compile_cpp(source, bench.ROOT / output, (f"-DTRIAL_BUILD={BUILDS[name]}",))
        return name, output

    with ThreadPoolExecutor(min(args.jobs, 3)) as pool:
        compiled = list(pool.map(compile_candidate, args.candidate))
    if args.compile_only:
        return
    for name, output in compiled:
        print(f"\n{name}", flush=True)
        result = subprocess.run([sys.executable, "-B", "work/bench.py", str(output), f"{args.tag}-{name}",
                                 "--seeds", str(args.seeds), "--offset", str(args.offset), "--mode",
                                 args.mode, "--maps", *args.maps, "--jobs", str(args.jobs)],
                                cwd=bench.ROOT, check=False)
        if result.returncode:
            raise SystemExit(result.returncode)


if __name__ == "__main__":
    main()

