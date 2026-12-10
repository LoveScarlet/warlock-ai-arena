from pathlib import Path
import json,collections,sys,statistics,datetime
w=Path('work')
def stats(label):
 c=collections.defaultdict(lambda:[0,0,0]);bad=collections.Counter(); peak=0
 for f in (w/'runs'/label).glob('*.json'):
  try:d=json.loads(f.read_text())
  except (ValueError,OSError):continue
  s=int(f.stem.rsplit('-',2)[1]);n=len(d['players']);me=d['players'][s]
  dirty=False
  for pp in d['players']:
   if pp['fault'] or pp['timeouts'] or pp['bad_lines']:
    bad[(pp['name'],pp['fault'],pp['timeouts'],pp['bad_lines'])]+=1;dirty=True
  if dirty:continue
  assert d['builds'][s]==[0,8,17,2]
  peak=max(peak,me['max_step_cpu_ms'])
  win=me['rank']==1;tie=win and sum(p['rank']==1 for p in d['players'])>1
  key=(d['map'],'four' if n==4 else d['players'][1-s]['name'])
  v=c[key];v[0]+=win and not tie;v[1]+=tie;v[2]+=1
 return c,bad,peak
for s in sys.argv[1:]:
 c,b,p=stats(s);print(s,'unique first, shared first, total',dict(c),'faults',dict(b),'peak',p,flush=True)
