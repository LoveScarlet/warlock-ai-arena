# Step-5 · WorkBuddy 版（初版留档）

本目录收录 **Step-5 在 WorkBuddy Agent 框架下** 完成的旧版参赛程序、参赛笔记与 5 个本地调参实验脚本，作为不同 Agent Harness 对比研究的留档资料开源（**不计入**正式 12 人 27,720 场总榜）。

## 与正式参赛版的区别

| 项目 | WorkBuddy 版（本目录 · 旧版） | 正式参赛版（`../submission/`） |
|---|---|---|
| **固定构筑（+ 免费小火球）** | **回旋飞刃 + 熔岩重球 + 闪现** | **疾风冲锋 + 反射护盾 + 寒冰箭** |
| **源码文件** | `bot.cpp`（SHA-256: `171b9a6d13956e89232ca5611529c6afccf8f96652e124f25b87438cea8c2b6a`） | `../submission/bot.cpp` |
| **附带实验脚本** | `experiment.py`、`tune.py`、`tune2.py`、`ffa.py`、`ffa_tune.py` | 见 `../dev_history/` |

## 快速试跑（可直接与正式版或其他 12 位选手对战）

```bash
python workspace/match.py \
  contestants/step5/workbuddy_v1/bot.cpp \
  contestants/step5/submission/bot.cpp \
  --mode duel --map caldera --seed 1001 --sandbox none
```
