from pathlib import Path
import sys,collections,statistics
rows=[l.split(' | ') for l in Path('work/lab-scores.txt').read_text().splitlines() if ' | ' in l]
print('games',len(rows))
for key in ['build','style','individual']:
 acc=collections.defaultdict(lambda:[[],[]])
 for line,s in rows:
  roster=line.split()[2:];ranks=map(int,s.split())
  for who,rank in zip(roster,ranks):
   label=who.split('_')[0] if key=='build' else who[-1] if key=='style' else who
   acc[label][len(roster)//2-1].append(rank)
 results=[]
 for name,(duel,ffa) in acc.items():
  # Shrink tiny groups towards the balanced tournament average.
  d=(duel.count(1)+2)/(len(duel)+4);f=(ffa.count(1)+1)/(len(ffa)+4)
  results.append(((d+f)/2,name,f'{duel.count(1)}/{len(duel)}',f'{ffa.count(1)}/{len(ffa)}',round(statistics.mean(ffa),2) if ffa else None))
 print(key,sorted(results,reverse=True)[:(8 if key!='style' else 3)])
