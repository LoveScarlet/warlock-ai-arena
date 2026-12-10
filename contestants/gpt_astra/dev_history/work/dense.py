from pathlib import Path
import math
p=Path('work/terrains/dense.txt')
ls=['WARLOCK_MAP 1','name dense','bounds 38','ice_from .45','island 0 0 11']
for j in range(15):
 a=j*2.4;r=7+j%4;ls.append(f'island {r*math.cos(a):.4f} {r*math.sin(a):.4f} 3.1')
for j in range(64):
 a=j*2.399963;r=2.2+math.sqrt(j)*1.75;ls.append(f'wall {r*math.cos(a):.4f} {r*math.sin(a):.4f} .54')
for j in range(32):
 a=j*2.399963+.56;r=1.2+math.sqrt(j)*2.;ls.append(f'ice {r*math.cos(a):.4f} {r*math.sin(a):.4f} .95')
p.write_text('\n'.join(ls)+'\n')
