"""Build the v1.2 Win32 referee into workspace/arena.exe."""
import argparse
import sys
import subprocess
from pathlib import Path

ENGINE = Path(__file__).resolve().parent
WORKSPACE = ENGINE.parent / "workspace"
sys.path.insert(0, str(WORKSPACE))
from build import compile_cpp


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("-o", "--output", type=Path, default=WORKSPACE / "arena.exe")
    parser.add_argument("--self-test", action="store_true", help="run deterministic engine fixtures")
    args = parser.parse_args()
    compile_cpp(ENGINE / "arena.cpp", args.output, ("-municode", "-luserenv", "-ladvapi32"))
    if args.self_test:
        test = compile_cpp(ENGINE / "self_test.cpp", WORKSPACE / "build" / "rule-self-test.exe")
        subprocess.run([str(test)], cwd=ENGINE.parent, check=True)


if __name__ == "__main__":
    main()