"""Run local matches and inspect replay .txt or statistics .json files."""
import argparse
import json
import subprocess
import sys
from collections import Counter, deque
from pathlib import Path

from build import WORKSPACE, compile_cpp


def summarize(path, tail=0):
    with path.open(encoding="utf-8") as stream:
        if path.suffix.lower() == ".json":
            stats = json.load(stream)
            print(f"{stats['map']} | {stats['ticks'] / 20:.2f}s | sandbox={stats['sandbox']}")
            for player in stats["players"]:
                print(f"#{player['rank']} seat={player['seat']} {player['name']} "
                      f"HP={player['hp']:.1f} spell={player['spell_kills']} lava={player['lava_kills']} "
                      f"timeouts={player['timeouts']} invalid={player['bad_lines']} "
                      f"fault={player['fault'] or '-'}")
            print(" | ".join(f"{name}={n}" for name, n in stats["event_counts"].items()))
            if density := stats.get("projectiles"):
                print(f"rendered projectiles: peak={density['peak']} p95={density['p95']}")
            return
        header = json.loads(next(stream))
        if header.get("format") != "WARLOCK-REPLAY 1":
            raise SystemExit("not a WARLOCK-REPLAY 1 file")
        counts = Counter()
        recent = deque(maxlen=tail)
        final, result = None, None
        for line in stream:
            record = json.loads(line)
            kind = record["type"]
            if kind == "FRAME":
                final = record
            else:
                counts[kind] += 1
                recent.append(record)
                if kind == "END":
                    result = record
        if final is None or result is None:
            raise SystemExit("replay has no final frame or END event")
        seats = " ".join(f"{p['seat']}:{p['hp']:.1f}HP" for p in final["players"])
        print(f"{header['map']} | seed={header['seed']} | {final['tick'] / 20:.2f}s | {seats}")
        print(f"END {result['detail']} winner={result['actor']} "
              + " ".join(f"{name}={n}" for name, n in sorted(counts.items())))
        for record in recent:
            print(json.dumps(record, ensure_ascii=False))


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv[:1] == ["summary"]:
        parser = argparse.ArgumentParser(prog="match.py summary")
        parser.add_argument("file", type=Path)
        parser.add_argument("--events", type=int, default=0, help="print the last N events from a replay")
        args = parser.parse_args(argv[1:])
        if args.events < 0:
            parser.error("--events must be nonnegative")
        summarize(args.file, args.events)
        return

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bots", nargs="*", type=Path, help="Bot .exe or .cpp paths")
    parser.add_argument("--mode", choices=("0", "1", "duel", "ffa"))
    parser.add_argument("--map", default="caldera")
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--sandbox", choices=("appcontainer", "none"), default="appcontainer")
    parser.add_argument("--replay", type=Path)
    parser.add_argument("--stats", type=Path)
    args = parser.parse_args(argv)
    if not 0 <= args.seed < 2**64:
        parser.error("--seed must fit an unsigned 64-bit integer")
    mode = {"0": 0, "1": 1, "duel": 0, "ffa": 1}.get(args.mode)
    if mode is None:
        mode = 1 if len(args.bots) > 2 else 0
    if args.bots and (not 2 <= len(args.bots) <= 8 or mode == 0 and len(args.bots) != 2):
        parser.error("duel needs 2 Bots; FFA needs 2–8")
    arena = WORKSPACE / "arena.exe"
    if not arena.is_file():
        subprocess.run([sys.executable, str(WORKSPACE.parent / "engine" / "build_engine.py")], check=True)
    bots = []
    if args.bots:
        for seat, bot in enumerate(args.bots):
            if bot.suffix.lower() == ".cpp":
                bot = compile_cpp(bot, WORKSPACE / "build" / f"seat{seat}-{bot.stem}.exe")
            if not bot.is_file() or bot.suffix.lower() != ".exe":
                parser.error(f"expected a .cpp or .exe Bot: {bot}")
            bots.append(bot.resolve())
    else:
        template = compile_cpp(WORKSPACE / "template.cpp", WORKSPACE / "build" / "template.exe")
        bots = [template] * (2 if mode == 0 else 4)
    map_path = Path(args.map)
    if not map_path.is_file():
        fname = map_path.name if map_path.suffix else f"{map_path.name}.txt"
        for mdir in (WORKSPACE / "maps", WORKSPACE.parent / "hidden_maps"):
            cand = mdir / fname
            if cand.is_file():
                map_path = cand
                break
    if not map_path.is_file():
        parser.error(f"map not found: {args.map}")
    stem = WORKSPACE / "build" / f"match-{map_path.stem}-{mode}-{args.seed}"
    replay = (args.replay or stem.with_suffix(".txt")).resolve()
    stats = (args.stats or stem.with_suffix(".json")).resolve()
    command = [str(arena), "--mode", str(mode), "--map", str(map_path.resolve()),
               "--seed", str(args.seed), "--sandbox", args.sandbox, "--replay", str(replay),
               "--stats", str(stats), "--", *map(str, bots)]
    checked = subprocess.run(command, check=False)
    if checked.returncode:
        raise SystemExit(checked.returncode)
    print(f"Replay: {replay}\nStats:  {stats}")


if __name__ == "__main__":
    main()