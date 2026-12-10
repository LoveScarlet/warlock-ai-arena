"""Run several compile-time variants with many seeds; write a compact summary table to _sweep_<tag>.txt
usage: python tools/sweep.py TAG SEEDS "name:K=V,K=V" "name2:" ...
"""
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import run  # noqa: E402


def main():
    tag, seeds = sys.argv[1], sys.argv[2]
    specs = sys.argv[3:]
    if (ROOT / f"_stop_{tag}").exists():
        (ROOT / f"_sweep_{tag}.txt").write_text(f"skipped by stop file at {time.strftime('%H:%M:%S')}\n")
        return
    snap = ROOT / "build" / f"src_sweep_{tag}.cpp"
    snap.write_text((ROOT / "submission" / "bot.cpp").read_text())
    rows = [f"sweep {tag} seeds={seeds} start {time.strftime('%H:%M:%S')}"]
    for spec in specs:
        if (ROOT / f"_stop_{tag}").exists():
            rows.append(f"stopped by stop file at {time.strftime('%H:%M:%S')}")
            break
        name, _, defs = spec.partition(":")
        defines = [d for d in defs.split(",") if d]
        exe = ROOT / "build" / f"sw_{tag}_{name}.exe"
        rc, log = run.compile_variant(snap, exe, defines)
        if rc:
            rows.append(f"{name}: compile failed {log[-500:]}")
            continue
        res = []
        tot_w = tot_n = 0
        if tag.startswith("F"):
            out = f"build\\_swf_{tag}_{name}.txt"
            rel = f"build\\sw_{tag}_{name}.exe"
            subprocess.run([sys.executable, str(ROOT / "tools" / "run.py"), "ffa", rel, "fm", "sb", "fm", "--seeds", seeds,
                            "--out", out, "--tag", f"swf{tag}{name}"], capture_output=True)
            txt = (ROOT / out).read_text()
            for line in txt.splitlines():
                if line.startswith("TOTAL"):
                    res.append(line.replace("TOTAL ", "").replace(rel, "ME"))
            maps = [l.strip() for l in txt.splitlines() if l.startswith("  ") and rel in l]
            res.append("[" + "; ".join(m.split()[0] + "=" + m.split()[-1] for m in maps) + "]")
            rows.append(f"{name:10s} {defs:40s} | " + " | ".join(res) + f"  ({time.strftime('%H:%M:%S')})")
            (ROOT / f"_sweep_{tag}.txt").write_text("\n".join(rows) + "\n")
            continue
        for opp in ("fm", "sb"):
            out = f"build\\_sw_{tag}_{name}_{opp}.txt"
            subprocess.run([sys.executable, str(ROOT / "tools" / "run.py"), "duel", str(exe), opp, "--seeds", seeds,
                            "--out", out, "--tag", f"sw{tag}{name}{opp}"], capture_output=True)
            txt = (ROOT / out).read_text()
            for line in txt.splitlines():
                if line.startswith("TOTAL") and opp not in line.split(":")[0]:
                    part = line.split("wins ")[1].split(" ")[0]
                    w, n = map(int, part.split("/"))
                    tot_w += w
                    tot_n += n
                    res.append(f"{opp} {w}/{n}")
            maps = [l.strip() for l in txt.splitlines() if l.startswith("  ") and str(exe.name) in l]
            res.append("[" + "; ".join(m.split()[0] + "=" + m.split()[-1] for m in maps) + "]")
        rows.append(f"{name:10s} {defs:40s} total {tot_w}/{tot_n} = {tot_w / max(1, tot_n):.3f} | " + " ".join(res)
                    + f"  ({time.strftime('%H:%M:%S')})")
        (ROOT / f"_sweep_{tag}.txt").write_text("\n".join(rows) + "\n")
    rows.append("done " + time.strftime('%H:%M:%S'))
    (ROOT / f"_sweep_{tag}.txt").write_text("\n".join(rows) + "\n")


if __name__ == "__main__":
    main()
