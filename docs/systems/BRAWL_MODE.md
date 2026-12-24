# 淫人王模式（主线）

依据《淫人王改造方案（第二版）》（https://claude.ai/artifact/YUgp3Ye2PTQ2FFPVVoydtX）。旧玩法一个参数都不动，仍是房间默认；淫人王是房间里新增的一个可选模式。擂台地图与外观见 `docs/systems/BRAWL_ARENA.md`。

## 1. 怎么进

1. `.\Scripts\BuildEditor.ps1` 编译（或 `.\Scripts\Verify.ps1 -Rules Auto`）。
2. `.\Scripts\OpenStandalone.ps1 -HostRoom` 开一个房间（直接进 `L_Demo` 的大厅）。
3. 大厅底栏的 **淫人王** 开关点成“开”（房主才能切；人数超过 6 时不可选）。开始按钮变成“进入擂台”。
4. 点“进入擂台”：整个房间切到 `/Game/Lockdown/Brawl/Maps/L_BrawlArena`，空位由名册对手补满 6 人。有真人时坐不满六个对手，谁缺席每局抽一次（`LDBrawlRoster::EntryOfSeat`）；以前固定按名册顺序坐，单人开局永远碰不到快手。
5. 打完冠军战出结算；“回到大厅”把房间带回 `L_Demo`，淫人王仍然选着。

## 2. 旧模式怎么保住

- 规则集 `ELDRuleset`（Classic / Practice / Brawl）跟着世界走：`L_Demo` 是 Classic，`/Game/测试关卡` 是 Practice，擂台是 Brawl。
- 淫人王的数值是一层覆盖：`SourceData/Demo/Rulesets/brawl.json` 的 `parameters` 只能改旧表里已有的参数（同单位、值必须不同），`rules` 是淫人王自己的规则。`Scripts/DemoRulesets.py` 把它编成 `Content/Lockdown/Data/Demo/ruleset_brawl.json` 和原生哈希 `LDDemoRulesetContract.h`。旧的 `demo_content.json`、它的哈希和清单一个字节不变。
- 数字锁：`Scripts/ClassicRulesetLock.json` 记着旧模式 parameters / formulas / policies / character / abilities / stats / cards / recipes / progression 的摘要，离线契约每次都核对。旧数值确需修改时用 `python -B Scripts/DemoRulesets.py --rebaseline-classic "原因"` 明确重定。
- 代码上，旧模式走的分支不变：原来 `IsVFXTestMode()` 的通用判断换成 `IsDirectFieldMode()`（Classic 为假、Practice 为真，和原来完全一样），淫人王另走 `ALDBrawlGameMode` 的钩子（`AdvanceModeWorld`、`AdvanceModeTransactions`、`ModeActionsOpen`、`NoteModeDamage`、`CloseModeIfDue`、`FillModeResult`、`NoteModeDeath`、`ModeSpawnPoint`、`ModeIsolationGroup`）。

每次改动擂台代码后，除了数字锁，还要让旧玩法真的从房间开一局：`.\Scripts\RunDemoOpponentCheck.ps1 -BotMatch`。2026-12-24 起有一段时间旧玩法带 AI 开不了局（按“场景布局”跳过营地名单，而经典地图自己也是场景布局），数字锁和规则测试都没有发现。

## 3. 第 1 步做了什么

| 项 | 实现 |
| --- | --- |
| 回合 | 6 回合：1–5 循环赛（圆桌法，6 人 5 回合人人相遇一次），第 6 回合名次战：3v4、5v6 先同时打，冠军战 1v2 等它们打完单独打，其他人观战，打完立刻加冕，不再停 8 秒结算 |
| 一回合 | 选牌窗 → 三场同时开打 → 结算 3 秒 |
| 选牌窗 | 第 1 回合 45 秒、之后 30 秒；在线真人手上都没有待选牌（且已过 3 秒）时提前结束。构筑（选牌、重抽、跳过、装卸、换招式、卖牌、加点）只在这个窗口里能改，开打到结算一律拒绝（`BrawlFight`）；商店和洗点整局不开。窗口结束时谁还有没选的牌，按对手的选牌打分替他选好并装上（`AutoPickBrawl`，日志 `LD_BRAWL_AUTO_PICK`），然后才开打。第 1 回合 4 次选牌（开局那一张算第一张），之后每回合 2 次；上一场输的人第一组四选一并多 1 次重抽；第 2 回合起每人每回合 1 次重抽 |
| 一场 | 循环赛先拿 2 次击倒，名次战 3v4、5v6 先拿 1 次（`BRAWL.PlacementWins`），冠军战先拿 3 次，榜首带 1 次。击倒 = 血打空 |
| 一球 | 只有球开着（`EBall::Live`）时才能普攻、放技能、冲刺、架招和受伤，其他时候请求按“还没开始”拒绝且不花费任何东西（`ModeActionsOpen`）。分出结果后先收尾 1.5 秒（`BRAWL.BallFinishSec`，`EBall::Finish`，战绩板 `Ball`=5）：双方留在原地，倒地和胜者动作能看完，飞行物、地面、牵连、标记全部清掉；然后双方回到两端，满血满劲、冷却清零。从击倒到下一球共 4 秒（`BRAWL.BallResetSec`，含收尾）；两人换边；出界也算击倒，见「台边」 |
| 发牌 | 第一手是三个打法族里选一个（`BrawlFamily`，不能跳过）：换上本族的三个技能，拿到并装上核心牌；这一窗其余的牌选完族才发。之后每组第一张有 `BRAWL.FamilyBias` 的概率从本族出，其余从全池出；再来一张就凑成配方的牌权重 ×2；`build.banned_cards` 的 26 张不出（多半是单挑里没用的牌）。对手开局直接拿自己的族。族、核心牌、技能和本族牌都在 `brawl.json` 的 `families` |
| 战绩 | 胜场 → 并列者之间的相互胜负 → 净击倒 → 每球结束时剩余生命之和 → 座位序 |
| 成长 | 全员固定 8 级，Q/W/E 开局全开，8 级的点数按属性顺序平均分；击倒不给经验。开局逐个座位核对：去掉牌以后等级、点数和 11 项投影属性必须完全一样，身体的血量和射程必须等于自己那套构筑算出来的（`LDBrawlStart`）；不一样时写 `LD_BRAWL_START_UNEQUAL`，非 Shipping 版直接停掉这局 |
| 对手 | 名册第一版 6 人（`LDBrawlRoster`）：名字、打法族、固定的流派目标（`LDBreakoutPresets`），选牌按流派加分。现有战斗逻辑不改 |
| 擂台 | 四个缺口、四根柱子，18 秒落栏、之后缩圈，见「台边」。三块擂台各在独立院子里，并各有一个隔离组 |
| 迷雾 | 覆盖层把 `VISION.RadiusCm` 设为 4200 cm，盖住整个 29 m 院子 |
| 显示 | `ALDBrawlBoard` 复制战绩板；HUD 顶部一行写回合、选牌倒计时、本场对手和比分，下面一行是名次表 |

## 台边（第二轮审计第 4 条）

| 项 | 规则 | 在哪 |
| --- | --- | --- |
| 栏杆在时 | 四个缺口和四根柱子从开球就在。自己走、冲、跳、闪最远到离圈心 672 cm，走不出缺口；被推、被拉、被击退不受这个限制 | `LDBrawlArena::HoldInside`，权威端和本机预测用同一条（`ULDCharacterMovementComponent::RingHold`）；跳跃、拴绳、换位、闪现走 `ALDGameMode::BoundTravel` / `ArenaBlocksTeleport` |
| 落栏 | 开打 18 秒（`BRAWL.RailDropSec`），之后整圈都是边，自己走出去也算 | `ALDBrawlGameMode::AdvanceRing` |
| 缩圈 | 落栏后 17 秒内（`BRAWL.ShrinkSec`）从 700 匀速缩到 120（`BRAWL.ShrunkRadius`） | `BoundaryOf` |
| 出界 | 脚下圆心越过边界就输掉这一球，不看血。两人同时出界，超出更多的输；一样多，血少的输 | `JudgeRingOut` |
| 最后一场 | 另外两场都分出胜负后，还在打的那场立刻落栏缩圈，它之后的每一球也从开球就落栏 | `IsLastDuel` |
| 换边 | 每打完一球，两人的入场点对调 | `EntrySideOf` |
| 技术保险 | 60 秒（`BRAWL.BallCapSec`）。圈早已缩完，正常到不了；到了写错误日志 `LD_BRAWL_BALL_CAP`，血多的拿下，血一样则离圈心近的拿下 | `AdvanceRing` |

战绩板给界面的字段：每场的 `RailDropAtMs`（这一球哪一刻落栏），规则里的 `RailDropMs`、`ShrinkMs`、`ShrunkRadiusCm`，结束方式 `LastEnd` 8 = 出界。倒计时应当显示到落栏，再显示缩圈，不显示 60 秒。

## 4. 遥测（`LogLDMatch` / `LogLDGrowth`）

- `LD_BRAWL_ARENA_READY`、`LD_BRAWL_ROSTER`、`LD_BRAWL_BUILD`
- `LD_BRAWL_ROUND_START`（配对与目标）、`LD_BRAWL_OFFERS`（每人这一窗的牌数、是否输家、重抽）、`LD_BRAWL_FIGHT`（选牌窗用了多久）
- `LD_BRAWL_KO`、`LD_BRAWL_BALL`（每球用时、结束方式 ko / ring_out / left / cap、比分、双方剩余生命）、`LD_BRAWL_RINGOUT`（谁出界、栏杆在不在、被推还是自己走、边界半径、超出多少、剩余生命）、`LD_BRAWL_HURRY`（最后一场提前落栏）、`LD_BRAWL_DUEL`
- `LD_BRAWL_ROUND_END`（名次表）、`LD_BRAWL_RESULT`（冠军与全部名次）
- 每次选牌的候选与结果沿用已有的卡牌日志。

### 加速遥测入口（DEV）

```powershell
.\Scripts\RunDemoOpponentCheck.ps1 -Brawl -MatchCount 3
```

- 直接开擂台，房主让座去候补席（`-LDBrawlHostAI`），六个名册对手打满六席；固定 60 步/秒、不渲染，一场赛事约 1 分钟墙钟时间；赛事出结果后进程自己退出（`-LDBrawlExitOnResult`）。
- `-FromRoom`：从普通房间开始，房主走玩家同一条路（淫人王开关、准备、进入擂台），传送到擂台后自己占一席（不操作）。
- 每场一个 `BrawlNN.log`；`Scripts/SummarizeBrawlTelemetry.py` 写 `BrawlSummary.json`（每场冠军、名次、球数、结束方式、每球用时中位数；每个对手的胜率、击倒比、平均名次）。只描述，不判平衡。
- 记作对手遥测预算（每个提交 2 次）。

### 第 1 步基线（2026-12-24，提交 2a52daee5）

`Artifacts/20261224-153135-124-DemoOpponent-Telemetry-Brawl/BrawlSummary.json`（本机，Artifacts 不进仓库）。三场赛事 54 场对决、121 球：120 球击倒、1 球 35 秒封顶、没有平局重开；每场赛事中位每球 11.0 / 12.2 / 16.7 秒。三场冠军各不相同（莽子、钉哥、快手）。

| 对手 | 胜率 | 击倒 | 平均名次 |
|---|---|---|---|
| 钉哥（推人撞墙） | 0.78 | 31-11 | 2.0 |
| 莽子（拳脚） | 0.61 | 26-16 | 3.0 |
| 快手（快手） | 0.44 | 17-25 | 3.0 |
| 风筝（元素） | 0.44 | 20-21 | 4.3 |
| 老包（摆件阵地） | 0.39 | 16-23 | 4.3 |
| 铁门（架招反打） | 0.33 | 14-28 | 4.3 |

三场样本太小，只够做第 2 步前后的对照基线，不是平衡结论。

## 5. 自己做的小决定（可改）

- 35 秒比血和平局重开已经不会发生：球只以击倒、出界或离场结束。赛事表里的平局规则（`FLDBrawlTournament::TieLimit`）还在，但没有入口会用到它。
- 有人中途离开，或断线超过 `LIFE.DisconnectSettleSec`：他这一球判负，之后每球都判负；断线的人重连后从下一球接着打。选牌窗和结算不等断线的人。
- 站位被挡住：每秒记一条 `LD_BRAWL_PLACE_BLOCKED`；1 秒后改用入场点旁边最近的空位；10 秒还站不上就带原因停下对局，不会无声卡住。
- 名次表在进入结算的那一刻就计入本回合（`FLDBrawlTournament::TallyRound`）。冠军战没有结算：1.5 秒收尾一过就计入并关局。
- 选牌窗结束时，如果还有在场真人的机器没加载完特效，就再等，最多 20 秒（`LDBrawlLoad::MaxWaitMs`），超时照常开打；同一名玩家一局最多等一次。等待时战绩板 `bWaitingForLoad` 为真、`StageEndsMs` 为 0。日志：`LD_BRAWL_EFFECTS_READY`、`LD_BRAWL_LOAD_WAIT`、`LD_BRAWL_LOAD_WAIT_END`。
- 3v4、5v6 只打一次击倒是协调在 2026-12-24 定的，为的是缩短冠军战前的等待；Shun 没有就这条表过态，不满意时改回。名次只看这两场谁赢，不看净击倒，所以排名算法不变；改回 2 次只需改 `BRAWL.PlacementWins`。2026-12-24 实测冠军战前的等待：先拿 2 次时 4 届为 49、57、69、79 秒，先拿 1 次后 5 届为 25、26、40、40、40 秒（游戏时间，电脑对局，那时一球最长 35 秒）；改成落栏缩圈以后 3 届为 22、23、26 秒。
- 冠军战最后打是协调在 2026-12-24 按画面审计定的，Shun 还没有确认，可以改回同时打（`ALDBrawlGameMode::IsFinalWaiting`）。等待时公开战绩板上 0 号擂台的 `Ball` 是 0（Idle），开打时记 `LD_BRAWL_FINAL_START`。
- 观战：自己的对决打完（收尾 1.5 秒后），或在等冠军战，身体离场，画面自动跟一座还在打的擂台；先看下一回合要碰到的那个人（循环赛的对阵是定好的），他没在打就看下一座；那一场打完换到下一座，都打完就停在最后一座，直到下一回合。服务器把被跟的人那份合法画面发给观战的人（和候补席同一条路，`ALDGameMode::ModeWatchFocus`、`ALDVisionDirector::PublishWatchers`），客户端用 `ALDPlayerController::IsWatching()` 判断，`BenchFocus` 是被跟的人。换场接口是 `CycleBrawlWatch(bNext)`，按键由界面加。
- 选牌窗里身体就站在新擂台的入场点上（受保护）；开打时再整体重站一次，让刚装上的牌和冷却生效。
- 离线模型定的构筑规则（一发封顶 1.5 倍、一次一张放大牌、Q/W/E/本体各 3 张、牌价减半等）写在 `brawl.json` 的 `build` 段，由服务器执行；每一项在哪生效见 [BRAWL_MODEL.md](BRAWL_MODEL.md) §7。装满时拒绝原因是 `SlotFull` / `AmpFull`，界面写“这个位置装满了 3/3”或“这个技能已经有一张放大牌”；选到放不下的牌先进背包，拖到一张已装的牌上换下它。
- 从擂台回房间时，房间原来的电脑对手数一起带回来（`?LDRoomAI=`）。
- 名册名字是占位，台词、性情和毛病是后面的内容工作。
- 战绩板和对手标签走单独的复制 Actor，不改大厅和对局视图的结构。
- 擂台里不刷营地和练功木桩；对手只打本轮对决的对手（读公开战绩板），沿用现有战斗逻辑。
- 回合之间的结算（战绩表）停 8 秒（`BRAWL.RoundSettleSec`），所有在场真人都按了跳过就提前结束（`ALDPlayerController::SkipBrawlSettle`，界面按钮由界面线程加）。

## 6. 还没做 / 没验证

- 方案第 1 步里“每次技能出手是命中、被走开、被冲刺躲还是被架”的遥测还没加。
- 打法族按对手的选牌偏好生效；反应时间、留招、距离、圈边意识、按毛病犯错是对手线程的新逻辑，第 1 步没有。
- 选牌窗里“看对手的全部牌和历史战绩”的面板还没做，HUD 只写出对手名字和打法族。
- 2、4、8 人赛制、冠军战栈桥、后街排行都在后面的步骤。
