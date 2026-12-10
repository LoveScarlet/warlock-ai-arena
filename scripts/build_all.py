#!/usr/bin/env python3
"""Compile the Warlock AI Arena referee (arena.exe) and all 12 AI contestants from C++17 source.

Usage:
  python scripts/build_all.py                 # Build engine + all 12 contestants
  python scripts/build_all.py --self-test     # Also run engine rule self-test
  python scripts/build_all.py --only gpt_astra gemini_neon
"""
import argparse
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WORKSPACE = ROOT / "workspace"
sys.path.insert(0, str(WORKSPACE))
from build import compile_cpp  # noqa: E402


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--self-test", action="store_true", help="Run deterministic C++ engine self-tests")
    ap.add_argument("--only", nargs="*", help="Build only the specified contestant directory names")
    ap.add_argument("--skip-engine", action="store_true", help="Skip compiling workspace/arena.exe")
    args = ap.parse_args()

    if not args.skip_engine:
        cmd = [sys.executable, str(ROOT / "engine" / "build_engine.py")]
        if args.self_test:
            cmd.append("--self-test")
        subprocess.run(cmd, check=True)

    cdir = ROOT / "contestants"
    targets = sorted(p for p in cdir.iterdir() if p.is_dir() and (p / "submission" / "bot.cpp").is_file())
    if args.only:
        wanted = set(args.only)
        targets = [p for p in targets if p.name in wanted]

    for p in targets:
        src = p / "submission" / "bot.cpp"
        out = p / "submission" / "bot.exe"
        compile_cpp(src, out)

    print(f"\nDone! Compiled {len(targets)} contestant bot(s).")


if __name__ == "__main__":
    main()
