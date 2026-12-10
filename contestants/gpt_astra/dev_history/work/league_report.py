from pathlib import Path
import collections,json,sys
for a in sys.argv[1:]:
 rows=[json.loads(l) for l in (Path('work/runs')/a/'league.jsonl').read_text().splitlines()]
 print(a,len(rows))
 for n in [2,4]:
  c=collections.defaultdict(list)
  for r in rows:
   if len(r['ranks'])!=n:continue
   for who,k in r['ranks'].items(): c[who].append(k)
  print(n,[(who,k.count(1),len(k),round(sum(k)/len(k),1)) for who,k in sorted(c.items(),key=lambda x:-x[1].count(1)/len(x[1]))])
