"""Measure how predictable a seat's movement is under damped linear extrapolation."""
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def main():
    rep = ROOT / "build" / "ana" / "rep.txt"
    seat = int(sys.argv[1])
    frames = []
    with rep.open(encoding="utf-8") as f:
        next(f)
        for line in f:
            r = json.loads(line)
            if r["type"] == "FRAME":
                frames.append(r)
    keys = list(frames[0]["players"][0].keys())
    out = [f"keys={keys}"]
    pos = [(fr["players"][seat]["pos"][0], fr["players"][seat]["pos"][1]) for fr in frames]
    vel = [(fr["players"][seat].get("velocity", [0, 0])[0], fr["players"][seat].get("velocity", [0, 0])[1]) for fr in frames]
    kb = [(fr["players"][seat].get("knockback", [0, 0])[0], fr["players"][seat].get("knockback", [0, 0])[1]) for fr in frames]
    for n in (7, 10, 13, 17, 27):
        row = []
        for d in (0.0, 0.5, 0.8, 0.9, 0.94, 0.97, 1.0):
            hits = tot = 0
            err = 0.0
            for t in range(len(frames) - n):
                px, py = pos[t]
                vx, vy = vel[t][0] - kb[t][0], vel[t][1] - kb[t][1]
                kx, ky = kb[t]
                w = 1.0
                for k in range(n):
                    px += (vx * w + kx) * 0.05
                    py += (vy * w + ky) * 0.05
                    kx *= 0.88
                    ky *= 0.88
                    w *= d
                ex = pos[t + n][0] - px
                ey = pos[t + n][1] - py
                e = (ex * ex + ey * ey) ** 0.5
                err += e
                tot += 1
                if e < 0.8:
                    hits += 1
            row.append(f"d={d}: hit{hits / max(1, tot):.2f} err{err / max(1, tot):.2f}")
        out.append(f"n={n}: " + " | ".join(row))
    (ROOT / "_pred.txt").write_text("\n".join(out))


if __name__ == "__main__":
    main()
