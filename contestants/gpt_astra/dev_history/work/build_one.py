import os,sys,subprocess
from pathlib import Path
root=Path.cwd()
area=root/'work'
mode=sys.argv[1]
skills=sys.argv[2] if len(sys.argv)>2 else 'GRAVITY,METEOR,WIND_STEP'
src=(area/os.environ.get('ARENA_TEMPLATE','bot.inc')).read_text(encoding='utf-8').replace('return {GRAVITY,METEOR,WIND_STEP};','return {'+skills+'};').replace('Vec go=-1.0==0?Vec{}:normalized(home-pos);','Vec go=normalized(home-pos);')
header=(root/'warlock.hpp').read_text(encoding='utf8').split('// The authority')[0]
physics=(root/'warlock.hpp').read_text(encoding='utf8').split('namespace physics {',1)[1].split('} // namespace physics',1)[0]
header += 'namespace physics {'+physics+'}\n} // namespace warlock\n#endif\n'
src=header+'\n'+src+'\nWARLOCK_MAIN(tactics::Bot)\n'
target=root/'submission'/'bot' if mode=='submit' else area/mode
target.with_suffix('.cpp').write_text(src,encoding='utf8')
env=dict(os.environ,TMP=str(area/'tmp'),TEMP=str(area/'tmp'),PYTHONDONTWRITEBYTECODE='1')
subprocess.run([sys.executable,'build.py',str(target.with_suffix('.cpp')),'-o',str(target.with_suffix('.exe'))],check=True,env=env)

