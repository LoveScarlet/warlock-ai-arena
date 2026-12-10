import json,sys,collections,statistics
from pathlib import Path
root=Path('work/runs')
dirs=[root/s for s in sys.argv[1:]] if len(sys.argv)>1 else sorted(root.iterdir())
for directory in dirs:
 if not (directory/'summary.jsonl').exists(): continue
 rows=[json.loads(s) for s in (directory/'summary.jsonl').read_text().splitlines() if s]
 print(directory.name,end=' ')
 for size in [2,4]:
  sub=[r for r in rows if r.get('n')==size]
  print(f'{size}p '+('/'.join(map(str,[sum(r['rank']==1 for r in sub),len(sub)]))), end='  ')
  for m in ['caldera','glacier','pillars','twin_bridge']:
   s=[r for r in sub if r['map']==m]
   print(f"{sum(r['rank']==1 for r in s)}/{len(s)}",end=' ')
 print(' faults',sum(r.get('bad',1) for r in rows))
