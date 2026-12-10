import argparse,concurrent.futures,json,itertools,random,subprocess,sys,collections
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('label');p.add_argument('seeds',type=int);p.add_argument('roster',nargs='+');p.add_argument('--workers',type=int,default=2);p.add_argument('--start',default=101,type=int);p.add_argument('--duel',action='store_true');p.add_argument('--ffa',action='store_true')
a=p.parse_args();out=Path('work/runs')/a.label;out.mkdir(parents=True,exist_ok=True)
tasks=[]
maps=['caldera','pillars','glacier','twin_bridge']
for j in range(a.seeds):
 for mi,m in enumerate(maps):
  seed=a.start+j
  if a.duel or not a.ffa:
   for pair in itertools.combinations(a.roster,2):
    seats=pair[::-1] if (j+mi)%2 else pair
    tasks.append((m,seed,seats))
  if a.ffa or not a.duel:
   if len(a.roster)<4:raise ValueError('Four distinct programs needed')
   # Cover every seat in every map while rotating the other participants.
   roster=list(a.roster);random.Random(810123+j//2+mi*103).shuffle(roster)
   for k in range(len(roster)) if len(roster)>4 else [0]:
    seats=[roster[(k+i)%len(roster)] for i in range(4)]
    seats=seats[(j+mi)%4:]+seats[:(j+mi)%4]
    tasks.append((m,seed,seats))
def run(t):
 m,s,roster=t
 stem=f"{m}-{s}-"+'-'.join(roster)
 f=out/(stem+'.json');r=out/(stem+'.txt')
 if not f.exists():
  args=['arena.exe','--mode',str(int(len(roster)>2)),'--map',str(Path('maps')/(m+'.txt')),'--seed',str(s),'--stats',str(f),'--replay',str(r),'--sandbox','none','--',*[str(Path('work')/(x+'.exe')) for x in roster]]
  cp=subprocess.run(args,capture_output=True)
  if cp.returncode:raise RuntimeError(cp.stderr.decode(errors='replace'))
  r.unlink(missing_ok=True)
 data=json.loads(f.read_text());return {'map':m,'seed':s,'ranks':{x:g['rank'] for x,g in zip(roster,data['players'])},'bad':sum(x['timeouts']+x['bad_lines']+bool(x['fault']) for x in data['players'])}
random.Random(123).shuffle(tasks)
with (out/'league.jsonl').open('w') as log, concurrent.futures.ThreadPoolExecutor(a.workers) as pool:
 for item in pool.map(run,tasks):log.write(json.dumps(item)+'\n');log.flush()
print('complete',len(tasks))
