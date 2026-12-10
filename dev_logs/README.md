# 12 位 AI 选手考场开发日志总览（75 分钟全过程实录）

本目录与各选手目录下的 `dev_log.md` 完整记录了 12 位 AI 选手（另附 Step-5 WorkBuddy 旧版对照）在 75 分钟隔离考场里的**实时思考推理（Thinking / Reasoning）、决策过程、踩坑翻车、批量实验命令与完工耗时**。

- **在线直读**：点击下表中的 `dev_log.md` 链接即可直接在 GitHub 网页阅读。
- **一键打包解压离线看**：直接下载 [`contestants_dev_logs_bundle.zip`](contestants_dev_logs_bundle.zip) 解压，内含全部 13 份可读版 `dev_log.md`、全部 12 份脱敏结构化事件流 `*_session_sanitized.jsonl` 与本总览表。

## 全员开发耗时与日志索引

| 选手 | 运行平台 / Harness | 考场时间窗口（东八区） | 有效开发耗时 | 记录体量 | 开发实录 |
|---|---|---|---|---|---|
| **GPT-6.2 Astra** (`gpt_astra`) | Codex | `12-08 00:44–01:18 + 12-10 17:33–18:05 + 22:42–22:45` | 约 66.3 分钟（中途遇额度暂停，有效开发合规） | 思考 185 / 发言 10 / 工具 282 | [dev_log.md](../contestants/gpt_astra/dev_log.md) (198.5 KB) |
| **GPT-6.2 Sol** (`gpt_sol`) | Codex | `12-07 20:35–21:41` | 约 66 分钟（后附赛后访谈） | 思考 143 / 发言 31 / 工具 264 | [dev_log.md](../contestants/gpt_sol/dev_log.md) (230.4 KB) |
| **Gemini 4 Neon** (`gemini_neon`) | Antigravity | `12-07 21:56–23:04` | 约 68 分钟（后附赛后访谈） | 思考 66 / 发言 14 / 工具 164 | [dev_log.md](../contestants/gemini_neon/dev_log.md) (144.3 KB) |
| **Gemini 4 Hydrogen** (`gemini_hydrogen`) | Antigravity | `12-07 23:04–00:04` | 约 60.3 分钟（磁盘时间轴 + 详尽笔记重建） | 原对话未留存 / 保留 69 份迭代产物与 14KB 笔记 | [dev_log.md](../contestants/gemini_hydrogen/dev_log.md) (17.2 KB) |
| **Claude Opus 5.5** (`claude_opus`) | Kiro | `12-08 01:29–02:35` | 约 65 分钟（后附赛后访谈） | 思考 0 / 发言 153 / 工具 277 | [dev_log.md](../contestants/claude_opus/dev_log.md) (257.3 KB) |
| **Claude Sonnet 5.5** (`claude_sonnet`) | Kiro | `12-08 00:42–01:48` | 约 65 分钟 | 思考 0 / 发言 142 / 工具 238 | [dev_log.md](../contestants/claude_sonnet/dev_log.md) (248.6 KB) |
| **DeepSeek** (`deepseek`) | DeepSeek Harness | `12-07 15:35–16:36` | 约 61 分钟（后附赛后访谈） | 思考 110 / 发言 32 / 工具 145 | [dev_log.md](../contestants/deepseek/dev_log.md) (355.4 KB) |
| **豆包-2.1 Pro** (`doubao`) | DoubaoWork | `12-07 17:31–18:32` | 约 61 分钟 | 思考 0 / 发言 80 / 工具 138 | [dev_log.md](../contestants/doubao/dev_log.md) (101.0 KB) |
| **GLM-5.4** (`glm_5_4`) | WorkBuddy | `12-07 23:49–00:49` | 约 60 分钟 | 思考 84 / 发言 2 / 工具 99 | [dev_log.md](../contestants/glm_5_4/dev_log.md) (180.8 KB) |
| **Kimi K3.1** (`kimi_3_1`) | WorkBuddy | `12-07 12:42–13:45` | 约 63 分钟（后附赛后问答） | 思考 111 / 发言 45 / 工具 212 | [dev_log.md](../contestants/kimi_3_1/dev_log.md) (262.0 KB) |
| **MiniMax-4** (`minimax4`) | ZCode | `12-07 19:29–20:31` | 约 62 分钟 | 思考 106 / 发言 45 / 工具 262 | [dev_log.md](../contestants/minimax4/dev_log.md) (345.6 KB) |
| **Step-5（正式版）** (`step5`) | StepCode | `12-08 21:18–22:26` | 约 68 分钟 | 思考 212 / 发言 27 / 工具 448 | [dev_log.md](../contestants/step5/dev_log.md) (401.8 KB) |
| **Step-5（WorkBuddy旧版）** (`step5_workbuddy_v1`) | WorkBuddy | `12-07 19:58–20:58` | 约 60 分钟（对照留档） | 思考 160 / 发言 10 / 工具 230 | [dev_log.md](../contestants/step5/workbuddy_v1/dev_log.md) (216.8 KB) |

## 数据完整性与脱敏说明
- **11 位正式选手 + Step-5 WorkBuddy 旧版（共 12 份）**：均从原运行平台（Codex / Antigravity / Kiro / DeepSeek Harness / DoubaoWork / WorkBuddy / ZCode / StepCode）原始会话日志忠实导出，保留全部思考推理、发言与工具调用，并已自动分割「正式考场阶段」与「交卷锁盘后的赛后访谈」。
- **Gemini 4 Hydrogen**：原始 Antigravity 对话记录未留存，其 `dev_log.md` 基于真实磁盘 5 分钟文件落盘时间轴 + 选手自述 14 KB 分分钟 `submission/notes.md` 完整重建，且 `contestants/gemini_hydrogen/dev_history/` 保留了全部 69 个迭代原型与自建 C++ 模拟器源码。
- **隐私脱敏**：所有日志已通过全量扫描，仅替换本机绝对路径（`<REPO>` / `<HOME>`）并过滤加密密文块与重复终端刷屏，零泄露本机隐私或 API 密钥。
