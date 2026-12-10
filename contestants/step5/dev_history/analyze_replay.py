import json
import sys
from pathlib import Path

path = Path(sys.argv[1])
seats = {int(x) for x in sys.argv[2].split(",")} if len(sys.argv) > 2 else {0, 3}
for line in path.read_text(encoding="utf-8").splitlines()[1:]:
    r = json.loads(line)
    if r.get("type") in {"HIT", "KILL_SPELL", "KILL_LAVA", "INTERRUPT", "CAST_START", "CAST_FIRE", "TELEPORT", "PICKUP"}:
        if r.get("actor") in seats or r.get("target") in seats:
            print(json.dumps(r, ensure_ascii=False))
