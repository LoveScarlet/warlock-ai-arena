#!/usr/bin/env python3
"""
One-Command Incremental Expansion for GPT-6.2 Astra.
Once contestants/gpt_astra/submission/bot.exe is ready, run this script to:
  1. Append ONLY Astra's 11 x 240 = 2,640 new 1v1 matches into 1v1/results.jsonl (~8 min)
  2. Append ONLY Astra's C(11,3)=165 x 24 = 3,960 new 4p-FFA matches into 4p_ffa/results_ffa.jsonl (~30 min)
  3. Regenerate the complete symmetric 12-bot reports (15,840 1v1 + 11,880 FFA = 27,720 matches total!)

Usage:
  python scripts/append_astra.py --repo /path/to/warlock-ai-arena
"""
import argparse
import subprocess
import sys
from pathlib import Path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo", type=Path, required=True, help="Path to warlock-ai-arena repository root")
    ap.add_argument("--workers-1v1", type=int, default=6)
    ap.add_argument("--workers-ffa", type=int, default=4)
    ap.add_argument("--sandbox", default="none", choices=["none", "appcontainer"])
    args = ap.parse_args()

    pack_root = Path(__file__).resolve().parent.parent
    astra_bin = args.repo / "contestants" / "gpt_astra" / "submission" / "bot.exe"
    if not astra_bin.is_file():
        raise FileNotFoundError(f"gpt_astra submission not found yet: {astra_bin}")

    print("=== STEP 1/2: Appending Astra's 2,640 new 1v1 matches ===")
    subprocess.run([
        sys.executable, str(pack_root / "scripts" / "run_1v1_round_robin.py"),
        "--repo", str(args.repo),
        "--out", str(pack_root / "1v1"),
        "--workers", str(args.workers_1v1),
        "--sandbox", args.sandbox,
        "--include-astra",
    ], check=True)

    print("\n=== STEP 2/2: Appending Astra's 3,960 new 4p-FFA matches ===")
    subprocess.run([
        sys.executable, str(pack_root / "scripts" / "run_4p_ffa_all_pods.py"),
        "--repo", str(args.repo),
        "--out", str(pack_root / "4p_ffa"),
        "--workers", str(args.workers_ffa),
        "--sandbox", args.sandbox,
        "--include-astra",
    ], check=True)

    print("\nALL DONE! Complete 12-bot results saved to 1v1/ and 4p_ffa/.")


if __name__ == "__main__":
    main()
