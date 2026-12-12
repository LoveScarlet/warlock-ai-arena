"""Recompute Tideglass's local scores. No network, compilation or match execution."""
import csv
import hashlib
from collections import Counter
from itertools import combinations
from pathlib import Path

HERE = Path(__file__).resolve().parent
BOT_SHA256 = "f196276694a8e91c5fdc5ced050472044e3e94f2bcb544572e56d34b2dee7c8a"
MAPS = ("caldera", "glacier", "pillars", "twin_bridge", "frost_citadel", "shattered_cross")


def score(rows):
    wins = draws = ties = errors = 0
    placements = Counter()
    points = 0
    for row in rows:
        names = row["players"].split("|")
        ranks = [int(rank) for rank in row["ranks"].split("|")]
        if names.count("codex") != 1 or len(names) != len(ranks):
            raise ValueError(f"Invalid lineup for match {row['id']}")
        rank = ranks[names.index("codex")]
        tied = ranks.count(rank)
        errors += sum(int(row[k]) for k in ("timeouts", "bad_lines", "faults"))
        if row["mode"] == "duel":
            wins += rank == 1 and tied == 1
            draws += tied > 1
        else:
            placements[rank] += 1
            ties += rank == 1 and tied > 1
            points += 4 - (rank + (tied - 1) / 2)
    ffa = sum(placements.values())
    duels = len(rows) - ffa
    raw = 50 * ((wins + draws / 2) / duels + points / (3 * ffa))
    return (f"duel {wins}/{duels} ({draws} drawn), FFA {placements[1]-ties}/{ffa}, "
            f"mean rank {4-points/ffa:.3f}, score {raw:.2f}, errors {errors}")


def check_schedule(rows):
    duels = Counter()
    seats = Counter()
    pairs = Counter()
    for row in rows:
        names = row["players"].split("|")
        seat = names.index("codex")
        names.pop(seat)
        if row["mode"] == "duel" and len(names) == 1:
            duels[names[0], row["seed"], seat] += 1
        elif row["mode"] == "ffa" and len(set(names)) == len(names) == 3:
            seats[seat] += 1
            pairs.update(combinations(sorted(names), 2))
        else:
            raise ValueError(f"Invalid mode or player count in match {row['id']}")
    opponents = {name for name, _, _ in duels}
    if (len(opponents) != 12 or len(duels) != 48 or set(duels.values()) != {1}
            or any(not duels[name, seed, 1-seat] for name, seed, seat in duels)
            or Counter(name for name, _, _ in duels) != {name: 4 for name in opponents}
            or seats != {i: 11 for i in range(4)}
            or pairs != {pair: 2 for pair in combinations(sorted(opponents), 2)}):
        raise ValueError("Unexpected opponent or seat distribution")


def main():
    if hashlib.sha256((HERE / "bot.cpp").read_bytes()).hexdigest() != BOT_SHA256:
        raise ValueError("bot.cpp does not match the source used in the benchmark")
    with (HERE / "matches.csv").open(encoding="utf-8", newline="") as stream:
        rows = list(csv.DictReader(stream))
    if len(rows) != 552 or len({row["id"] for row in rows}) != 552:
        raise ValueError("Expected 552 unique matches")
    for name in MAPS:
        group = [r for r in rows if r["map"] == name]
        check_schedule(group)
        print(name, score(group))
    for label, maps in [("public", MAPS[:4]), ("hidden", MAPS[4:]), ("total", MAPS)]:
        print(label, score([r for r in rows if r["map"] in maps]))


if __name__ == "__main__":
    main()
