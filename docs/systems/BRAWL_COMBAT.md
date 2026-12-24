# 淫人王第 2 步：战斗手感和对手战斗脑

依据《淫人王改造方案（第二版）》“战斗”一节（https://claude.ai/artifact/YUgp3Ye2PTQ2FFPVVoydtX）和数值模型 `claude/brawl-model` 1f751549（`docs/systems/BRAWL_MODEL.md`）。分支 `claude/brawl-combat`，从 `claude/brawl` 89b0ec213 起。

## 1. 旧模式怎么保住

- 所有改动都挂在 `FLDBrawlCombat`（`LDDemoContentDefinitions.h`）的开关上，开关只由乱斗覆盖层的 `combat` 段打开（`SourceData/Demo/Rulesets/brawl.json`，`Scripts/DemoRulesets.py` 的 `COMBAT` 表校验键、单位和上下限）。经典和练习目录里它是默认值，全部关闭，`AnyOn()` 为假。
- 战斗代码每一处新分支都先读开关；对手只在 `DUEL.Brain` 开、且是乱斗名册里的对手时才进战斗脑。
- 经典内容锁 `Scripts/ClassicRulesetLock.json` 不动，`python -B Scripts/DemoRulesets.py --check` 通过。
- 覆盖层里新增两个旧参数：走速 `UNIT.MoveSpeedCmPerSec` 300；每球开局劲 `MOMENTUM.Start` 100（方案写的是满血满劲，旧值 50）。`MOMENTUM.Start` 同时是脱战后劲慢慢回到的目标，所以乱斗里脱战也会回满。

## 2. 开关和数值（`combat` 段，单位见生成器）

| 开关 | 做什么 | 数 |
| --- | --- | --- |
| `DUEL.Projectile` | 方向弹飞行速度统一，牌的倍率保留 | 1400 cm/s |
| `DUEL.GroundDelay` | 地面落点至少延迟 | 0.5 s |
| `DUEL.Lock` | 锁定技能前摇至少 0.4 s（锁定大招 0.5 s），超出射程 60 cm 才落空，直接伤害 ×1（锁定的伤害代价在 `build.skills` 的行倍率里，见 BRAWL_MODEL.md §7） | |
| `DUEL.BasicReach` | 普攻出手时目标超出射程 +30 cm 就挥空 | |
| `DUEL.DashGuard` | 自带冲刺前 0.1 s 免伤 | |
| `DUEL.Parry` | 人人都有的架招（F 键）：窗口 0.4 s 接一下，不吃伤害和控制，打人的减速 30% 0.6 s；冷却 12 s；开着时自己不能出手，正在抬手的招会取消（按假动作收费）；接住立刻能还手；什么都没接到则 0.85 s 不能出手、移速减半 | |
| `DUEL.Whiff` | 伤害技能一出手就进收招，命中立刻取消：Q/W 0.25 s；E 到飞过对手或落地爆开后 0.75 s，期间不能出手、不能冲刺、移速减半。只放地面物的 E 按 Q/W 算；连发、返程、地面物的晚到命中都算命中 | |
| `DUEL.Feint` | 取消自己的技能前摇（S、冲刺、架招）：该技能 1 s 后才能再放，扣 5 点劲 | |
| `DUEL.Stagger` | 重击、第三拳、暴击让对手停步 0.15 s（不算控制：不推进硬控递减，不挡冲刺，免控时无效），减速 30% 0.4 s；同一目标 1.5 s 一次 | |
| `DUEL.Push` | E 自带 320 cm 推、第三拳 120 cm；推距 ×(0.5 + 1.5×掉血比例)，牌最多放大到 1.5 倍；梭哈不再放大距离 | |
| `DUEL.Health` | 最终生命上限 ×0.8 | |
| `DUEL.Brain` | 对手战斗脑（第 4 节） | |

## 3. 遥测和给界面的事件（`LogLDCombat` / `LogLDAI`）

- `LD_DUEL_CAST t src active slot face outcome took_ms whiff_ms`：每次学会的 Q/W/E 伤害技能出手后判一次，`outcome` 是 hit、parried、dashed、missed、walked。命中率就从这里算。
- `LD_DUEL_SWING outcome=walked|landed`：普攻出手时的距离复查。
- `LD_DUEL_PARRY outcome=open|caught|whiff`、`LD_DUEL_PARRY_REFUSED`（原因同时发给按键的玩家：提示一行，F 槽闪一下红框）、`LD_DUEL_GUARD`、`LD_DUEL_DASH`、`LD_DUEL_STAGGER`、`LD_DUEL_PUSH`。
- `LD_DUEL_RECOVER t src active slot pass_ms laid until`：收招开始。`LD_DUEL_PUNISH t body by source basic left_ms`：E 放空或架空的收招里挨的第一下，罚中率从这里算。`LD_DUEL_FEINT t src slot via left_ms paid`：取消前摇（via 是 stop、dash、parry）。
- 公开标记 `LDObservation::DuelOpen`（schema 53）：E 收招和架空收招期间，双方都看得见（红圈、前倾的姿势、头顶“空”）。
- `LD_AI_DUEL t contender answer threat flaw parry_refused`：对手每次回答一招（1 走出、2 冲刺、3 架招、4 毛病里的提前冲刺、5 来不及）。同一招连续走开只记第一次。
- 自己的 owner view（`FLDCombatOwnerView`，只在淫人王里有值，HUD 要显示）：`bDuelParry`（这个模式有架招）、`DuelParryReadyAtMs`（架招再次可用的权威时刻）、`DuelParryUntilMs`（窗口开着时到何时，关着为 0）、`DuelActLockUntilMs`（E 收招或架空后到何时不能出手，能走；命中会提前清零）。
- 界面可用：架招开着时身体带公开的 `ReflectWindow` 标记；接住时放 `CardParry` 特效；服务器侧另有 `ALDCombatDirector::DuelParryReadyAt` / `DuelActLockUntil`（对手用）；架招键是 F（`LDCombatDuel::ParryKeyName`）。

## 4. 对手战斗脑（`LDOpponentPolicy.cpp` “the duel brain”）

- 看招：`LDOpponentFrame::ReadDuelThreats` 只读人看得见的东西：对手的出手提示（锁定、方向弹、直线、自身范围、普攻和第几拳）、飞行中的技能、地面警示。
- 反应时间：每一招按名册的均值和标准差抽一次正态（稳定哈希，同一招同一结果），截在 [均值−2σ, 均值+3σ]，不低于 120 ms。对局里每 100 ms 决策一次，抽到的时间先减 50 ms 抵掉平均等待。普通难度：莽子 0.30、钉哥 0.31、风筝 0.35、老包 0.35、铁门 0.35、快手 0.42 秒，σ 0.08，漏看 0。
- 回答顺序：走得出去就走（锁定、普攻走出射程，直线和弹道侧移）；走不出去时，铁门先架招、别人先冲刺，冲刺不行再架招（要求打中时窗口还剩 60 ms）。轻拳不冲刺。自己在出手时只能架招。
- 留招：E 留着，等对手刚交过冲刺（4 s 内）、刚交过架招（10 s 内且窗口已关）、被定住或晕住、站在圈边 250 cm 内、身后 300 cm 有墙，或自己血低于 35%。快手不留。
- 冲刺留着回答，不拿来追（莽子除外）。
- 距离：拳脚 150、推人 250、元素 550、摆件 450、架招 220、快手 250 cm，且不超过手上这招的射程。远程族有招能放时站在自己的距离上，放完一招退 1.2 秒（快手不退，一直压），没招可放就上来挥拳，把劲打回来；推人族从圈中心一侧贴上去，让推的方向朝外。除莽子外，离边 150 cm 内先往里走（圈小于 300 cm 时取半径的一半）。
- 台边：落栏以后按 1.5 秒后的边界算位置；离那条线不到 40 cm，谁都先往里走。自己带位移的技能不会落到圈外。
- 各有各的三个技能：开局按名册的流派样本（`LDBreakoutPresets`）换好 Q/W/E 的出手方式（`LD_BRAWL_KIT`）。以前六个人用的都是默认的锁定 Q、投掷 W、方向 E。
- 惩罚：看到公开的“空”标记（E 放空、架空）后抽一次，抽中就在半个反应时间后全力上，E 不再留，够不着先冲刺。莽子 40%、钉哥 60%、风筝 50%、老包 50%、铁门 90%、快手 70%。
- 骗招：留着 E 时每 3 秒抽一次，抽中就出手，前摇走到 60% 收掉（对手的架招一亮也收），照付 1 秒重放和 5 点劲（`LD_DUEL_FEINT via=feint`）。莽子 5%、钉哥 15%、风筝 20%、老包 10%、铁门 0、快手 35%。
- 记骗招：同一场里，某个技能被看到中途收掉几次，对它前摇的回应就按 100、75、50、40% 打折。真放出来的弹道是新的一招，照常回应。
- 收招时不出手也不冲刺，走开。
- 各人的打法：莽子两次技能之间必有一拳；钉哥等推线能推到边时放 E；老包地面技能落下 2.5 秒内放锁定 E；铁门靠 90% 的惩罚；快手靠 35% 的骗招。
- 上面的惩罚、骗招、记骗招幅度是设计起始值，没有计算依据，按 AI 对打校准。
- 一球打到 18 秒（方案里栏杆落下的时刻）以后，所有人都压上：不留 E，不保持距离。
- 不撤退：乱斗里血低也打。
- 毛病（模型的 `share` 是被利用时丢掉的输出份额，不是概率，所以毛病每次都发作）：
  - 莽子 edge_chase：追到圈边也不停，冲刺拿来追。
  - 钉哥 predictable_route：你站在圈中间 200 cm 内时，他总往同一边绕，技能不打提前量。
  - 风筝 early_dash：被逼到边上、你进到 300 cm 内，马上把冲刺交掉往中间跑。
  - 老包 stays_home：守住出生那块地方：人进到 450 cm 内就正常打，人不进来就回原地等 6 秒，再把阵地挪到人旁边；缩圈让那块出了圈就跑到中间。
  - 铁门 fixed_parry：每一招都在固定反应时间架招，不管打中时窗口还在不在，能骗。
  - 快手 dry_spell：劲付不起任何技能时，3 秒什么技能都不放，只会挥拳。

## 5. 自己做的小决定（可改）

- `combat` 段和 `rules` 段分开，避免和主线的覆盖层格式改动打架。
- 架招不是可改键位的新动作，F 键只在乱斗世界、F 上没有别的绑定时生效，所以经典的键位表和设置不变。
- 空招的统计按每次出手定时判（弹道按射程/速度 +150 ms，返程加倍；地面按延迟、跳和冲按行程 +150 ms；其余 150 ms），连发的后续弹算在同一次里。收招不等这个判定。
- E 带了自带推力就算重招，锁定 E 的前摇按已有规则到 0.5 s。
- 对手看对方有没有冲刺是按速度判的（超过最高走速 2.5 倍、至少 900 cm/s）；带“被推”公开标记的 0.25 秒内不算。

## 6. 实测（`RunDemoOpponentCheck.ps1 -Brawl`，每批 15 场赛事，全部对手互打）

| 批次 | 提交 | 一球中位 | 35 秒封顶 | 六人胜率 | 技能命中 |
| --- | --- | ---: | ---: | --- | ---: |
| 开关全关（`-LDDuelOff`） | 87ce1dd85 | 14.9 s | 1.2% | .43–.56 | 没有记 |
| 全开，修远程打法之前 | 59f3ccf9c | 24.0 s | 32% | .26–.80 | 38% |
| 全开，修远程打法之后 | 157543e4d | 18.4 s | 4.6% | .38–.61 | 39% |

- 命中率没到方案的 45–60%：锁定 48%、方向弹 44%、地面 26%。
- 封顶 4.6% 只是刚过 5% 的线。

## 7. 还没做 / 没验证

- 满劲（`MOMENTUM.Start` 100）和离线模型的数值合进 claude/brawl（a147b586c）后已编译并跑过 3 场遥测（全部对手互打，127 球）：一球中位约 22 s，35 秒封顶 15%（19 球），比上表最后一行差。只有 3 场，没有逐项拆开是哪处改动造成的，等 brawl-duel 合并后按 15 场重测。
- 圈的缺口在第 4 步，出界率现在验证不了；莽子和钉哥的毛病也要到那时才真正吃亏。
- 没有真人实机打过。好不好玩以 Shun 实玩为准，这里只保证规则和测试。
