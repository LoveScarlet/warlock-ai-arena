import json, subprocess, sys, os
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
W = Path(__file__).resolve().parent
A = W / "arena.exe"
B = Path(sys.argv[1]) if len(sys.argv) > 1 else W / "build" / "final1.exe"
S1 = W / "bots" / "sparring_frost_magma.exe"
S2 = W / "bots" / "sparring_shield_barrage.exe"
MAPS = ["caldera", "glacier", "pillars", "twin_bridge"]
mode = sys.argv[2] if len(sys.argv) > 2 else "ffa"
seeds = range(int(sys.argv[3]), int(sys.argv[3]) + 4) if len(sys.argv) > 3 else range(1, 5)

def one(a):
    bots, mp, seed, m, seat, tag = a
    st = W / "build" / "t" / f"z{tag}.json"
    rp = W / "build" / "t" / f"z{tag}.txt"
    subprocess.run([str(A), "--mode", str(m), "--map", str(W / "maps" / f"{mp}.txt"), "--seed", str(seed),
                    "--sandbox", "none", "--replay", str(rp), "--stats", str(st), "--"] + [str(b) for b in bots],
                   capture_output=True, text=True)
    try:
        d = json.loads(st.read_text(encoding="utf-8"))
        st.unlink(missing_ok=True); rp.unlink(missing_ok=True)
    except Exception:
        return None
    q = d["players"][seat]
    return mp, q["rank"] == 1, q["hp"], q["lava_damage"], q["damage"]

jobs = []
for mp in MAPS:
    for s in seeds:
        for seat in (0, 1, 2, 3):
            if mode == "ffa":
                b = [S1, S2, S1]
                b.insert(seat, B)
                jobs.append((b, mp, s, 1, seat, f"{mp}{s}{seat}f"))
            else:
                b = [B, S1] if seat % 2 == 0 else [S1, B]
                jobs.append((b, mp, s, 0, 0 if seat % 2 == 0 else 1, f"{mp}{s}{seat}d"))
w = [0, 0, 0.0, 0.0, 0.0]
per = {}
with ThreadPoolExecutor(max_workers=7) as ex:
    for r in ex.map(one, jobs):
        if r is None: continue
        w[0] += 1; w[1] += 1 if r[1] else 0; w[2] += r[2]; w[3] += r[3]; w[4] += r[4]
        per.setdefault(r[0], [0, 0]); per[r[0]][1] += 1; per[r[0]][0] += 1 if r[1] else 0
print(f"{mode}: {w[1]}/{w[0]} = {100.0*w[1]/max(1,w[0]):.1f}%  hp={w[2]/max(1,w[0]):.1f} lava={w[3]/max(1,w[0]):.1f} dmg={w[4]/max(1,w[0]):.1f}")
print("  " + " ".join(f"{k}:{v[0]}/{v[1]}" for k, v in per.items()))
