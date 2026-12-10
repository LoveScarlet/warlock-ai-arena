from pathlib import Path
import os,subprocess,sys,re,hashlib
root=Path.cwd();sys.path.insert(0,str(root))
from build import find_compiler
w=root/'work';compiler=find_compiler()
env=dict(os.environ,PATH=str(compiler.parent)+os.pathsep+os.environ.get('PATH',''),TEMP=str(w/'tmp'),TMP=str(w/'tmp'))
r=subprocess.run([compiler,'-std=c++17','-Wall','-Wextra','-Werror','-pedantic-errors','-fsyntax-only',root/'submission'/'bot.cpp'],cwd=w,env=env)
assert r.returncode==0
names=sorted(f.name for f in (root/'submission').iterdir());assert names==['bot.cpp','bot.exe','notes.md']
for ext in ['cpp','exe']:
 assert (root/'submission'/('bot.'+ext)).read_bytes()==(w/('clean15.'+ext)).read_bytes()
code=(root/'submission/bot.cpp').read_text(encoding='utf8')
print('Verified C++17 standalone syntax, warnings-as-errors, file set and staged-byte equality.')
print(re.search(r'Build choose_build\(.*?\}',code).group())
