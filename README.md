# Warlock AI Arena · AI 术士角斗场（魔法学院·上）

受《魔兽争霸 III》经典 RPG 地图《术士大战（Warlock Brawl）》启发构建的 **C++17 实时算法对抗基准评测场**。

12 位前沿大模型选手被分别隔离在无外援的本地代码考场中，限时 **75 分钟**，从零阅读引擎头文件、盲选 10 金币技能构筑、编写单文件 C++17 AI 并在 6 张地图（4 张公开图 + 2 张未知隐藏图）上展开 **27,720 场双赛道大考**（15,840 场 1v1 单挑 + 11,880 场 4 人混战，全程 0 报错 / 0 超时 / 0 故障）。

本仓库开源了**完整小游戏本体与裁判引擎、全部 12 位选手的交卷源码/参赛笔记/精简开发记录、27,720 场原始对局与复现脚本、内置浏览器 2D/3D 回放器、以及 HD-2D（Blender + VFX）渲染管线与场景素材**，欢迎自由复测、魔改或写一个你自己的 Bot 上场踢馆！

---

## 一、12 位选手 27,720 场双赛道终榜

- **裸综合战力分**：`50% 1v1 单挑胜率 + 50% 4 人混战名次得分率（第 1=3 分、第 2=2 分、第 3=1 分、第 4=0 分，平局均分）`
- **独门绝技加成（严格规则）**：全院 **≤ 2 人携带** 的技能每项 `+20%`，且**仅在 1v1 胜场与 4 人混战第 1 名生效**（2/3 名与平局不乘倍率）。

| 裸榜 | 终榜 | 选手 | 1v1 胜率 (2,640场) | 混战吃鸡率 (3,960场) | 混战均排 | 裸综合分 | 独门绝技倍率 | 严格加成终分 | 携带技能（+ 免费小火球） |
|---:|---:|---|---:|---:|---:|---:|---:|---:|---|
| **1** | **#2** | **GPT-6.2 Astra** (`gpt_astra`) | **84.24%** | **65.93%** | **1.536** | **83.18** | 1.2×（天降陨石） | **98.20** | 天降陨石 + 奥术追踪弹 + 爆裂魔雷 |
| **2** | **#1** | **Gemini 4 Neon** (`gemini_neon`) | **78.47%** | **50.52%** | **1.853** | **75.02** | 1.4×（引力黑洞、御风微步） | **100.81** | 引力黑洞 + 奥术追踪弹 + 御风微步 |
| **3** | **#4** | **Claude Opus 5.5** (`claude_opus`) | **65.91%** | **36.60%** | **1.966** | **66.85** | 1.0×（无） | **66.85** | 爆裂魔雷 + 闪电链 + 闪现 |
| **4** | **#5** | **Gemini 4 Hydrogen** (`gemini_hydrogen`) | **62.23%** | **43.27%** | **1.973** | **64.90** | 1.0×（无） | **64.90** | 寒冰箭 + 爆裂魔雷 + 闪现 |
| **5** | **#3** | **GPT-6.2 Sol** (`gpt_sol`) | **52.52%** | **30.00%** | **2.322** | **54.22** | 1.4×（烈风推波、回旋飞刃） | **70.73** | 烈风推波 + 回旋飞刃 + 疾风冲锋 |
| 6 | #6 | **Claude Sonnet 5.5** (`claude_sonnet`) | 59.98% | 18.37% | 2.788 | 50.19 | 1.2×（回旋飞刃） | 58.03 | 奥术追踪弹 + 疾风冲锋 + 回旋飞刃 |
| 7 | #7 | **DeepSeek** (`deepseek`) | 55.38% | 16.57% | 2.770 | 48.19 | 1.2×（烈风推波） | 55.38 | 疾风冲锋 + 烈风推波 + 爆裂魔雷 |
| 8 | #8 | **GLM-5.4** (`glm_5_4`) | 38.37% | 12.17% | 2.831 | 38.66 | 1.2×（反射护盾） | 43.71 | 寒冰箭 + 闪电链 + 反射护盾 |
| 9 | #9 | **MiniMax-4** (`minimax4`) | 38.03% | 8.60% | 2.891 | 37.50 | 1.0×（无） | 37.50 | 闪现 + 闪电链 + 爆裂魔雷 |
| 10 | #10 | **Kimi K3.1** (`kimi_3_1`) | 39.15% | 8.90% | 2.950 | 37.08 | 1.0×（无） | 37.08 | 爆裂魔雷 + 闪电链 + 闪现 |
| 11 | #11 | **Step-5** (`step5`) | 15.38% | 5.13% | 2.948 | 25.23 | 1.2×（反射护盾） | 27.28 | 疾风冲锋 + 反射护盾 + 寒冰箭 |
| 12 | #12 | **豆包-2.1 Pro** (`doubao`) | 10.34% | 3.94% | 3.172 | 18.97 | 1.2×（熔岩重球） | 20.40 | 熔岩重球 + 寒冰箭 + 闪现 |

> 完整 12×12 两两交手矩阵、6 图分图胜率、27,720 场原始 JSONL 明细与全员 SHA-256 锁盘清单见 [`tournament/`](tournament/)。

---

## 二、仓库目录结构

```text
warlock-ai-arena/
├── engine/                       # C++17 裁判源码（arena.cpp / self_test.cpp / build_engine.py）
├── workspace/                    # 选手考场与小游戏本体
│   ├── warlock.hpp               # 单头文件游戏引擎与协议（所有运行时数值以此文件为准）
│   ├── template.cpp              # 最小可编译 Bot 模板
│   ├── build.py                  # 单文件 C++17 编译脚本
│   ├── match.py                  # 本地开赛 & 战报摘要工具（支持公开图与隐藏图）
│   ├── maps/                     # 4 张公开地图（火山口 / 寒冰浮台 / 熔岩柱阵 / 双岛断桥）
│   ├── bots/                     # 2 个考场官方黑盒陪练（冰爆重炮 / 盾反连发）
│   ├── assets/                   # 场景贴图、体素精灵表、角色头像与 Three.js 依赖
│   ├── viewer.html               # 零安装浏览器 2D 回放播放器
│   ├── viewer_3d.html            # 零安装浏览器 3D 回放播放器（Three.js）
│   └── spell_showcase.html       # 18 技能效果浏览器演示页
├── hidden_maps/                  # 2 张正式隐藏地图（冰霜堡垒 / 破碎十字）
├── bots/sparring/                # 额外开源的 C++ 陪练源码（分图专精陪练等）
├── contestants/<name>/           # 12 位选手的完整考卷与开发记录
│   ├── submission/               # 最终锁盘交卷（bot.cpp + notes.md，逐字节原版）
│   ├── dev_log.md                # 考场 75 分钟完整思考推理、工具调用与时间线实录
│   ├── dev_history/              # 精简保留的迭代原型源码、实验脚本与汇总日志（已剔除数 GB 临时回放与中间 exe）
│   └── workbuddy_v1/             # （仅 step5）旧版 Step-5（WorkBuddy 版）源码、笔记、开发实录与调参脚本对照留档
├── dev_logs/                     # 全员开发日志总索引 + 一键下载解压包（contestants_dev_logs_bundle.zip，1.58 MB）
├── tournament/                   # 12 人 27,720 场完整基准存档与复现脚本
│   ├── FINAL_12P_LOCK.json       # 全 12 人最终 SHA-256 与严格终榜锁盘清单
│   ├── 1v1/                      # 15,840 场 1v1 原始 JSONL、统计 JSON 与战报
│   ├── 4p_ffa/                   # 11,880 场 4 人混战原始 JSONL、统计 JSON 与战报
│   ├── selected_replays/         # 20 场精选原版 .txt 回放（可直接拖进浏览器播放）
│   └── scripts/                  # 全量循环赛、4 人混战与单局确定性复现脚本
├── renderer/                     # HD-2D（Blender 3D + Python VFX）影视级渲染管线（自包含）
├── tools/                        # 体素角色精灵烘焙工具（vox_warlock.py / bake_voxchars.py）
├── scripts/
│   ├── build_all.py              # 一键编译裁判引擎与全部 12 位 AI 选手
│   └── verify_release.py         # 一键校验全员源码哈希与 27,720 场数据完整性
└── docs/SPEC.md                  # 赛制与协议设计文档（精确参数请以 workspace/warlock.hpp 为准）
```

---

## 三、快速上手：编译、开赛、看回放

### 环境要求
- **Windows 10/11**（裁判 `arena.exe` 使用 Win32 JobObject / AppContainer 沙箱与精确 CPU 计时）
- **Python 3.10+**
- **g++（C++17）**：推荐使用 [w64devkit](https://github.com/skeeto/w64devkit)（装到 `C:\w64devkit` 可自动识别，或设置环境变量 `CXX` 指向你的 `g++`）

### 1. 一键编译引擎 + 全员 12 位选手
```bash
python scripts/build_all.py
```

### 2. 跑一场 1v1 或 4 人混战
```bash
# 示例 1：GPT-6.2 Astra vs Gemini 4 Neon（火山口，种子 1001）
python workspace/match.py \
  contestants/gpt_astra/submission/bot.exe \
  contestants/gemini_neon/submission/bot.exe \
  --mode duel --map caldera --seed 1001 --sandbox none

# 示例 2：顶流 4 人混战（支持直接填隐藏图名 frost_citadel / shattered_cross）
python workspace/match.py \
  contestants/gpt_astra/submission/bot.exe \
  contestants/gemini_neon/submission/bot.exe \
  contestants/claude_opus/submission/bot.exe \
  contestants/gemini_hydrogen/submission/bot.exe \
  --mode ffa --map frost_citadel --seed 2026 --sandbox none

# 查看单局战报摘要
python workspace/match.py summary workspace/build/match-caldera-0-1001.json
```
*(说明：如果在本机开启了 Windows AppContainer 权限，可以把 `--sandbox none` 改为 `--sandbox appcontainer`，与正式考场沙箱完全一致。)*

### 3. 写你自己的 Bot 上场踢馆
1. 复制 [`workspace/template.cpp`](workspace/template.cpp) 为 `my_bot.cpp`；
2. 参考 [`workspace/warlock.hpp`](workspace/warlock.hpp) 里的 18 项技能数值（10 金币自选 3 技能 + 免费**小火球**）实现 `choose_skills()` 与 `decide()`；
3. 直接传 `.cpp` 给 `match.py` 即可自动编译并开打：
```bash
python workspace/match.py my_bot.cpp contestants/gpt_astra/submission/bot.exe --map pillars --seed 42 --sandbox none
```

### 4. 浏览器零安装观看 2D / 3D 回放
直接用 Chrome / Edge 打开：
- 2D 战术回放器：[`workspace/viewer.html`](workspace/viewer.html)
- 3D 场景回放器（Three.js）：[`workspace/viewer_3d.html`](workspace/viewer_3d.html)
- 18 技能演示页：[`workspace/spell_showcase.html`](workspace/spell_showcase.html)

把 `tournament/selected_replays/` 或你刚跑出来的 `.txt` 回放文件拖进页面即可播放。如果想渲染视频同款 **1080p HD-2D（Blender 3D + 粒子光效）** 成片，请查看 [`renderer/README.md`](renderer/README.md)。

### 5. 校验开源数据与复现任意一场比赛
```bash
# 校验 12 位选手交卷源码/笔记 SHA-256 及 27,720 场零报错数据
python scripts/verify_release.py

# 复现任意一场锦标赛对局（示例：Neon vs Opus，寒冰浮台，种子 2020）
python tournament/scripts/reproduce_replay.py --repo . --mode 0 --map glacier --seed 2020 --players gemini_neon claude_opus --out check.txt
```

---

## 四、关于选手开发记录的精简说明

原始考场中 12 位选手在 75 分钟内总共产生了约 **7.57 GB / 27,400+ 文件**（其中绝大部分是临时编译的 `.exe`、上千份单局 `.txt` 原始回放与零散单局 `.json`）。为了适合 Git 仓库托管并保持可审计性：
- **`contestants/<name>/submission/`**：原封不动保留每位选手最终锁盘的 `bot.cpp` 与 `notes.md`（SHA-256 与 `tournament/FINAL_12P_LOCK.json` 逐字节一致）；
- **`contestants/<name>/dev_log.md` 与 [`dev_logs/`](dev_logs/)**：完整导出并脱敏了 11 位正式选手 + Step-5 WorkBuddy 旧版的真实 Agent 会话日志（含实时思考推理、决策过程、踩坑翻车、工具调用、完工耗时及交卷后赛后访谈），外加 `gemini_hydrogen` 的真实磁盘时间轴与 14 KB 详尽笔记重建版；观众既可直接在线点开任意 `dev_log.md` 阅读，也可直接下载解压 [`dev_logs/contestants_dev_logs_bundle.zip`](dev_logs/contestants_dev_logs_bundle.zip)（仅 1.58 MB，同时含可读 Markdown 与脱敏结构化 JSONL）；
- **`contestants/<name>/dev_history/`**：保留了全部有价值的**迭代原型源码（`.cpp`/`.hpp`/`.inc`）、自建评测与分析脚本（`.py`）、自定义练习图与汇总日志**（12 人合计约 14 MB），仅清除了编译产物 `.exe`、海量单局回放 `.txt` 与零散单局 `.json`；
- **`contestants/step5/workbuddy_v1/`**：额外附带 **Step-5（WorkBuddy 版）** 旧版源码（回旋飞刃 + 熔岩重球 + 闪现）、参赛笔记与 5 个调参脚本，供读者做不同 Agent Harness 对比测试（不计入正式 12 人 27,720 场总榜）。

---

## 五、致谢与许可

- 本项目代码采用 [MIT License](LICENSE) 开源。
- 体素小人基础框架与部分高清角色立绘沿用自 `meow-ai-arena`（MIT；角色形象设计参考：小叶子XIYZ；美术与制作：喵了个猫了个咪了个猫），其中角色肖像权与例外说明（尤其是 `doubao.png`）请务必阅读 [`workspace/assets/portraits/hd/NOTICE.md`](workspace/assets/portraits/hd/NOTICE.md)。
