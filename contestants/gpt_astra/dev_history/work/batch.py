import argparse,subprocess,json,itertools,time,concurrent.futures,os,random
from pathlib import Path
p=argparse.ArgumentParser()
p.add_argument('label');p.add_argument('bot');p.add_argument('start',type=int);p.add_argument('n',type=int)
p.add_argument('--workers',type=int,default=2);p.add_argument('--ffa',action='store_true');p.add_argument('--duel',action='store_true');p.add_argument('--full',action='store_true')
p.add_argument('--map-dir',default='maps');p.add_argument('--vs',nargs='+');p.add_argument('--sandbox',default='none');p.add_argument('--maps',nargs='+',default=['caldera','glacier','pillars','twin_bridge']);p.add_argument('--keep',action='store_true')
args=p.parse_args()
directory=Path('work/runs')/args.label
directory.mkdir(parents=True,exist_ok=True)
roster=args.vs or ['bots/sparring_frost_magma.exe','bots/sparring_shield_barrage.exe']
tasks=[]
for i in range(args.start,args.start+args.n):
 for mi,m in enumerate(args.maps):
  if args.duel or not args.ffa:
   for oi,other in enumerate(roster):
    for seat in (range(2) if args.full else [(i+oi+mi)%2]):
     seats=[other]*2; seats[seat]=args.bot
     tasks.append((m,i,seat,seats,oi))
  if args.ffa or not args.duel:
   for seat in (range(4) if args.full else [(i+mi)%4]):
    seats=[roster[(i+mi+k)%len(roster)] for k in range(3)]
    seats.insert(seat,args.bot);tasks.append((m,i,seat,seats,0))
def match(task):
 m,i,seat,seats,oi=task
 name=f'{m}-{len(seats)}-{i}-{seat}-{oi}'
 out=directory/(name+'.json');rep=directory/(name+'.txt')
 if not out.exists():
  cmd=['arena.exe','--mode',str(int(len(seats)>2)),'--map',str(Path(args.map_dir)/(m+'.txt')),'--seed',str(i),'--sandbox',args.sandbox,'--stats',str(out),'--replay',str(rep),'--',*seats]
  r=subprocess.run(cmd,capture_output=True)
  if r.returncode:
   return {'error':r.stderr.decode(errors='replace')[-1024:]+r.stdout.decode(errors='replace')[-512:],'name':name}
 stats=json.loads(out.read_text(encoding='utf8'))
 me=stats['players'][seat]
 if not args.keep:rep.unlink(missing_ok=True)
 return {'map':m,'n':len(seats),'seed':i,'seat':seat,'op':oi,'rank':me['rank'],'hp':round(me['hp'],1),'ticks':stats['ticks'],'lava':round(me.get('lava_damage',0),1),'bad':sum(p['timeouts']+p['bad_lines']+bool(p['fault']) for p in stats['players']),'opp':','.join(Path(s).stem for k,s in enumerate(seats) if k!=seat)}
random.Random(19271).shuffle(tasks)
with (directory/'summary.jsonl').open('w',encoding='utf8') as log, concurrent.futures.ThreadPoolExecutor(args.workers) as pool:
 for v in pool.map(match,tasks):
  log.write(json.dumps(v)+'\n');log.flush()
  if 'error' in v:print(v,flush=True)
print(f'Finished {len(tasks)} matches in {directory}',flush=True)
