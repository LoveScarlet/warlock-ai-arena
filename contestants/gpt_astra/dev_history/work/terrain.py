from pathlib import Path
import math,random
p=Path('work/terrains');p.mkdir(exist_ok=True)
def make(name,lines):
 (p/(name+'.txt')).write_text('WARLOCK_MAP 1\nname '+name+'\nbounds 36\n'+'\n'.join(lines)+'\n',encoding='ascii')
make('offset', ['island 2.2 -1.0 6.2','island -6 1 4.9','island 6.5 4.8 4.2','island -1 7.2 4.5',
 'island -3 -6.2 4.7','wall 1.3 0.4 1.5','wall -2 1.1 .83','wall 5.5 -3.7 1.1','wall -4.2 -3.2 .95','ice 2.8 -2 3.0'])
make('fault', ['island -7.3 1.2 4.8','island 6.9 -.8 4.5','island 1.1 7.7 3.5','bridge 3.6 .95 520',
 'wall -6.2 2.6 1.1','wall 6.1 -1.0 .85','wall -3.9 .8 .62','ice -5.4 -.4 2','ice 5.9 1.5 2.2'])
rng=random.Random(23)
ls=['ice_from .38','wall 0 0 1.4']
for j in range(18):
 a=j*2.39996+.3;r=3.6+(j%4)*1.85
 ls.append('wall %.3f %.3f %.3f'%(r*math.cos(a),r*math.sin(a),rng.uniform(.54,1.08)))
make('spiral',ls)
make('shelf',['ice_from .32','ice -2 0 4','island -2.3 -.8 8.2','island 5.2 1.5 6.5','island -.4 7.3 4.8','wall -.2 2.2 1.3','wall -.2 -.4 1.05','wall -.2 -3 1.0'])
