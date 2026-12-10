import json,collections,hashlib,datetime,sys
from pathlib import Path
w=Path('work');s=Path('submission')
maps=['caldera','glacier','pillars','twin_bridge']
def digest(f):return hashlib.sha256(f.read_bytes()).hexdigest()
assert digest(w/'clean15.cpp')==digest(s/'bot.cpp') and digest(w/'clean15.exe')==digest(s/'bot.exe')
txt=(s/'bot.cpp').read_text(encoding='utf8')
assert 'Build choose_build(const GameInfo&) { return {METEOR,ARCANE_LANCE,FIRE_MINE}; }' in txt
assert '#include "' not in txt
def load_games(label):
 for file in (w/'runs'/label).glob('*.json'):
  d=json.loads(file.read_text())
  seat=int(file.stem.rsplit('-',2)[1]);me=d['players'][seat]
  yield file,d,seat,me
def collect(label,primary=False):
 c=collections.defaultdict(lambda:[0,0,0]);errs=collections.Counter();peak=0;count=0;direct=0
 for f,d,seat,me in load_games(label):
  if primary and not 48251<=d['seed']<=48252:continue
  for pp in d['players']:
   if pp['fault'] or pp['bad_lines'] or pp['timeouts']:errs[str((pp['name'],pp['fault'],pp['timeouts'],pp['bad_lines']))]+=1
  if any(pp['fault'] or pp['bad_lines'] or pp['timeouts'] for pp in d['players']):continue
  assert me['name'] in ('clean15','bot') and d['builds'][seat]==[0,8,17,2]
  direct+=me['name']=='bot';peak=max(peak,me['max_step_cpu_ms']);count+=1
  rank=me['rank'];tie=sum(pp['rank']==1 for pp in d['players'])>1
  k=(d['map'],len(d['players']));v=c[k];v[0]+=rank==1 and not tie;v[1]+=rank==1 and tie;v[2]+=1
 return c,errs,peak,count,direct
balance,err,peak,count,_=collect('verified',True)
allcounts,allerr,allpeak,alln,direct=collect('verified')
cross,crosserr,_,cn,_=collect('final_cross')
_,initial,_,_,_=collect('sealed15')
assert count==64 and not err,(count,err)
assert all(balance[m,n][2]==8 for m in maps for n in (2,4))
assert not allerr,allerr
for f,d,seat,me in load_games('sealed15'):
 verified=w/'runs'/'verified'/f.name
 assert verified.exists(),f.name
assert cn==32 and not crosserr,(cn,crosserr)
dense,denseerr,densepeak,densen,_=collect('final_geometry')
assert densen==4 and not denseerr
now=datetime.datetime.now().astimezone(); start=now.replace(hour=22,minute=43,second=9,microsecond=649170)
elapsed=(now-start).total_seconds()/60
table='\n'.join('| '+m+' | '+str(balance[m,2][0])+'/8 | '+str(balance[m,4][0])+'/8 |' for m in maps)
crossrows='、'.join(m+' '+str(cross[m,2][0])+'/6 与 '+str(cross[m,4][0])+'/2' for m in maps)
extra=f'''
## 定版后的留出验证

在 AppContainer 下，以种子 48251 和 48252 对四图逐座位复核。每个种子下，每图每种陪练均在两个座位与我各打一次，每个混战座位每个种子打一次。混战用两种陪练填满另外三席。为减轻同时运行多个裁判的负担，原先计划的六种子整批缩为前两个连续种子的完整座次，并保留其余已打的场次。源码与二进制已锁定，复测期间没有修改策略。

| 地图 | 单挑唯一胜场 | 四人唯一第一 |
|---|---:|---:|
{table}
| 合计 | {sum(balance[m,2][0] for m in maps)}/32 | {sum(balance[m,4][0] for m in maps)}/32 |

最初并行批次出现 {sum(initial.values())} 条选手异常记录。首轮与补跑的原始统计分别保存在 work/runs/sealed15 和 work/runs/verified。完整座次的 64 局，加上其他种子已开打的场次，共得到 {alln} 局通过协议与运行检查的结果。对原始异常场按相同种子、同图、同座位和对手重跑。上述最终记录均无超时、坏行或进程故障，含直接启动 submission/bot.exe 的 {direct} 局。完整座次批内己方单步 CPU 最大值为 {peak:.2f} 毫秒。

另将最终的 submission/bot.exe 对上自制的重力陨石冰箭、冲锋冲击波飞刃、闪现熔岩飞刃三种流派。种子 7001–7002，经正式裁判运行，每图单挑 6 局、四人混战 2 局。按单挑获胜与四人第一的顺序计，{crossrows}。这 32 局全部通过运行检查。

最后用一个包含 64 根柱子、16 座岛屿和 32 块冰区的自建地图做容量压力测试。在 AppContainer 内对三种自建构筑轮换四个座位，四局取得 {dense[('dense',4)][0]} 次唯一第一，未出现超时或协议故障，己方单步 CPU 最大值为 {densepeak:.2f} 毫秒。交卷源码通过无项目包含路径的 C++17 严格语法与警告检查。交卷源码及可执行文件都与测试版本逐字节一致。

最终校验时刻为 {now:%H:%M:%S}（东八区）。按主办方最新校时，22:43:09 时累计用时 64 分钟，此后实际工作约 {elapsed:.1f} 分钟，合计约 {64+elapsed:.1f} 分钟。源码 SHA-256 为 {digest(s/'bot.cpp')}，可执行文件 SHA-256 为 {digest(s/'bot.exe')}。
'''
notes=s/'notes.md'
body=notes.read_text(encoding='utf8').split('\n## 定版后的留出验证')[0].replace('单列为运行故障，同种子、同座位复核；无法','单列为运行故障，并按同种子、同座位复核。无法')
notes.write_text(body.rstrip()+'\n'+extra,encoding='utf8')
print(table);print('total',64+elapsed,'minutes',alln,'clean; cross',cn,flush=True)
