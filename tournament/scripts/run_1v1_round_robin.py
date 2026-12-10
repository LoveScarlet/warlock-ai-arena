#!/usr/bin/env python3
"""
Portable 1v1 Round-Robin Tournament Runner for Warlock AI Arena.
- 240 matches per pair = 6 maps (4 public + 2 hidden) x 20 fixed seeds x 2 seat swaps.
- Fixed pair-independent seeds allow zero-rerun incremental expansion when adding a new contestant.
- Crash-proof & resumable via append-only JSONL.

Usage:
  python scripts/run_1v1_round_robin.py --repo /path/to/warlock-ai-arena --out ./1v1 --workers 6
  python scripts/run_1v1_round_robin.py --repo /path/to/warlock-ai-arena --out ./1v1 --include-astra
"""
import argparse
import hashlib
import json
import os
import subprocess
import time
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

BASE_11 = [
    "claude_opus",
    "claude_sonnet",
    "deepseek",
    "doubao",
    "gemini_hydrogen",
    "gemini_neon",
    "glm_5_4",
    "gpt_sol",
    "kimi_3_1",
    "minimax4",
    "step5",
]

MAP_SPECS = [
    ("caldera", "workspace/maps/caldera.txt", "public", 1000),
    ("glacier", "workspace/maps/glacier.txt", "public", 2000),
    ("pillars", "workspace/maps/pillars.txt", "public", 3000),
    ("twin_bridge", "workspace/maps/twin_bridge.txt", "public", 4000),
    ("frost_citadel", "hidden_maps/frost_citadel.txt", "hidden", 5000),
    ("shattered_cross", "hidden_maps/shattered_cross.txt", "hidden", 6000),
]

SEEDS_PER_MAP = 20  # 6 maps * 20 seeds * 2 seats = 240 matches/pair


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def match_key(a, b, map_name, seed, swap):
    return f"{a}|{b}|{map_name}|{seed}|{int(swap)}"


def load_existing(jsonl_path: Path):
    done = {}
    if jsonl_path.exists():
        with jsonl_path.open("r", encoding="utf-8") as f:
            for line in f:
                line = line.strip()
                if not line:
                    continue
                try:
                    rec = json.loads(line)
                    k = match_key(rec["a"], rec["b"], rec["map"], rec["seed"], rec["swap"])
                    done[k] = rec
                except Exception:
                    pass
    return done


def run_one(arena: Path, repo: Path, tmp_dir: Path, a, b, map_name, map_rel, group, seed, swap, job_id, sandbox):
    p0, p1 = (b, a) if swap else (a, b)
    tag = f"m_{job_id}_{os.getpid()}"
    replay = tmp_dir / f"{tag}.txt"
    stats_path = tmp_dir / f"{tag}.json"
    cmd = [
        str(arena),
        "--mode", "0",
        "--map", str(repo / map_rel),
        "--seed", str(seed),
        "--sandbox", sandbox,
        "--replay", str(replay),
        "--stats", str(stats_path),
        "--",
        str(repo / "contestants" / p0 / "submission" / "bot.exe"),
        str(repo / "contestants" / p1 / "submission" / "bot.exe"),
    ]
    last_err = ""
    for attempt in range(3):
        res = subprocess.run(cmd, capture_output=True, text=True)
        if res.returncode == 0 and stats_path.exists():
            try:
                data = json.loads(stats_path.read_text(encoding="utf-8"))
                replay.unlink(missing_ok=True)
                stats_path.unlink(missing_ok=True)
                pl0, pl1 = data["players"][0], data["players"][1]

                def slim(pl):
                    return {
                        "rank": int(pl.get("rank", 2)),
                        "hp": round(float(pl.get("hp", 0.0)), 2),
                        "dmg": round(float(pl.get("damage", pl.get("damage_dealt", 0.0))), 2),
                        "lava_taken": round(float(pl.get("lava_damage", 0.0)), 2),
                        "sk": int(pl.get("spell_kills", 0)),
                        "lk": int(pl.get("lava_kills", 0)),
                        "to": int(pl.get("timeouts", 0)),
                        "bad": int(pl.get("bad_lines", 0)),
                        "fault": pl.get("fault", ""),
                    }

                by_name = {p0: slim(pl0), p1: slim(pl1)}
                winner = "DRAW" if pl0["rank"] == pl1["rank"] else (p0 if pl0["rank"] < pl1["rank"] else p1)
                return {
                    "a": a,
                    "b": b,
                    "p0": p0,
                    "p1": p1,
                    "map": map_name,
                    "group": group,
                    "seed": seed,
                    "swap": int(swap),
                    "ticks": int(data.get("ticks", 0)),
                    "winner": winner,
                    "by_name": by_name,
                }, None
            except Exception as e:
                last_err = f"parse err: {e}"
        else:
            last_err = f"rc={res.returncode} stderr={res.stderr.strip()[:200]}"
        replay.unlink(missing_ok=True)
        stats_path.unlink(missing_ok=True)
        time.sleep(0.05 * (attempt + 1))
    return None, f"{a} vs {b} {map_name} s{seed} sw{int(swap)}: {last_err}"


def build_report(records, names, out_dir: Path):
    st = {
        n: {
            "w": 0, "l": 0, "d": 0, "g": 0,
            "pw": 0, "pd": 0, "pg": 0,
            "hw": 0, "hd": 0, "hg": 0,
            "sk": 0, "lk": 0, "to": 0, "bad": 0, "faults": 0,
            "by_map": {m[0]: [0, 0, 0] for m in MAP_SPECS},
        }
        for n in names
    }
    h2h = defaultdict(lambda: [0, 0, 0])

    for r in records:
        a, b, w = r["a"], r["b"], r["winner"]
        if a not in st or b not in st:
            continue
        mp = r["map"]
        pub = (r["group"] == "public")
        st[a]["g"] += 1; st[b]["g"] += 1
        if pub:
            st[a]["pg"] += 1; st[b]["pg"] += 1
        else:
            st[a]["hg"] += 1; st[b]["hg"] += 1

        if w == a:
            st[a]["w"] += 1; st[b]["l"] += 1
            st[a]["by_map"][mp][0] += 1; st[b]["by_map"][mp][1] += 1
            h2h[(a, b)][0] += 1; h2h[(b, a)][1] += 1
            if pub: st[a]["pw"] += 1
            else: st[a]["hw"] += 1
        elif w == b:
            st[b]["w"] += 1; st[a]["l"] += 1
            st[b]["by_map"][mp][0] += 1; st[a]["by_map"][mp][1] += 1
            h2h[(a, b)][1] += 1; h2h[(b, a)][0] += 1
            if pub: st[b]["pw"] += 1
            else: st[b]["hw"] += 1
        else:
            st[a]["d"] += 1; st[b]["d"] += 1
            st[a]["by_map"][mp][2] += 1; st[b]["by_map"][mp][2] += 1
            h2h[(a, b)][2] += 1; h2h[(b, a)][2] += 1
            if pub:
                st[a]["pd"] += 1; st[b]["pd"] += 1
            else:
                st[a]["hd"] += 1; st[b]["hd"] += 1

        for nm in (a, b):
            pl = r["by_name"][nm]
            st[nm]["sk"] += pl["sk"]
            st[nm]["lk"] += pl["lk"]
            st[nm]["to"] += pl["to"]
            st[nm]["bad"] += pl["bad"]
            if pl.get("fault"):
                st[nm]["faults"] += 1

    ranked = sorted(names, key=lambda n: (-(st[n]["w"] + 0.5 * st[n]["d"]) / max(1, st[n]["g"]), -st[n]["w"], st[n]["l"]))
    lines = [
        f"=== {len(names)}-BOT 1V1 ROUND ROBIN ({len(records)} matches; 240/pair = 6 maps x 20 seeds x 2 seats) ===",
        "",
        f"{'Rk':>2} {'Contestant':<16} | {'W-L-D':>13} | {'WinRate':>7} | {'Public(4)':>10} | {'Hidden(2)':>10} | {'Kills(S/L)':>11} | {'TO/Bad/Flt':>10}",
        "-" * 100,
    ]
    for idx, n in enumerate(ranked, 1):
        s = st[n]
        wr = 100.0 * (s["w"] + 0.5 * s["d"]) / max(1, s["g"])
        pwr = 100.0 * (s["pw"] + 0.5 * s["pd"]) / max(1, s["pg"])
        hwr = 100.0 * (s["hw"] + 0.5 * s["hd"]) / max(1, s["hg"])
        lines.append(
            f"{idx:2d} {n:<16} | {s['w']}-{s['l']}-{s['d']:>1} | {wr:6.2f}% | {pwr:9.2f}% | {hwr:9.2f}% | {s['sk']}/{s['lk']:>5} | {s['to']}/{s['bad']}/{s['faults']:>4}"
        )

    report = "\n".join(lines)
    (out_dir / "report.txt").write_text(report, encoding="utf-8")
    (out_dir / "summary.json").write_text(
        json.dumps({"total_matches": len(records), "ranked": ranked, "stats": st, "h2h": {f"{a}_vs_{b}": v for (a, b), v in h2h.items()}}, indent=2, ensure_ascii=False),
        encoding="utf-8",
    )
    return report


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo", type=Path, required=True, help="Path to warlock-ai-arena repository root")
    ap.add_argument("--out", type=Path, default=Path("1v1"), help="Output directory")
    ap.add_argument("--workers", type=int, default=6)
    ap.add_argument("--sandbox", default="none", choices=["none", "appcontainer"])
    ap.add_argument("--include-astra", action="store_true", help="Include gpt_astra for full 12-bot round robin")
    ap.add_argument("--report-only", action="store_true")
    args = ap.parse_args()

    names = sorted(BASE_11 + (["gpt_astra"] if args.include_astra else []))
    args.out.mkdir(parents=True, exist_ok=True)
    tmp_dir = args.out / "_tmp"
    tmp_dir.mkdir(parents=True, exist_ok=True)
    jsonl_path = args.out / "results.jsonl"

    if args.report_only:
        done = load_existing(jsonl_path)
        print(build_report(list(done.values()), names, args.out))
        return

    arena = args.repo / "workspace" / "arena.exe"
    manifest = {}
    for n in names:
        p = args.repo / "contestants" / n / "submission" / "bot.exe"
        if not p.is_file():
            raise FileNotFoundError(f"Missing submission binary: {p}")
        manifest[n] = {"rel_path": f"contestants/{n}/submission/bot.exe", "sha256": sha256_file(p), "size": p.stat().st_size}
    (args.out / "binaries_manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")

    all_jobs = []
    for i in range(len(names)):
        for j in range(i + 1, len(names)):
            a, b = names[i], names[j]
            for map_name, map_rel, group, base_seed in MAP_SPECS:
                for s_off in range(1, SEEDS_PER_MAP + 1):
                    seed = base_seed + s_off
                    for swap in (False, True):
                        all_jobs.append((a, b, map_name, map_rel, group, seed, swap))

    done = load_existing(jsonl_path)
    pending = [j for j in all_jobs if match_key(j[0], j[1], j[2], j[5], j[6]) not in done]
    print(f"Target={len(all_jobs)} | Already={len(done)} | Pending={len(pending)} | Workers={args.workers}", flush=True)

    t0 = time.time()
    completed = 0
    errors = 0
    with jsonl_path.open("a", encoding="utf-8") as fout:
        with ThreadPoolExecutor(max_workers=args.workers) as ex:
            for start in range(0, len(pending), 240):
                batch = pending[start:start + 240]
                futs = [ex.submit(run_one, arena, args.repo, tmp_dir, *j, start + idx, args.sandbox) for idx, j in enumerate(batch)]
                for fut in as_completed(futs):
                    rec, err = fut.result()
                    if err:
                        errors += 1
                        print("[ERR]", err, flush=True)
                    else:
                        k = match_key(rec["a"], rec["b"], rec["map"], rec["seed"], rec["swap"])
                        done[k] = rec
                        fout.write(json.dumps(rec, ensure_ascii=False) + "\n")
                        completed += 1
                fout.flush()
                dt = max(0.001, time.time() - t0)
                print(f"[{100.0*(len(done))/len(all_jobs):5.1f}%] {len(done)}/{len(all_jobs)} | {completed/dt:.2f} m/s | err={errors}", flush=True)

    print(build_report(list(done.values()), names, args.out))


if __name__ == "__main__":
    main()
