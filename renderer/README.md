# 渲染与回放工具说明（Browser 2D/3D + Blender HD-2D）

本仓库提供两套完全开源的观战与视频渲染方案：

## 方案 A：零安装浏览器回放（推荐日常复测）

直接用浏览器打开 `workspace/` 目录下的静态 HTML（或用 `python -m http.server` 起本地静态服务以避免部分浏览器本地文件跨域限制）：
- **`workspace/viewer.html`**：轻量 2D 战术视图（支持暂停、倍速、拖进度条、显示弹道与血条）
- **`workspace/viewer_3d.html`**：Three.js 实时 3D 渲染（自带火山岩/浮冰/木桥/岩浆贴图与术士精灵）
- **`workspace/spell_showcase.html`**：18 项技能交互演示页

将 `tournament/selected_replays/*.txt` 或 `workspace/match.py` 生成的任意回放 `.txt` 拖入页面即可播放。

---

## 方案 B：HD-2D 影视级渲染管线（Blender 3D + Python VFX）

视频正片同款的 **1080p HD-2D（体素角色 3D 骨架动画 + 熔岩/冰面/石柱 PBR 场景 + 2D 粒子/拖尾/弹反特效合成）** 渲染脚本已全部解耦并打包在当前 `renderer/` 目录（无任何本机硬编码路径）。

### 依赖准备
1. **Blender 4.2+ / 5.x**（需要可从命令行调用 `blender --background`）
2. **FFmpeg**（用于将渲染序列合成 MP4）
3. **Python 依赖**：
   ```bash
   pip install -r requirements.txt
   ```

### 核心文件说明
- `renderer/voxlib/`：自包含体素小人基础库（`voxchars/`、`voxkit.py`、`geom.py`、`vox_warlock.py`）
- `renderer/blender_hd2d_core.py`：Blender 3D 场景与 10 关节术士体素角色动画内核
- `renderer/render_hd2d_bg.py`：从 `.txt` 回放文件驱动 Blender 渲染 3D 底片帧序列与相机轨迹 `cam_track.json`
- `renderer/compose_hd2d_vfx_v3.py`：锁定版 V3 2D 粒子/光效/弹道/血条/HUD 合成与音效生成管线
- `renderer/compose_hd2d_v4_director.py`：支持动态跟拍镜头、局部慢放与大尺寸熔岩重球特效的 V4 导演版合成器

### 典型两步渲染流程
```bash
# 第 1 步：用 Blender 渲染 3D 底片帧序列与相机追踪 JSON
blender --background --python renderer/render_hd2d_bg.py -- \
  --replay tournament/selected_replays/19_neon_dominates_opus.txt \
  --out-dir ./render_out/bg \
  --width 1920 --height 1080 --fps 30

# 第 2 步：叠加 V3 特效、粒子、HUD 并合成 MP4（具体参数可运行 --help 查看）
python renderer/compose_hd2d_vfx_v3.py --help
```
