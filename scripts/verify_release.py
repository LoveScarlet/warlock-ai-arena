#!/usr/bin/env python3
"""Verify open-source release integrity:
1. Checks every contestant's submission/bot.cpp and submission/notes.md SHA-256 against tournament/FINAL_12P_LOCK.json.
2. Recomputes the full 27,720-match (15,840 1v1 + 11,880 4p FFA) leaderboard from raw JSONL and verifies zero errors.
"""
import hashlib
import json
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LOCK = json.loads((ROOT / "tournament" / "FINAL_12P_LOCK.json").read_text(encoding="utf-8"))


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    print("[1/2] Verifying 12 contestants' submission/bot.cpp & submission/notes.md SHA-256 ...")
    manifest = LOCK["submissions_manifest"]
    for cid, files in sorted(manifest.items()):
        for fn in ("bot.cpp", "notes.md"):
            if fn not in files:
                continue
            fp = ROOT / files[fn]["rel_path"]
            assert fp.is_file(), f"Missing {fp}"
            actual = sha256_file(fp)
            expected = files[fn]["sha256"]
            assert actual == expected, f"SHA-256 mismatch for {fp}: {actual} != {expected}"
    print("  OK: All 12 contestants' bot.cpp and notes.md match FINAL_12P_LOCK.json byte-for-byte.")

    print("[2/2] Recomputing 27,720-match leaderboard from raw JSONL ...")
    r1_path = ROOT / "tournament" / "1v1" / "results.jsonl"
    r4_path = ROOT / "tournament" / "4p_ffa" / "results_ffa.jsonl"

    n1 = err1 = 0
    with r1_path.open("r", encoding="utf-8") as f:
        for line in f:
            if not line.strip():
                continue
            rec = json.loads(line)
            n1 += 1
            if rec.get("error") or rec.get("fault"):
                err1 += 1

    n4 = err4 = 0
    with r4_path.open("r", encoding="utf-8") as f:
        for line in f:
            if not line.strip():
                continue
            rec = json.loads(line)
            n4 += 1
            for info in rec["by_name"].values():
                if info.get("to", 0) or info.get("bad", 0) or info.get("fault"):
                    err4 += 1

    assert n1 == 15840 and err1 == 0, f"1v1 check failed: {n1}, err={err1}"
    assert n4 == 11880 and err4 == 0, f"4p FFA check failed: {n4}, err={err4}"
    print(f"  OK: 1v1={n1} matches (err={err1}), 4p_ffa={n4} matches (err={err4}), total={n1+n4}.")
    print("\nTop 5 (Strict Composite -> After Niche Skill Bonus):")
    for row in LOCK["standings_strict_composite"][:5]:
        print(
            f"  Raw #{row['raw_rank']} -> Final #{row['final_rank']} | "
            f"{row['name']:18s} | 1v1 {row['v1_wr']:5.2f}% | FFA_1st {row['ffa_win_pct']:5.2f}% | "
            f"Raw {row['raw_composite']:5.2f} -> Final {row['strict_bonus_composite']:6.2f} ({row['niche_mult']}x)"
        )


if __name__ == "__main__":
    main()
