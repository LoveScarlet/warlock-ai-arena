"""Compile and benchmark 14 elite v2 builds vs sparring bots across 4 public maps."""
import concurrent.futures
import sys
import time
from collections import defaultdict
from pathlib import Path

WORKSPACE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(WORKSPACE))
from build import compile_cpp
from lab.eval import PUBLIC_MAPS, SPARRING, run_one

BUILDS = [
    ("v2_grav_light_rush",   ("GRAVITY", "LIGHTNING", "RUSH")),
    ("v2_grav_lance_wind",   ("GRAVITY", "ARCANE_LANCE", "WIND_STEP")),
    ("v2_grav_met_wind",     ("GRAVITY", "METEOR", "WIND_STEP")),
    ("v2_grav_magma_rush",   ("GRAVITY", "MAGMA_ORB", "RUSH")),
    ("v2_grav_barrage_rush", ("GRAVITY", "FIRE_BARRAGE", "RUSH")),
    ("v2_grav_light_wind",   ("GRAVITY", "LIGHTNING", "WIND_STEP")),
    ("v2_grav_frost_rush",   ("GRAVITY", "FROSTBOLT", "RUSH")),
    ("v2_grav_mine_rush",    ("GRAVITY", "FIRE_MINE", "RUSH")),
    ("v2_grav_hook_rush",    ("GRAVITY", "HOOK", "RUSH")),
    ("v2_sw_light_rush",     ("SHOCKWAVE", "LIGHTNING", "RUSH")),
    ("v2_sw_lance_wind",     ("SHOCKWAVE", "ARCANE_LANCE", "WIND_STEP")),
    ("v2_sh_rush_wind",      ("SHIELD", "RUSH", "WIND_STEP")),
    ("v2_tp_magma_frost",    ("TELEPORT", "MAGMA_ORB", "FROSTBOLT")),
    ("v2_sh_magma_frost",    ("SHIELD", "MAGMA_ORB", "FROSTBOLT")),
]

OUT_DIR = WORKSPACE / "lab" / "builds_v2"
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
        for name, exe in ex.map(compile_one, BUILDS):
            compiled[name] = exe
    print(f"Compiled {len(compiled)} v2 builds in {time.time() - t0:.1f}s")

    jobs = []
    for name, exe in compiled.items():
        for m in PUBLIC_MAPS:
            for sp in SPARRING:
                jobs.append((0, m, 1, [exe, sp], "none", None))
                jobs.append((0, m, 2, [sp, exe], "none", None))
            jobs.append((1, m, 1, [exe, SPARRING[0], SPARRING[1], SPARRING[0]], "none", None))
            jobs.append((1, m, 2, [SPARRING[1], exe, SPARRING[0], SPARRING[1]], "none", None))

    print(f"Running {len(jobs)} matches...")
    t1 = time.time()
    dw = defaultdict(float); dg = defaultdict(int)
    fw = defaultdict(float); fg = defaultdict(int); fr = defaultdict(float)
    by_sp = defaultdict(lambda: [0.0, 0])
    by_map = defaultdict(lambda: [0.0, 0])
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
                if nm not in compiled: continue
                to_cnt[nm] += p["timeouts"]
                w = (1.0 / n_win) if p["rank"] == 1 else 0.0
                if r["_mode"] == 0:
                    dw[nm] += w; dg[nm] += 1
                    opp = names[1 - p["seat"]]
                    by_sp[(nm, opp)][0] += w; by_sp[(nm, opp)][1] += 1
                    by_map[(nm, r["map"])][0] += w; by_map[(nm, r["map"])][1] += 1
                else:
                    fw[nm] += w; fg[nm] += 1; fr[nm] += p["rank"]
    print(f"Done in {time.time() - t1:.1f}s\n")
    print(f"{'Build':22s} | {'1v1 All':13s} | {'vs FM':6s} | {'vs SB':6s} | {'FFA 1st':12s} | {'AvgR':4s} | cal/gla/pil/twb")
    print("-" * 102)
    ranked = sorted(compiled.keys(), key=lambda n: -(dw[n]/max(1,dg[n]) + fw[n]/max(1,fg[n])))
    for nm in ranked:
        d_pct = 100 * dw[nm] / max(1, dg[nm])
        f_pct = 100 * fw[nm] / max(1, fg[nm])
        fm_w, fm_g = by_sp[(nm, "sparring_frost_magma")]
        sb_w, sb_g = by_sp[(nm, "sparring_shield_barrage")]
        mp = "/".join(f"{int(by_map[(nm, m.stem)][0])}" for m in PUBLIC_MAPS)
        print(f"{nm:22s} | {dw[nm]:4.1f}/{dg[nm]:<2d} ({d_pct:4.1f}%) | "
              f"{100*fm_w/max(1,fm_g):5.1f}% | {100*sb_w/max(1,sb_g):5.1f}% | "
              f"{fw[nm]:4.1f}/{fg[nm]:<2d} ({f_pct:4.1f}%) | {fr[nm]/max(1,fg[nm]):4.2f} | {mp}")


if __name__ == "__main__":
    main()
