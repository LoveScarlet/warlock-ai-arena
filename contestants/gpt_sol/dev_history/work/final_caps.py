"""Record a final 64-pillar stress case and the selected skills' use in official replays."""
import collections
import json
import math
from pathlib import Path
import subprocess
import sys

from bench import ROOT, FROST, SHIELD


def arena(name, map_path, bots, seed):
    space = ROOT / "work" / "last_audit"
    space.mkdir(exist_ok=True)
    stats, replay = (space / f"{name}.{ext}" for ext in ("json", "txt"))
    argv = [str(ROOT / "arena.exe"), "--mode", str(int(len(bots) == 4)), "--map", str(map_path),
            "--seed", str(seed), "--sandbox", "appcontainer", "--replay", str(replay), "--stats",
            str(stats), "--", *(str(ROOT / b) for b in bots)]
    subprocess.run(argv, check=True, cwd=ROOT, capture_output=True, timeout=75)
    data = json.loads(stats.read_text())
    events = collections.Counter()
    for line in replay.read_text(encoding="utf-8").splitlines():
        e = json.loads(line)
        if e.get("actor") == 0 and e["type"] in ("CAST_FIRE", "BOOMERANG_CATCH", "HIT", "PICKUP"):
            events[e["type"], e["skill"]] += 1
    row = data["players"][0]
    print(name, data["builds"][0], f"rank {row['rank']} / cpu {row['max_step_cpu_ms']:.3f} ms",
          f"faults {row['timeouts'] + row['bad_lines'] + bool(row['fault'])}", dict(sorted(events.items())))
    if row["timeouts"] or row["bad_lines"] or row["fault"]:
        raise SystemExit(f"{name} transport fault")


def main():
    bot = sys.argv[1]
    shell = ROOT / "work" / "last_audit"
    shell.mkdir(exist_ok=True)
    dense = shell / "sixty_four.map"
    lines = ["WARLOCK_MAP 1", "name sixty_four", "bounds 36"]
    for ring, (r, shift) in enumerate(((3.7, .12), (6.3, .0), (9.0, .12), (11.8, .0))):
        for k in range(16):
            angle = k / 16 * math.tau + shift
            lines.append(f"wall {r * math.cos(angle):.6f} {r * math.sin(angle):.6f} {(.57 + .025 * ring):.3f}")
    dense.write_text("\n".join(lines) + "\n", encoding="utf-8")
    arena("open", ROOT / "maps" / "caldera.txt", [bot, SHIELD], 140029)
    arena("shards", ROOT / "maps" / "glacier.txt", [bot, FROST, SHIELD, "work/audit-swap-grav.exe"], 1234571)
    arena("bridge", ROOT / "maps" / "twin_bridge.txt", [bot, FROST, SHIELD, "work/foil4.exe"], 45617)
    arena("dense64", dense, [bot, FROST, SHIELD, "work/audit-swap-grav.exe"], 31339)


if __name__ == "__main__":
    main()

