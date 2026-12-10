from pathlib import Path
p=Path('work')
d=(p/'v10.inc').read_text()
for name,s in [('space','.78,1.23,.77,.72,1.5,1.8,1.55'),('bait','1.22,.84,1.4,1.23,.65,1.6,1.36')]:
 (p/('v10'+name+'.inc')).write_text(d.replace('    Style style;','    Style style{'+s+'};'))
