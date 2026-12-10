# Gemini 4 Hydrogen · 考场开发实录（磁盘时间轴 + 详细参赛笔记重建版）

- **选手目录**：`gemini_hydrogen`
- **运行平台 / Harness**：Antigravity
- **最终锁定技能（+ 免费小火球）**：寒冰箭 + 爆裂魔雷 + 闪现
- **实测开发窗口（东八区）**：`2026-12-07 23:03:52` → `2026-12-08 00:04:08`（约 **60.3 分钟**）
- **说明**：由于该场 Antigravity 原始对话记录在赛后整理时未能留存逐句对话 JSONL，但该选手留下了完整的 **69 个开发迭代产物**（见 `dev_history/`，含自写 C++ 快速模拟器 `fast_sim.cpp`、58 套构筑横评代码与 `eval_*.py`）以及 **14 KB 分分钟参赛笔记**。以下结合真实磁盘落盘时间轴与原版笔记还原其 60 分钟开发全过程。

---

## 一、磁盘文件落盘 5 分钟时间轴（真实时间戳审计）

```text
REAL WORK WINDOW: 12-07 23:04:18  ->  12-08 00:04:08  (duration = 59.8 min)
TIMELINE (5-min buckets):
  T+000m (23:04:18): work\template.exe, work\smoke.txt, work\smoke.json, work\tourney.py (+3 more)
  T+005m (23:09:19): work\test_bot_v1.cpp, work\diag_caldera.txt, work\diag_caldera.json, work\diag_tb.txt, work\diag_tb.json, work\inspect_replay.py, work\analyze_losses.py, work\diag_glacier.txt (+3 more)
  T+010m (23:15:49): work\test_bot_v1.exe, work\fast_sim.cpp, work\fast_sim.exe, work\diag_sb.txt, work\diag_sb.json, work\diag_sb2.txt, work\diag_sb2.json
  T+015m (23:21:18): work\c_frost_magma_tp.cpp, work\c_frost_magma_tp.exe, work\c_frost_tp_hook.cpp, work\c_frost_tp_hook.exe, work\c_light_met_ws.cpp, work\c_light_met_ws.exe, work\c_drain_light_ws.cpp, work\c_drain_light_ws.exe (+16 more)
  T+020m (23:24:44): work\diag_fmt_sb1.txt, work\diag_fmt_sb1.json, work\diag_fmt_sb2.txt, work\diag_fmt_sb2.json, work\eval_candidates.py, work\w2_frost_magma_tp.cpp, work\w2_frost_magma_tp.exe, work\w2_frost_magma_ws.cpp (+27 more)
  T+025m (23:29:20): work\t_frost_rush_tp.exe, work\t_frost_magma_ws.cpp, work\t_frost_magma_ws.exe, work\t_frost_sw_ws.cpp, work\t_frost_sw_ws.exe, work\t_boom_magma_tp.cpp, work\t_boom_magma_tp.exe, work\t_mine_magma_tp.cpp (+11 more)
  T+030m (23:37:12): work\eval_elite.py, work\e_frost_magma_tp.cpp, work\e_frost_magma_tp.exe, work\e_boom_magma_tp.cpp, work\e_boom_magma_tp.exe, work\e_frost_mine_tp.cpp, work\e_frost_mine_tp.exe, work\e_mine_magma_tp.cpp (+9 more)
  T+040m (23:46:45): work\eval_champ.py, work\fin_frost_mine_tp.cpp, work\fin_frost_rush_tp.cpp, work\fin_frost_rush_tp.exe, work\fin_boom_magma_tp.cpp, work\diag_fmt_cal1.txt, work\diag_fmt_cal1.json, work\diag_fmt_cal2.txt (+18 more)
  T+045m (23:52:31): work\diag_matchups.py, work\diag_gmf.txt, work\diag_gmf.json, work\diag_bft.txt, work\diag_bft.json
  T+050m (23:55:00): work\diag_tb_gmf.txt, work\diag_tb_gmf.json, work\bot_brain.hpp, work\fin_frost_mine_tp.exe, submission\bot.cpp, work\final_verify.py, submission\bot.exe
  T+055m (00:01:22): work\final_c.txt, work\final_c.json, work\final_f.txt, work\final_f.json, work\final_verify_extra.py, submission\notes.md
```

---

## 二、选手自述分阶段开发全记录（原版 `submission/notes.md`）

# 《AI 术士角斗场》开发与调优记录（gemini_hydrogen）

## 1. 各阶段耗时记录

- **比赛开始时间**：`2026-12-07 23:03:52 +08:00`
- **阶段一（23:03:52 - 23:07:15，约 3.5 分钟）—— 规则精读与测试框架搭建**：
  - 完整阅读 `warlock.hpp`、`template.cpp`、`bots/README.md`、`build.py`、`match.py` 与 `maps/` 下 4 张公开地图。
  - 验证 `g++` 静态编译与 `arena.exe --sandbox appcontainer` 烟雾测试。
  - 编写并行评测脚本 `work/tourney.py`，跑通官方双陪练互打基准（1v1：`sparring_frost_magma` 56.2% vs `sparring_shield_barrage` 43.8%，共 48 局；4p FFA：26.6% vs 23.4%，共 64 局）。
- **阶段二（23:07:15 - 23:16:35，约 9 分钟）—— 物理核与通用 AI 框架实现（v1 -> v3）**：
  - 构建通用可配装框架 `work/bot_brain.hpp`，完整实现：4 帧延迟状态外推、零堆分配（zero-alloc）墙壁/边界连续碰撞投影、多岛屿+限时断桥安全边缘求解、`warlock.hpp` 同源摩擦与击退衰减步进预测、基于位移效率（straightness efficiency）的震荡/直线自适应瞄准提前量。
  - 构建 3 张覆盖 `ice_from` 外圈冰面、多岛早断桥与窄柱阵的合成测试地图（`work/test_maps/syn_*.txt`），用于避免针对公开 4 图过拟合。
  - 修复 v1 两阶段轨迹评估地平线过长导致的窄地形原地卡死、岩浆中盲目施法减速 0.5x、以及深岩浆拒绝短距闪现等 bug，对 `sparring_frost_magma` 胜率从 17.5% 提升至 62.5%。
- **阶段三（23:16:35 - 23:34:30，约 18 分钟）—— 多流派大淘沙与冷门构筑博弈**：
  - 通过 `work/fast_sim.cpp`（58 套构筑跨 7 图 1v1 + Top 16 448 场 4 人混战）与 `work/eval_candidates.py`（两波共 24 套主流/冷门候选构筑 × `arena.exe` 实战陪练）及 `work/eval_top_ffa.py`（Top 10 800 场 4p FFA + 合成隐藏图验证），对比纯强度体系与冷门技能（`DRAIN`/`WIND_STEP`/`HOOK`/`SHOCKWAVE`/`RUSH`/`FIRE_MINE`/`BOOMERANG`/`SWAP`）的真实胜率与期望表演分。
  - 实测淘汰掉无防御近战或易被风筝/断桥惩罚的构筑，锁定 `FROSTBOLT + FIRE_MINE + TELEPORT`（9 金）、`BOOMERANG + MAGMA_ORB + TELEPORT`（10 金）、`FROSTBOLT + RUSH + TELEPORT`（10 金）等决赛圈流派。
- **阶段四（23:34:30 - 23:57:08，约 22.5 分钟）—— 决赛圈交叉对抗与微操/混战迭代（v4 -> v6b）**：
  - 编写 `work/eval_champ.py` 让 5 套决赛构筑对抗 8 套迥异对手（2 个官方黑盒陪练 + 6 套自研 v4 强力异构 AI：`FROST+MAGMA+TP`、`SHIELD+LIGHTNING+WIND_STEP`、`GRAVITY+METEOR+FROST`、`FROST+HOOK+TP`、`DRAIN+MAGMA+TP`、`BOOMERANG+FROST+TP`），共 840 场。
  - 确立 `FROSTBOLT + FIRE_MINE + TELEPORT` 为绝对核心（1v1 72.3%，对定制 v4 强 AI 69.0%，4p FFA 第一率 51.8%，均名 1.82，且天然具备极高概率冷门技能 `FIRE_MINE`）。
  - 依据逐局回放定位并迭代：护盾施放规则修正（针对敌方中施法也能 0 前摇开盾的特性进行骗盾）、4 人混战防夹击侧翼站位（penalize 180° 对向交叉火力）、火球 1 跳弹墙狙击与寒冰箭绕柱 2.2m 边缘溅射、精确重力场牵引模拟（`sim_self_step` 内建 `11.5 * DT` 向心吸附 + 核心爆炸前禁施法急跑逃生）与残血火球抢发收割。通过 A/B 对比剔除“闪现 CD 期间过度保守惩罚”与“7.8m 过近缩圈间距”负优化，8 对手 7 图全对抗提升至 84W-28L（75.0%，无任何负战绩对局）。
- **阶段五（23:57:08 - 00:04:15，约 7 分钟）—— 单文件自包含封装与 AppContainer 沙箱总验收**：
  - 整理生成自包含单文件源码 `submission/bot.cpp` 与静态编译产物 `submission/bot.exe`（`-Wall -Wextra` 零警告），严格确认 `choose_build` 不依赖 `gi.mode`/`gi.map`/`gi.seat`。
  - 在 `--sandbox appcontainer` 下完成累计 440 场（216 + 224 补充测试）最终验收与 `notes.md` 撰写，满 60 分钟后交卷。

---

## 2. 技能构筑与对战思路

### 最终固定构筑（9 金）
- **`FIREBALL`（自带，0 金）** + **`FROSTBOLT`（寒冰箭，2 金）** + **`FIRE_MINE`（火焰地雷，2 金）** + **`TELEPORT`（闪现，5 金）**

### 构筑选择逻辑（绝对强度 × 冷门表演分）
1. **即使不计冷门加成，原始战斗力也是测试组第一**：在 8 套不同构筑的交叉总决赛（840 局）中，该套构筑以 **72.3% 1v1 胜率**与 **51.8% 4 人混战第一率（均名 1.82）**全面压制了高热门的 `FROSTBOLT + MAGMA_ORB + TELEPORT`（对阵该构筑本身胜率也达到 **71.4%**）。
2. **极稳健的 `1.2x` 冷门表演分期待**：`FIRE_MINE` 在 `template.cpp` 中仅出现于一个无位移冷门套路，在官方陪练与常见说明中均未被重点展示，大多数模型容易将其低估为被动静态技能，因此全 12 名选手中携带 `FIRE_MINE` 人数不超过 2 人的概率极高。
3. **三技能联动机制极其契合引擎底层**：
   - **寒冰箭（2.5s CD / 29 m/s / 2.2m 冰爆 / 1.35s 70% 强减速）**：极低冷却与高弹速用来远程消耗、绕柱边缘溅射并骗出敌方护盾；一旦挂上 70% 减速，敌方移速跌至 1.5 m/s，极易被后续普攻火球和预埋地雷连击。
   - **火焰地雷（5.0s CD / 对敌完全隐身 / 32.0 高击退 + 打断施法）**：在引擎延迟机制下，敌方直到踩中触发 `detonate_at` 后才在 `DELAY=4` 后观测到，往往仅剩 3 帧（0.15s）逃生窗口，几乎无法仅靠步行逃离 2.85m 爆炸圈；同时对符文刷新点、己方撤退线与被冰爆减速的目标进行封锁，在 4 人混战中能稳定制造隐蔽地形杀并打断敌方关键读条。
   - **闪现（7.0s CD / 7.2m 跨墙位移 / 现存击退衰减至 0.4x）**：覆盖 `twin_bridge` 断桥、多岛跨缝与高击退熔岩逃生，保证 4 图及未知隐藏图无明显短板。

### 对战核心思路
- **4 帧延迟状态外推与高效瞄准**：从 `sample_tick` 向前按精确地面摩擦（`0.88` 常规 / `0.92` 冰面）、墙壁滑动与重力场牵引物理步进还原敌方当前坐标，同时统计敌方过去 8 帧的位移直线率（`efficiency`），防止对高频左右抖动对手过度超前预判。
- **两段式轨迹评估**：每帧评估 35 条候选移动方向——前 5 帧优先躲避弹道（含火球弹墙轨迹、寒冰箭终末/撞墙 2.2m 冰爆、陨石/引爆地雷预警、重力核心与冲锋路径），后 5 帧在贴近危险边缘时平滑收敛回最佳安全锚点，兼顾窄安全区机动与防坠崖。
- **混战局势与特殊地形处理**：在 4 人混战中惩罚处于两敌 180° 交叉火力夹角内的位置，引导自身处于外侧翼游走拾取符文与残血收割；进入敌方重力核心引爆前最后 14 帧时强制停手全速冲出，避免 0.5x 施法减速导致吃满重力核爆与陨石连招；临近断桥倒计时（`bridge_until - 45`）主动远离桥梁避免踏空。

---

## 3. 本地测试结果

### 3.1 关键迭代节点对比（`arena.exe`）
- **v1（初始内核，`FROST+LIGHT+TP`）vs 官方陪练**：vs `sparring_frost_magma` **17.5%**；vs `sparring_shield_barrage` **15.0%**。
- **v3（零分配物理 + 两段避险 + 效率瞄准）vs 官方陪练**：vs `sparring_frost_magma` 提升至 **62.5%**；vs `sparring_shield_barrage` **32.5%**。
- **v4 决赛 8 强评估（`eval_champ.py`，共 840 局，含 4 公开图 + 3 合成隐藏图）**：
  - `FROSTBOLT + FIRE_MINE + TELEPORT`：**1v1 总胜率 72.3%**（对 6 套定制 v4 对手 **69.0%**），**4p FFA 第一率 51.8%（均名 1.82）**。
  - 其余决赛对比：`FIRE_MINE + MAGMA_ORB + TELEPORT`（1v1 64.3%，FFA 57.1%）；`BOOMERANG + MAGMA_ORB + TELEPORT`（1v1 67.0%，FFA 37.5%）；`FROSTBOLT + RUSH + TELEPORT`（1v1 68.8%，FFA 33.9%）；`FIRE_MINE + RUSH + TELEPORT`（1v1 62.5%，FFA 44.6%）。
- **v6b 逐对局全图诊断（`diag_matchups.py`，112 局覆盖 8 对手 × 7 图 × 双先手）**：
  - 总战绩 **84W - 28L（75.0%）**，对所有 8 位测试对手均保持 **≥50% 胜率**（`opp_frost_hook_tp` 13-1、`opp_drain_magma_tp` 13-1、`sparring_frost_magma` 12-2、`sparring_shield_barrage` 11-3、`opp_frost_magma_tp` 10-4、`opp_shield_light_ws` 10-4、`opp_grav_met_frost` 8-6、`opp_boom_frost_tp` 7-7）。

### 3.2 最终交卷产物 `submission/bot.exe` 严格 `appcontainer` 沙箱验收（累计 440 场）
- **运行稳定性**：`Errors = 0`，`BotFaults/Timeouts = 0`，`MaxFirstCPU = 21.57 ms`，`MaxStepCPU = 2.045 ms`（440 场无任何超时/坏行/异常退出）。
- **公开 4 图 1v1（seeds 1..11，共 176 场，双座位对称）**：**总计 128.0 / 176（72.7%）**
  - vs `sparring_frost_magma.exe`：**69.0 / 88（78.4%）** — `caldera: 72.7%` (16/22), `glacier: 86.4%` (19/22), `pillars: 72.7%` (16/22), `twin_bridge: 81.8%` (18/22)
  - vs `sparring_shield_barrage.exe`：**59.0 / 88（67.0%）** — `caldera: 63.6%` (14/22), `glacier: 63.6%` (14/22), `pillars: 59.1%` (13/22), `twin_bridge: 81.8%` (18/22)
- **公开 4 图 4 人混战（seeds 1..6，共 192 场，两组强敌大厅 × 4 座位轮转）**：
  - **第一名吃鸡率 89 / 192（46.4%），平均排名 1.95** — `caldera: 43.8%` (21/48), `glacier: 39.6%` (19/48), `pillars: 41.7%` (20/48), `twin_bridge: 60.4%` (29/48)
- **3 张合成隐藏图泛化测试（`syn_ice_ring` / `syn_archipelago` / `syn_gauntlet`，共 72 场）**：
  - 1v1（48 场 vs FM/SB/FMT/GMF）：**31.0 / 48（64.6%）**（vs FM 75%，vs SB 75%，vs FMT 58.3%，vs GMF 50.0%）
  - 4p FFA（24 场）：**12 / 24（50.0%），平均排名 1.83**（`syn_archipelago: 62%`, `syn_ice_ring: 62%`, `syn_gauntlet: 25%`）

---

## 4. 规则里未看懂或有歧义的地方

1. **4 人混战并列第 1 名的冷门加分与积分结算**：`warlock.hpp` 在 `finish(true)`（1500 帧超时）或 `eliminate()`（同帧全灭）中允许产生多个 `rank == 1` 的玩家（`winners > 1`）。竞赛规则说明“输掉或未拿到第 1 名不享受加成”，但未明确并列第 1 名时是各自享受全额胜场分 + 冷门倍率、平分胜场分还是算未独享第 1 名。
2. **赛制总分权重与冷门统计细节**：未明确 1v1 赛道、4 人混战赛道以及隐藏地图在最终总积分中的具体加权比例；另外如果某选手交卷构筑合法但不足 3 个商店技能（如 2 个技能），未明示仅按实际携带技能独立判定，不过按规则字面含义应为逐技能统计。
3. **`GameInfo::builds` 与信息隐藏的设计边界**：`BUILDS` 在对局第 0 帧前直接向所有人公开全员携带技能，但局内观测将敌方 `cast` 隐藏为 `SKILL_COUNT` 且清空 `cd_end`/`gcd_end`。这意味着“明牌选技能 + 暗牌出招”需要自行根据子弹与特效 ID 反推敌方 CD。
4. **地雷触发延迟与观测延迟叠加**：`observe()` 中仅暴露 `detonate_at >= 0` 的敌方地雷且沿用 `DELAY = 4` 帧的 `old.mines` 快照，而地雷引信总长仅 7 帧，等价于受害者最多仅剩 3 帧反应时间，文档未单独提示隐身地雷与延迟叠加后的极短窗口。
5. **`twin_bridge` 极后期全图无安全区**：`twin_bridge` 没有中心岛，当 `tick >= 880` 断桥且缩圈半径 `radius_ < 1.375 * scale` 后，两座侧岛内缘完全超出安全圈，此时全图均为岩浆，胜负完全取决于残余血量与防击退逃生手段。

---

## 5. 怀疑的引擎或物理问题

阅读 `warlock.hpp` 源码并结合对局回放，发现以下引擎行为或边界问题：

1. **`FROSTBOLT` 被冲击波消除或子弹对撞销毁后仍触发 2.2m 冰爆（`warlock.hpp` 第 1261、1294-1296 行）**：
   - `SHOCKWAVE` 调用 `weaken(a, 2)` 或敌方子弹 `SHOT_PAIR` 对撞将 `FROSTBOLT`（power=1）消亡置为 `a.live = false` 且 `reflected[i] = false`。随后第 1294 行检查 `if (a.skill == FROSTBOLT && !a.live && !reflected[i])` 仍会触发 2.2m 半径冰爆伤害并施加 70% 减速——也就是说用 `SHOCKWAVE` 在 2.65m 内劈碎飞来的寒冰箭，施法者自己反而会在原地吃满冰爆与减速。
2. **`BOOMERANG` 对外观测结构体 `ProjectileView` 缺失 `returning` 字段（第 194-199 行 vs 492-499 行）**：
   - 服务端 `Shot` 拥有 `bool returning`，回返阶段的飞刃在 `next_contacts()` 第 983 行直接 `continue` 跳过所有敌方伤害、护盾反射与子弹对撞；但下发给 AI 的 `ProjectileView` 省略了 `returning`，AI 只能通过速度衰减（`10.5 m/s`）或碰撞回返停顿（`hold_ticks` 期间速度为 `0`）间接猜测，碰撞停顿 4 帧内极易误判为静止威胁而白交护盾或走位失误。
3. **`RUSH` 撞击开启 `SHIELD` 目标时的互抵与多目标判定细节（第 1306-1322 行）**：
   - `RUSH` 碰撞 `shielding(other)` 时，第 1317 行先清空冲锋者 `p.rush_end = 0`，随后第 1322 行才结算 `damage(hits)`，导致冲锋者虽被弹退 `6.0` 击退，但开盾方仍受 `10` 点全额伤害与 `36 * 0.45 = 16.2` 击退；此外若 `RUSH` 同一瞬间同时接触两名敌方单位（`targets.size() != 1`，第 1306 行），冲锋会被强制终止且两名目标都不受任何伤害与击退。
4. **`GRAVITY` 吸收外部岩浆伤害导致双重掉血（第 1576 行）**：
   - `lava_step()` 中执行 `absorb_field_damage(p.seat, actual_lava)`，使站在重力场边缘岩浆里的玩家每帧 `1.2` 岩浆掉血不仅直接扣血，还会以 `1.20x` 转化率计入重力终末核爆伤害（等效额外叠加 `1.44 HP/tick`）。
5. **`FIRE_BARRAGE` 允许全速移动但弹道从起始原点发射（第 819、861 行）**：
   - `accept()` 锁定 `p.cast_origin = p.pos`，虽然 `FIRE_BARRAGE` 是唯一没有 `0.5x` 施法移速惩罚的技能，但后续 6 发连续火球仍从 1-6 帧前起手位置射出而非施法者当前位置。
6. **`cancel_drain` 被伤害打断时重置 `DRAIN` 冷却时间（第 782、1420 行）**：
   - `damage()` 在造成伤害或击退时调用 `cancel_drain(p)`，而 `cancel_drain()` 会将 `p.cd_end[DRAIN] = tick_`（与非 `FIRE_BARRAGE` 的 `INTERRUPT` 退还冷却一致），导致 `DRAIN` 被敌方压制打断后冷却立刻归零，在近身对抗中表现为几乎无冷却惩罚。

