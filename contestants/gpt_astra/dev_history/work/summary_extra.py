from pathlib import Path
from collections import defaultdict
import json,sys,statistics as st
for name in sys.argv[1:]:
 d=Path('work/runs')/name
 c=defaultdict(list)
 for line in (d/'summary.jsonl').read_text().splitlines():
  v=json.loads(line)
  if 'map'in v:c[v['map'],v['n']].append(v)
 for (m,n),r in sorted(c.items()):
  print(name,m,n,sum(v['rank']==1 for v in r),len(r),'rank',round(st.mean(v['rank'] for v in r),2),'lava',round(st.mean(v['lava'] for v in r)))
