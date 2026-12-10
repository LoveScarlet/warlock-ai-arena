import sys,json,math
from pathlib import Path
path=Path(sys.argv[1]);seat=int(path.stem.rsplit('-',4)[3]);hist=[];cur=None
for l in path.open():
 v=json.loads(l);k=v['type'];t=v.get('tick',0)
 if k=='FRAME':
  cur=v
  if t%60==0:
   print(t,round(v['radius'],1),' | '.join('%s %s hp%s'%(p['seat'],tuple(round(x,1) for x in p['pos']),round(p['hp'])) for p in v['players'] if p['alive']))
 elif k in ('HIT','PICKUP','KILL_LAVA','KILL_SPELL') and (v['target']==seat or v['actor']==seat):
  print(' ',t,k,v['actor'],'->',v['target'],'skill',v['skill'],'val',round(v['value'],1))
