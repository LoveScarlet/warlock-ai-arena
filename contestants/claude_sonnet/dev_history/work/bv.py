"""Compile a shop-build variant, then optionally run one analysed duel.
usage: bv.py NAME SKILLS [mode map seed opponent_exe out.txt]"""
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import tools  # noqa: E402

name, skills = sys.argv[1], sys.argv[2].split(",")
exe = tools.build_variant(name, skills)
print("built", exe, flush=True)
if len(sys.argv) > 3:
    mode, map_name, seed, opp, out = sys.argv[3:8]
    subprocess.run([sys.executable, os.path.join(os.path.dirname(__file__), "one.py"), mode, map_name, seed,
                    out, str(exe), opp], check=False)
