# 开发指南

按章节查阅，不需要通读。协作约束见 [AGENTS](../AGENTS.md)，产品规则见 [App Spec](APP_SPEC.md)。

## 按任务读取系统手册

| 工作 | 手册 |
| --- | --- |
| 关卡、地编、美术、TA 与场景相关功能（必读） | [关卡创作自由与开发约束](LEVEL_AUTHORING_CONTRACT.md) |
| 会话、Lobby、联机、时间线与休息、终局、运行日志 | [架构与网络](systems/ARCHITECTURE_AND_NETWORKING.md) |
| 输入、订单、寻路、位移、镜头、本地设置 | [移动、输入与镜头](systems/MOVEMENT_INPUT_AND_CAMERA.md) |
| 伤害、属性、冷却、元素、白板技能合成 | [战斗与成长](systems/COMBAT_AND_GROWTH.md) |
| 经验、奖励、牌候选、构筑命令、事务 | [成长事务](systems/GROWTH_TRANSACTIONS.md) |
| 对手 AI | [对手 AI](systems/OPPONENT_AI.md) |
| 视野、HUD、构筑页、设置 | [视野与 UI](systems/VISION_AND_UI.md) |
| 世界空间特效 | [VFX 手册](systems/VFX.md) |
| 声音、动作、打击感 | [音频、动画与打击感](systems/AUDIO_AND_FEEL.md) |
| 第三方素材授权与存放 | [第三方素材](systems/THIRD_PARTY_ASSETS.md) |
| 地形、碰撞、营地、世界数据、资产 | [世界与数据管线](systems/WORLD_AND_DATA_PIPELINE.md) |
| 检查与场景覆盖、共用机器 | [验证手册](systems/VERIFICATION.md) |
| 打包、版本、PR 检查、runner | [CI 与发布](systems/CI_AND_RELEASE.md) |
| 构筑评估实验 | [构筑评估 Harness](systems/BUILD_EVALUATION.md) |

跨域语义在[共享契约](demo/SHARED_CONTRACTS.md)，数值在 `SourceData/Demo/content.json`（读法见[内容与数值](demo/CONTENT_AND_BALANCE.md)）。

## 环境与首次启动

平台基线在 [PlatformLock.json](../Config/PlatformLock.json)，环境检查由 [Preflight.ps1](../Scripts/Preflight.ps1) 执行。

```powershell
git lfs install
git lfs pull                     # 新工作区的 Content 只有 LFS 指针
# 在根目录 .env 写 LD_UE_ROOT="<UE 5.9.0 安装目录>"（已忽略）
.\Scripts\Preflight.ps1
.\Scripts\BuildEditor.ps1        # 编辑器、规则测试与 -game 都只需要它
.\Scripts\OpenStandalone.ps1     # 前端；-HostRoom 直接以房主进入 L_Demo
.\Scripts\OpenEditor.ps1        # 对当前工作区做增量构建，成功后再打开编辑器
```

- 引擎解析与错误边界见 [Resolve-LDEngine](../Scripts/Common.ps1)。
- 修改反射类前先关闭编辑器。`BuildGame.ps1` 只用于里程碑检查。
- 仓库的 `unreal-mcp`（`.mcp.json`）由编辑器插件在 `127.0.0.1:8000` 提供，只在 `OpenEditor.ps1` 打开的编辑器运行时可连；它改的是那个编辑器打开的工作区。
- 无头编辑器 Python 用于临时的地图与资产排查或批量处理，不需要重编 C++。`PythonScriptPlugin` 和 `EditorScriptingUtilities` 只在 Editor 目标启用，不进打包版。
  脚本放在会话目录或 `Artifacts`，不进仓库；已经打开编辑器时优先用 `unreal-mcp`。
  真实移动、寻路和联网权威的回归门禁仍然写 C++ 规则测试。

  ```powershell
  . .\Scripts\Common.ps1; $ue = Join-Path (Resolve-LDEngine) 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
  & $ue "$PWD\Lockdown.uproject" -run=pythonscript -script="<脚本绝对路径>" -unattended -nullrhi   # 读写资产、加载地图、查导航
  & $ue "$PWD\Lockdown.uproject" -unattended -nullrhi -ExecCmds="py <脚本>" `
      -ini:Engine:[/Script/EngineSettings.GameMapsSettings]:EditorStartupMap=/Engine/Maps/Entry `
      -ini:EditorPerProjectUserSettings:[/Script/ModelContextProtocolEngine.ModelContextProtocolSettings]:bAutoStartServer=False   # 需要射线或重叠检测
  ```

  commandlet 不 tick 世界，射线和重叠检测都会返回空。需要这类检测时改用 `-ExecCmds="py ..."` 启动编辑器：
  先用 `unreal.register_slate_post_tick_callback` 等到探测点能打到碰撞再扫描，结束时调用 `unreal.SystemLibrary.quit_editor()`。
  自动化和 `-game` 启动都带 `-DisablePython`，跳过约 3 秒的 Python 初始化。

## 验证

在根目录运行：

```powershell
.\Scripts\Verify.ps1                       # 按改动决定跑什么
.\Scripts\Verify.ps1 -Plan                 # 只列出会跑的检查（-Json、-Paths 可模拟）
.\Scripts\Verify.ps1 -Filter <测试全名>     # 另跑这些规则测试（只写本批新增或改过的测试全名）
.\Scripts\Verify.ps1 -Rules Auto           # 按 include 闭包跑有界的受影响规则
.\Scripts\RunChain.ps1 -Filter <测试全名> -Scenario Vision   # 构建 → 定向测试 → 场景，一条命令
python -B .\Scripts\CheckDocs.py --json    # 机读文档诊断
```

实际选择以 `Verify.ps1 -Plan -Json` 的输出为准，不在文档维护第二份分流表。实现见[本地选择器](../Scripts/LocalVerification.py)和 [CI 选择器](../Scripts/CIChangeScope.py)；无法由改动路径决定的场景选择见[验证手册](systems/VERIFICATION.md#最小验证选择)。

- 它比较工作区（含未提交与未跟踪文件）与 `origin/main` 的合并基点；局部选择是静态分析，CI 完整门禁兜底，局部通过不等于完整验收。
  超过本地上限的计划会标为交 CI，不自动跑全量。通过记录在忽略的 `Artifacts/Verification`；换了外部引擎或 SDK 后用 `-Force`。
- 原生测试集合与报告规则由[检查器](../Scripts/CheckRuleReport.py)及其[回归](../Scripts/TestRuleReport.py)定义；在 PR 写明新增测试名。
- Python 测试失败看输出末尾 `Log:`，修复后 `python -B .\Scripts\RunPythonTests.py --failed` 只重跑失败项。
- 合并冲突涉及生成文件（`Content/Lockdown/Data`、生成资产、`*Contract.h`）时沿 Sync 入口重新生成，不手工拼接。
- 场景、渲染运行、打包与帧率测量的选择与成本见[验证手册](systems/VERIFICATION.md)。新 worktree 不继承 `Binaries` / `Intermediate`，首次构建要几分钟；改广泛包含的头文件会重编大部分合并块，头文件改动尽量攒在一批。
- fork PR 不跑原生 CI：改了 `Source` 的 fork PR 在本地跑受影响的规则并在 PR 写明，合并前由维护者补跑。

## 数据修改

- 改 `SourceData`，不直接改生成载荷或 contract 宏；源文件可能按字节哈希，不做无关的换行或排版修改。依赖链会同时更新载荷与头文件，不能只提交一边。
- 先 `python -B .\Scripts\SyncDemoWorldData.py`，再 `python -B .\Scripts\SyncDemoContentData.py`（检查用 `--check`）；导入回归 `python -B -m unittest discover -s .\Scripts -p "Test*Import.py"`。
- 只改内容时 `BootstrapAssets.ps1 -Mode RefreshDefinitions`（不重写地图或 mesh，几何或导航不匹配会失败）；改几何时重建 Editor 后 `-Mode Regenerate`（刷新派生碰撞、导航与目录，不重新摆放对象）。
  默认 `Validate` 从保存的地图重载并核对碰撞、导航与地点绑定。
- 生成器失败要修正输入或真实依赖，不跳过校验、不填默认值。
- 正式地图在 UE 关卡里编辑，规则见[世界与数据管线](systems/WORLD_AND_DATA_PIPELINE.md)。

**调参热重载（DEV）**：`OpenEditor.ps1 -DevContentReload` 或 `OpenStandalone.ps1 -HostRoom -DevContentReload`，改 `content.json` 后跑 Sync，回大厅开新局即用新数值。
每局开始读一次并固定到局末；只放开 `demo_content.json`，世界、schema、原生 ID 与 contract 必须与构建一致，否则开局失败；房间拒绝远程客户端；打包版带此开关直接失败。
热重载结果不作为验收证据，批准后的数值照常 Sync、Refresh 与构建。

## 运行与联机

- `OpenStandalone.ps1` 与包内入口打开 `L_Frontend`；编辑器默认打开 `L_Demo`。`LDDemoEntry` 在旅行前与 GameMode 内拒绝旧地图和不匹配的载荷。
- 同机用回环地址，其他设备用局域网地址；公网直连需要自行配置网络，没有自动穿透。同一验证中各端用相同的构建与内容。
- 排查远程卡顿：设置“界面”里打开网络诊断与 FPS，异常时按 F9，保留同一局客户端与房主日志；不要通过放宽视野权限或关闭服务器校正掩盖丢包。
  `RunDemoVisionCheck.ps1 -NetEmulation "-PktLag=… -PktLoss=…"` 可在回环上模拟高延迟与丢包，不替代跨机器实测。

**DEV 测试模式**：房主用 `OpenStandalone.ps1 -DevTest`（打包版 `OpenPackaged.ps1 -DevTest`，即 `-LDDevGrowthFixture`）开房，或开发构建里房主按 `Ctrl+回车` 开启；
全员可见“测试模式”标记。面板与 `ld.Dev.*` 控制台命令（注册在 `LDPlayerDevTest.cpp`）只把输入换成 DEV 命令，结果由服务器在 Transactions 阶段按真实规则提交；
改变整局的命令只接受房主，其他人回 `NotAuthority`；没有开关的房主、Shipping 构建、旧局或旧生命的请求明确拒绝。测试会话的结果是夹具证据，不能当无作弊整局的验收。
**研究工作台**：测试模式下 `Ctrl+回车` 打开，战斗、构筑、场景、节奏、AI 与遥测六页直接切换。
`Ctrl+R` 以相同参数重复本局上一条已发送的修改命令，不包含采样、翻页与本机诊断；遥测页的帧率、帧耗时与网络模拟只作用于本进程。
构筑先编辑草稿，再原子应用到本人或房主指定的已注册 AI；失败不部分安装。读取本人、清空草稿、恢复开局是不同操作，切换页签不丢草稿。
预设在本机 `Saved/ResearchWorkbench` 的八个槽位保存配方与地点书签；加载只替换草稿，应用与传送分别执行，并要求内容目录和地图一致。
遥测复用本人 Combat ledger，以权威模拟时间计算区间 DPS，支持测量起点、A/B 区间与复制 CSV；不计休息训练和隔离组，不是逐击录像或确定性回放。
测量起点不会清除旧构筑已释放的效果；“期间未改构筑”不代表区间内所有效果都由该构筑释放。CSV 带内容目录、地图、配方与计量单位。
AI 数量与地图沿大厅流程配置，局内仅控制现有 AI；不支持任意生成参赛者、障碍或全世界状态快照。特效测试场保留发行练习白名单，不开放完整工作台。
特效测试场的野怪假人是测试专用营地（`LDCamp::BuildTestFieldRoster`），走普通营地的生成、仇恨、技能与死亡流程；`RunPracticeRoomCheck.ps1` 由房主挑一只验证反击与三秒复活，`-CaptureHost` 另存 `PracticeMonsters.png`。
控制台仍可用 `` ` `` 打开：`ld.Dev.Cards [关键字]` 查牌、`ld.Dev.Card <id> [份数]` 入库，`ld.Dev.Reset` 恢复开局。

## 试玩问题排查

| 运行方式 | 日志 |
| --- | --- |
| 打包版（直接启动或 `OpenPackaged.ps1`）、`OpenStandalone.ps1`、编辑器 | 用户主目录 `.FogPortLog\Lockdown-<产品版本>-<UTC 启动时间>-<进程号>.log`，每次启动一份；另有引擎自带的 `Saved\Logs\Lockdown.log` |
| `RunDemo*Check.ps1` 等显式指定 `-abslog`、`-unattended` 或 commandlet | 只写各自输出目录里的 `Host.log`、`Client1.log`…，不进 `.FogPortLog` |

- 每份日志开头的 `LD_LOG_HEADER` 记录产品版本、`release`/`dev` 构建、提交、渠道（`packaged`/`game`/`editor`）和共享日志路径；
  每次启动时删除 `.FogPortLog` 里超过 30 天未写入的本功能日志，仍在使用的跳过并记 `LD_LOG_PRUNE_SKIPPED`。实现见 `LDLogFile.h`。
- 时间戳是 UTC。房主日志有完整权威信息（命中、心跳、死亡原因、经验、选牌、网络质量、局末汇总）；客户端日志只有该玩家能看到的。要查“实际为什么”需要同一局房主的日志。
- 对局中遇到怪事按 F9：本人与房主日志都记下这一刻的序号，抱怨时说“第 N 个标记附近”。
- 整理：`python -B .\Scripts\SummarizePlaytestLog.py 房主=<房主日志> 我=<本人日志> --out Artifacts\Playtest.md`（也接受单份日志或 RunDemo 输出目录，`--check-client` 核对客户端日志没有房主专有行，`--metrics-only` 只出指标）。
  缺数据的指标写 “no data”，不输出 0；指标口径见脚本。`LD_HIT reaction=<反应名>` 标出反应本身的伤害（主目标与溅射，即结算页的反应伤害），整理时单列「reaction」占比并按选手写出各自对选手伤害中反应的占比；旧日志没有该字段，写 “no data”。
- `-LogCmds="LogLDTrace off"` 关掉每秒心跳；`-LogCmds="LogLDNav Verbose"` 打开某一分类。
- **界面重叠探针**：启动参数加 `-LDUIAudit`（Development/Debug 构建；Test/Shipping 只记 `LD_UI_AUDIT_UNAVAILABLE`）。逐帧读游戏窗口实际画出的每段文字、图标（贴图图片或贴图网格，两边都不超过 160 像素）、Slate 按钮与不透明面板，
  报告文字互相压字（`overlap`）、文字跨过不属于它的图标（`over_icon`）或按钮（`over_button`）、被另一界面画在上面的不透明面板挡住一部分（`under_panel`）、横向被裁掉字（`clipped`）、跑出窗口（`offscreen`）。持续 0.3 秒后每个问题记一次 `LD_UI_OVERLAP`（数字不区分问题），前 20 个各截一张图（`Saved\Screenshots\UIAudit_*.png`，截图里问题框描成品红），每 30 秒及退出时记一行 `LD_UI_AUDIT` 统计（每帧文字、图标、按钮、面板数）。
  不算问题：被更高层不透明面板完整盖住的字或图标、两者交叠处被它们之间的面板盖住、文字阴影（偏移不超过 4 像素或字高的 5%）、同一界面上重述自己某段字的闪光（如升级时亮起的「LV 16」盖着「LV」「16」）、同一文本块自己的多行、图标上的角标或字（交叠占文字或图标 60% 以上，含行内图标）、按钮自己的标签、同一界面自己的面板、占窗口四分之一以上的弹窗或整页面板边缘露出的底页文字、伤害数字互相堆叠、飘过头顶标签或沉到 HUD 面板下。
  头顶标签、伤害数字和小地图同样检查重叠（伤害数字只查与固定 HUD），但它们随世界滑出窗口或面板边缘不算被裁或出屏。图标靠渲染资源识别，无渲染（NullRHI）的自动化测试里只验证规则。整理脚本在「UI audit」一节列出全部问题。实现见 `LDUIAudit.h`。
  全界面巡检：`.\Scripts\CaptureUICoverage.ps1 -UIAudit [-PackageRoot <打包目录>]` 给前端、房主和客人进程都加上探针，结束时按日志列出 `LD_UI_OVERLAP` 条数；覆盖截图优先，探针只在没有待截的覆盖图时截自己的图。
- **帧率**：`.\Scripts\RunPerfBudget.ps1 -Match -PackageRoot <打包目录>`（结论以打包版为准；不加 `-PackageRoot` 是编辑器 `-game`，波动大只用于定位）。
  `-Trace` 录 Unreal Insights，`-ExtraArguments '-ExecCmds="<cvar> <值>"'` 做单项 A/B；整局追踪用 `RunDemoOpponentCheck.ps1 -Trace`，追踪那一局不作帧率结论。
  `-Audio` 用真实音频设备代替 `-nosound`；`-Pacing`（隐含 `-Match` 与 `-Audio`）改跑真负载节奏：真实对局走过 R1 入场与返场转场和终局 6 人以上弹幕，报告转场最大帧与弹幕 P99（见[验证：真负载节奏](systems/VERIFICATION.md#真负载节奏)）。
  这两项只有提议阈值（转场 50 ms、P99 33.3 ms），超出只发告警、不判失败，批准前不作门禁。
  无界面导出计时表：`UnrealInsights.exe -OpenTraceFile="<utrace>" -ExecOnAnalysisCompleteCmd="TimingInsights.ExportTimerStatistics <csv> -threads=GameThread" -AutoQuit -NoUI`。
  隐藏窗口离屏运行时 Windows 11 会把进程当后台节流（降频并忽略计时器精度，所有线程每约 55 ms 一起停约 15 ms）；游戏与无人值守的编辑器进程启动时退出节流（`LockdownModule.cpp`，日志 `LD_POWER_THROTTLING_OFF`），此前的离屏帧时间与启动时长都偏慢，与之后的数字不可直接比较。
  权威阶段（`LDPhase_*`）、视野、HUD 等已有 `LD*` 追踪区段；按身体触发的代码不加区段（一局会多出上千万个事件）。

## 多会话协作

仅在协调多个会话、派生会话或后台代理时读。会话的主要成本是每次调用重读整段上下文，所以协调者的上下文要小，派出的工作要一次做对。

- **协调者只拆分、派发、集成**：不读实现代码，不跑非集成构建，不替派生会话修编译或测试。一批集成结束后换新会话，靠 Issue 与交接摘要衔接。
- **先定设计再派实现**：设计经用户批准定稿记入 Issue 后，才启动依赖它的实现会话。
- **派发**：同时运行的代码会话不超过[共用机器](systems/VERIFICATION.md#多人共用一台机器)的编译名额，多出的排队或改派不占引擎的工作。
  启动提示链接 Issue 与规格章节，写明验证终点（构建、哪些测试全名、是否要场景）。
- **共享契约先入基线**：并行任务依赖同一份正在变动的接口时，先由一人把已批准契约及其检查合入基线，再派发不争用文件的实现。
- **工作区**：并行隔离用工具自带的 worktree（Claude Code `--worktree` / `isolation: worktree`，Copilot 应用 worktree 会话），创建与清理交给工具；
  新 worktree 的 `.env` 由 `.worktreeinclude`（Claude Code）与 `.github/github-app.yml` 的 `session.create`（Copilot 应用）带入。
  首次构建是冷构建（[成本](systems/VERIFICATION.md#verify-选择缓存与工作区成本)），串行任务在已构建的工作区切分支。
- **工作区与推送门禁**：[应用配置](../.github/github-app.yml)、[GitHooks](../Scripts/GitHooks.py)及其[真实推送回归](../Scripts/TestGitHooks.py)。
- **可恢复**：长任务用独立会话与分支，定期提交；随父进程结束而中断的后台子代理只做短的只读检索。
- **按任务选模型与推理强度**：架构、集成与疑难排查用高配；文档整理、机械改动与按明确失败修测试用中低配。
- **交回**：一条消息写明分支、提交、验证结果（通过 / 失败 / 未运行）与阻塞项。

## 任务管理：Issue、Milestone、Project

- 需要排期、讨论或用户拍板的工作建票；范围明确的小修并入当前会话的 PR（一个会话一个 PR，不按问题拆分）。同一系统同类工作合成一张票，子项用 checklist；先搜现有票能并入就并入。
- 票只写目标、范围（checklist）与验收标准，引用规格章节与已批准决定的原话。
- 标签：一个类型标签（`类型:逻辑`、`类型:数值数据`、`类型:表现`、`类型:工具工程`、`类型:测试`、`类型:流程`），另按情况加 `12/31之后`、`bug`、`question`。
- 新票必做：类型标签、负责人、Milestone（或 `12/31之后`）、加入[看板](https://github.com/users/sinmentis/projects/4) 并设 Todo 与起止日期（结束不晚于 Milestone 截止日），漏一项就不进排期。改 Milestone 或负责人时同步改结束日期。
- 重复的票用 `gh issue close <N> --duplicate-of <M>`。产品决定原话记在 Issue，落地后写进 App Spec 或 `content.json`。
- PR 描述写 `Fixes #N`（一个 PR 解决多张票时逐张写；票只完成一部分时写 `Part of #N`）、改动内容、验证结果（通过 / 失败 / 未运行分开）与新增测试名；验证通过后以 merge commit 合并并删分支。
