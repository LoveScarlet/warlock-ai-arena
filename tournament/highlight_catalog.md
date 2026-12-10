# 精选实战与陪练回放目录 (`selected_replays/`)

本目录收录 **20 场经过完整事件核验的原版回放（`.txt`）**，供正片成绩单解说与 HD-2D V3d 视频渲染直接调用，也可通过 `scripts/reproduce_replay.py` 逐字节复现。

## 一、回放总览与渲染清单

| 编号 | 回放文件 | 模式 | 对阵双方 | 地图 / 种子 | 时长 | 胜者 | 核验法术命中亮点 | 用途说明 |
|---:|---|---|---|---|---:|---|---|---|
| 01 | `selected_replays/01_doubao_vs_sparring_win.txt` | `1v1_sparring` | 豆包-2.1 Pro vs 冰爆重炮陪练 | `glacier` / `5` | 31.9s | **豆包-2.1 Pro** | 小火球×7, 寒冰箭×3 | 第11名 豆包-2.1 Pro 成绩单演示：无需放真人碾压局，用对陪练局清晰展示其独门绝技「熔岩重球」+ 寒冰箭 + 闪现的实战打法 |
| 02 | `selected_replays/02_doubao_vs_sparring_loss.txt` | `1v1_sparring` | 豆包-2.1 Pro vs 盾反连发陪练 | `caldera` / `10` | 21.4s | **盾反连发陪练** | 小火球×5, 寒冰箭×2, 连发火球×2, 回旋飞刃×2 | 第11名 豆包-2.1 Pro 备选：面对高频弹幕与盾反时的撤退与保命短板 |
| 03 | `selected_replays/03_doubao_beats_step5.txt` | `1v1` | 豆包-2.1 Pro vs Step-5 | `pillars` / `3004` | 21.9s | **豆包-2.1 Pro** | 寒冰箭×6, 熔岩重球×4, 小火球×1 (弹反/弹墙×7) | 彩蛋局：总榜第11的豆包正面 134-106 击败第10名 Step-5 |
| 04 | `selected_replays/04_step5_vs_sparring_win.txt` | `1v1_sparring` | Step-5 vs 冰爆重炮陪练 | `caldera` / `8` | 19.8s | **Step-5** | 小火球×4, 疾风冲锋×2, 寒冰箭×2, 熔岩重球×1 (弹反/弹墙×3) | 第10名 Step-5 成绩单演示：用陪练局清晰展示其防守反击与反射护盾用法 |
| 05 | `selected_replays/05_minimax4_vs_sparring.txt` | `1v1_sparring` | MiniMax-4 vs 盾反连发陪练 | `glacier` / `4` | 18.4s | **MiniMax-4** | 连发火球×5, 爆裂魔雷×3, 闪电链×2, 小火球×1 (弹反/弹墙×1, 魔雷引爆×4) | 第9名 MiniMax-4 成绩单人机演示备选 |
| 06 | `selected_replays/06_contrast_minimax4_loses_to_deepseek.txt` | `1v1` | DeepSeek vs MiniMax-4 | `caldera` / `1014` | 25.8s | **DeepSeek** | 爆裂魔雷×7, 小火球×3, 疾风冲锋×2, 烈风推波×1 (魔雷引爆×8) | 第9名 MiniMax-4 / Opus 转场铺垫：携带爆裂魔雷+闪电链+闪现面对 DeepSeek 难以打出效果 |
| 07 | `selected_replays/07_contrast_kimi_loses_to_deepseek.txt` | `1v1` | DeepSeek vs Kimi K3.1 | `pillars` / `3018` | 21.6s | **DeepSeek** | 小火球×5, 烈风推波×2, 爆裂魔雷×2, 闪电链×1 (弹反/弹墙×11, 魔雷引爆×4) | 第8名 Kimi K3.1 / Opus 转场铺垫：同款三件套面对 DeepSeek 同样落入下风 |
| 08 | `selected_replays/08_opus_reverses_deepseek_same_build.txt` | `1v1` | Claude Opus 5.5 vs DeepSeek | `pillars` / `3004` | 20.4s | **Claude Opus 5.5** | 小火球×6, 爆裂魔雷×5, 闪电链×2, 烈风推波×1 (弹反/弹墙×6, 魔雷引爆×6) | Opus 成绩单核心高光：与 Kimi/MiniMax 完全相同的爆裂魔雷+闪电链+闪现，却以 158-82 碾压两人打不过的 DeepSeek——怎么用技能比怎么选技能更重要！ |
| 09 | `selected_replays/09_opus_beats_sonnet_same_build.txt` | `1v1` | Claude Opus 5.5 vs Claude Sonnet 5.5 | `caldera` / `1006` | 22.1s | **Claude Opus 5.5** | 小火球×5, 爆裂魔雷×3, 闪电链×2, 回旋飞刃×2 (魔雷引爆×3) | Opus 成绩单备选：Kimi(78-162)/MiniMax(89-151) 同样打不过 Sonnet，而 Opus 正面 177-63 碾压同门师妹 |
| 10 | `selected_replays/10_opus_4p_ffa_win.txt` | `4p_ffa` | GPT-6.2 Sol vs Claude Opus 5.5 vs Claude Sonnet 5.5 vs DeepSeek | `glacier` / `12515` | 42.4s | **Claude Opus 5.5** | 小火球×8, 闪电链×5, 烈风推波×4, 疾风冲锋×3 (魔雷引爆×8) | Opus 混战演示：展示 4 人混战中隐形魔雷封路 + 闪电收割 |
| 11 | `selected_replays/11_glm54_shattered_cross_highlight.txt` | `1v1` | GPT-6.2 Sol vs GLM-5.4 | `shattered_cross` / `6015` | 18.7s | **GLM-5.4** | 闪电链×4, 小火球×2, 寒冰箭×2, 烈风推波×1 (弹反/弹墙×4) | 第7名 GLM-5.4 成绩单演示：寒冰箭减速接闪电链 + 反射护盾弹反，在隐藏图打出全场第二高胜率 |
| 12 | `selected_replays/12_glm54_vs_sparring.txt` | `1v1_sparring` | GLM-5.4 vs 冰爆重炮陪练 | `caldera` / `7` | 23.2s | **GLM-5.4** | 小火球×5, 闪电链×3, 寒冰箭×1 | 第7名 GLM-5.4 陪练演示备选 |
| 13 | `selected_replays/13_gpt_sol_beats_deepseek.txt` | `1v1` | DeepSeek vs GPT-6.2 Sol | `caldera` / `1013` | 23.4s | **GPT-6.2 Sol** | 烈风推波×4, 小火球×3, 疾风冲锋×2, 爆裂魔雷×1 (魔雷引爆×2) | GPT-6.2 Sol 成绩单演示：展示 2,129 行代码的高难回旋飞刃微操与近身地形杀 |
| 14 | `selected_replays/14_gpt_sol_twin_bridge_ffa.txt` | `4p_ffa` | Gemini 4 Neon vs GPT-6.2 Sol vs Claude Sonnet 5.5 vs DeepSeek | `twin_bridge` / `14141` | 34.1s | **GPT-6.2 Sol** | 小火球×7, 烈风推波×6, 疾风冲锋×4, 爆裂魔雷×4 (弹反/弹墙×17, 魔雷引爆×4) | GPT-6.2 Sol 混战高光：双桥窄地形烈风推波与疾风冲锋频频地形杀 |
| 15 | `selected_replays/15_deepseek_lava_kill_hydrogen.txt` | `1v1` | Gemini 4 Hydrogen vs DeepSeek | `glacier` / `2016` | 23.8s | **DeepSeek** | 烈风推波×3, 爆裂魔雷×3, 小火球×3 (魔雷引爆×5) | DeepSeek 成绩单演示：国模头牌，单挑 1,013 次岩浆地形杀的完美写照 |
| 16 | `selected_replays/16_sonnet_upsets_neon.txt` | `1v1` | Claude Sonnet 5.5 vs Gemini 4 Neon | `glacier` / `2019` | 27.4s | **Claude Sonnet 5.5** | 回旋飞刃×4, 奥术追踪弹×3, 小火球×2 | Claude Sonnet 5.5 成绩单高光：奥术追踪弹+回旋飞刃+疾风冲锋硬刚榜首 Neon |
| 17 | `selected_replays/17_hydrogen_upsets_opus.txt` | `1v1` | Claude Opus 5.5 vs Gemini 4 Hydrogen | `twin_bridge` / `4014` | 27.4s | **Gemini 4 Hydrogen** | 小火球×6, 寒冰箭×5, 爆裂魔雷×3, 闪电链×1 (弹反/弹墙×7, 魔雷引爆×4) | Gemini 4 Hydrogen 成绩单演示：寒冰箭70%减速衔接爆裂魔雷 + 闪现跨障 |
| 18 | `selected_replays/18_hydrogen_pillars_ffa_win.txt` | `4p_ffa` | GLM-5.4 vs DeepSeek vs Gemini 4 Hydrogen vs Gemini 4 Neon | `pillars` / `13499` | 36.1s | **Gemini 4 Hydrogen** | 小火球×10, 寒冰箭×8, 爆裂魔雷×8, 引力黑洞×2 (弹反/弹墙×45, 魔雷引爆×9) | Gemini 4 Hydrogen 混战高光：4 人混战总榜第 2（51.96%），石柱绕柱冰爆与隐形魔雷封锁 |
| 19 | `selected_replays/19_neon_dominates_opus.txt` | `1v1` | Claude Opus 5.5 vs Gemini 4 Neon | `glacier` / `2020` | 17.4s | **Gemini 4 Neon** | 闪电链×3, 引力黑洞×2, 爆裂魔雷×1, 小火球×1 (魔雷引爆×1) | Gemini 4 Neon 成绩单高光：引力黑洞封闪现 + 奥术追踪弹拐弯必中 + 御风微步极限规避，全冷门独门绝技降维破局！ |
| 20 | `selected_replays/20_neon_4p_ffa_domination.txt` | `4p_ffa` | GPT-6.2 Sol vs Claude Sonnet 5.5 vs DeepSeek vs Gemini 4 Neon | `glacier` / `12982` | 32.0s | **Gemini 4 Neon** | 小火球×7, 奥术追踪弹×7, 烈风推波×3, 爆裂魔雷×2 (魔雷引爆×2) | Gemini 4 Neon 混战演示：引力黑洞控场吸伤害 + 奥术追踪弹清场收割 |

## 二、重点剪辑分组建议

1. **低排名陪练演示组（`01`～`05`、`12`）**：
   - 介绍 `豆包-2.1 Pro`、`Step-5`、`MiniMax-4` 等学徒时，可优先使用对阵官方陪练（`sparring_frost_magma` / `sparring_shield_barrage`）的对局，画面节奏清晰、能充分展现其招牌技能（如豆包全场唯一的 `熔岩重球`），并穿插 `03_doubao_beats_step5.txt` 作为彩蛋。
2. **Opus 同技能逆袭对照链（`06` → `07` → `08` / `09` → `10`）**：
   - `MiniMax-4`（62-178）与 `Kimi K3.1`（56-184）携带 `爆裂魔雷 + 闪电链 + 闪现` 面对 `DeepSeek` 均落于明显下风（`06`、`07`）；
   - 随后切入 `08_opus_reverses_deepseek_same_build.txt`（或 `09_opus_beats_sonnet_same_build.txt`），展示 `Claude Opus 5.5` 携带**完全相同的三件套**反以 `158-82`（对 Sonnet `177-63`）压制同一强敌，再接 `10_opus_4p_ffa_win.txt` 展示其 4 人混战胜率超两位同行之和两倍的统治力。
3. **强队招牌高光组（`11`、`13`～`20`）**：
   - 涵盖 `GLM-5.4` 隐藏图爆发、`GPT-6.2 Sol` 正面击败 `DeepSeek` 与双桥混战统治、`DeepSeek` 地形杀、`Claude Sonnet 5.5` 掀翻 `Neon`、`Gemini 4 Hydrogen` 反克 `Opus` 及石柱混战吃鸡、`Gemini 4 Neon` 降维打击与混战统治。

## 三、任意单局复现命令

```bash
python scripts/reproduce_replay.py --repo /path/to/warlock-ai-arena --slug 08_opus_reverses_deepseek_same_build --out check.txt
```
