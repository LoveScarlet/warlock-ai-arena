from pathlib import Path
import subprocess,random,itertools,sys,concurrent.futures
w=Path('work')
styles={
 'base':(1,1,1,1,1,1,1),'space':(.78,1.23,.77,.72,1.5,1.8,1.55),
 'press':(1.45,.87,1.18,1.42,1.2,1.48,.8),'wide':(1.45,1.31,1.16,.72,1.2,2.2,1.42),
 'bait':(1.22,.84,1.4,1.23,.65,1.6,1.36),'tight':(.8,.78,.87,1.58,1.1,1.32,.68)
}
rivals=['punch','quill','dart','rushmine','tide','flash','guard','trap','boulder','echo','ritual','wing']
orig=(w/'lab-roster.txt').read_text().splitlines()
rows=[]
for line in orig:
 k,*vals=line.split()
 rows.append(' '.join([k,'7',*vals]))
tests=[]
for v in [8,9,10]:
 for style,s in styles.items():
  k=f'x{v}_{style}';tests.append(k);rows.append(' '.join(map(str,[k,v,8,17,2,*s])))
(w/'mixed-profiles.txt').write_text('\n'.join(rows)+'\n')
arenas=['maps/caldera','maps/glacier','maps/pillars','maps/twin_bridge','work/terrains/offset','work/terrains/spiral']
tasks=[]
for seed in range(751,759):
 for mi,map in enumerate(arenas):
  for n in [2,4]:
   r=random.Random(seed*4981+mi*24+n)
   ops=[k+'_'+r.choice('abc') for k in r.sample(rivals,n-1)]
   seat=(mi+seed)%n
   for bot in tests:
    seats=ops.copy();seats.insert(seat,bot)
    tasks.append(' '.join([map,str(seed),*seats]))
random.Random(4501).shuffle(tasks)
def run(g):
 cp=subprocess.run([w/'mixed.exe'],input='\n'.join(g)+'\n',capture_output=True,text=True,check=True)
 return cp.stdout
with (w/'mixed-results.txt').open('w',buffering=1) as log, concurrent.futures.ThreadPoolExecutor(2) as pool:
 for out in pool.map(run,[tasks[i:i+8] for i in range(0,len(tasks),8)]):log.write(out)
print('Finished',len(tasks))
