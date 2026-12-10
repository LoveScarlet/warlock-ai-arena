#!/usr/bin/env python3
"""
Deterministic Single-Match Replay Reproducer for Warlock AI Arena.
Reproduces any match from 1v1/results.jsonl, 4p_ffa/results_ffa.jsonl, or selected_replays_index.json byte-for-byte.

Usage:
  python scripts/reproduce_replay.py --repo /path/to/warlock-ai-arena --mode 0 --map glacier --seed 2001 --players gemini_neon claude_opus --out replay.txt
  python scripts/reproduce_replay.py --repo /path/to/warlock-ai-arena --slug 08_opus_reverses_deepseek_same_build --out check.txt
"""
import argparse
import json
import subprocess
from pathlib import Path

MAP_REL = {
    "caldera": "workspace/maps/caldera.txt",
    "glacier": "workspace/maps/glacier.txt",
    "pillars": "workspace/maps/pillars.txt",
    "twin_bridge": "workspace/maps/twin_bridge.txt",
    "frost_citadel": "hidden_maps/frost_citadel.txt",
    "shattered_cross": "hidden_maps/shattered_cross.txt",
}


def bot_path(repo: Path, name: str) -> Path:
    if name in ("sparring_frost_magma", "sparring_shield_barrage"):
        return repo / "workspace" / "bots" / f"{name}.exe"
    return repo / "contestants" / name / "submission" / "bot.exe"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo", type=Path, required=True, help="Path to warlock-ai-arena repository root")
    ap.add_argument("--slug", help="Optional replay slug from selected_replays_index.json")
    ap.add_argument("--mode", type=int, choices=[0, 1])
    ap.add_argument("--map", choices=list(MAP_REL.keys()))
    ap.add_argument("--seed", type=int)
    ap.add_argument("--players", nargs="+")
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--stats", type=Path, default=None)
    ap.add_argument("--sandbox", default="none", choices=["none", "appcontainer"])
    args = ap.parse_args()

    if args.slug:
        idx_path = Path(__file__).resolve().parent.parent / "selected_replays_index.json"
        entries = json.loads(idx_path.read_text(encoding="utf-8"))
        hit = next((e for e in entries if e["slug"] == args.slug), None)
        if not hit:
            raise SystemExit(f"Slug not found: {args.slug}")
        mode, mp, seed, players = hit["mode"], hit["map"], hit["seed"], hit["players"]
    else:
        if args.mode is None or not args.map or args.seed is None or not args.players:
            raise SystemExit("Provide either --slug or all of --mode --map --seed --players")
        mode, mp, seed, players = args.mode, args.map, args.seed, args.players

    stats_out = args.stats or args.out.with_suffix(".stats.json")
    cmd = [
        str(args.repo / "workspace" / "arena.exe"),
        "--mode", str(mode),
        "--map", str(args.repo / MAP_REL[mp]),
        "--seed", str(seed),
        "--sandbox", args.sandbox,
        "--replay", str(args.out),
        "--stats", str(stats_out),
        "--",
        *[str(bot_path(args.repo, p)) for p in players],
    ]
    print("Running:", " ".join(cmd))
    subprocess.run(cmd, check=True)
    print(f"Saved replay -> {args.out}")


if __name__ == "__main__":
    main()
