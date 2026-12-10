import time,os,random,sys,itertools,json,subprocess
from pathlib import Path
p=Path('work')
builds={'punch':(4,5,15),'quill':(17,7,15),'dart':(17,8,16),'ring':(17,4,15),'wing':(17,5,15),'rushmine':(5,4,2),'boulder':(5,7,15),'blaze':(8,5,15),'brawl':(4,5,7),'trap':(17,8,2),'cinder':(17,2,15),'ritual':(17,9,16),'tide':(9,8,1),'flash':(7,12,15),'echo':(4,8,15),'speed':(5,12,15),'push':(5,4,1),'hail':(17,1,7),'guard':(11,5,15),'bolt':(6,5,15)}
styles={'a':(1,1,1,1,1,1,1),'b':(1.70,.83,1.20,1.5,1.5,1.5,.85),'c':(.78,1.23,.77,.72,1.5,1.8,1.55)}
rows=[(k+'_'+s,*b,*v) for k,b in builds.items() for s,v in styles.items()]
(p/'lab-roster.txt').write_text('\n'.join(' '.join(map(str,row)) for row in rows)+'\n')
rng=random.Random(9457)
configs=[r[0] for r in rows]
names=['caldera','glacier','pillars','twin_bridge']
with (p/'lab-scores.txt').open('w',buffering=1) as scores:
 started=time.monotonic()
 for epoch in range(16):
  tasks=[]
  for i,m in enumerate(names):
   for n in [2,4]:
    order=configs.copy();rng.shuffle(order)
    for group in range(0,len(order),n):
     q=order[group:group+n]
     if len(q)<n:continue
     tasks.append(' '.join([m,str(121+epoch*4+i),*q]))
  rng.shuffle(tasks)
  for idx in range(0,len(tasks),12):
   result=subprocess.run([p/'lab.exe'],input='\n'.join(tasks[idx:idx+12])+'\n',text=True,capture_output=True)
   scores.write(result.stdout)
   if time.monotonic()-started>1250:sys.exit(0)
   if result.returncode:raise RuntimeError(result.stderr)
  print('completed epoch',epoch,flush=True)
