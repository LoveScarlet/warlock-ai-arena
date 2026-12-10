import subprocess,hashlib,concurrent.futures,sys,json
from pathlib import Path
p=Path('work');out=p/'parity';out.mkdir(exist_ok=True)
def compare(v):
 maps=['caldera','glacier','pillars','twin_bridge']
 records=[]
 for i,m in enumerate(maps):
  n=2 if i%2==0 else 4
  ops=['bots/sparring_shield_barrage.exe','work/v7b_tide.exe','bots/sparring_frost_magma.exe'][:n-1]
  seat=(i+1)%n
  hashes=[]
  for tag in ['v'+v+'_trap','clean'+v]:
   players=ops.copy();players.insert(seat,str(p/(tag+'.exe')))
   stats=out/(tag+m+'.json');rep=out/(tag+m+'.txt')
   cmd=['arena.exe','--mode',str(int(n>2)),'--map',str(Path('maps')/(m+'.txt')),'--seed','81927','--sandbox','none','--replay',str(rep),'--stats',str(stats),'--',*players]
   subprocess.run(cmd,capture_output=True,check=True)
   h=hashlib.sha256()
   with rep.open('rb') as f: next(f);h.update(f.read())
   hashes.append(h.hexdigest());rep.unlink()
   data=json.loads(stats.read_text())
   assert data['builds'][seat]==[0,8,17,2]
  records.append((v,m,hashes[0]==hashes[1]))
 return records
with concurrent.futures.ThreadPoolExecutor(2) as pool:
 for result in pool.map(compare,sys.argv[1:]):print(result,flush=True)
