#!/usr/bin/env python3
"""
Verify whether contestants/gpt_astra/submission/bot.exe changed after Astra's final wrap-up.
- If SHA256 matches: zero rerun needed; optionally refreshes reports/manifest.
- If SHA256 changed: strips ONLY gpt_astra rows from 1v1/results.jsonl and 4p_ffa/results_ffa.jsonl
  (preserving all 21,120 base 11-bot matches untouched), updates astra_tested_sha256.txt,
  and re-runs append_astra.py cleanly.

Usage:
  python scripts/verify_or_rerun_astra.py --repo /path/to/warlock-ai-arena
  python scripts/verify_or_rerun_astra.py --repo ... --check-only
"""
import argparse
import hashlib
import json
import subprocess
import sys
from pathlib import Path


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest().upper()


def strip_astra_from_1v1(jsonl_path: Path) -> tuple[int, int]:
    kept, removed = [], 0
    with jsonl_path.open("r", encoding="utf-8") as f:
        for line in f:
            s = line.strip()
            if not s:
                continue
            rec = json.loads(s)
            if rec.get("a") == "gpt_astra" or rec.get("b") == "gpt_astra":
                removed += 1
            else:
                kept.append(s)
    jsonl_path.write_text("\n".join(kept) + "\n", encoding="utf-8")
    return len(kept), removed


def strip_astra_from_ffa(jsonl_path: Path) -> tuple[int, int]:
    kept, removed = [], 0
    with jsonl_path.open("r", encoding="utf-8") as f:
        for line in f:
            s = line.strip()
            if not s:
                continue
            rec = json.loads(s)
            if "gpt_astra" in rec.get("pod", []):
                removed += 1
            else:
                kept.append(s)
    jsonl_path.write_text("\n".join(kept) + "\n", encoding="utf-8")
    return len(kept), removed


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo", type=Path, required=True)
    ap.add_argument("--check-only", action="store_true")
    ap.add_argument("--workers-1v1", type=int, default=6)
    ap.add_argument("--workers-ffa", type=int, default=4)
    ap.add_argument("--sandbox", default="none", choices=["none", "appcontainer"])
    args = ap.parse_args()

    pack_root = Path(__file__).resolve().parent.parent
    hash_file = pack_root / "astra_tested_sha256.txt"
    bot_exe = args.repo / "contestants" / "gpt_astra" / "submission" / "bot.exe"
    if not bot_exe.is_file():
        raise FileNotFoundError(f"Missing Astra binary: {bot_exe}")

    cur_hash = sha256_file(bot_exe)
    old_hash = hash_file.read_text(encoding="utf-8").strip().upper() if hash_file.is_file() else ""

    print(f"Tested  SHA256: {old_hash or '<none>'}")
    print(f"Current SHA256: {cur_hash}")

    if cur_hash == old_hash:
        print("MATCHED! Astra's bot.exe did NOT change. Zero rerun needed.")
        return

    print("CHANGED! Astra's bot.exe hash differs from tested build.")
    if args.check_only:
        sys.exit(2)

    p1 = pack_root / "1v1" / "results.jsonl"
    p4 = pack_root / "4p_ffa" / "results_ffa.jsonl"
    if p1.is_file():
        k1, r1 = strip_astra_from_1v1(p1)
        print(f"Stripped Astra from 1v1: kept={k1}, removed={r1}")
    if p4.is_file():
        k4, r4 = strip_astra_from_ffa(p4)
        print(f"Stripped Astra from 4p_ffa: kept={k4}, removed={r4}")

    hash_file.write_text(cur_hash + "\n", encoding="utf-8")
    subprocess.run([
        sys.executable, str(pack_root / "scripts" / "append_astra.py"),
        "--repo", str(args.repo),
        "--workers-1v1", str(args.workers_1v1),
        "--workers-ffa", str(args.workers_ffa),
        "--sandbox", args.sandbox,
    ], check=True)
    print("Re-run completed cleanly for updated Astra binary.")


if __name__ == "__main__":
    main()
