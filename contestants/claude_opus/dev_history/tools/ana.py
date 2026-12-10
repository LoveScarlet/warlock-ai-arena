"""Run one match keeping the replay, then print a compact event digest."""
import json
import subprocess
import sys
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ALIASES = {"fm": ROOT / "bots" / "sparring_frost_magma.exe", "sb": ROOT / "bots" / "sparring_shield_barrage.exe"}
SK = ["fireball", "frostbolt", "fire_mine", "drain", "shockwave", "rush", "lightning", "magma_orb", "meteor",
      "gravity", "swap", "shield", "teleport", "fire_barrage", "hook", "boomerang", "wind_step", "arcane_lance"]


def main():
    mode, mapname, seed = sys.argv[1], sys.argv[2], sys.argv[3]
    bots = [str(ALIASES.get(b, ROOT / b)) for b in sys.argv[4:]]
    out = ROOT / "build" / "ana"
    out.mkdir(parents=True, exist_ok=True)
    rep = out / "rep.txt"
    st = out / "st.json"
    cmd = [str(ROOT / "arena.exe"), "--mode", mode, "--map", str(ROOT / "maps" / f"{mapname}.txt"), "--seed", seed,
           "--sandbox", "none", "--replay", str(rep), "--stats", str(st), "--"] + bots
    subprocess.run(cmd, capture_output=True)
    lines = []
    cnt = Counter()
    hits = Counter()
    dmg = Counter()
    frames = {}
    with rep.open(encoding="utf-8") as f:
        header = json.loads(next(f))
        lines.append(json.dumps(header)[:1500])
        for line in f:
            r = json.loads(line)
            t = r["type"]
            if t == "FRAME":
                if r["tick"] % 20 == 0:
                    frames[r["tick"]] = r
                continue
            a = r.get("actor")
            sk = r.get("skill")
            skn = SK[sk] if isinstance(sk, int) and 0 <= sk < len(SK) else sk
            cnt[(a, t, skn)] += 1
            if t == "HIT":
                hits[(a, r.get("target"), skn)] += 1
                dmg[(a, r.get("target"))] += r.get("value", 0)
            if t in ("HIT", "KILL_LAVA", "KILL_SPELL", "END", "TELEPORT", "PICKUP", "REFLECT", "INTERRUPT"):
                lines.append(f"{r['tick']:5d} {t:10s} a={a} tg={r.get('target')} sk={skn} v={r.get('value', 0):.1f} "
                             f"pos=({r['pos'][0]:.1f},{r['pos'][1]:.1f}) {r.get('detail', '')}" if 'pos' in r else
                             f"{r['tick']:5d} {t} {json.dumps(r)[:200]}")
    lines.append("--- counts")
    for k, v in sorted(cnt.items(), key=lambda kv: str(kv[0])):
        lines.append(f"{k}: {v}")
    lines.append("--- hits")
    for k, v in sorted(hits.items(), key=lambda kv: str(kv[0])):
        lines.append(f"{k}: {v}")
    lines.append("--- dmg " + str(dict(dmg)))
    lines.append("--- frames")
    for tk in sorted(frames):
        fr = frames[tk]
        ps = " | ".join(f"s{p['seat']} hp{p['hp']:.0f} ({p['pos'][0]:.1f},{p['pos'][1]:.1f})" for p in fr["players"])
        lines.append(f"{tk:5d} R={fr.get('radius', 0):.1f} {ps}")
    (ROOT / "_ana.txt").write_text("\n".join(lines))


if __name__ == "__main__":
    main()
