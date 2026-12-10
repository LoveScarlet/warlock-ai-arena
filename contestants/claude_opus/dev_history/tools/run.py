"""Local test harness: compile variants and run many arena matches in parallel.

Usage examples:
  python tools/run.py compile NAME [-D K=V ...]
  python tools/run.py duel BOT_A BOT_B --maps caldera,glacier --seeds 1-10 --out res.txt
  python tools/run.py ffa BOT1 BOT2 BOT3 BOT4 --maps ... --seeds ... --out res.txt
Bots: path to .exe; short names 'fm' and 'sb' map to the sparring bots.
"""
import json
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GPP = Path("C:/w64devkit/bin/g++.exe")
ALIASES = {
    "fm": ROOT / "bots" / "sparring_frost_magma.exe",
    "sb": ROOT / "bots" / "sparring_shield_barrage.exe",
    "me": ROOT / "submission" / "bot.exe",
}


def resolve(b):
    if b in ALIASES:
        return ALIASES[b]
    p = Path(b)
    if not p.is_absolute():
        p = ROOT / p
    return p


def compile_variant(src, out, defines):
    env = dict(os.environ)
    env["PATH"] = str(GPP.parent) + os.pathsep + env.get("PATH", "")
    cmd = [str(GPP), "-std=c++17", "-O2", "-Wall", "-Wextra", "-ffp-contract=off", "-static",
           "-I", str(ROOT), str(src), "-o", str(out)] + [f"-D{d}" for d in defines]
    r = subprocess.run(cmd, env=env, capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def parse_seeds(s):
    out = []
    for part in s.split(","):
        if "-" in part:
            a, b = part.split("-")
            out += list(range(int(a), int(b) + 1))
        else:
            out.append(int(part))
    return out


def run_one(mode, mapname, seed, bots, tag):
    bdir = ROOT / "build" / "runs"
    bdir.mkdir(parents=True, exist_ok=True)
    stem = bdir / f"{tag}-{mapname}-{mode}-{seed}"
    stats = stem.with_suffix(".json")
    replay = stem.with_suffix(".txt")
    cmd = [str(ROOT / "arena.exe"), "--mode", str(mode), "--map", str(ROOT / "maps" / f"{mapname}.txt"),
           "--seed", str(seed), "--sandbox", "none", "--replay", str(replay), "--stats", str(stats), "--"]
    cmd += [str(b) for b in bots]
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=600)
    try:
        with stats.open(encoding="utf-8") as f:
            data = json.load(f)
    except Exception as exc:  # noqa
        return {"error": f"rc={r.returncode} {exc} {r.stderr[-500:]}"}
    try:
        replay.unlink()
    except OSError:
        pass
    return data


def main():
    argv = sys.argv[1:]
    cmd = argv[0]
    if cmd == "compile":
        name = argv[1]
        defines = []
        i = 2
        while i < len(argv):
            if argv[i] == "-D":
                defines.append(argv[i + 1]); i += 2
            else:
                i += 1
        out = ROOT / "build" / f"{name}.exe"
        out.parent.mkdir(parents=True, exist_ok=True)
        rc, log = compile_variant(ROOT / "submission" / "bot.cpp", out, defines)
        (ROOT / "build" / f"compile-{name}.log").write_text(log)
        print("rc", rc)
        print(log[-3000:])
        return
    bots = []
    i = 1
    opts = {"--maps": "caldera,glacier,pillars,twin_bridge", "--seeds": "1-6", "--out": "results.txt", "--tag": "t",
            "--rot": "1"}
    while i < len(argv):
        if argv[i] in opts:
            opts[argv[i]] = argv[i + 1]; i += 2
        else:
            bots.append(argv[i]); i += 1
    mode = 0 if cmd == "duel" else 1
    maps = opts["--maps"].split(",")
    seeds = parse_seeds(opts["--seeds"])
    rot = opts["--rot"] == "1"
    paths = [resolve(b) for b in bots]
    jobs = []
    for m in maps:
        for s in seeds:
            rots = range(len(paths)) if rot else [0]
            for r in rots:
                order = paths[r:] + paths[:r]
                names = bots[r:] + bots[:r]
                jobs.append((m, s, order, names, r))
    results = []

    def work(job):
        m, s, order, names, r = job
        data = run_one(mode, m, s, order, f"{opts['--tag']}{r}")
        return job, data

    with ThreadPoolExecutor(max_workers=8) as ex:
        for job, data in ex.map(work, jobs):
            results.append((job, data))
    # summarise
    lines = []
    wins = {}
    per_map = {}
    errors = 0
    for (m, s, order, names, r), data in results:
        if "error" in data:
            errors += 1
            lines.append(f"ERR {m} {s} {names}: {data['error']}")
            continue
        ranks = {}
        info = []
        for p in data["players"]:
            nm = names[p["seat"]]
            ranks[nm] = p["rank"]
            info.append(f"{nm}:r{p['rank']}:hp{p['hp']:.0f}:t{p.get('timeouts',0)}:b{p.get('bad_lines',0)}:{p.get('fault') or '-'}")
        lines.append(f"{m} s{s} rot{r} ticks={data['ticks']} " + " ".join(info))
        for nm, rk in ranks.items():
            wins.setdefault(nm, [0, 0, 0.0])
            wins[nm][1] += 1
            if rk == 1:
                wins[nm][0] += 1
            wins[nm][2] += rk
            per_map.setdefault((m, nm), [0, 0])
            per_map[(m, nm)][1] += 1
            if rk == 1:
                per_map[(m, nm)][0] += 1
    out = []
    out.append(f"errors={errors}")
    for nm, (w, n, rs) in wins.items():
        out.append(f"TOTAL {nm}: wins {w}/{n} = {w / max(1, n):.2f}  avg_rank {rs / max(1, n):.2f}")
    for (m, nm), (w, n) in sorted(per_map.items()):
        out.append(f"  {m:12s} {nm}: {w}/{n}")
    text = "\n".join(out) + "\n\n" + "\n".join(lines) + "\n"
    (ROOT / opts["--out"]).write_text(text)
    print("\n".join(out))


if __name__ == "__main__":
    main()
