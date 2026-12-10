"""Read only ordinary match replays and public statistics."""
import argparse
from collections import Counter, defaultdict
from itertools import groupby
import json
import math
from pathlib import Path

NAMES = "fire frost mine drain shock rush lightning magma meteor gravity swap shield teleport barrage hook boom step lance".split()


def skill(n):
    return NAMES[n] if 0 <= n < len(NAMES) else "-"


def inspect(path, seat, verbose):
    records = [json.loads(line) for line in path.read_text(encoding="utf-8").splitlines()]
    header = records[0]
    frame_by_tick = {r["tick"]: r for r in records if r["type"] == "FRAME"}
    frames = list(frame_by_tick.values())
    events = [r for r in records[1:] if r["type"] != "FRAME"]
    if not frames:
        return
    final = frames[-1]
    stat = json.loads(path.with_suffix(".json").read_text(encoding="utf-8"))
    player = stat["players"][seat]
    print(f"{path.stem} seat={seat} rank={player['rank']} hp={player['hp']:.1f} "
          f"dmg={player['damage']:.1f} lava={player['lava_damage']:.1f} heal={player['healed']:.1f} "
          f"ticks={stat['ticks']} builds={[[skill(s) for s in b] for b in header['builds']]}")
    for q in range(len(final["players"])):
        casts = Counter(skill(e["skill"]) for e in events if e["actor"] == q and e["type"] == "CAST_START")
        hits = Counter(skill(e["skill"]) for e in events if e["actor"] == q and e["type"] == "HIT")
        dealt = defaultdict(float)
        for e in events:
            if e["type"] == "HIT" and e["actor"] == q:
                dealt[skill(e["skill"])] += e["value"]
        runes = [e["tick"] for e in events if e["actor"] == q and e["type"] == "PICKUP"]
        print(f"  {q} casts {dict(casts)} hits {dict(hits)} runes {runes}")
    if not verbose:
        return
    own_lava = [f for f in frames if f["players"][seat]["lava"] and f["players"][seat]["alive"]]
    lava_intervals = []
    for _, block in groupby(enumerate(own_lava), key=lambda x: x[1]["tick"] - x[0]):
        seq = [f for _, f in block]
        end = seq[-1]["tick"]
        start = seq[0]["tick"]
        if end - start < 4:
            continue
        cause = None
        for e in events:
            if e["type"] == "HIT" and e["target"] == seat and start - 20 <= e["tick"] < start + 1:
                cause = (e["tick"], skill(e["skill"]), e["actor"])
        lava_intervals.append((start, end, cause))
    for start, end, cause in lava_intervals:
        a, b = frame_by_tick[start], frame_by_tick[end]
        pos = lambda f: tuple(round(v, 2) for v in f["players"][seat]["pos"])
        print(f"  lava {start:4d}-{end:4d} ({end-start+1:2d}) {pos(a)}->{pos(b)} "
              f"ring={a['radius']:.2f} prior={cause}")
    for e in events:
        interests = {"PICKUP", "KILL_SPELL", "KILL_LAVA", "HIT", "SWAP", "TELEPORT", "REFLECT", "END"}
        if e["type"] in interests:
            if seat in (e["actor"], e["target"]) or e["type"] in {"END", "PICKUP"}:
                f = frame_by_tick.get(e["tick"])
                pos = f["players"][seat]["pos"] if f else e["pos"]
                eq = f["players"][seat]["hp"] if f else 0.
                hp = f"hp={eq:.1f}"
                print(f"  {e['tick']:4d} {e['type']:12s} {e['actor']}->{e['target']} "
                      f"{skill(e['skill']):9s} {e['value']:6.1f} own={pos[0]:.2f},{pos[1]:.2f} {hp} {e['detail']}")


def main():
    p = argparse.ArgumentParser()
    p.add_argument("file", type=Path)
    p.add_argument("--seat", type=int)
    p.add_argument("--brief", action="store_true")
    args = p.parse_args()
    if args.file.is_file():
        inspect(args.file, args.seat or 0, not args.brief)
    else:
        for row in json.loads((args.file / "summary.json").read_text()):
            if row["rank"] != 1:
                stem = f"{row['map']}-{row['kind']}-{row['seed']}-{row['seat']}"
                inspect(args.file / f"{stem}.txt", row["seat"], False)


if __name__ == "__main__":
    main()

