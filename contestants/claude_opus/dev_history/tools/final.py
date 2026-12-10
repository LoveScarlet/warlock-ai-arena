"""Final build with the official build.py flags + sanity matches. Appends to _final.txt
If sweep D has finished and one of its candidates clearly beat the base config, its values are written
into the #define defaults of submission/bot.cpp before compiling (so bot.cpp and bot.exe stay identical).
"""
import re
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BASE_WINS = 160  # base config, sweep A (320 games)
CANDIDATES = {"str25": {"STRAFE_W": "2.5"}, "pref59": {"PREF_MIN": "5.0", "PREF_MAX": "9.0"}}


def maybe_adopt(log):
    sw = ROOT / "_sweep_D.txt"
    if not sw.exists() or "done" not in sw.read_text():
        log.append("sweep D not finished: keep defaults")
        return
    best, best_w = None, BASE_WINS + 16  # require ~+5% (about 1.8 sigma) to switch
    for line in sw.read_text().splitlines():
        parts = line.split()
        if not parts or parts[0] not in CANDIDATES or "total" not in parts:
            continue
        w, n = map(int, parts[parts.index("total") + 1].split("/"))
        if n == 320 and w >= best_w:
            best, best_w = parts[0], w
    if not best:
        log.append("sweep D: no clear winner, keep base defaults")
        return
    src = ROOT / "submission" / "bot.cpp"
    text = src.read_text()
    for key, val in CANDIDATES[best].items():
        text, k = re.subn(rf"(#define {key} )[0-9.]+", rf"\g<1>{val}", text, count=1)
        log.append(f"adopt {best} ({best_w}/320): {key}={val} (replaced {k})")
    src.write_text(text)


def main():
    log = [f"start {time.strftime('%H:%M:%S')}"]
    maybe_adopt(log)
    r = subprocess.run([sys.executable, str(ROOT / "build.py"), str(ROOT / "submission" / "bot.cpp"), "-o",
                        str(ROOT / "submission" / "bot.exe")], capture_output=True, text=True)
    log.append(f"build rc={r.returncode}\n{r.stdout[-2000:]}\n{r.stderr[-3000:]}")
    if r.returncode == 0:
        for args, out in ((["duel", "submission\\bot.exe", "fm", "--seeds", "1-3"], "_final_duel_fm.txt"),
                          (["duel", "submission\\bot.exe", "sb", "--seeds", "1-3"], "_final_duel_sb.txt"),
                          (["ffa", "submission\\bot.exe", "fm", "sb", "fm", "--seeds", "1-2"], "_final_ffa.txt")):
            subprocess.run([sys.executable, str(ROOT / "tools" / "run.py"), *args, "--out", out, "--tag", "fin"],
                           capture_output=True)
            txt = (ROOT / out).read_text() if (ROOT / out).exists() else "missing"
            log.append(f"== {' '.join(args)}\n" + txt.split("\n\n")[0])
    log.append(f"end {time.strftime('%H:%M:%S')}\n\n")
    prev = (ROOT / "_final.txt").read_text() if (ROOT / "_final.txt").exists() else ""
    (ROOT / "_final.txt").write_text(prev + "\n".join(log) + "\n")


if __name__ == "__main__":
    main()
