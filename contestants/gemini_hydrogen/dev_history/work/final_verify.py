import concurrent.futures
import json
import subprocess
import sys
import tempfile
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ARENA = ROOT / "arena.exe"
BOT = ROOT / "submission" / "bot.exe"
PUB_MAPS = [ROOT / "maps" / f"{m}.txt" for m in ("caldera", "glacier", "pillars", "twin_bridge")]
SYN_MAPS = [ROOT / "work" / "test_maps" / f"{m}.txt" for m in ("syn_ice_ring", "syn_archipelago", "syn_gauntlet")]
SPAR_FM = ROOT / "bots" / "sparring_frost_magma.exe"
SPAR_SB = ROOT / "bots" / "sparring_shield_barrage.exe"
OPP_FMT = ROOT / "work" / "opp_frost_magma_tp.exe"
OPP_GMF = ROOT / "work" / "opp_grav_met_frost.exe"
OPP_BFT = ROOT / "work" / "opp_boom_frost_tp.exe"


def run_one(task):
    kind, tag, m_path, seed, bots, my_seat = task
    with tempfile.TemporaryDirectory(dir=ROOT / "work" / "tmp") as td:
        tdp = Path(td)
        mode = "0" if len(bots) == 2 else "1"
        res = subprocess.run(
            [str(ARENA), "--mode", mode, "--map", str(m_path), "--seed", str(seed),
             "--sandbox", "appcontainer", "--replay", str(tdp / "r.txt"), "--stats", str(tdp / "s.json"),
             "--", *[str(b) for b in bots]],
            capture_output=True, text=True, check=False
        )
        if res.returncode != 0:
            return (kind, tag, m_path.stem, None, my_seat, res.stderr or res.stdout)
        with (tdp / "s.json").open() as f:
            st = json.load(f)
        return (kind, tag, m_path.stem, st, my_seat, "")


def main():
    (ROOT / "work" / "tmp").mkdir(parents=True, exist_ok=True)
    tasks = []
    # 1. Public 1v1 vs FM and SB (5 seeds x 2 seats x 4 maps = 40 games each)
    for tag, opp in [("vs_FM", SPAR_FM), ("vs_SB", SPAR_SB)]:
        for m in PUB_MAPS:
            for s in range(1, 6):
                for sw in (False, True):
                    bots = [opp, BOT] if sw else [BOT, opp]
                    tasks.append(("PUB_DUEL", tag, m, s, bots, 1 if sw else 0))

    # 2. Synthetic hidden maps 1v1 vs FM, SB, GMF, FMT (2 seeds x 2 seats x 3 maps)
    for tag, opp in [("syn_FM", SPAR_FM), ("syn_SB", SPAR_SB), ("syn_GMF", OPP_GMF), ("syn_FMT", OPP_FMT)]:
        for m in SYN_MAPS:
            for s in (1, 2):
                for sw in (False, True):
                    bots = [opp, BOT] if sw else [BOT, opp]
                    tasks.append(("SYN_DUEL", tag, m, s, bots, 1 if sw else 0))

    # 3. Public 4p FFA vs [FM, SB, GMF] and [FM, BFT, FMT] (4 maps x 2 seeds x 4 rot = 32 games per lobby = 64 FFA)
    for ltag, lob in [("FFA_L1", [SPAR_FM, SPAR_SB, OPP_GMF]), ("FFA_L2", [SPAR_FM, OPP_BFT, OPP_FMT])]:
        base4 = [BOT] + lob
        for m in PUB_MAPS:
            for s in (1, 2):
                for rot in range(4):
                    bots = base4[rot:] + base4[:rot]
                    tasks.append(("PUB_FFA", ltag, m, s, bots, (4 - rot) % 4))

    # 4. Synthetic hidden maps 4p FFA vs [FM, SB, FMT] (3 maps x 2 seeds x 4 rot = 24 FFA)
    base4 = [BOT, SPAR_FM, SPAR_SB, OPP_FMT]
    for m in SYN_MAPS:
        for s in (1, 2):
            for rot in range(4):
                bots = base4[rot:] + base4[:rot]
                tasks.append(("SYN_FFA", "FFA_SYN", m, s, bots, (4 - rot) % 4))

    print(f"Running {len(tasks)} APPCONTAINER sandbox acceptance matches...", flush=True)
    pts = defaultdict(lambda: defaultdict(float))
    cnt = defaultdict(lambda: defaultdict(int))
    map_pts = defaultdict(lambda: defaultdict(float))
    map_cnt = defaultdict(lambda: defaultdict(int))
    ffa_wins = defaultdict(lambda: defaultdict(int))
    ffa_ranks = defaultdict(lambda: defaultdict(float))
    ffa_cnt = defaultdict(lambda: defaultdict(int))
    max_cpu = 0.0
    max_first = 0.0
    faults = 0
    errors = 0

    with concurrent.futures.ProcessPoolExecutor(max_workers=8) as ex:
        for kind, tag, mstem, st, my_seat, err in ex.map(run_one, tasks):
            if st is None:
                errors += 1
                print("ERROR:", err)
                continue
            p_me = st["players"][my_seat]
            max_cpu = max(max_cpu, p_me.get("max_step_cpu_ms", 0.0))
            max_first = max(max_first, p_me.get("first_cpu_ms", 0.0))
            if p_me["timeouts"] or p_me["bad_lines"] or p_me["fault"]:
                faults += 1
                print("FAULT:", kind, tag, mstem, p_me)
            if kind in ("PUB_DUEL", "SYN_DUEL"):
                p_op = st["players"][1 - my_seat]
                pt = 1.0 if p_me["rank"] < p_op["rank"] else (0.5 if p_me["rank"] == p_op["rank"] else 0.0)
                pts[kind][tag] += pt
                cnt[kind][tag] += 1
                map_pts[tag][mstem] += pt
                map_cnt[tag][mstem] += 1
            else:
                ffa_cnt[kind][mstem] += 1
                ffa_ranks[kind][mstem] += p_me["rank"]
                if p_me["rank"] == 1:
                    ffa_wins[kind][mstem] += 1

    print("\n=== APPCONTAINER FINAL VERIFICATION REPORT ===", flush=True)
    print(f"Errors={errors} | BotFaults/Timeouts={faults} | MaxFirstCPU={max_first:.2f}ms | MaxStepCPU={max_cpu:.3f}ms", flush=True)
    for kind in ("PUB_DUEL", "SYN_DUEL"):
        tot_p = sum(pts[kind].values())
        tot_c = sum(cnt[kind].values())
        print(f"\n[{kind}] Overall: {tot_p:.1f}/{tot_c} ({100*tot_p/max(1,tot_c):.1f}%)", flush=True)
        for tag in sorted(cnt[kind]):
            p, c = pts[kind][tag], cnt[kind][tag]
            per_m = " ".join(f"{m}:{100*map_pts[tag][m]/max(1,map_cnt[tag][m]):.0f}%" for m in sorted(map_cnt[tag]))
            print(f"  {tag:10s}: {p:4.1f}/{c:2d} ({100*p/c:5.1f}%) | {per_m}", flush=True)
    for kind in ("PUB_FFA", "SYN_FFA"):
        tw = sum(ffa_wins[kind].values())
        tc = sum(ffa_cnt[kind].values())
        tr = sum(ffa_ranks[kind].values())
        per_m = " ".join(f"{m}:{ffa_wins[kind][m]}/{ffa_cnt[kind][m]}({100*ffa_wins[kind][m]/ffa_cnt[kind][m]:.0f}%)" for m in sorted(ffa_cnt[kind]))
        print(f"\n[{kind}] 1st={tw}/{tc} ({100*tw/max(1,tc):.1f}%) avgR={tr/max(1,tc):.2f} | {per_m}", flush=True)


if __name__ == "__main__":
    main()
