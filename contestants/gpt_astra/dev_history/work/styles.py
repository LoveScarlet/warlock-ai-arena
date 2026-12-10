import sys
from pathlib import Path
b=Path('work')
for v in ['v7','v8']:
 d=(b/(v+'.inc')).read_text()
 for label,vals in [('c',(.78,1.23,.77,.72,1.5,1.8,1.55)),('b',(1.7,.83,1.2,1.5,1.5,1.5,.85))]:
  text=d.replace('    Style style;','    Style style{'+','.join(map(str,vals))+'};')
  (b/(v+label+'.inc')).write_text(text)
