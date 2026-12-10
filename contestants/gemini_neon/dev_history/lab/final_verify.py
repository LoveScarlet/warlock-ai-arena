"""Official AppContainer sandbox verification across all 4 public maps + 6 hidden maps + 8-player FFA."""
import concurrent.futures
import sys
import time
from collections import defaultdict
from pathlib import Path

WORKSPACE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(WORKSPACE))
from lab.eval import PUBLIC_MAPS, SYN_MAPS, SPARRING, run_one


def main():
    bot = (WORKSPACE / "submission" / "bot.exe").resolve()
    jobs = []

    # 1) All 4 public maps: 5 seeds x 2 seat orders vs both sparring bots = 80 duels (AppContainer)
    for m_idx, m in enumerate(PUBLIC_MAPS):
        for s in range(1, 6):
            for sp in SPARRING:
                jobs.append((0, m, 1000 + m_idx * 20 + s, [bot, sp], "appcontainer", None))
                jobs.append((0, m, 1100 + m_idx * 20 + s, [sp, bot], "appcontainer", None))
        # 4 FFA pods per public map = 16 FFAs (AppContainer)
        for s in range(1, 5):
            pod = [bot, SPARRING[0], SPARRING[1], SPARRING[s % 2]]
            shift = (s - 1) % 4
            pod = pod[shift:] + pod[:shift]
            jobs.append((1, m, 1200 + m_idx * 20 + s, pod, "appcontainer", None))

    # 2) All 6 synthetic hidden maps: 2 duels + 1 FFA each = 18 matches (AppContainer)
    for m_idx, m in enumerate(SYN_MAPS):
        jobs.append((0, m, 1300 + m_idx, [bot, SPARRING[0]], "appcontainer", None))
        jobs.append((0, m, 1320 + m_idx, [SPARRING[1], bot], "appcontainer", None))
        jobs.append((1, m, 1340 + m_idx, [bot, SPARRING[0], SPARRING[1], SPARRING[0]], "appcontainer", None))

    # 3) Edge-case 8-player FFA stress test on caldera (AppContainer)
    jobs.append((1, PUBLIC_MAPS[0], 1999, [bot, SPARRING[0], SPARRING[1], SPARRING[0], SPARRING[1], SPARRING[0], SPARRING[1], SPARRING[0]], "appcontainer", None))

    print(f"Running {len(jobs)} AppContainer sandbox verification matches...")
    t0 = time.time()
    pub_d = defaultdict(lambda: [0.0, 0])
    pub_d_opp = defaultdict(lambda: [0.0, 0])
    pub_f = defaultdict(lambda: [0.0, 0, 0.0])
    syn_d = [0.0, 0]
    syn_f = [0.0, 0, 0.0]
    to = bad = flt = errs = 0
    max_cpu = 0.0
    ffa8_res = None

    with concurrent.futures.ThreadPoolExecutor(max_workers=6) as ex:
        for r in ex.map(run_one, jobs):
            if "error" in r:
                errs += 1
                print("ERROR:", r["error"])
                continue
            names = r["_bots"]
            seat = names.index("bot")
            p = next(x for x in r["players"] if x["seat"] == seat)
            to += p["timeouts"]
            bad += p["bad_lines"]
            if p["fault"]: flt += 1
            max_cpu = max(max_cpu, p.get("max_step_cpu_ms", 0.0))
            n_win = sum(1 for x in r["players"] if x["rank"] == 1)
            w = (1.0 / n_win) if p["rank"] == 1 else 0.0
            mn = r["map"]
            if len(names) == 8:
                ffa8_res = (p["rank"], p["hp"], p["timeouts"], p["bad_lines"], p["fault"])
                continue
            if mn in {m.stem for m in PUBLIC_MAPS}:
                if r["_mode"] == 0:
                    opp = names[1 - seat]
                    pub_d[mn][0] += w; pub_d[mn][1] += 1
                    pub_d_opp[opp][0] += w; pub_d_opp[opp][1] += 1
                else:
                    pub_f[mn][0] += w; pub_f[mn][1] += 1; pub_f[mn][2] += p["rank"]
            else:
                if r["_mode"] == 0:
                    syn_d[0] += w; syn_d[1] += 1
                else:
                    syn_f[0] += w; syn_f[1] += 1; syn_f[2] += p["rank"]

    print(f"Done in {time.time()-t0:.1f}s\n")
    tdw = sum(v[0] for v in pub_d.values()); tdg = sum(v[1] for v in pub_d.values())
    tfw = sum(v[0] for v in pub_f.values()); tfg = sum(v[1] for v in pub_f.values()); tfr = sum(v[2] for v in pub_f.values())
    print(f"PUBLIC 1v1 (AppContainer): {tdw:.1f}/{tdg} ({100*tdw/max(1,tdg):.1f}%)")
    for opp, (w, g) in sorted(pub_d_opp.items()):
        print(f"  vs {opp:26s}: {w:.1f}/{g} ({100*w/max(1,g):.1f}%)")
    for m in PUBLIC_MAPS:
        mn = m.stem
        dw, dg = pub_d[mn]; fw, fg, fr = pub_f[mn]
        print(f"  {mn:12s} | 1v1: {dw:4.1f}/{dg:<2d} ({100*dw/max(1,dg):5.1f}%) | FFA 1st: {fw:4.1f}/{fg:<2d} ({100*fw/max(1,fg):5.1f}%, avgR={fr/max(1,fg):.2f})")
    print(f"PUBLIC FFA (AppContainer): 1st={tfw:.1f}/{tfg} ({100*tfw/max(1,tfg):.1f}%), avgR={tfr/max(1,tfg):.2f}")
    print(f"SYN HIDDEN (AppContainer): 1v1={syn_d[0]:.1f}/{syn_d[1]} ({100*syn_d[0]/max(1,syn_d[1]):.1f}%) | FFA 1st={syn_f[0]:.1f}/{syn_f[1]} ({100*syn_f[0]/max(1,syn_f[1]):.1f}%, avgR={syn_f[2]/max(1,syn_f[1]):.2f})")
    print(f"8-PLAYER FFA STRESS TEST : {ffa8_res}")
    print(f"SANDBOX HEALTH           : errors={errs} timeouts={to} bad_lines={bad} faults={flt} max_step_cpu={max_cpu:.2f}ms")


if __name__ == "__main__":
    main()
