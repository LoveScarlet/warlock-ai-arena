"""Verify packed bot and selected trial produce the same replay events and frames."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import subprocess

import bench


def run_one(map_name, mode, seed, seat, bot, directory):
    field = [bench.FROST] if mode == 0 else [bench.FROST, bench.SHIELD, "work/foil0.exe"]
    field.insert(seat, bot)
    mark = Path(bot).stem
    stem = directory / f"{map_name}-{mode}-{seed}-{mark}"
    stats, replay = stem.with_suffix(".json"), stem.with_suffix(".txt")
    root = bench.ROOT
    cmd = [str(root / "arena.exe"), "--map", str(root / "maps" / f"{map_name}.txt"), "--mode",
           str(mode), "--seed", str(seed), "--sandbox", "appcontainer", "--stats", str(stats),
           "--replay", str(replay), "--", *(str(root / p) for p in field)]
    subprocess.run(cmd, cwd=root, check=True, capture_output=True, timeout=60)
    st = json.loads(stats.read_text(encoding="utf-8"))
    if any(p["fault"] or p["bad_lines"] or p["timeouts"] for p in st["players"]):
        raise ValueError("Transport fault: " + str(stats))
    with replay.open("rb") as stream:
        address = hashlib.sha256()
        # The replay title contains the exe basename. Frames and events do not.
        next(stream)
        for line in stream:
            address.update(line)
    replay.unlink()
    return address.hexdigest()


def main():
    p = argparse.ArgumentParser()
    p.add_argument("trial")
    p.add_argument("packed")
    p.add_argument("tag")
    a = p.parse_args()
    directory = bench.ROOT / "work" / a.tag
    directory.mkdir(exist_ok=True)
    tests = [(m, mode, 298301 * (k + 1) + mode, (k + mode) % (4 if mode else 2))
             for k, m in enumerate(bench.MAPS) for mode in (0, 1)]
    def pair(test):
        first = run_one(*test, a.trial, directory)
        second = run_one(*test, a.packed, directory)
        return test, first == second
    with ThreadPoolExecutor(2) as pool:
        results = list(pool.map(pair, tests))
    for test, matched in results:
        print(*test, "identical" if matched else "different")
    if not all(match for _, match in results):
        raise SystemExit(1)


if __name__ == "__main__":
    main()

