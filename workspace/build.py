"""Compile a standalone C++17 Bot against warlock.hpp."""
import argparse
import os
import shutil
import subprocess
import tempfile
from pathlib import Path

WORKSPACE = Path(__file__).resolve().parent


def find_compiler():
    configured = os.environ.get("CXX")
    if configured:
        result = shutil.which(configured) or configured
        if not Path(result).is_file():
            raise SystemExit(f"CXX compiler not found: {configured}")
        return Path(result).resolve()
    bundled = Path("C:/w64devkit/bin/g++.exe")
    if bundled.is_file():
        return bundled
    found = shutil.which("g++")
    if found:
        return Path(found).resolve()
    raise SystemExit("g++ not found. Set CXX or install w64devkit.")


def compile_cpp(source, output, extra_flags=()):
    source, output = Path(source).resolve(), Path(output).resolve()
    if not source.is_file():
        raise SystemExit(f"C++ source not found: {source}")
    compiler = find_compiler()
    output.parent.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ)
    env["PATH"] = str(compiler.parent) + os.pathsep + env.get("PATH", "")
    with tempfile.TemporaryDirectory(prefix="warlock-cxx-", dir=output.parent) as temporary:
        pending = Path(temporary) / "program.exe"
        command = [str(compiler), "-std=c++17", "-O2", "-Wall", "-Wextra", "-ffp-contract=off",
                   "-static", "-I", str(WORKSPACE), str(source), "-o", str(pending), *extra_flags]
        result = subprocess.run(command, env=env, check=False)
        if result.returncode:
            raise SystemExit(result.returncode)
        pending.replace(output)
    print(f"{compiler} -> {output}", flush=True)
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", nargs="?", type=Path, default=WORKSPACE / "template.cpp")
    parser.add_argument("-o", "--output", type=Path)
    args = parser.parse_args()
    compile_cpp(args.source, args.output or WORKSPACE / "build" / f"{args.source.stem}.exe")


if __name__ == "__main__":
    main()