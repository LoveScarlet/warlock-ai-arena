from pathlib import Path
import sys,json,collections,hashlib,re
from statistics import mean
p=Path('work')
def digest(file):
 return hashlib.sha256(file.read_bytes()).hexdigest()
def analyze(label, name, sealed=False):
 out=p/'runs'/label
 gpu=collections.defaultdict(lambda:[0,0,0,0,0.,0.])
 counts=collections.Counter()
 max_cpu=0
 for f in out.glob('*.json'):
  raw=json.loads(f.read_text(encoding='utf8'));s=int(f.stem.rsplit('-',2)[1])
  players=raw['players'];me=players[s];n=len(players)
  if me['name']!=name:raise ValueError((f.name,me['name'],name))
  if raw['builds'][s]!=[0,8,17,2]:raise ValueError((f,raw['builds'][s]))
  if sealed:assert raw['sandbox']
  win=me['rank']==1;tie=win and sum(it['rank']==1 for it in players)>1
  category=players[1-s]['name'] if n==2 else 'four'
  item=gpu[(raw['map'],category)]
  item[0]+=win and not tie;item[1]+=tie;item[2]+=1;item[3]+=me['rank']
  item[4]+=me['lava_damage'];item[5]+=me['damage']
  counts['self_timeout']+=me['timeouts'];counts['self_invalid']+=me['bad_lines'];counts['self_fault']+=bool(me['fault'])
  counts['other_faults']+=sum(it['timeouts']+it['bad_lines']+bool(it['fault']) for it in players if it!=me)
  counts['games']+=1;max_cpu=max(max_cpu,me['max_step_cpu_ms'])
  if sealed:
   assert 48251<=raw['seed']<=48256 and raw['map'] in ['caldera','pillars','twin_bridge','glacier']
   counts[raw['map'],category,s]+=1
 for k,r in sorted(gpu.items()):
  print(k, f'{r[0]}/{r[2]} sole first, {r[1]} shared; average rank {r[3]/r[2]:.2f}, lava {r[4]/r[2]:.1f}')
 print('totals', {k:v for k,v in counts.items() if isinstance(k,str)},'worst single step ms',round(max_cpu,3))
 if sealed:
  assert counts['games']==192
  assert all(v==6 for k,v in counts.items() if isinstance(k,tuple))
 return gpu
if __name__=='__main__':
 label,name=sys.argv[1:3]
 analyze(label,name,'--sealed' in sys.argv)
 cpp=p/(name+'.cpp');exe=p/(name+'.exe')
 if cpp.exists():
  code=cpp.read_text(encoding='utf8')
  assert re.search(r'choose_build\(const GameInfo&\)\s*\{\s*return\s*\{METEOR,ARCANE_LANCE,FIRE_MINE\};\s*\}',code)
  assert not re.findall(r'#include\s*"',code)
  assert not re.search(r'#include\s*<(fstream|filesystem|windows.h|winsock2.h|chrono|random)>',code)
  assert exe.read_bytes()[:2]==b'MZ'
  print('standalone, fixed shop ids 8+17+2; SHA256 source',digest(cpp),'binary',digest(exe))
