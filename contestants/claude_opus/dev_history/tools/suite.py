"""Compile a variant and run duel suites vs both sparring bots (+ optional FFA). Writes _suite_<name>.txt
usage: python tools/suite.py NAME SEEDS [FFA_SEEDS] [-D K=V ...]
"""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import run  # noqa: E402


def main():
    name = sys.argv[1]
    seeds = sys.argv[2]
    ffa = None
    defines = []
    i = 3
    while i < len(sys.argv):
        if sys.argv[i] == "-D":
            defines.append(sys.argv[i + 1]); i += 2
        else:
            ffa = sys.argv[i]; i += 1
    out = ROOT / "build" / f"{name}.exe"
    snap = ROOT / "build" / f"src_{name}.cpp"
    snap.write_text((ROOT / "submission" / "bot.cpp").read_text())
    rc, log = run.compile_variant(snap, out, defines)
    report = [f"compile rc={rc}", log[-2000:]]
    if rc == 0:
        exe = f"build\\{name}.exe"
        for opp in ("fm", "sb"):
            subprocess.run([sys.executable, str(ROOT / "tools" / "run.py"), "duel", exe, opp, "--seeds", seeds,
                            "--out", f"build\\_d_{name}_{opp}.txt", "--tag", f"{name}{opp}"], capture_output=True)
            txt = (ROOT / "build" / f"_d_{name}_{opp}.txt").read_text()
            report.append(f"== duel vs {opp}\n" + txt.split("\n\n")[0])
        if ffa:
            subprocess.run([sys.executable, str(ROOT / "tools" / "run.py"), "ffa", exe, "fm", "sb", "fm", "--seeds", ffa,
                            "--out", f"build\\_f_{name}.txt", "--tag", f"{name}ffa"], capture_output=True)
            txt = (ROOT / "build" / f"_f_{name}.txt").read_text()
            report.append("== ffa me,fm,sb,fm\n" + txt.split("\n\n")[0])
    (ROOT / f"_suite_{name}.txt").write_text("\n".join(report))


if __name__ == "__main__":
    main()
