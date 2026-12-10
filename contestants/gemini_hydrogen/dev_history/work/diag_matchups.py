import concurrent.futures
import json
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(".")
MAPS = [
    "maps/caldera.txt", "maps/glacier.txt", "maps/pillars.txt", "maps/twin_bridge.txt",
    "work/test_maps/syn_ice_ring.txt", "work/test_maps/syn_archipelago.txt", "work/test_maps/syn_gauntlet.txt"
]
OPPS = [
    "work/opp_frost_magma_tp.exe", "work/opp_grav_met_frost.exe",
    "work/opp_shield_light_ws.exe", "work/opp_frost_hook_tp.exe",
    "work/opp_drain_magma_tp.exe", "work/opp_boom_frost_tp.exe",
    "bots/sparring_frost_magma.exe", "bots/sparring_shield_barrage.exe"
]
HERO = "work/fin_frost_mine_tp.exe"

def run_one(args):
    oi, o, m, sw = args
    with tempfile.TemporaryDirectory(dir="work/tmp") as td:
        bots = [o, HERO] if sw else [HERO, o]
        subprocess.run(
            ["./arena.exe", "--mode", "0", "--map", m, "--seed", "1", "--sandbox", "none",
             "--replay", f"{td}/r.txt", "--stats", f"{td}/s.json", "--", *bots],
            capture_output=True
        )
        st = json.load(open(f"{td}/s.json"))
        me, op = st["players"][sw], st["players"][1 - sw]
        res = "W" if me["rank"] < op["rank"] else ("L" if me["rank"] > op["rank"] else "T")
        return oi, res, pathlib.Path(m).stem, sw, op["hp"], st["ticks"], me["lava_damage"]

if __name__ == "__main__":
    tasks = [(oi, o, m, sw) for oi, o in enumerate(OPPS) for m in MAPS for sw in (0, 1)]
    by_opp = {oi: [] for oi in range(len(OPPS))}
    with concurrent.futures.ProcessPoolExecutor(max_workers=8) as ex:
        for oi, res, mstem, sw, ohp, t, ld in ex.map(run_one, tasks):
            by_opp[oi].append((res, mstem, sw, ohp, t, ld))

    for oi, o in enumerate(OPPS):
        rows = by_opp[oi]
        w = sum(1 for r in rows if r[0] == "W")
        l = sum(1 for r in rows if r[0] == "L")
        t = sum(1 for r in rows if r[0] == "T")
        losses = [f"{r[1]}({r[2]},ohp={r[3]:.0f},t={r[4]},lava={r[5]:.0f})" for r in rows if r[0] == "L"]
        print(f"{pathlib.Path(o).stem:22s}: {w:2d}W-{l:2d}L-{t}T | losses={losses}")
