#!/usr/bin/env python3
"""
Portable 4-Player FFA Complete-Combinations Tournament Runner for Warlock AI Arena.
- Runs EVERY unique 4-player pod across all 6 maps x 4 cyclic seat rotations (24 matches/pod).
- 11 bots: C(11,4) = 330 pods = 7,920 matches (2,880 per bot).
- 12 bots (--include-astra): C(12,4) = 495 pods = 11,880 matches (3,960 per bot).
  Appending gpt_astra later ONLY runs the 165 new pods (3,960 matches) with zero reruns!

Usage:
  python scripts/run_4p_ffa_all_pods.py --repo /path/to/warlock-ai-arena --out ./4p_ffa --workers 4
  python scripts/run_4p_ffa_all_pods.py --repo /path/to/warlock-ai-arena --out ./4p_ffa --include-astra
"""
import argparse
import hashlib
import itertools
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
    ("caldera", "workspace/maps/caldera.txt", "public", 11000),
    ("glacier", "workspace/maps/glacier.txt", "public", 12000),
    ("pillars", "workspace/maps/pillars.txt", "public", 13000),
    ("twin_bridge", "workspace/maps/twin_bridge.txt", "public", 14000),
    ("frost_citadel", "hidden_maps/frost_citadel.txt", "hidden", 15000),
    ("shattered_cross", "hidden_maps/shattered_cross.txt", "hidden", 16000),
]


def deterministic_pod_seed(pod, map_name, base_seed):
    key = f"{'|'.join(pod)}@{map_name}".encode("utf-8")
    h = int(hashlib.md5(key).hexdigest()[:8], 16)
    return base_seed + (h % 997) + 1


def match_key(pod, map_name, seed, rot):
    return f"{'|'.join(pod)}|{map_name}|{seed}|{rot}"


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
                    k = match_key(rec["pod"], rec["map"], rec["seed"], rec["rot"])
                    done[k] = rec
                except Exception:
                    pass
    return done


def run_one_ffa(arena: Path, repo: Path, tmp_dir: Path, pod, map_name, map_rel, group, seed, rot, job_id, sandbox):
    order = list(pod[rot:] + pod[:rot])
    tag = f"f_{job_id}_{os.getpid()}"
    replay = tmp_dir / f"{tag}.txt"
    stats_path = tmp_dir / f"{tag}.json"
    cmd = [
        str(arena),
        "--mode", "1",
        "--map", str(repo / map_rel),
        "--seed", str(seed),
        "--sandbox", sandbox,
        "--replay", str(replay),
        "--stats", str(stats_path),
        "--",
        *[str(repo / "contestants" / n / "submission" / "bot.exe") for n in order],
    ]
    last_err = ""
    for attempt in range(3):
        res = subprocess.run(cmd, capture_output=True, text=True)
        if res.returncode == 0 and stats_path.exists():
            try:
                data = json.loads(stats_path.read_text(encoding="utf-8"))
                replay.unlink(missing_ok=True)
                stats_path.unlink(missing_ok=True)
                by_name = {}
                for pl in data["players"]:
                    nm = order[int(pl["seat"])]
                    by_name[nm] = {
                        "rank": int(pl.get("rank", 4)),
                        "hp": round(float(pl.get("hp", 0.0)), 2),
                        "dmg": round(float(pl.get("damage", pl.get("damage_dealt", 0.0))), 2),
                        "lava_taken": round(float(pl.get("lava_damage", 0.0)), 2),
                        "sk": int(pl.get("spell_kills", 0)),
                        "lk": int(pl.get("lava_kills", 0)),
                        "to": int(pl.get("timeouts", 0)),
                        "bad": int(pl.get("bad_lines", 0)),
                        "fault": pl.get("fault", ""),
                    }
                winners = [nm for nm, pl in by_name.items() if pl["rank"] == 1]
                return {
                    "pod": list(pod),
                    "order": order,
                    "map": map_name,
                    "group": group,
                    "seed": seed,
                    "rot": rot,
                    "ticks": int(data.get("ticks", 0)),
                    "winners": winners,
                    "by_name": by_name,
                }, None
            except Exception as e:
                last_err = f"parse err: {e}"
        else:
            last_err = f"rc={res.returncode} stderr={res.stderr.strip()[:200]}"
        replay.unlink(missing_ok=True)
        stats_path.unlink(missing_ok=True)
        time.sleep(0.05 * (attempt + 1))
    return None, f"{pod} {map_name} s{seed} r{rot}: {last_err}"


def build_report(records, names, out_dir: Path):
    st = {
        n: {
            "g": 0, "r1": 0, "r2": 0, "r3": 0, "r4": 0,
            "sole1": 0, "frac1": 0.0, "rsum": 0,
            "pg": 0, "p_r1": 0, "p_frac1": 0.0,
            "hg": 0, "h_r1": 0, "h_frac1": 0.0,
            "sk": 0, "lk": 0, "to": 0, "bad": 0, "faults": 0,
            "by_map": {m[0]: [0, 0, 0.0] for m in MAP_SPECS},
        }
        for n in names
    }
    for rec in records:
        by_name = rec["by_name"]
        mp = rec["map"]
        pub = (rec["group"] == "public")
        winners = [nm for nm, pl in by_name.items() if pl["rank"] == 1]
        nw = max(1, len(winners))
        for nm, pl in by_name.items():
            if nm not in st:
                continue
            rk = pl["rank"]
            s = st[nm]
            s["g"] += 1; s["rsum"] += rk; s["by_map"][mp][0] += 1
            if pub: s["pg"] += 1
            else: s["hg"] += 1
            if rk == 1:
                s["r1"] += 1; s["frac1"] += 1.0 / nw
                s["by_map"][mp][1] += 1; s["by_map"][mp][2] += 1.0 / nw
                if nw == 1: s["sole1"] += 1
                if pub: s["p_r1"] += 1; s["p_frac1"] += 1.0 / nw
                else: s["h_r1"] += 1; s["h_frac1"] += 1.0 / nw
            elif rk == 2: s["r2"] += 1
            elif rk == 3: s["r3"] += 1
            else: s["r4"] += 1
            s["sk"] += pl["sk"]; s["lk"] += pl["lk"]
            s["to"] += pl["to"]; s["bad"] += pl["bad"]
            if pl.get("fault"): s["faults"] += 1

    ranked = sorted(names, key=lambda n: (-st[n]["frac1"] / max(1, st[n]["g"]), st[n]["rsum"] / max(1, st[n]["g"])))
    lines = [
        f"=== {len(names)}-BOT 4P-FFA COMPLETE PODS ({len(records)} matches) ===",
        f"{'Rk':>2} {'Contestant':<16} | {'1st(Sole)':>11} | {'WinRate':>7} | {'AvgRk':>5} | {'Pub4':>7} | {'Hid2':>7} | {'Kills(S/L)':>11} | {'TO/B/F':>7}",
        "-" * 95,
    ]
    for idx, n in enumerate(ranked, 1):
        s = st[n]
        g = max(1, s["g"])
        wr = 100.0 * s["frac1"] / g
        ar = s["rsum"] / g
        pwr = 100.0 * s["p_frac1"] / max(1, s["pg"])
        hwr = 100.0 * s["h_frac1"] / max(1, s["hg"])
        lines.append(
            f"{idx:2d} {n:<16} | {s['r1']}({s['sole1']}) | {wr:6.2f}% | {ar:5.2f} | {pwr:6.2f}% | {hwr:6.2f}% | {s['sk']}/{s['lk']} | {s['to']}/{s['bad']}/{s['faults']}"
        )
    report = "\n".join(lines)
    (out_dir / "report_ffa.txt").write_text(report, encoding="utf-8")
    (out_dir / "summary_ffa.json").write_text(
        json.dumps({"total_matches": len(records), "ranked": ranked, "stats": st}, indent=2, ensure_ascii=False),
        encoding="utf-8",
    )
    return report


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo", type=Path, required=True, help="Path to warlock-ai-arena repository root")
    ap.add_argument("--out", type=Path, default=Path("4p_ffa"), help="Output directory")
    ap.add_argument("--workers", type=int, default=4)
    ap.add_argument("--sandbox", default="none", choices=["none", "appcontainer"])
    ap.add_argument("--include-astra", action="store_true", help="Include gpt_astra for all C(12,4)=495 pods")
    ap.add_argument("--report-only", action="store_true")
    args = ap.parse_args()

    names = sorted(BASE_11 + (["gpt_astra"] if args.include_astra else []))
    args.out.mkdir(parents=True, exist_ok=True)
    tmp_dir = args.out / "_tmp"
    tmp_dir.mkdir(parents=True, exist_ok=True)
    jsonl_path = args.out / "results_ffa.jsonl"

    if args.report_only:
        done = load_existing(jsonl_path)
        print(build_report(list(done.values()), names, args.out))
        return

    arena = args.repo / "workspace" / "arena.exe"
    pods = list(itertools.combinations(names, 4))
    all_jobs = []
    for pod in pods:
        for map_name, map_rel, group, base_seed in MAP_SPECS:
            seed = deterministic_pod_seed(pod, map_name, base_seed)
            for rot in range(4):
                all_jobs.append((pod, map_name, map_rel, group, seed, rot))

    done = load_existing(jsonl_path)
    pending = [j for j in all_jobs if match_key(j[0], j[1], j[4], j[5]) not in done]
    print(f"FFA Target={len(all_jobs)} ({len(pods)} pods) | Already={len(done)} | Pending={len(pending)} | Workers={args.workers}", flush=True)

    t0 = time.time()
    completed = 0
    errors = 0
    with jsonl_path.open("a", encoding="utf-8") as fout:
        with ThreadPoolExecutor(max_workers=args.workers) as ex:
            for start in range(0, len(pending), 120):
                batch = pending[start:start + 120]
                futs = [ex.submit(run_one_ffa, arena, args.repo, tmp_dir, *j, start + idx, args.sandbox) for idx, j in enumerate(batch)]
                for fut in as_completed(futs):
                    rec, err = fut.result()
                    if err:
                        errors += 1
                        print("[ERR]", err, flush=True)
                    else:
                        k = match_key(rec["pod"], rec["map"], rec["seed"], rec["rot"])
                        done[k] = rec
                        fout.write(json.dumps(rec, ensure_ascii=False) + "\n")
                        completed += 1
                fout.flush()
                dt = max(0.001, time.time() - t0)
                print(f"[{100.0*(len(done))/len(all_jobs):5.1f}%] {len(done)}/{len(all_jobs)} | {completed/dt:.2f} m/s | err={errors}", flush=True)

    print(build_report(list(done.values()), names, args.out))


if __name__ == "__main__":
    main()
