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

FINALISTS = [
    ("fin_frost_mine_tp",  "FROSTBOLT, FIRE_MINE, TELEPORT"),
    ("fin_frost_rush_tp",  "FROSTBOLT, RUSH, TELEPORT"),
    ("fin_boom_magma_tp",  "BOOMERANG, MAGMA_ORB, TELEPORT"),
    ("fin_mine_magma_tp",  "FIRE_MINE, MAGMA_ORB, TELEPORT"),
    ("fin_mine_rush_tp",   "FIRE_MINE, RUSH, TELEPORT"),
]

# Diverse strong custom opponents piloted by our v4 brain (zero sparring-bot overfitting!)
OPPONENTS = [
    ("opp_frost_magma_tp", "FROSTBOLT, MAGMA_ORB, TELEPORT"),
    ("opp_shield_light_ws","SHIELD, LIGHTNING, WIND_STEP"),
    ("opp_grav_met_frost", "GRAVITY, METEOR, FROSTBOLT"),
    ("opp_frost_hook_tp",  "FROSTBOLT, HOOK, TELEPORT"),
    ("opp_drain_magma_tp", "DRAIN, MAGMA_ORB, TELEPORT"),
    ("opp_boom_frost_tp",  "BOOMERANG, FROSTBOLT, TELEPORT"),
]


def run_match(task):
    kind, idx, tag, m_path, seed, bots, my_seat = task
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
            return (kind, idx, tag, m_path.stem, None, my_seat)
        with (tdp / "s.json").open() as f:
            st = json.load(f)
        return (kind, idx, tag, m_path.stem, st, my_seat)


def main():
    (ROOT / "work" / "tmp").mkdir(parents=True, exist_ok=True)
    fin_exes = []
    for name, skills in FINALISTS:
        cpp = ROOT / "work" / f"{name}.cpp"
        cpp.write_text(
            f'#include "bot_brain.hpp"\nusing namespace warlock;\n'
            f'struct B : brain::GenericBot {{ B() : GenericBot(brain::Config{{{{{skills}}}}}) {{}} }};\n'
            f'WARLOCK_MAIN(B)\n',
            encoding="utf-8"
        )
        fin_exes.append((name, compile_cpp(cpp, ROOT / "work" / f"{name}.exe")))

    opp_exes = [("FM", SPAR_FM), ("SB", SPAR_SB)]
    for name, skills in OPPONENTS:
        cpp = ROOT / "work" / f"{name}.cpp"
        cpp.write_text(
            f'#include "bot_brain.hpp"\nusing namespace warlock;\n'
            f'struct B : brain::GenericBot {{ B() : GenericBot(brain::Config{{{{{skills}}}}}) {{}} }};\n'
            f'WARLOCK_MAIN(B)\n',
            encoding="utf-8"
        )
        opp_exes.append((name, compile_cpp(cpp, ROOT / "work" / f"{name}.exe")))

    tasks = []
    # 1. 1v1 against ALL 8 diverse opponents across all 7 maps (1 seed x 2 seats = 112 duels per finalist)
    for idx, (fname, fexe) in enumerate(fin_exes):
        for oname, oexe in opp_exes:
            for m in ALL_MAPS:
                for sw in (False, True):
                    bots = [oexe, fexe] if sw else [fexe, oexe]
                    tasks.append(("DUEL", idx, oname, m, 1, bots, 1 if sw else 0))

    # 2. 4p FFA vs 3 tough custom v4 bots across all 7 maps (2 lobbies x 4 rot x 7 maps = 56 FFA games per finalist)
    lobbies = [
        [opp_exes[2][1], opp_exes[4][1], opp_exes[5][1]], # frost_magma_tp, grav_met_frost, frost_hook_tp
        [opp_exes[0][1], opp_exes[1][1], opp_exes[7][1]], # FM, SB, boom_frost_tp
    ]
    for idx, (fname, fexe) in enumerate(fin_exes):
        for l_id, lob in enumerate(lobbies):
            base4 = [fexe] + lob
            for m in ALL_MAPS:
                for rot in range(4):
                    bots = base4[rot:] + base4[:rot]
                    tasks.append(("FFA", idx, f"L{l_id}", m, 10 + l_id, bots, (4 - rot) % 4))

    print(f"Running {len(tasks)} Championship matches against 8 diverse AI builds...", flush=True)
    d_pts = defaultdict(float)
    d_cnt = defaultdict(int)
    d_custom_pts = defaultdict(float)
    d_custom_cnt = defaultdict(int)
    f_wins = defaultdict(int)
    f_cnt = defaultdict(int)
    f_ranks = defaultdict(float)

    with concurrent.futures.ProcessPoolExecutor(max_workers=8) as ex:
        for kind, idx, tag, mstem, st, my_seat in ex.map(run_match, tasks):
            if st is None:
                continue
            p_me = st["players"][my_seat]
            if kind == "DUEL":
                p_op = st["players"][1 - my_seat]
                pt = 1.0 if p_me["rank"] < p_op["rank"] else (0.5 if p_me["rank"] == p_op["rank"] else 0.0)
                d_pts[idx] += pt
                d_cnt[idx] += 1
                if tag not in ("FM", "SB"):
                    d_custom_pts[idx] += pt
                    d_custom_cnt[idx] += 1
            else:
                f_cnt[idx] += 1
                f_ranks[idx] += p_me["rank"]
                if p_me["rank"] == 1:
                    f_wins[idx] += 1

    print("\n=== CHAMPIONSHIP VS 8 DIVERSE OPPONENTS (v4 BRAIN) ===", flush=True)
    for idx, (fname, _) in enumerate(fin_exes):
        da = 100.0 * d_pts[idx] / max(1, d_cnt[idx])
        dc = 100.0 * d_custom_pts[idx] / max(1, d_custom_cnt[idx])
        fw = 100.0 * f_wins[idx] / max(1, f_cnt[idx])
        ar = f_ranks[idx] / max(1, f_cnt[idx])
        raw_comb = 0.5 * (da + fw)
        print(f"{fname:18s} | 1v1_ALL={da:5.1f}% (vsCustomV4={dc:5.1f}%) | FFA_1st={fw:5.1f}% (avgR={ar:.2f}) | Comb={raw_comb:5.1f} | x1.2={raw_comb*1.2:5.1f}", flush=True)


if __name__ == "__main__":
    main()
