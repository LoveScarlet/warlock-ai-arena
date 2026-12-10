"""Diverse 10-opponent Gauntlet benchmark (1v1 + 4p FFA across 4 public + 4 synthetic hidden maps)."""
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
OPPONENTS = [
    SPARRING[0],
    SPARRING[1],
    BDIR / "v2_grav_magma_rush.exe",
    BDIR / "v2_grav_light_rush.exe",
    BDIR / "v2_sw_light_rush.exe",
    BDIR / "v2_grav_barrage_rush.exe",
    BDIR / "v2_grav_lance_wind.exe",
    BDIR / "v2_sh_magma_frost.exe",
    BDIR / "v2_sh_rush_wind.exe",
    BDIR / "v2_grav_mine_rush.exe",
]


def eval_gauntlet(bot_exe, workers=10):
    bot = Path(bot_exe).resolve()
    maps = list(PUBLIC_MAPS) + list(HIDDEN_MAPS)
    pub_set = {m.stem for m in PUBLIC_MAPS}
    jobs = []

    # 1v1: vs all 10 opponents across all 8 maps (2 seat orders per map for sparring, 1 alternating for v2 -> 96 duels)
    for m_idx, m in enumerate(maps):
        for o_idx, opp in enumerate(OPPONENTS):
            if o_idx < 2:  # Both seat orders vs both official sparring bots (32 duels)
                jobs.append((0, m, 11 + m_idx, [bot, opp], "none", None))
                jobs.append((0, m, 21 + m_idx, [opp, bot], "none", None))
            else:  # Alternating seat order vs all 8 diverse archetypes (64 duels)
                if (m_idx + o_idx) % 2 == 0:
                    jobs.append((0, m, 31 + o_idx, [bot, opp], "none", None))
                else:
                    jobs.append((0, m, 41 + o_idx, [opp, bot], "none", None))

    # 4p FFA: 4 diverse pods per map = 32 FFAs across 8 maps!
    rng = random.Random(777)
    for m_idx, m in enumerate(maps):
        for p_idx in range(4):
            opps = rng.sample(OPPONENTS, 3)
            pod = [bot] + opps
            shift = (m_idx + p_idx) % 4
            pod = pod[shift:] + pod[:shift]
            jobs.append((1, m, 200 + m_idx * 10 + p_idx, pod, "none", None))

    t0 = time.time()
    pub_dw = pub_dg = hid_dw = hid_dg = 0.0
    pub_fw = pub_fg = hid_fw = hid_fg = 0.0
    ffa_rank_sum = 0.0
    by_opp = defaultdict(lambda: [0.0, 0])
    by_map_d = defaultdict(lambda: [0.0, 0])
    by_map_f = defaultdict(lambda: [0.0, 0, 0.0])
    timeouts = bad_lines = faults = 0
    max_cpu = 0.0

    with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as ex:
        for r in ex.map(run_one, jobs):
            if "error" in r:
                print("ERR:", r["error"])
                continue
            names = r["_bots"]
            seat = names.index(bot.stem)
            p = next(x for x in r["players"] if x["seat"] == seat)
            timeouts += p["timeouts"]
            bad_lines += p["bad_lines"]
            if p["fault"]: faults += 1
            max_cpu = max(max_cpu, p.get("max_step_cpu_ms", 0.0))
            n_win = sum(1 for x in r["players"] if x["rank"] == 1)
            w = (1.0 / n_win) if p["rank"] == 1 else 0.0
            is_pub = r["map"] in pub_set
            if r["_mode"] == 0:
                opp = names[1 - seat]
                by_opp[opp][0] += w; by_opp[opp][1] += 1
                by_map_d[r["map"]][0] += w; by_map_d[r["map"]][1] += 1
                if is_pub: pub_dw += w; pub_dg += 1
                else: hid_dw += w; hid_dg += 1
            else:
                by_map_f[r["map"]][0] += w; by_map_f[r["map"]][1] += 1; by_map_f[r["map"]][2] += p["rank"]
                ffa_rank_sum += p["rank"]
                if is_pub: pub_fw += w; pub_fg += 1
                else: hid_fw += w; hid_fg += 1

    tot_dw = pub_dw + hid_dw; tot_dg = pub_dg + hid_dg
    tot_fw = pub_fw + hid_fw; tot_fg = pub_fg + hid_fg
    print(f"\n=== 10-OPPONENT GAUNTLET: {bot.stem} ({len(jobs)} matches in {time.time()-t0:.1f}s) ===")
    print(f"1v1 OVERALL : {tot_dw:4.1f}/{int(tot_dg)} ({100*tot_dw/max(1,tot_dg):5.1f}%)  [Public: {100*pub_dw/max(1,pub_dg):5.1f}% | Hidden: {100*hid_dw/max(1,hid_dg):5.1f}%]")
    print(f"FFA OVERALL : {tot_fw:4.1f}/{int(tot_fg)} ({100*tot_fw/max(1,tot_fg):5.1f}%)  [Public: {100*pub_fw/max(1,pub_fg):5.1f}% | Hidden: {100*hid_fw/max(1,hid_fg):5.1f}%] avgR={ffa_rank_sum/max(1,tot_fg):.2f}")
    print(f"HEALTH      : timeouts={timeouts} bad={bad_lines} faults={faults} max_step_cpu={max_cpu:.2f}ms")
    print("\nBy Opponent (1v1):")
    for opp in OPPONENTS:
        nm = opp.stem
        w, g = by_opp[nm]
        print(f"  vs {nm:26s}: {w:4.1f}/{g:<2d} ({100*w/max(1,g):5.1f}%)")
    print("\nBy Map:")
    for m in maps:
        mn = m.stem
        dw, dg = by_map_d[mn]; fw, fg, fr = by_map_f[mn]
        print(f"  {mn:16s} | 1v1: {dw:4.1f}/{dg:<2d} ({100*dw/max(1,dg):5.1f}%) | FFA 1st: {fw:4.1f}/{fg:<2d} ({100*fw/max(1,fg):5.1f}%, avgR={fr/max(1,fg):.2f})")


if __name__ == "__main__":
    eval_gauntlet(sys.argv[1] if len(sys.argv) > 1 else str(WORKSPACE / "submission" / "bot.exe"))
