import concurrent.futures
import json
import sys
import subprocess
import tempfile
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from build import compile_cpp

ARENA = ROOT / "arena.exe"
PUB_MAPS = [ROOT / "maps" / f"{m}.txt" for m in ("caldera", "glacier", "pillars", "twin_bridge")]
SYN_MAPS = [ROOT / "work" / "test_maps" / f"{m}.txt" for m in ("syn_ice_ring", "syn_archipelago", "syn_gauntlet")]
ALL_MAPS = PUB_MAPS + SYN_MAPS
SPAR_FM = ROOT / "bots" / "sparring_frost_magma.exe"
SPAR_SB = ROOT / "bots" / "sparring_shield_barrage.exe"

TOP_BUILDS = [
    ("t_frost_magma_tp",  "FROSTBOLT, MAGMA_ORB, TELEPORT"),
    ("t_frost_mine_tp",   "FROSTBOLT, FIRE_MINE, TELEPORT"),
    ("t_frost_rush_tp",   "FROSTBOLT, RUSH, TELEPORT"),
    ("t_frost_magma_ws",  "FROSTBOLT, MAGMA_ORB, WIND_STEP"),
    ("t_frost_sw_ws",     "FROSTBOLT, SHOCKWAVE, WIND_STEP"),
    ("t_boom_magma_tp",   "BOOMERANG, MAGMA_ORB, TELEPORT"),
    ("t_mine_magma_tp",   "FIRE_MINE, MAGMA_ORB, TELEPORT"),
    ("t_frost_grav_ws",   "FROSTBOLT, GRAVITY, WIND_STEP"),
    ("t_frost_shd_ws",    "FROSTBOLT, SHIELD, WIND_STEP"),
    ("t_drain_frost_tp",  "DRAIN, FROSTBOLT, TELEPORT"),
]


def run_match(task):
    kind, tag, m_path, seed, bots, meta = task
    with tempfile.TemporaryDirectory(dir=ROOT / "work" / "tmp") as td:
        tdp = Path(td)
        mode = "0" if len(bots) == 2 else "1"
        res = subprocess.run(
            [str(ARENA), "--mode", mode, "--map", str(m_path), "--seed", str(seed),
             "--sandbox", "none", "--replay", str(tdp / "r.txt"), "--stats", str(tdp / "s.json"),
             "--", *[str(b) for b in bots]],
            capture_output=True, text=True, check=False
        )
        if res.returncode != 0:
            return (kind, tag, m_path.stem, None, meta)
        with (tdp / "s.json").open() as f:
            st = json.load(f)
        return (kind, tag, m_path.stem, st, meta)


def main():
    (ROOT / "work" / "tmp").mkdir(parents=True, exist_ok=True)
    exes = []
    for name, skills in TOP_BUILDS:
        cpp = ROOT / "work" / f"{name}.cpp"
        cpp.write_text(
            f'#include "bot_brain.hpp"\n'
            f'using namespace warlock;\n'
            f'struct B : brain::GenericBot {{ B() : GenericBot(brain::Config{{{{{skills}}}}}) {{}} }};\n'
            f'WARLOCK_MAIN(B)\n',
            encoding="utf-8"
        )
        exes.append((name, compile_cpp(cpp, ROOT / "work" / f"{name}.exe")))

    tasks = []
    # 1. FFA vs [sparring_frost_magma, sparring_shield_barrage, t_frost_magma_tp] across all 7 maps x 2 seeds x 4 seat rotations = 56 FFA games per build!
    anchor_fm_tp = exes[0][1]
    for idx, (name, exe) in enumerate(exes):
        opp3 = anchor_fm_tp if idx != 0 else exes[1][1]
        base4 = [exe, SPAR_FM, SPAR_SB, opp3]
        for m in ALL_MAPS:
            for seed in (1, 2):
                for rot in range(4):
                    bots = base4[rot:] + base4[:rot]
                    my_seat = (4 - rot) % 4
                    tasks.append(("FFA", idx, m, seed, bots, my_seat))

    # 2. Duel on synthetic hidden maps vs FM + SB (3 maps x 2 seeds x 2 seats = 12 per opp = 24 games)
    for idx, (name, exe) in enumerate(exes):
        for opp_name, opp in [("FM", SPAR_FM), ("SB", SPAR_SB)]:
            for m in SYN_MAPS:
                for seed in (1, 2):
                    for sw in (False, True):
                        bots = [opp, exe] if sw else [exe, opp]
                        my_seat = 1 if sw else 0
                        tasks.append(("SYN_DUEL", idx, m, seed, bots, my_seat))

    print(f"Running {len(tasks)} FFA + Synthetic Hidden Map arena.exe matches...", flush=True)
    ffa_wins = defaultdict(int)
    ffa_pub_wins = defaultdict(int)
    ffa_syn_wins = defaultdict(int)
    ffa_ranks = defaultdict(float)
    ffa_cnt = defaultdict(int)
    ffa_pub_cnt = defaultdict(int)
    ffa_syn_cnt = defaultdict(int)

    syn_pts = defaultdict(float)
    syn_cnt = defaultdict(int)
    pub_set = {p.stem for p in PUB_MAPS}

    with concurrent.futures.ProcessPoolExecutor(max_workers=8) as ex:
        for kind, idx, mstem, st, my_seat in ex.map(run_match, tasks):
            if st is None:
                continue
            p_me = st["players"][my_seat]
            if kind == "FFA":
                ffa_cnt[idx] += 1
                ffa_ranks[idx] += p_me["rank"]
                win = 1 if p_me["rank"] == 1 else 0
                ffa_wins[idx] += win
                if mstem in pub_set:
                    ffa_pub_cnt[idx] += 1
                    ffa_pub_wins[idx] += win
                else:
                    ffa_syn_cnt[idx] += 1
                    ffa_syn_wins[idx] += win
            else:
                p_op = st["players"][1 - my_seat]
                pt = 1.0 if p_me["rank"] < p_op["rank"] else (0.5 if p_me["rank"] == p_op["rank"] else 0.0)
                syn_pts[idx] += pt
                syn_cnt[idx] += 1

    print("\n=== 4p FFA (vs FM + SB + Anchor) & SYNTHETIC HIDDEN-MAP RESULTS ===", flush=True)
    rows = []
    for idx, (name, _) in enumerate(exes):
        fw = 100.0 * ffa_wins[idx] / max(1, ffa_cnt[idx])
        fpw = 100.0 * ffa_pub_wins[idx] / max(1, ffa_pub_cnt[idx])
        fsw = 100.0 * ffa_syn_wins[idx] / max(1, ffa_syn_cnt[idx])
        ar = ffa_ranks[idx] / max(1, ffa_cnt[idx])
        sd = 100.0 * syn_pts[idx] / max(1, syn_cnt[idx])
        rows.append((fw, fpw, fsw, ar, sd, name))
    rows.sort(reverse=True)
    for r, (fw, fpw, fsw, ar, sd, name) in enumerate(rows, 1):
        print(f"{r:2d}. {name:18s} | FFA_1st={fw:5.1f}% (Pub={fpw:4.1f}% Syn={fsw:4.1f}%) avgR={ar:.2f} | SynDuel={sd:5.1f}%", flush=True)


if __name__ == "__main__":
    main()
