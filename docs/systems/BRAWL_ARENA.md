# 淫人王擂台地图与视觉

淫人王模式的独立地图 `/Game/Lockdown/Brawl/Maps/L_BrawlArena`：三块相同的一对一擂台，尺寸按《淫人王改造方案（第二版）》§擂台。
旧地图、旧资产和旧玩法都不碰：地图、材质与代码都是新增的，`L_Demo`、`L_Frontend`、`/Game/测试关卡` 和它们引用的资产一个字节都不改。
本文件只管几何、碰撞和外观；谁站在哪块圈里、什么时候落栏杆、什么算出界，由主线的规则层决定，并通过下面的接口驱动擂台。

## 1. 几何（`LDBrawlArena`，`Source/Lockdown/Public/World/LDBrawlArena.h`）

坐标是擂台本地平面（厘米），`+X` 东、`+Y` 南，正北是 `-Y`，和 `L_Demo` 一致。

| 构件 | 数值 | 常量 |
| --- | --- | --- |
| 圈 | 半径 700 cm | `RingRadiusCm` |
| 缺口 | 正北、东、南、西各一个，弦长 275 cm，合计约占周长四分之一 | `GapWidthCm`、`GapAngle`、`GapHalfAngle` |
| 柱子 | 4 根，半径 60 cm，在四条对角线上离圈心 350 cm，高 210 cm | `PillarRadiusCm`、`PillarRingCm`、`PillarCentre` |
| 入场点 | 边 0 西南、边 1 东北，离圈心 550 cm；两点连线穿过两根柱子，身后是栏杆 | `EntryRingCm`、`EntryPoint`、`EntryYaw` |
| 栏杆 | 高 100 cm，碰撞板厚 12 cm，内表面在 700 cm；每块弦长不超过 75 cm，贴圆误差约 1 cm | `RailHeightCm`、`RailSlabs` |
| 自己走能到的最远处 | 672 cm（700 减胶囊半径 28）：栏杆在时走、冲、跳、闪都出不去，被推才会穿过缺口 | `HoldRadiusCm`、`HoldInside` |
| 院子 | 每块擂台在一个 29 m × 29 m 的院子里，四面墙挡住被推出去的人 | `CourtHalfCm` |
| 三块擂台 | 沿 `+X` 相隔 90 m，互相看不见、打不着 | `SiteSpacingCm`、`SiteCount` |

纯函数 `BoundaryAt`（落栏后任一时刻的边界）、`OutsideCm`（圆心离边界多远）和 `RingOutVictim`（谁算出界）给规则层判出界用；缩圈的时刻和终点是规则（`brawl.json` 的 `BRAWL.RailDropSec` / `ShrinkSec` / `ShrunkRadius`），不在这里写。

## 2. 碰撞与弹道

| 构件 | 挡人 | 挡弹道 | 挡视线 | 推人撞上 | 导航 |
| --- | --- | --- | --- | --- | --- |
| 栏杆 | 是（`WorldStatic`，阻挡 `Pawn`） | 否（没有 `LDFadeable`） | 否（忽略 `LDVision`） | 算墙，钉墙和反弹照常读它 | 不进导航，圈里圈外一张网 |
| 柱子 | 是 | 是（带 `LDFadeable`，弹道的建筑挡墙规则） | 否（擂台内没有迷雾） | 算墙 | 进导航（烘焙时柱子在） |
| 院墙 | 是 | 是 | 是 | 算墙 | 进导航 |
| 地面 | 支撑面，`LDGroundAim` 落点通道阻挡 | — | 否 | — | 可走 |

依据：弹道只在带 `LDFadeable` 的静态体上停（`FLDSightGeometry::TraceReach`，`bFlightEnds`），视线只读 `LDVision` 通道。
落栏杆时栏杆碰撞立刻关掉，外观在 `RailDropSeconds`（0.45 秒）内沉进地面。

实机核对（`Scripts/CaptureBrawlArena.ps1`）：在真实世界里用角色胶囊从圈心往外扫，第 1 步的平圈在正北、栏杆弧和对角线上都停在 672 cm（700 减胶囊半径 28）；
开缺口后正北一路穿过去，对角线停在柱子前 262 cm（350 − 60 − 28）；落栏杆后栏杆方向不再挡人。

## 3. 接口：主线怎么驱动擂台

`ALDBrawlArena`（`World/LDBrawlArena.h`），地图里每块擂台一个，`ArenaIndex` 0..2，带 Actor 标签 `LDSceneAnchor:brawl_arena_<n>`。

- `ALDBrawlArena::Find(World, Index)` 取某块擂台。`CentreWorld()`、`EntryWorld(Side)`、`EntryRotation(Side)`、`ToLocal(World)` 给位置。
- `SetState(const FLDBrawlArenaState&)`：在权威端调用，擂台自己复制给客户端（`bReplicates`、`bAlwaysRelevant`，`OnRep` 后应用）。客户端若从规则层自己的视图读到状态，也可以直接本地调用。
- `FLDBrawlArenaState` 各字段：
  - `bGaps`、`bPillars`：第 4 步的两件构件，分开开关。对局里两者一直是 `true`。
  - `bRailsDown`：开打 18 秒落栏杆。
  - `BoundaryRadiusCm`：地面画出的实时边界；小于 700 时显示缩圈的亮线和圈外的斜线。规则层每 5 cm 推一次（向里取整），地面自己平滑过渡。
  - `SeatA`、`SeatB`：站在入场点 0 / 1 的席位（0..7，用座位色），255 表示该角不上色。
  - `bLive`：正在打（全亮）还是空闲（压暗）。
- 导航在柱子立着时烘焙（`InitialState.bPillars`）：柱子藏着时没有碰撞，烘出来的路线会直穿柱子，每球开头两人就会在柱子前顶住 2 秒。生成脚本会检查 12 根柱子的位置都不在导航上。
- 每个入场点有一个 `PlayerStart`，`PlayerStartTag` 为 `brawl_<擂台>_<边>`。
- 镜头提示：`LDBrawlArena::FramingFocus(OwnLocal)` 给出镜头该看的本地点（自己身体往圈心收三分之一），`FramingArmLength` 是能把整圈装进画面的臂长（换算前）。是否采用由主线的镜头决定。

需要主线配合的事（这条线不改对局代码）：

1. 入口白名单：`LDDemoEntry::ValidateSelection`、`IsWorldMap`、`ExpectedGameMode` 和 `ULDGameEngine::Browse` 目前只认三张旧图，要把 `L_BrawlArena` 加进去，并给它配主线的 GameMode。地图的 `WorldSettings` 没有保存 GameMode（走项目默认）。
2. 地图注册表 `ULDMapRegistry` 对 `L_Demo` 要求 `ALDMapAnchor` + `DA_DemoWorld`；练功场走 `bTestField` 分支。新图需要同样的分支，地面识别可以认组件标签 `LDBrawlFloor`。
3. 迷雾：方案要求擂台内没有迷雾，由主线在视野层关掉。
4. 出界判定由规则层用 `IsInside` / `ExitGap` 做；落栏杆、缩圈、换边、每球的座位都通过 `SetState`。
5. 导航是静态烘焙的，柱子按“在”烘焙。第 1 步柱子关掉时，AI 绕的是不存在的柱子，只是路线稍保守，不会卡住。
6. 打包：`Config/DefaultGame.ini` 里加了这张图的 `MapsToCook` 和 `/Game/Lockdown/Brawl` 的常驻烘焙目录。

## 4. 视觉身份：后街夜擂

雾港大学城后街，打烊后的院子里一盏灯、一个圈。取舍记在这里：

- **可读性第一**：圈里所有东西都是灰和白，八个座位色是画面里唯一饱和的颜色。暖色只在圈外（灯泡串）。每块擂台有一个自己的主色（0 绯红、1 青绿、2 紫），只用在圈外：霓虹招牌、栏杆脚下的灯管、栏外的喷漆和东西两盏边缘光。
- **一盏顶灯**：圈正上方一盏暖白聚光灯是主光，把圈和圈外分成亮暗两层；北面一盏冷色背光给人物打轮廓；体积雾让光柱在空气里看得见。
- **地面会说话**：白漆圈线、每 15° 一个刻度、圈心的王冠标、柱子脚下的漆圈；缺口打开时地上是黑白箭头，指向外面；两个入场点是座位色的垫子，0 边圆、1 边方，色弱也分得开。缩圈时边界亮成一条线，圈外压暗加斜线。
- **院子**：北墙是镜头里的背景，四间卷帘门店面、二楼窗、招牌和霓虹，墙后是更高的楼和零星亮着的窗；南墙在镜头背后，矮。院角放报废车、集装箱、木箱、垃圾桶和一盏街灯，全部离缺口远、刷成中性灰；墙、柱子和道具都带 `LDFadeable`，挡住人时照常淡出。
- **灯**：顶灯之外，南北两串暖色灯泡各挂两盏小点光，街灯一盏暖光，把圈外照亮一点，让被推出圈的人仍看得见。天空光用引擎自带的 `SunsetAmbientCubemap`（场景里没有天空，实时捕捉等于零）。曝光是手动的，圈里的地面落在中灰，座位色衣服比地面亮且饱和。
- **围观的人**（`ALDBrawlCrowd`）：只在本机、只围着屏幕上那块擂台，18 个压暗的营地角色站在栏外，避开四个缺口的出口，有人倒下时跳起来。没有碰撞，不复制。
- **素材**：只用引擎自带的基本几何体、仓库已有的 `M_ArtSurface` / `M_ArtSurfaceFade` 母材质、已有的 Noto Sans SC 中文字体、美术目录里已导入的 CC0 道具网格（Quaternius Toon Shooter Game Kit 的车、集装箱、木箱，Kenney 的垃圾桶和街灯，登记在 `SourceData/Art/art_assets.json`），以及这条线自己写的地面材质 `M_LDBrawlFloor`（`Scripts/BrawlArenaFloor.hlsl`）。没有引入新的第三方资产。

## 5. 生成与检查

- `.\Scripts\BuildBrawlArena.ps1`：无界面编辑器跑 `LDBrawlArenaMap` commandlet，生成地面材质和地图（三块擂台、夜间灯光雾和调色、入场点、导航）。确定性，可重复运行，只写 `/Game/Lockdown/Brawl`。
- `.\Scripts\CaptureBrawlArena.ps1`：真实游戏渲染下打开这张图。用命令行 INI 覆盖换成原版 GameEngine / GameInstance 和 `ALDBrawlArenaPreview`，所以不改任何发行入口。
  三块擂台分别摆成第 1 步平圈、第 4 步缺口加柱子、落栏杆加缩圈，六个座位的人物站进去，跑碰撞探针，从游戏镜头截图，写 `BrawlArena.json`。任何一条探针不过即失败。
