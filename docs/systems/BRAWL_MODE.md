# 淫人王模式（主线）

依据《淫人王改造方案（第二版）》（https://claude.ai/artifact/YUgp3Ye2PTQ2FFPVVoydtX）。旧玩法一个参数都不动，仍是房间默认；淫人王是房间里新增的一个可选模式。擂台地图与外观见 `docs/systems/BRAWL_ARENA.md`。

## 1. 怎么进

1. `.\Scripts\BuildEditor.ps1` 编译（或 `.\Scripts\Verify.ps1 -Rules Auto`）。
2. `.\Scripts\OpenStandalone.ps1 -HostRoom` 开一个房间（直接进 `L_Demo` 的大厅）。
3. 大厅底栏的 **淫人王** 开关点成“开”（房主才能切；人数超过 6 时不可选）。开始按钮变成“进入擂台”。
4. 点“进入擂台”：整个房间切到 `/Game/Lockdown/Brawl/Maps/L_BrawlArena`，空位由名册对手补满 6 人。
5. 打完冠军战出结算；“回到大厅”把房间带回 `L_Demo`，淫人王仍然选着。

## 2. 旧模式怎么保住

- 规则集 `ELDRuleset`（Classic / Practice / Brawl）跟着世界走：`L_Demo` 是 Classic，`/Game/测试关卡` 是 Practice，擂台是 Brawl。
- 淫人王的数值是一层覆盖：`SourceData/Demo/Rulesets/brawl.json` 的 `parameters` 只能改旧表里已有的参数（同单位、值必须不同），`rules` 是淫人王自己的规则。`Scripts/DemoRulesets.py` 把它编成 `Content/Lockdown/Data/Demo/ruleset_brawl.json` 和原生哈希 `LDDemoRulesetContract.h`。旧的 `demo_content.json`、它的哈希和清单一个字节不变。
- 数字锁：`Scripts/ClassicRulesetLock.json` 记着旧模式 parameters / formulas / policies / character / abilities / stats / cards / recipes / progression 的摘要，离线契约每次都核对。旧数值确需修改时用 `python -B Scripts/DemoRulesets.py --rebaseline-classic "原因"` 明确重定。
- 代码上，旧模式走的分支不变：原来 `IsVFXTestMode()` 的通用判断换成 `IsDirectFieldMode()`（Classic 为假、Practice 为真，和原来完全一样），淫人王另走 `ALDBrawlGameMode` 的钩子（`AdvanceModeWorld`、`CloseModeIfDue`、`NoteModeDeath`、`ModeSpawnPoint`、`ModeIsolationGroup`）。

## 3. 第 1 步做了什么

| 项 | 实现 |
| --- | --- |
| 回合 | 6 回合：1–5 循环赛（圆桌法，6 人 5 回合人人相遇一次），第 6 回合名次战 1v2、3v4、5v6 |
| 一回合 | 选牌窗 → 三场同时开打 → 结算 3 秒 |
| 选牌窗 | 第 1 回合 45 秒、之后 30 秒；真人手上没有待选牌（且已过 3 秒）时提前结束。第 1 回合 4 次选牌（开局那一张算第一张），之后每回合 2 次；上一场输的人第一组四选一并多 1 次重抽；第 2 回合起每人每回合 1 次重抽 |
| 一场 | 先拿 2 次击倒（名次战第一场先拿 3 次，榜首带 1 次）。击倒 = 血打空 |
| 一球 | 击倒后双方回到两端，满血满劲、冷却清零，保护 4 秒后再开；35 秒到点剩余生命比例高者拿下，比例相同这一球作废重开 |
| 战绩 | 胜场 → 并列者之间的相互胜负 → 净击倒 → 每球结束时剩余生命之和 → 座位序 |
| 成长 | 全员固定 8 级，Q/W/E 开局全开，8 级的点数按属性顺序平均分；击倒不给经验 |
| 对手 | 名册第一版 6 人（`LDBrawlRoster`）：名字、打法族、固定的流派目标（`LDBreakoutPresets`），选牌按流派加分。现有战斗逻辑不改 |
| 擂台 | 第 1 步是栏杆围成的平圈：没有缺口、柱子、落栏杆和缩圈（`SetState` 每帧按此写）。三块擂台各在独立院子里，并各有一个隔离组 |
| 迷雾 | 覆盖层把 `VISION.RadiusCm` 设为 4200 cm，盖住整个 29 m 院子 |
| 显示 | `ALDBrawlBoard` 复制战绩板；HUD 顶部一行写回合、选牌倒计时、本场对手和比分，下面一行是名次表 |

## 4. 遥测（`LogLDMatch` / `LogLDGrowth`）

- `LD_BRAWL_ARENA_READY`、`LD_BRAWL_ROSTER`、`LD_BRAWL_BUILD`
- `LD_BRAWL_ROUND_START`（配对与目标）、`LD_BRAWL_OFFERS`（每人这一窗的牌数、是否输家、重抽）、`LD_BRAWL_FIGHT`（选牌窗用了多久）
- `LD_BRAWL_KO`、`LD_BRAWL_BALL`（每球用时、结束方式 ko / cap / cap_tie / left、比分、双方剩余生命）、`LD_BRAWL_DUEL`
- `LD_BRAWL_ROUND_END`（名次表）、`LD_BRAWL_RESULT`（冠军与全部名次）
- 每次选牌的候选与结果沿用已有的卡牌日志。

## 5. 自己做的小决定（可改）

- 出界判负没做：第 1 步栏杆一直在，只有血打空算击倒；落栏杆、缺口、缩圈和出界按方案排在后面的步骤。
- 35 秒比血相同时重开这一球。双方都从满血开始，比例相同就是伤害相同，方案里“再看伤害”的规则在这里没有区别。
- 有人中途离开：他这一球判负，之后每球都判负。
- 选牌窗里身体就站在新擂台的入场点上（受保护）；开打时再整体重站一次，让刚装上的牌和冷却生效。
- 名册名字是占位，台词、性情和毛病是后面的内容工作。
- 战绩板和对手标签走单独的复制 Actor，不改大厅和对局视图的结构。

## 6. 还没做 / 没验证

- 方案第 1 步里“每次技能出手是命中、被走开、被冲刺躲还是被架”的遥测还没加。
- 打法族按对手的选牌偏好生效；反应时间、留招、距离、圈边意识、按毛病犯错是对手线程的新逻辑，第 1 步没有。
- 选牌窗里“看对手的全部牌和历史战绩”的面板还没做，HUD 只写出对手名字和打法族。
- 2、4、8 人赛制、冠军战栈桥、后街排行都在后面的步骤。
