import os,sys,subprocess
from pathlib import Path
ver=sys.argv[1];start=int(sys.argv[2]);n=int(sys.argv[3]);workers=sys.argv[4]
for arg in sys.argv[5:]:
 name,skills=arg.split(':')
 name=ver+'_'+name
 env=dict(os.environ,ARENA_TEMPLATE=ver+'.inc')
 subprocess.run([sys.executable,'-B','work/build_one.py',name,skills],check=True,env=env)
 subprocess.run([sys.executable,'-B','work/batch.py','screen_'+name,'work/'+name+'.exe',str(start),str(n),'--workers',workers],check=True)
