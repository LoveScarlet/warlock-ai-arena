"""Compile 16 candidate builds and benchmark them vs sparring bots and round-robin."""
import concurrent.futures
import subprocess
import sys
import time
from collections import defaultdict
from pathlib import Path

WORKSPACE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(WORKSPACE))
from build import compile_cpp
from lab.eval import PUBLIC_MAPS, SYN_MAPS, SPARRING, run_one

BUILDS = [
    # Group A: Classic Meta (expected 0-1 niche)
    ("tp_magma_frost",  ("TELEPORT", "MAGMA_ORB", "FROSTBOLT")),
    ("sh_light_frost",  ("SHIELD", "LIGHTNING", "FROSTBOLT")),
    ("sh_magma_frost",  ("SHIELD", "MAGMA_ORB", "FROSTBOLT")),
    ("tp_light_frost",  ("TELEPORT", "LIGHTNING", "FROSTBOLT")),
    # Group B: Shield/TP + Niche Hybrid (expected 1-2 niche)
    ("sh_hook_wind",    ("SHIELD", "HOOK", "WIND_STEP")),
    ("sh_light_wind",   ("SHIELD", "LIGHTNING", "WIND_STEP")),
    ("sh_rush_wind",    ("SHIELD", "RUSH", "WIND_STEP")),
    ("sh_magma_wind",   ("SHIELD", "MAGMA_ORB", "WIND_STEP")),
    ("sh_hook_boom",    ("SHIELD", "HOOK", "BOOMERANG")),
    ("tp_hook_frost",   ("TELEPORT", "HOOK", "FROSTBOLT")),
    # Group C: Pure Niche / 4g Powerhouses (expected 2-3 niche)
    ("sw_grav_wind",    ("SHOCKWAVE", "GRAVITY", "WIND_STEP")),
    ("sw_lance_wind",   ("SHOCKWAVE", "ARCANE_LANCE", "WIND_STEP")),
    ("grav_met_wind",   ("GRAVITY", "METEOR", "WIND_STEP")),
    ("sw_hook_rush",    ("SHOCKWAVE", "HOOK", "RUSH")),
    ("grav_lance_wind", ("GRAVITY", "ARCANE_LANCE", "WIND_STEP")),
    ("lance_hook_rush", ("ARCANE_LANCE", "HOOK", "RUSH")),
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
    print(f"Compiling {len(BUILDS)} candidate builds...")
    compiled = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=8) as ex:
        for name, exe in ex.map(compile_one, BUILDS):
            compiled[name] = exe
    print(f"Compiled {len(compiled)} builds in {time.time() - t0:.1f}s")

    # Stage 1: Evaluate all 16 builds vs both sparring bots across all 4 public maps (1v1 both seats + 4p FFA)
    jobs = []
    for name, exe in compiled.items():
        for m in PUBLIC_MAPS:
            # 1v1 vs both sparring bots (both seats, 1 seed each = 16 duels per build)
            for sp in SPARRING:
                jobs.append((0, m, 1, [exe, sp], "none", None))
                jobs.append((0, m, 2, [sp, exe], "none", None))
            # 4p FFA: 2 pods per map (8 FFAs per build)
            jobs.append((1, m, 1, [exe, SPARRING[0], SPARRING[1], SPARRING[0]], "none", None))
            jobs.append((1, m, 2, [SPARRING[1], exe, SPARRING[0], SPARRING[1]], "none", None))

    print(f"Running {len(jobs)} sparring benchmark matches...")
    t1 = time.time()
    dw = defaultdict(float); dg = defaultdict(int)
    fw = defaultdict(float); fg = defaultdict(int); fr = defaultdict(float)
    by_sp = defaultdict(lambda: [0.0, 0])
    to_cnt = defaultdict(int)
    with concurrent.futures.ThreadPoolExecutor(max_workers=10) as ex:
        for r in ex.map(run_one, jobs):
            if "error" in r:
                print("ERR:", r["error"])
                continue
            names = r["_bots"]
            n_win = sum(1 for x in r["players"] if x["rank"] == 1)
            for p in r["players"]:
                nm = names[p["seat"]]
                if nm not in compiled:
                    continue
                to_cnt[nm] += p["timeouts"]
                w = (1.0 / n_win) if p["rank"] == 1 else 0.0
                if r["_mode"] == 0:
                    dw[nm] += w; dg[nm] += 1
                    opp = names[1 - p["seat"]]
                    by_sp[(nm, opp)][0] += w; by_sp[(nm, opp)][1] += 1
                else:
                    fw[nm] += w; fg[nm] += 1; fr[nm] += p["rank"]
    print(f"Done in {time.time() - t1:.1f}s\n")
    print(f"{'Build':18s} | {'1v1 All':13s} | {'vs FrostM':9s} | {'vs ShldB':9s} | {'FFA 1st':12s} | {'AvgR':5s} | TO")
    print("-" * 85)
    ranked = sorted(compiled.keys(), key=lambda n: -(dw[n]/max(1,dg[n]) + fw[n]/max(1,fg[n])))
    for nm in ranked:
        d_pct = 100 * dw[nm] / max(1, dg[nm])
        f_pct = 100 * fw[nm] / max(1, fg[nm])
        fm_w, fm_g = by_sp[(nm, "sparring_frost_magma")]
        sb_w, sb_g = by_sp[(nm, "sparring_shield_barrage")]
        print(f"{nm:18s} | {dw[nm]:4.1f}/{dg[nm]:<2d} ({d_pct:4.1f}%) | "
              f"{100*fm_w/max(1,fm_g):5.1f}%    | {100*sb_w/max(1,sb_g):5.1f}%    | "
              f"{fw[nm]:4.1f}/{fg[nm]:<2d} ({f_pct:4.1f}%) | {fr[nm]/max(1,fg[nm]):4.2f}  | {to_cnt[nm]}")


if __name__ == "__main__":
    main()
