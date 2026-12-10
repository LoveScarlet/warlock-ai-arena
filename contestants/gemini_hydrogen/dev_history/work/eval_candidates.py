import concurrent.futures
import json
import subprocess
import tempfile
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
from build import compile_cpp
ARENA = ROOT / "arena.exe"
MAPS = [ROOT / "maps" / f"{m}.txt" for m in ("caldera", "glacier", "pillars", "twin_bridge")]
SPAR_FM = ROOT / "bots" / "sparring_frost_magma.exe"
SPAR_SB = ROOT / "bots" / "sparring_shield_barrage.exe"

CANDIDATES = [
    ("w2_frost_magma_tp",   "FROSTBOLT, MAGMA_ORB, TELEPORT"),
    ("w2_frost_magma_ws",   "FROSTBOLT, MAGMA_ORB, WIND_STEP"),
    ("w2_frost_magma_rush", "FROSTBOLT, MAGMA_ORB, RUSH"),
    ("w2_frost_magma_swap", "FROSTBOLT, MAGMA_ORB, SWAP"),
    ("w2_frost_magma_sw",   "FROSTBOLT, MAGMA_ORB, SHOCKWAVE"),
    ("w2_frost_rush_tp",    "FROSTBOLT, RUSH, TELEPORT"),
    ("w2_frost_swap_tp",    "FROSTBOLT, SWAP, TELEPORT"),
    ("w2_frost_mine_tp",    "FROSTBOLT, FIRE_MINE, TELEPORT"),
    ("w2_frost_sw_ws",      "FROSTBOLT, SHOCKWAVE, WIND_STEP"),
    ("w2_frost_met_ws",     "FROSTBOLT, METEOR, WIND_STEP"),
    ("w2_boom_magma_tp",    "BOOMERANG, MAGMA_ORB, TELEPORT"),
    ("w2_drain_magma_tp",   "DRAIN, MAGMA_ORB, TELEPORT"),
]


def run_one(task):
    idx, vs_name, m_path, seed, swap_seat, bot_exe, opp_exe = task
    bots = [opp_exe, bot_exe] if swap_seat else [bot_exe, opp_exe]
    my_seat = 1 if swap_seat else 0
    with tempfile.TemporaryDirectory(dir=ROOT / "work" / "tmp") as td:
        tdp = Path(td)
        res = subprocess.run(
            [str(ARENA), "--mode", "0", "--map", str(m_path), "--seed", str(seed),
             "--sandbox", "none", "--replay", str(tdp / "r.txt"), "--stats", str(tdp / "s.json"),
             "--", str(bots[0]), str(bots[1])],
            capture_output=True, text=True, check=False
        )
        if res.returncode != 0:
            return (idx, vs_name, m_path.stem, 0.0, 0.0)
        with (tdp / "s.json").open() as f:
            st = json.load(f)
        p_me = st["players"][my_seat]
        p_op = st["players"][1 - my_seat]
        pt = 1.0 if p_me["rank"] < p_op["rank"] else (0.5 if p_me["rank"] == p_op["rank"] else 0.0)
        return (idx, vs_name, m_path.stem, pt, p_me["damage"])


def main():
    (ROOT / "work" / "tmp").mkdir(parents=True, exist_ok=True)
    exes = []
    for name, skills in CANDIDATES:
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
    seeds = [1, 2, 3]
    for idx, (name, exe) in enumerate(exes):
        for vs_name, opp in [("FM", SPAR_FM), ("SB", SPAR_SB)]:
            for m in MAPS:
                for s in seeds:
                    for sw in (False, True):
                        tasks.append((idx, vs_name, m, s, sw, exe, opp))

    print(f"Running {len(tasks)} arena.exe matches across 8 workers...", flush=True)
    scores = defaultdict(lambda: defaultdict(float))
    counts = defaultdict(lambda: defaultdict(int))
    map_scores = defaultdict(lambda: defaultdict(float))
    map_counts = defaultdict(lambda: defaultdict(int))

    with concurrent.futures.ProcessPoolExecutor(max_workers=8) as ex:
        for idx, vs_name, mstem, pt, dmg in ex.map(run_one, tasks):
            scores[idx][vs_name] += pt
            counts[idx][vs_name] += 1
            map_scores[idx][mstem] += pt
            map_counts[idx][mstem] += 1

    print("\n=== CANDIDATE RESULTS VS SPARRING BOTS (48 games each) ===", flush=True)
    rows = []
    for idx, (name, _) in enumerate(exes):
        fm = 100.0 * scores[idx]["FM"] / max(1, counts[idx]["FM"])
        sb = 100.0 * scores[idx]["SB"] / max(1, counts[idx]["SB"])
        tot = 0.5 * (fm + sb)
        mstr = " ".join(f"{m.stem[:3]}:{100*map_scores[idx][m.stem]/max(1,map_counts[idx][m.stem]):.0f}%" for m in MAPS)
        rows.append((tot, fm, sb, name, mstr))
    rows.sort(reverse=True)
    for rank, (tot, fm, sb, name, mstr) in enumerate(rows, 1):
        print(f"{rank:2d}. {name:20s} | ALL={tot:5.1f}% | vsFM={fm:5.1f}% | vsSB={sb:5.1f}% | {mstr}", flush=True)


if __name__ == "__main__":
    main()
