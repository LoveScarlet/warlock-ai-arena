import sys,json,collections,math
from pathlib import Path
d=Path('work/runs')/sys.argv[1]; name=sys.argv[2] if len(sys.argv)>2 else None
counts=collections.defaultdict(list); shots=collections.Counter()
for file in d.glob('*.txt'):
 if name and name not in file.name:continue
 frames={}; headers={}; fire={}
 m,sz,i,seat,op=file.stem.rsplit('-',4)
 seat=int(seat)
 for line in file.open(encoding='utf8'):
  v=json.loads(line);t=v.get('tick',0)
  if v['type']=='FRAME': frames[t]=v
  if v['type']=='CAST_START': shots[('us' if v['actor']==seat else 'op',v['skill'])]+=1
  if v['type']=='CAST_FIRE': fire[v['id']]=v
  if v['type']!='HIT':continue
  a=v['actor'];target=v['target']
  if a!=seat and target!=seat: continue
  s=v['skill'];f=frames[max(0,t-1)]; player=f['players'][target]
  if v['id'] in fire:ft=fire[v['id']]['tick']
  else:ft=t
  sp=frames[min(ft,max(frames))]['players']
  dist=math.dist(sp[a]['pos'],sp[target]['pos'])
  edge=f['radius']-math.hypot(*player['pos']);slow=player['slow_end']>t
  counts['us' if a==seat else 'op',s].append((v['value'],dist,edge,slow,t-ft))
  if name:print(file.stem, t,a,'->',target,'skill',s,'damage',round(v['value'],1),'distance',round(dist,1),'edge',round(edge,1),'slow',slow,'flight',t-ft)
for k,vs in sorted(counts.items()):
 n=len(vs)
 print(k,'casts',shots[k],'hits',n,'damage',round(sum(v[0] for v in vs)),'start distance',round(sum(v[1] for v in vs)/n,1),'avgedge',round(sum(v[2] for v in vs)/n,1),'slowed',round(sum(v[3] for v in vs)/n,2),'flight',round(sum(v[4] for v in vs)/n,1))
