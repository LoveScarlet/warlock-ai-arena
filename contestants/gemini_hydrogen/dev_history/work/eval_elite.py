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

ELITE = [
    ("e_frost_magma_tp",  "FROSTBOLT, MAGMA_ORB, TELEPORT"),
    ("e_boom_magma_tp",   "BOOMERANG, MAGMA_ORB, TELEPORT"),
    ("e_frost_mine_tp",   "FROSTBOLT, FIRE_MINE, TELEPORT"),
    ("e_mine_magma_tp",   "FIRE_MINE, MAGMA_ORB, TELEPORT"),
    ("e_boom_mine_tp",    "BOOMERANG, FIRE_MINE, TELEPORT"),
    ("e_boom_frost_tp",   "BOOMERANG, FROSTBOLT, TELEPORT"),
    ("e_frost_rush_tp",   "FROSTBOLT, RUSH, TELEPORT"),
    ("e_frost_sw_ws",     "FROSTBOLT, SHOCKWAVE, WIND_STEP"),
]


def run_match(task):
    kind, idx, subtag, m_path, seed, bots, my_seat = task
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
            return (kind, idx, subtag, m_path.stem, None, my_seat)
        with (tdp / "s.json").open() as f:
            st = json.load(f)
        return (kind, idx, subtag, m_path.stem, st, my_seat)


def main():
    (ROOT / "work" / "tmp").mkdir(parents=True, exist_ok=True)
    exes = []
    for name, skills in ELITE:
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
    # 1. 1v1 vs FM + SB across ALL 7 maps (3 seeds on public, 2 on syn, both seats)
    for idx, (name, exe) in enumerate(exes):
        for opp_tag, opp in [("FM", SPAR_FM), ("SB", SPAR_SB)]:
            for m in ALL_MAPS:
                seeds = (1, 2, 3) if m in PUB_MAPS else (1, 2)
                for s in seeds:
                    for sw in (False, True):
                        bots = [opp, exe] if sw else [exe, opp]
                        tasks.append(("DUEL", idx, opp_tag, m, s, bots, 1 if sw else 0))

    # 2. 1v1 vs e_frost_magma_tp (meta mirror benchmark!) on all 7 maps x 2 seeds x 2 seats
    anchor = exes[0][1]
    for idx in range(1, len(exes)):
        exe = exes[idx][1]
        for m in ALL_MAPS:
            for s in (1, 2):
                for sw in (False, True):
                    bots = [anchor, exe] if sw else [exe, anchor]
                    tasks.append(("VS_META", idx, "FMT", m, s, bots, 1 if sw else 0))

    # 3. 4p FFA vs [FM, SB, e_frost_magma_tp] (or e_boom_magma_tp when idx==0) across all 7 maps x 2 seeds x 4 rot
    for idx, (name, exe) in enumerate(exes):
        opp3 = exes[0][1] if idx != 0 else exes[1][1]
        base4 = [exe, SPAR_FM, SPAR_SB, opp3]
        for m in ALL_MAPS:
            for s in (1, 2):
                for rot in range(4):
                    bots = base4[rot:] + base4[:rot]
                    tasks.append(("FFA", idx, "MIX", m, s, bots, (4 - rot) % 4))

    print(f"Running {len(tasks)} v4 elite evaluation matches...", flush=True)
    duel_pts = defaultdict(lambda: defaultdict(float))
    duel_cnt = defaultdict(lambda: defaultdict(int))
    map_pts = defaultdict(lambda: defaultdict(float))
    map_cnt = defaultdict(lambda: defaultdict(int))
    vs_meta_pts = defaultdict(float)
    vs_meta_cnt = defaultdict(int)
    ffa_wins = defaultdict(int)
    ffa_pub_wins = defaultdict(int)
    ffa_syn_wins = defaultdict(int)
    ffa_ranks = defaultdict(float)
    ffa_cnt = defaultdict(int)
    ffa_pub_cnt = defaultdict(int)
    ffa_syn_cnt = defaultdict(int)
    pub_set = {p.stem for p in PUB_MAPS}

    with concurrent.futures.ProcessPoolExecutor(max_workers=8) as ex:
        for kind, idx, subtag, mstem, st, my_seat in ex.map(run_match, tasks):
            if st is None:
                continue
            p_me = st["players"][my_seat]
            if kind == "DUEL":
                p_op = st["players"][1 - my_seat]
                pt = 1.0 if p_me["rank"] < p_op["rank"] else (0.5 if p_me["rank"] == p_op["rank"] else 0.0)
                duel_pts[idx][subtag] += pt
                duel_cnt[idx][subtag] += 1
                duel_pts[idx]["ALL"] += pt
                duel_cnt[idx]["ALL"] += 1
                if mstem in pub_set:
                    duel_pts[idx]["PUB"] += pt
                    duel_cnt[idx]["PUB"] += 1
                else:
                    duel_pts[idx]["SYN"] += pt
                    duel_cnt[idx]["SYN"] += 1
                map_pts[idx][mstem] += pt
                map_cnt[idx][mstem] += 1
            elif kind == "VS_META":
                p_op = st["players"][1 - my_seat]
                pt = 1.0 if p_me["rank"] < p_op["rank"] else (0.5 if p_me["rank"] == p_op["rank"] else 0.0)
                vs_meta_pts[idx] += pt
                vs_meta_cnt[idx] += 1
            else:
                ffa_cnt[idx] += 1
                ffa_ranks[idx] += p_me["rank"]
                w = 1 if p_me["rank"] == 1 else 0
                ffa_wins[idx] += w
                if mstem in pub_set:
                    ffa_pub_cnt[idx] += 1
                    ffa_pub_wins[idx] += w
                else:
                    ffa_syn_cnt[idx] += 1
                    ffa_syn_wins[idx] += w

    print("\n=== ELITE 8 (v4 BRAIN) FULL SCORECARD ===", flush=True)
    for idx, (name, _) in enumerate(exes):
        d_all = 100.0 * duel_pts[idx]["ALL"] / max(1, duel_cnt[idx]["ALL"])
        d_pub = 100.0 * duel_pts[idx]["PUB"] / max(1, duel_cnt[idx]["PUB"])
        d_syn = 100.0 * duel_pts[idx]["SYN"] / max(1, duel_cnt[idx]["SYN"])
        d_fm = 100.0 * duel_pts[idx]["FM"] / max(1, duel_cnt[idx]["FM"])
        d_sb = 100.0 * duel_pts[idx]["SB"] / max(1, duel_cnt[idx]["SB"])
        vm = 50.0 if idx == 0 else 100.0 * vs_meta_pts[idx] / max(1, vs_meta_cnt[idx])
        fw = 100.0 * ffa_wins[idx] / max(1, ffa_cnt[idx])
        fpw = 100.0 * ffa_pub_wins[idx] / max(1, ffa_pub_cnt[idx])
        fsw = 100.0 * ffa_syn_wins[idx] / max(1, ffa_syn_cnt[idx])
        ar = ffa_ranks[idx] / max(1, ffa_cnt[idx])
        mstr = " ".join(f"{m.stem[:3]}:{100*map_pts[idx][m.stem]/max(1,map_cnt[idx][m.stem]):.0f}%" for m in PUB_MAPS)
        print(f"{name:18s} | DUEL={d_all:5.1f}% (Pub:{d_pub:4.1f}% Syn:{d_syn:4.1f}% FM:{d_fm:4.1f}% SB:{d_sb:4.1f}% vsFMT:{vm:4.1f}%) | FFA={fw:5.1f}% (Pub:{fpw:4.1f}% Syn:{fsw:4.1f}% avgR:{ar:.2f}) | {mstr}", flush=True)


if __name__ == "__main__":
    main()
