"""Run one match and dump a replay summary.  usage: one.py mode map seed out.txt exe1 exe2 [...]"""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
mode, map_name, seed, out = sys.argv[1:5]
exes = [str(Path(p).resolve()) for p in sys.argv[5:]]
replay = ROOT / "work" / "last_replay.txt"
stats = ROOT / "work" / "last_stats.json"
cmd = [str(ROOT / "arena.exe"), "--mode", mode, "--map", str(ROOT / "maps" / f"{map_name}.txt"),
       "--seed", seed, "--sandbox", "appcontainer", "--replay", str(replay), "--stats", str(stats), "--", *exes]
subprocess.run(cmd, check=False, capture_output=True)
subprocess.run([sys.executable, str(ROOT / "work" / "rp.py"), str(replay), out, "20"], check=False)
