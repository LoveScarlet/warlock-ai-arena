from pathlib import Path
from collections import defaultdict
import sys,statistics
x=defaultdict(lambda:[[],[]])
for s in Path('work/mixed-results.txt').read_text().splitlines():
 if ' | ' not in s:continue
 game,r=s.split(' | ')
 m,seed,*seats=game.split()
 if len(sys.argv)>1 and sys.argv[1]=='public' and 'maps/' not in m:continue
 who=next(i for i in seats if i.startswith('x'))
 rank=int(r.split()[seats.index(who)])
 x[who][len(seats)//2-1].append(rank)
for who,(d,f) in sorted(x.items(),key=lambda item:-sum((g.count(1)+1)/(len(g)+3) for g in item[1])):
 print(who,f'{d.count(1)}/{len(d)}',f'{f.count(1)}/{len(f)}',round(statistics.mean(f),2) if f else '')
