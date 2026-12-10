import concurrent.futures
import json
import subprocess
import tempfile
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ARENA = ROOT / "arena.exe"
BOT = ROOT / "submission" / "bot.exe"
PUB_MAPS = [ROOT / "maps" / f"{m}.txt" for m in ("caldera", "glacier", "pillars", "twin_bridge")]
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
    # Seeds 6..11 vs FM and SB (6 seeds x 2 seats x 4 maps = 48 games each = 96 duels)
    for tag, opp in [("vs_FM", SPAR_FM), ("vs_SB", SPAR_SB)]:
        for m in PUB_MAPS:
            for s in range(6, 12):
                for sw in (False, True):
                    bots = [opp, BOT] if sw else [BOT, opp]
                    tasks.append(("PUB_DUEL", tag, m, s, bots, 1 if sw else 0))

    # Seeds 3..6 for FFA (2 lobbies x 4 maps x 4 seeds x 4 rot = 128 FFA games)
    for ltag, lob in [("FFA_L1", [SPAR_FM, SPAR_SB, OPP_GMF]), ("FFA_L2", [SPAR_FM, OPP_BFT, OPP_FMT])]:
        base4 = [BOT] + lob
        for m in PUB_MAPS:
            for s in range(3, 7):
                for rot in range(4):
                    bots = base4[rot:] + base4[:rot]
                    tasks.append(("PUB_FFA", ltag, m, s, bots, (4 - rot) % 4))

    print(f"Running {len(tasks)} extra APPCONTAINER validation matches (seeds 6..11 duel + seeds 3..6 FFA)...", flush=True)
    pts = defaultdict(float)
    cnt = defaultdict(int)
    map_pts = defaultdict(lambda: defaultdict(float))
    map_cnt = defaultdict(lambda: defaultdict(int))
    ffa_wins = defaultdict(int)
    ffa_ranks = defaultdict(float)
    ffa_cnt = defaultdict(int)
    max_cpu = 0.0
    faults = 0

    with concurrent.futures.ProcessPoolExecutor(max_workers=8) as ex:
        for kind, tag, mstem, st, my_seat, err in ex.map(run_one, tasks):
            if st is None:
                faults += 1
                continue
            p_me = st["players"][my_seat]
            max_cpu = max(max_cpu, p_me.get("max_step_cpu_ms", 0.0))
            if p_me["timeouts"] or p_me["bad_lines"] or p_me["fault"]:
                faults += 1
            if kind == "PUB_DUEL":
                p_op = st["players"][1 - my_seat]
                pt = 1.0 if p_me["rank"] < p_op["rank"] else (0.5 if p_me["rank"] == p_op["rank"] else 0.0)
                pts[tag] += pt
                cnt[tag] += 1
                map_pts[tag][mstem] += pt
                map_cnt[tag][mstem] += 1
            else:
                ffa_cnt[mstem] += 1
                ffa_ranks[mstem] += p_me["rank"]
                if p_me["rank"] == 1:
                    ffa_wins[mstem] += 1

    print(f"\n=== EXTRA APPCONTAINER REPORT (Faults={faults}, MaxStepCPU={max_cpu:.3f}ms) ===", flush=True)
    tot_p = sum(pts.values())
    tot_c = sum(cnt.values())
    print(f"[DUEL seeds 6..11] {tot_p:.1f}/{tot_c} ({100*tot_p/max(1,tot_c):.1f}%)", flush=True)
    for tag in sorted(cnt):
        per_m = " ".join(f"{m}:{100*map_pts[tag][m]/max(1,map_cnt[tag][m]):.0f}%" for m in sorted(map_cnt[tag]))
        print(f"  {tag:8s}: {pts[tag]:4.1f}/{cnt[tag]} ({100*pts[tag]/cnt[tag]:5.1f}%) | {per_m}", flush=True)
    tw = sum(ffa_wins.values())
    tc = sum(ffa_cnt.values())
    tr = sum(ffa_ranks.values())
    per_m = " ".join(f"{m}:{ffa_wins[m]}/{ffa_cnt[m]}({100*ffa_wins[m]/ffa_cnt[m]:.0f}%)" for m in sorted(ffa_cnt))
    print(f"[FFA seeds 3..6] 1st={tw}/{tc} ({100*tw/max(1,tc):.1f}%) avgR={tr/max(1,tc):.2f} | {per_m}", flush=True)


if __name__ == "__main__":
    main()
