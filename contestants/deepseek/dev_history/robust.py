import json, subprocess, sys
from pathlib import Path
W = Path(__file__).resolve().parent
A = W / "arena.exe"
B = W / "submission" / "bot.exe"
S1 = W / "bots" / "sparring_frost_magma.exe"
S2 = W / "bots" / "sparring_shield_barrage.exe"
cases = []
for mp in ["caldera", "glacier", "pillars", "twin_bridge"]:
    cases.append((1, mp, 7, [B, S1, S2, B, S1, B, S2, B]))   # 8 players
    cases.append((2, mp, 3, [B, S1, B, S2]))                 # team mode 2
    cases.append((1, mp, 11, [B, S1, S2, B]))                # 4 ffa
bad = 0
for mode, mp, seed, bots in cases:
    st = W / "build" / "rb.json"
    rp = W / "build" / "rb.txt"
    cmd = [str(A), "--mode", str(mode), "--map", str(W / "maps" / f"{mp}.txt"), "--seed", str(seed),
           "--sandbox", "appcontainer", "--replay", str(rp), "--stats", str(st), "--"] + [str(b) for b in bots]
    p = subprocess.run(cmd, capture_output=True, text=True)
    try:
        d = json.loads(st.read_text(encoding="utf-8"))
    except Exception:
        print("FAIL", mode, mp, p.returncode, p.stdout[-300:], p.stderr[-300:])
        bad += 1
        continue
    me = [q for q in d["players"] if q["name"] == "bot"]
    info = " ".join(f"r{q['rank']}/ms{q['max_step_cpu_ms']:.2f}/to{q['timeouts']}/bad{q['bad_lines']}/f{bool(q['fault'])}" for q in me)
    print(f"mode{mode} {mp:12s} ticks={d['ticks']:5d} {info}")
print("bad:", bad)
