import os,sys,subprocess
from pathlib import Path
modes={
'trio':'METEOR,MAGMA_ORB,LIGHTNING',
'storm':'METEOR,LIGHTNING,FROSTBOLT',
'blink':'TELEPORT,MAGMA_ORB,BOOMERANG',
'guard':'SHIELD,MAGMA_ORB,BOOMERANG',
'tide':'GRAVITY,METEOR,FROSTBOLT',
'aegis':'SHIELD,LIGHTNING,BOOMERANG',
'ember':'FIRE_MINE,MAGMA_ORB,METEOR',
'iron':'DRAIN,METEOR,MAGMA_ORB',
'quasar':'GRAVITY,MAGMA_ORB,LIGHTNING',
'warp':'TELEPORT,MAGMA_ORB,FIRE_MINE',
'volt':'METEOR,LIGHTNING,BOOMERANG',
'comet':'METEOR,MAGMA_ORB,BOOMERANG',
}
for name in sys.argv[1:]:
 subprocess.run([sys.executable,'-B','work/build_one.py',name,modes[name]],check=True)
 subprocess.run([sys.executable,'-B','work/batch.py','screen_'+name,'work/'+name+'.exe','21','3','--workers','2'],check=True)
