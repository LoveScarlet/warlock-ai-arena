from pathlib import Path
import subprocess,json,shutil,collections
w=Path('work');raw=w/'runs'/'sealed15';out=w/'runs'/'verified';out.mkdir(exist_ok=True)
maps=['caldera','glacier','pillars','twin_bridge']
roster=['bots/sparring_frost_magma.exe','bots/sparring_shield_barrage.exe']
expected=[0,8,17,2]
issues=collections.Counter()
def verify(path,seat,roster):
 try:d=json.loads(path.read_text(encoding='utf8'))
 except (OSError,ValueError):return False
 return d['sandbox'] and d['builds'][seat]==expected and len(d['players'])==len(roster) and all(not(p['timeouts'] or p['bad_lines'] or p['fault']) for p in d['players'])
for seed in range(48251,48257):
 for mi,m in enumerate(maps):
  for n in [2,4]:
   for op in range(2 if n==2 else 1):
    for seat in range(n):
     lineup=[roster[op]] if n==2 else [roster[(seed+mi+k)%2] for k in range(3)]
     lineup.insert(seat,'submission/bot.exe')
     label=f'{m}-{n}-{seed}-{seat}-{op}'
     orig=raw/(label+'.json');target=out/(label+'.json')
     if seed>48252 and not orig.exists():continue
     if verify(orig,seat,lineup):shutil.copyfile(orig,target);continue
     if orig.exists():
      data=json.loads(orig.read_text())
      for pp in data['players']:
       if pp['fault'] or pp['bad_lines'] or pp['timeouts']:
        issues[('self' if pp['seat']==seat else 'opponent',pp['fault'],pp['timeouts'],pp['bad_lines'])]+=1
     else:issues[('missing','',0,0)]+=1
     if verify(target,seat,lineup):continue
     for attempt in range(3):
      replay=out/(label+'.txt')
      cp=subprocess.run(['arena.exe','--mode',str(int(n==4)),'--map',str(Path('maps')/(m+'.txt')),'--seed',str(seed),'--sandbox','appcontainer','--stats',str(target),'--replay',str(replay),'--',*lineup],capture_output=True)
      replay.unlink(missing_ok=True)
      if cp.returncode==0 and verify(target,seat,lineup):break
     else:print('unresolved',label,flush=True)
print('Initial anomalies',dict(issues),flush=True)
(out/'initial-anomalies.txt').write_text(str(dict(issues)))
