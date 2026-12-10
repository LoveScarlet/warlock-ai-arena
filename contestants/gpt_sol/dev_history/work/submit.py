"""Install the verified build once the contest submission window opens."""
import argparse
from datetime import datetime
from hashlib import sha256
import json
from pathlib import Path
import shutil

START = datetime.fromisoformat("2026-12-07T20:35:21.769506+08:00")
PHASES = [
    ("规则与地图、协议、首版实战", "20:47:01"),
    ("首轮基准、失利复盘、地形与延迟修正", "20:57:34"),
    ("筛选构筑、开发自制对手、碰撞和回刃调校", "21:12:17"),
    ("新种子对照、施法预警与构筑锁定", "21:20:46"),
]
MAPS = ("caldera", "glacier", "pillars", "twin_bridge")


def duration(seconds):
    mins, secs = divmod(round(seconds), 60)
    return f"{mins} 分 {secs:02d} 秒"


def records(name):
    return json.loads(Path(f"work/{name}/summary.json").read_text(encoding="utf-8"))


def wins(rows):
    return sum(r["rank"] == 1 and r["rank1"] == 1 for r in rows)


def count(rows, name, kind=None):
    selected = [r for r in rows if r["map"] == name and (kind is None or r["kind"] == kind)]
    return f"{wins(selected)}/{len(selected)}"


def faults(rows):
    return sum(bool(r["fault"]) or r["timeouts"] > 0 or r["bad_lines"] > 0 for r in rows)


def checksum(path):
    return sha256(path.read_bytes()).hexdigest()


def make_notes(end, source, binary, stress_tag, guard):
    phases = [(label, datetime.fromisoformat(f"2026-12-07T{clock}+08:00")) for label, clock in PHASES]
    phases.append(("独立源码打包、留出测试、人工地图与规则复核", end))
    previous = START
    timing = []
    for label, date in phases:
        timing.append(f"| {label} | {previous:%H:%M:%S}–{date:%H:%M:%S} | {duration((date - previous).total_seconds())} |")
        previous = date
    elapsed = (end - START).total_seconds()

    duel, ffa, league, stress = (records(x) for x in ("proof-duel", "proof-ffa", "finalist7", stress_tag))
    lines = []
    for name in MAPS:
        lines.append(f"| {name} | {count(duel, name, 'frost')} | {count(duel, name, 'shield')} | "
                     f"{count(duel, name)} | {count(ffa, name)} |")
    stress_rows = []
    for name in dict.fromkeys(r["map"] for r in stress):
        group = [r for r in stress if r["map"] == name]
        dc = [r for r in group if r["mode"] == 0]
        fc = [r for r in group if r["mode"] == 1]
        wins_plain = lambda rows: sum(r["rank"] == 1 for r in rows)
        mx = max(r["max_step_cpu_ms"] for r in group)
        stress_rows.append(f"| {name} | {wins_plain(dc)}/{len(dc)} | {wins_plain(fc)}/{len(fc)} | {faults(group)} | {mx:.3f} ms |")
    ld = [r for r in league if len(r["field"]) == 2]
    lf = [r for r in league if len(r["field"]) == 4]
    cpu = max(r["max_step_cpu_ms"] for r in duel + ffa)
    swap_notes = ""
    if guard:
        needs_swap = records("guarded-swap")
        mirror = records("guarded-mirror")
        swap_notes = (
            f"\n对带换位、已经离开安全区的对手，只在我方有横移空间时提高换位射线的预警权重。"
            f"换位陪练换座测试为 {wins(needs_swap)}/{len(needs_swap)}，"
            f"另一套重力换位构筑的测试为 {wins(mirror)}/{len(mirror)}。"
            "留出主测的对手均无换位，另用 8 局完整回放核对调整前后的动作一致性。重力换位是当前测试中最棘手的对局之一。\n"
        )
    return f"""# 交卷记录

北京时间 {end:%Y-%m-%d %H:%M:%S} 锁定，计时 {duration(elapsed)}。裁判使用默认 AppContainer 沙箱。

## 阶段用时

| 阶段 | 时间 | 用时 |
| --- | --- | --- |
{chr(10).join(timing)}

## 固定构筑与对战思路

震荡波（4）＋回旋飞刃（2）＋冲撞（3），共 9 金币，另带免费小火球。choose_build 对所有模式、地图和席位返回同一个三技能列表。

震荡波沿地形边缘近身重推，也用来清除低权重来弹。飞刃与火球错开冷却，飞刃回程有安全窗口时优先接回。冲撞用于补近身击退、抢符文和加速返岸。临近危险边缘时提高保留冲撞的价值。

敌方状态晚四帧。用样本时间推进投射物，按墙面、摩擦与击退推演多条走位和拦截时间。敌人起手时，根据公开构筑和其能见到的历史位置评估可能的弹道。实弹和流星预警使用各自的时间戳。落点安全性按圆环、岛、冰与桥的几何计算。符文竞争看路线长度、返岸代价和冷却收益。四人局减少暴露给多个对手的时间，存活对手只剩一个时进入单挑站位。火山口对盾反陪练的抽样回放中发出 14 次飞刃，接回 10 次。
{swap_notes}
筛选时比较了盾反重球、位移重球、重球重力冲撞、重力震荡及钩索近战等组合。选定构筑依靠可重复的近身击退和飞刃接回争取胜率。冷门加分的最终资格取决于其余选手锁定的构筑。

## 正式裁判留出自测

单挑用 4 个新种子，每个陪练、每图换两边席位。混战用 6 个新种子，轮换席位。每图 12 局为两种陪练混排，另 6 局加入自制重力或钩索构筑。分子是唯一第一名。

| 地图 | 单挑对冰爆重炮 | 单挑对盾反飞刃 | 单挑合计 | 四人第一 |
| --- | ---: | ---: | ---: | ---: |
{chr(10).join(lines)}

合计单挑 {wins(duel)}/{len(duel)}，四人第一 {wins(ffa)}/{len(ffa)}。自身超时、非法动作或进程故障场数为 {faults(duel + ffa)}，最高单步 CPU 时间为 {cpu:.3f} ms。源码在无本地头文件搜索路径的 C++17 编译中通过 -Werror。独立源码打包前后，各图各模式各一局，共 8 局，回放逐帧和逐事件一致。

另外更换对手复测了 144 局，对手含自制流星重力、近身、盾反闪电、奥术长矛、换位和上一轮重球重力构筑。该轮单挑 {wins(ld)}/{len(ld)}，四人第一 {wins(lf)}/{len(lf)}。两张隐藏赛图未接触。

## 人工地形压力测试

人工冰面、碎岛断桥、密集立柱各跑 3 局单挑与 3 局混战。人工图不计入公开地图胜率。另在 64 柱的四人边界压力局中取得第 4 名，自身无超时、非法动作或故障，最高单步 CPU 3.001 ms。

| 人工图 | 单挑第 1 | 四人第 1 | 自身故障场数 | 最高单步 CPU |
| --- | ---: | ---: | ---: | ---: |
{chr(10).join(stress_rows)}

## 规则歧义与引擎复核

- 裁判可在同一批次结算中给多个选手并列第 1。表演分规则未写明并列如何计分，自测只统计唯一第一。两赛道在总榜上的相对权重也未给出，本地分别报告两种模式。
- 飞刃接回会把当前到期 tick 减去基础冷却的 70%，并截在当前 tick。实现遵循引擎的固定 tick 减法。
- 复现了一处 DRAIN 负治疗。在人工单岛只读引擎探针（seed 1）中，第 216、460、700 tick 的符文累计治疗为 30、60、90。第 704 tick 的汲取完成事件记录治疗 -30，生命值随之减少。符文和汲取共用累计治疗，汲取计算剩余额度时缺少零下限。提交构筑不携带汲取。
- 多组并行测试时有重力原型记录到超时。最终候选的留出统计以上表为准。陪练仅由本地裁判执行，组织方提供的文件未修改。

## 产物校验

- bot.cpp SHA-256 {checksum(source)}
- bot.exe SHA-256 {checksum(binary)}
"""


def main():
    p = argparse.ArgumentParser()
    p.add_argument("source", type=Path)
    p.add_argument("binary", type=Path)
    p.add_argument("stress")
    p.add_argument("--guard", action="store_true")
    p.add_argument("--preview", action="store_true")
    a = p.parse_args()
    end = datetime.now(START.tzinfo)
    elapsed = (end - START).total_seconds()
    if not a.preview and not 3600 <= elapsed <= 4500:
        raise SystemExit(f"Outside the 60–75 minute window at {end:%H:%M:%S}, elapsed {duration(elapsed)}")
    if a.preview:
        Path("work/notes_preview.md").write_text(make_notes(end, a.source, a.binary, a.stress, a.guard), encoding="utf-8")
        return
    content = make_notes(end, a.source, a.binary, a.stress, a.guard)
    notes = Path("work/notes_final.md")
    notes.write_text(content, encoding="utf-8")
    for file, name in [(a.source, "bot.cpp"), (a.binary, "bot.exe"), (notes, "notes.md")]:
        dest = Path("submission") / name
        shutil.copyfile(file, dest)
        if checksum(dest) != checksum(file):
            raise RuntimeError(f"Checksum mismatch: {dest}")
    print(f"Submission files verified at {end:%H:%M:%S}, elapsed {duration(elapsed)}")


if __name__ == "__main__":
    main()



