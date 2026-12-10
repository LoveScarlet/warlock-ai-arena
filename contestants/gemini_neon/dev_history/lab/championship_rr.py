"""12-bot Round-Robin Championship across 4 public + 4 synthetic hidden maps (1v1 + 4p FFA)."""
import concurrent.futures
import random
import sys
import time
from collections import defaultdict
from pathlib import Path

WORKSPACE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(WORKSPACE))
from lab.eval import PUBLIC_MAPS, SPARRING, run_one

HIDDEN_MAPS = [
    WORKSPACE / "lab" / "maps" / "syn_ice_ring.txt",
    WORKSPACE / "lab" / "maps" / "syn_archipelago.txt",
    WORKSPACE / "lab" / "maps" / "syn_donut.txt",
    WORKSPACE / "lab" / "maps" / "syn_fortress.txt",
]

BDIR = WORKSPACE / "lab" / "builds_v2"
CONTENDERS = [
    BDIR / "v2_grav_barrage_rush.exe",
    BDIR / "v2_grav_magma_rush.exe",
    BDIR / "v2_grav_light_rush.exe",
    BDIR / "v2_grav_frost_rush.exe",
    BDIR / "v2_grav_mine_rush.exe",
    BDIR / "v2_grav_lance_wind.exe",
    BDIR / "v2_sw_light_rush.exe",
    BDIR / "v2_sh_rush_wind.exe",
    BDIR / "v2_sh_magma_frost.exe",
    BDIR / "v2_tp_magma_frost.exe",
    SPARRING[0],
    SPARRING[1],
]

# Conservative expected underdog multiplier estimate (<= 2 picks among 12 real AI models)
EST_MULT = {
    "v2_grav_barrage_rush": 1.6,  # GRAVITY + FIRE_BARRAGE + RUSH
    "v2_grav_magma_rush":   1.4,  # GRAVITY + RUSH (MAGMA popular)
    "v2_grav_light_rush":   1.4,  # GRAVITY + RUSH (LIGHTNING borderline)
    "v2_grav_frost_rush":   1.4,  # GRAVITY + RUSH (FROST popular)
    "v2_grav_mine_rush":    1.6,  # GRAVITY + FIRE_MINE + RUSH
    "v2_grav_lance_wind":   1.6,  # GRAVITY + ARCANE_LANCE + WIND_STEP
    "v2_sw_light_rush":     1.4,  # SHOCKWAVE + RUSH (or 1.2-1.6)
    "v2_sh_rush_wind":      1.4,  # RUSH + WIND_STEP (SHIELD popular)
    "v2_sh_magma_frost":    1.0,  # all popular
    "v2_tp_magma_frost":    1.0,  # all popular
    "sparring_frost_magma": 1.0,
    "sparring_shield_barrage": 1.4,
}


def main():
    maps = list(PUBLIC_MAPS) + list(HIDDEN_MAPS)
    pub_set = {m.stem for m in PUBLIC_MAPS}
    jobs = []
    # Balanced 1v1: every pair plays on all 8 maps, alternating seat order by (i+j+m_idx)%2
    for m_idx, m in enumerate(maps):
        for i in range(len(CONTENDERS)):
            for j in range(i + 1, len(CONTENDERS)):
                if (i + j + m_idx) % 2 == 0:
                    pair = [CONTENDERS[i], CONTENDERS[j]]
                else:
                    pair = [CONTENDERS[j], CONTENDERS[i]]
                jobs.append((0, m, 10 + m_idx, pair, "none", None))
    # 4p FFA: 4 full shuffled rounds per map = 4 * 3 pods * 8 maps = 96 FFA matches (32 FFAs per bot!)
    rng = random.Random(2026)
    for m_idx, m in enumerate(maps):
        for r_idx in range(4):
            perm = list(CONTENDERS)
            rng.shuffle(perm)
            for k in range(0, 12, 4):
                jobs.append((1, m, 100 + m_idx * 20 + r_idx * 4 + k, perm[k:k+4], "none", None))

    print(f"Running {len(jobs)} championship matches (12 bots x 8 maps: 4 public + 4 hidden)...")
    t0 = time.time()
    dw = defaultdict(float); dg = defaultdict(int)
    pub_dw = defaultdict(float); pub_dg = defaultdict(int)
    hid_dw = defaultdict(float); hid_dg = defaultdict(int)
    fw = defaultdict(float); fg = defaultdict(int); fr = defaultdict(float)
    pub_fw = defaultdict(float); pub_fg = defaultdict(int)
    hid_fw = defaultdict(float); hid_fg = defaultdict(int)

    with concurrent.futures.ThreadPoolExecutor(max_workers=10) as ex:
        for r in ex.map(run_one, jobs):
            if "error" in r:
                print("ERR:", r["error"])
                continue
            names = r["_bots"]
            n_win = sum(1 for x in r["players"] if x["rank"] == 1)
            is_pub = r["map"] in pub_set
            for p in r["players"]:
                nm = names[p["seat"]]
                w = (1.0 / n_win) if p["rank"] == 1 else 0.0
                if r["_mode"] == 0:
                    dw[nm] += w; dg[nm] += 1
                    if is_pub: pub_dw[nm] += w; pub_dg[nm] += 1
                    else: hid_dw[nm] += w; hid_dg[nm] += 1
                else:
                    fw[nm] += w; fg[nm] += 1; fr[nm] += p["rank"]
                    if is_pub: pub_fw[nm] += w; pub_fg[nm] += 1
                    else: hid_fw[nm] += w; hid_fg[nm] += 1

    print(f"Finished {len(jobs)} matches in {time.time() - t0:.1f}s\n")
    print(f"{'Bot':24s} | {'1v1 All':12s} | {'Pub1v1':6s} | {'Hid1v1':6s} | {'FFA 1st':12s} | {'AvgR':4s} | {'RawIdx':6s} | {'EstMult':7s} | {'AdjIdx':6s}")
    print("-" * 112)
    rows = []
    for b in CONTENDERS:
        nm = b.stem
        d_rate = dw[nm] / max(1, dg[nm])
        f_rate = fw[nm] / max(1, fg[nm])
        # Raw index: equal weight to 1v1 winrate and 4p FFA winrate (normalized by 2.0 since baseline FFA is 25% vs 50%)
        raw_idx = 50.0 * d_rate + 100.0 * f_rate
        mult = EST_MULT.get(nm, 1.0)
        adj_idx = raw_idx * mult
        rows.append((adj_idx, raw_idx, nm, d_rate, f_rate, mult))
    for adj_idx, raw_idx, nm, d_rate, f_rate, mult in sorted(rows, reverse=True):
        print(f"{nm:24s} | {dw[nm]:4.1f}/{dg[nm]:<2d}({100*d_rate:4.1f}%) | "
              f"{100*pub_dw[nm]/max(1,pub_dg[nm]):5.1f}% | {100*hid_dw[nm]/max(1,hid_dg[nm]):5.1f}% | "
              f"{fw[nm]:4.1f}/{fg[nm]:<2d}({100*f_rate:4.1f}%) | {fr[nm]/max(1,fg[nm]):4.2f} | "
              f"{raw_idx:6.1f} | {mult:5.1f}x  | {adj_idx:6.1f}")


if __name__ == "__main__":
    main()
