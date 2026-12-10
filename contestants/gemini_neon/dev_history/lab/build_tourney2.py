"""Compile 8 additional creative candidate builds and benchmark them vs sparring bots."""
import concurrent.futures
import sys
import time
from collections import defaultdict
from pathlib import Path

WORKSPACE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(WORKSPACE))
from build import compile_cpp
from lab.eval import PUBLIC_MAPS, SPARRING, run_one

BUILDS2 = [
    ("sh_barrage_wind", ("SHIELD", "FIRE_BARRAGE", "WIND_STEP")),
    ("sh_swap_wind",    ("SHIELD", "SWAP", "WIND_STEP")),
    ("sw_met_wind",     ("SHOCKWAVE", "METEOR", "WIND_STEP")),
    ("sw_magma_rush",   ("SHOCKWAVE", "MAGMA_ORB", "RUSH")),
    ("sw_light_rush",   ("SHOCKWAVE", "LIGHTNING", "RUSH")),
    ("grav_light_rush", ("GRAVITY", "LIGHTNING", "RUSH")),
    ("grav_hook_rush",  ("GRAVITY", "HOOK", "RUSH")),
    ("tp_shield",       ("TELEPORT", "SHIELD", "-1")),
]

OUT_DIR = WORKSPACE / "lab" / "builds"
OUT_DIR.mkdir(parents=True, exist_ok=True)
SRC = WORKSPACE / "lab" / "engine_bot.cpp"


def compile_one(item):
    name, (s1, s2, s3) = item
    exe = OUT_DIR / f"{name}.exe"
    compile_cpp(SRC, exe, extra_flags=(f"-DBUILD_S1={s1}", f"-DBUILD_S2={s2}", f"-DBUILD_S3={s3}"))
    return name, exe


def main():
    t0 = time.time()
    compiled = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=8) as ex:
        for name, exe in ex.map(compile_one, BUILDS2):
            compiled[name] = exe
    print(f"Compiled {len(compiled)} builds in {time.time() - t0:.1f}s")

    jobs = []
    for name, exe in compiled.items():
        for m in PUBLIC_MAPS:
            for sp in SPARRING:
                jobs.append((0, m, 1, [exe, sp], "none", None))
                jobs.append((0, m, 2, [sp, exe], "none", None))
            jobs.append((1, m, 1, [exe, SPARRING[0], SPARRING[1], SPARRING[0]], "none", None))
            jobs.append((1, m, 2, [SPARRING[1], exe, SPARRING[0], SPARRING[1]], "none", None))

    t1 = time.time()
    dw = defaultdict(float); dg = defaultdict(int)
    fw = defaultdict(float); fg = defaultdict(int); fr = defaultdict(float)
    by_sp = defaultdict(lambda: [0.0, 0])
    with concurrent.futures.ThreadPoolExecutor(max_workers=10) as ex:
        for r in ex.map(run_one, jobs):
            if "error" in r: continue
            names = r["_bots"]
            n_win = sum(1 for x in r["players"] if x["rank"] == 1)
            for p in r["players"]:
                nm = names[p["seat"]]
                if nm not in compiled: continue
                w = (1.0 / n_win) if p["rank"] == 1 else 0.0
                if r["_mode"] == 0:
                    dw[nm] += w; dg[nm] += 1
                    opp = names[1 - p["seat"]]
                    by_sp[(nm, opp)][0] += w; by_sp[(nm, opp)][1] += 1
                else:
                    fw[nm] += w; fg[nm] += 1; fr[nm] += p["rank"]
    print(f"Done in {time.time() - t1:.1f}s\n")
    print(f"{'Build':18s} | {'1v1 All':13s} | {'vs FrostM':9s} | {'vs ShldB':9s} | {'FFA 1st':12s} | {'AvgR':5s}")
    print("-" * 80)
    ranked = sorted(compiled.keys(), key=lambda n: -(dw[n]/max(1,dg[n]) + fw[n]/max(1,fg[n])))
    for nm in ranked:
        d_pct = 100 * dw[nm] / max(1, dg[nm])
        f_pct = 100 * fw[nm] / max(1, fg[nm])
        fm_w, fm_g = by_sp[(nm, "sparring_frost_magma")]
        sb_w, sb_g = by_sp[(nm, "sparring_shield_barrage")]
        print(f"{nm:18s} | {dw[nm]:4.1f}/{dg[nm]:<2d} ({d_pct:4.1f}%) | "
              f"{100*fm_w/max(1,fm_g):5.1f}%    | {100*sb_w/max(1,sb_g):5.1f}%    | "
              f"{fw[nm]:4.1f}/{fg[nm]:<2d} ({f_pct:4.1f}%) | {fr[nm]/max(1,fg[nm]):4.2f}")


if __name__ == "__main__":
    main()
