# 淫人王 UI and sound

The brawl mode's interface, moments, music and sounds (plan: 《淫人王改造方案（第二版）》). Flow and rules live in
`BRAWL_MODE.md`; this file only covers what the player sees and hears. The classic mode's interface and sounds are unchanged:
every brawl branch is gated by `LDRuleset::OfWorld(World) == ELDRuleset::Brawl`, by the replicated `ALDBrawlBoard`, or by the
lobby's brawl switch.

## Look

Same identity as the arena (`BRAWL_ARENA.md`, 「后街夜擂」): the broadcast ink panels of the classic HUD, plus one neon red
(`LDBrawlStyle::Neon`, the arena's sign colour, sRGB #FF455A) and warm bulb light (`LDBrawlStyle::Bulb`). Neon is kept for the
words that belong to the brawl alone: 淫人王, 王 (current leader), 冠军战. Orange stays "me / what I can act on", live red stays
danger, as in the classic HUD.

## Where things are

All painted by `LDBrawlHud::Paint` on one full-screen `ULDPaintLayer` in `ULDUIRoot` (`BrawlLayer`), from the read model
`LDBrawlHud::Build(FInputs)` over `FLDBrawlBoardView`.

| Piece | Place | Shows |
| --- | --- | --- |
| Duel bar | top centre | my plate, name, family·record, life; the score knock `1 : 0` with pips; round title `第 n / N 回合`; in pick `选牌 N`; the edge's clock: 落栏 + seconds (red in the last 5 s), then 缩圈 + seconds, then 圈缩到底了; a ball has no time limit to show; "这一场赢了 / 输了" when decided |
| Foe build | under the duel bar, pick window only | the foe's cards and actives (`LDResultBuild::Make`) |
| Standings strip | left | compact rank, name, record; "战绩 Tab 展开" |
| Table | centre, on Tab or for the whole settle stage | rank, seat, family, one mark per round (beat, lost, a dash for a draw), 胜 / 平 / 负 / 净击倒, my row in orange, 王 neon for the leader; under it how my duel was ruled, "N 秒后进下一回合" and the skip |
| Others | under the duel bar once mine is decided or waits | "还有 n 场在打" with their live scores, ← → while another ring can be watched |
| Championship card | bottom, while the own championship waits | both finalists, records, who beat whom, the head start, the opponent's build |
| Crown | full screen at the end | the lit ring and the dancing champion, neon 淫人王, their plate; then the results page at the right: places, records, net knockouts |

In a brawl world the classic score bug (top left), the minimap, the classic held scoreboard and the death panel (its
"N 秒后回场" has no meaning where a body returns with the next ball or round) stand aside (`LDHUD.cpp`), because the duel bar,
the callouts and the brawl table replace them. The 战况 link reads 战绩.

Lobby: when the host turns 淫人王 on, a neon 淫人王 sign lights on the room's right wall with
"五场循环赛 · 第一对第二打冠军战 · 约 10 分钟", and the rule line under the room count swaps from the classic badge line to
"六人循环斗牛 · 先拿 2 次击倒赢一场". Turned off, the room is exactly the classic one.

## Watching

A seat whose duel is decided, or whose championship waits, watches a ring still fighting (`ALDPlayerController::IsWatching`,
`BenchFocus`). `LDBrawlHud::BuildWatched` makes that duel a model of its own: the duel bar shows its two sides with both life bars,
its callouts name who took the ball (never 你 / 他), and every score there sounds alike. Left and right arrows ask for the next ring
(`CycleBrawlWatch`). `ULDBrawlStage::FrameWatched` frames both fighters as for their own players.

`bWaitingForLoad`: the bar reads 等待加载 with no countdown and the pick page is closed.

The closed match's board pairs nobody, so `ULDUIRoot` keeps the placement round's scores as last seen (`FInputs::Placed`) for the
results page.

## Pick page and entry curtain

- `ULDBrawlPick` stands in for the build page through the pick window: both builds in words, up to four large cards with where
  each one goes, reroll / skip / open the build page. A refused pick gives the cards back after a second.
- `ULDBrawlEntry` hangs a curtain with the round's three pairings over the travel into the arena and lifts it once they are known
  (`LD_BRAWL_ENTRY`).

- The first pick is a family (`FBatch::bFamily`, `PaintFamily`): its name, how it fights in one line (`LDBrawlPick::WayOf`; a
  new family needs a line there, `Lockdown.Rules.Brawl.FamilyPick` checks it), its three skills and the core card it brings. It
  cannot be skipped. A card that completes a recipe says 就差这一张.

## Opponents' outfits

`LDBrawlLooks` (Character/LDBrawlLooks.h) gives each roster family pieces to wear over the shared body and a slightly different
build, so the six differ by outline: gloves, hard hat and hammer, kite, frame pack, steel door, visor and scarf. Engine shapes in
the house surface, no collision, no gameplay size; `ULDHumanoidVisualComponent::DressBrawl` hangs them, keyed on the board's
family label. The classic mode never calls it.

## Moments

`LDBrawlHud::FMoments::Observe` turns board changes into moments (each fires once and plays one cue):

| Moment | When | Lasts | Cue |
| --- | --- | --- | --- |
| Reveal | a new round's pick, incl. the first sample | 3.4 s | `BrawlReveal` |
| FinalIntro | pick of the placement round with me in ring 0 | 4.2 s | `BrawlFinalIntro` |
| BallLive | my ring's ball goes live (fallback: pick → fight) | 1.0 s | `BrawlBell` |
| RailsDown | the live ball's rails drop (a ball that starts without them says so under its bell) | 1.6 s | none (the arena's own sound, `ULDBrawlStage::HearRails`) |
| ScoreFor / ScoreAgainst | a knock-out within the same duel | 1.5 s | `BrawlScoreFor` / `BrawlScoreAgainst` |
| BallTied | my ball tied (at the cap, or both down) and is replayed | 1.5 s | none |
| DuelDrawn | my duel drawn | 2.6 s | `BrawlBell` (the pipe that opens a ball also closes a duel nobody won) |
| DuelWon / DuelLost | my duel decided (overrides the score moment) | 2.6 / 2.2 s | `BrawlDuelWon` / `BrawlDuelLost` |
| Table | fight → settle | stage | `UIScoreboard` (existing) |
| Champion / Crowned | → over, someone else / me | stage | `BrawlChampion` / `BrawlCrowned` |

The last three seconds before a ball goes live count down big in the centre, with the existing `CountdownTick`.

## How a ball was ruled

`LDBrawlHud::Ruling` puts `FLDBrawlBoardRing::LastEnd` in words, for the side that took the ball. A knockout needs none.

| LastEnd | Words |
| --- | --- |
| 2 cap | 时间到，你剩的血多 / 他剩的血多 |
| 3 cap_tie | 时间到，血量一样，这一球重打 |
| 4 left | 对手离场 |
| 5 tie_damage | 又打平，这一场你的伤害多 / 他的伤害多 |
| 6 tie_draw | 又打平，伤害也一样，算平局 |
| 7 tie_seed | 又打平，伤害也一样，你名次高 / 他名次高 |
| 8 ring_out | 他出圈了 / 你出圈了 (the callout's own big word) |
| 9 both_down | 两人同时倒下，这一球重打 |

A code without words here reads 拿下一球 / 丢了一球,
never 击倒.

It stands under the callout, stays under the 3-2-1 before the next ball (the callout alone is gone after a second), and is
repeated under the settle's table. A duel's result is `FModel::Outcome`, never a comparison of the knockouts: a draw and a
title by standing leave them undecided. The title reads the ranks from the pick window, because knockouts move the live ones.
Records show 平 only once there is a draw.

## The settle

Eight seconds, or until every present human skips: the button under the table or Space, a fresh press
(`ULDUIRoot::SkipBrawlSettle` → `ALDPlayerController::SkipBrawlSettle`). After it the button reads 已跳过，等其他人.

The server enters a round's results as the settle starts (`FLDBrawlTournament::TallyRound`), so the board's rows already hold the
round while the table is up. `LDBrawlHud::Build` shows their `Wins`, `Played`, `LostMask` and `Rank` as they are and adds
nothing; a duel decided while others still play enters the records with the settle.
The rows stand in the old order first and roll to the new one
after 0.9 s, with the places gained or lost.

## Staging (`ULDBrawlStage`, Character/LDBrawlStage.h)

A local world subsystem, null outside 淫人王. It moves no body and decides nothing.

- **Knockout** (`ALDBrawlBoard::MulticastFall` → `NoteFall`): both bodies hold the blow for 0.15 s, the loser's puppet is thrown
  along it for 0.46 s (a rail or pillar cuts the way short), the picture leans in by 12 %, a low hit sounds over the music at
  -6 dB, the onlookers jump. The puppet lies until its ring is set for the next ball. The score's sting waits 0.3 s.
- **Ring-out** (`TumbleOut`, the ring's `LastEnd` 8): nobody died, so the loser's own body goes down where it left, with the
  same hold, lean and hit, and stands again as the ring is set for the next ball.
- **Opening** (`LDObservation::DuelOpen`): 破绽 stands over the own opponent for as long as it recovers from a miss.
- **Caught parry** (`NoteParry`): 0.11 s hold, gold burst and ring, 架住 over the body. The open window is a guard stance.
- **Winner**: a nod for a ball, the dance for a duel.
- **Camera** (`Frame`): between both bodies and the centre; the arm grows up to 16 % as they part.
- **Crown**: the whole Results phase looks at the champion in the final's ring; the results page comes in beside them once the
  classic winner moment's time is over. The classic plate, report and K.O. plates stay out of a brawl.
- **Pick page**: opens by itself after the reveal, closes 1.2 s after the last offer or with the window.
- **Effects** (`ULDEffectsKeeper`): what the room loaded stays loaded across the travel to the arena.

## Music

`LDAudio::SelectMusic` reads `FLDMusicInput::Brawl`: waiting → Menu, pick/settle → Rest, fight → `FarmTrack(generation,
round)` and the Final track in the placement round, over → none (the crown's own sting carries it). Classic selection is
untouched when the input has no brawl board.

## Sounds

Nine new cues appended to `ELDAudioCue` after `LowHealthHeart` (append-only numbering), all in the `lockdown-style` pack,
made by `SourceData/Audio/Style/build_style_audio.py` (numpy synthesis, the pack's 111 BPM A dorian funk and its "street
objects": struck scaffold pipe, crate thumps, neon hum and buzz). No outside assets. No existing sound was replaced: the full
regeneration left every existing WAV byte-identical.

How they were checked: these sounds were **not listened to** by the author. They were checked by waveform and spectrum
plots, by `Scripts/MeasureDemoAudioLoudness.py` (levels in `audio_cues.json`), by `ImportDemoAudio.ps1 -Mode Validate`, and in
a real match by the `-LDAudioEventLog` lines, which show each cue firing at its moment. Someone should listen once.

In 淫人王 the classic kill notice, victory / defeat and respawn sounds stay silent. The bell plays at 2.4 times its catalogue level,
the champion's sting at 2.2 and the crown at 1.7 (`ULDUIRoot::TickBrawlBoard`); a rebound off the rail sounds as steel, so
`SelfParry` is the parry's alone; the refusal thud sounds at most once in 1.5 s.

## Dev capture

Development builds only (`WITH_DEV_AUTOMATION_TESTS`):

- `-LDBrawlUIProbe`: the host turns 淫人王 on and starts by itself (the same SetBrawlMode / StartMatch calls the lobby buttons make), so the real arena can be captured with nobody at the keyboard; it skips each settle after three seconds.
- `-LDBrawlShowPilot`: plays the host's seat through the calls the keys make, room to crown and back into a second match, for
  `-LDRecordGame` (command below); `-LDBrawlShowWin` with `-LDDevGrowthFixture` keeps it unhurt. Its results say nothing about balance.
  Without those two it plays under the normal rules. Six minutes to the crown, then the room and a second match; end it with
  a timeout. Frames, their times and the sound land in `<out>/rec`, the pilot's steps in the log as `LD_BRAWL_PILOT`:

  ```
  UnrealEditor.exe <repo>/Lockdown.uproject "/Game/Lockdown/Generated/Maps/L_Demo?listen" -game -windowed -RenderOffScreen
    -ForceRes -ResX=1920 -ResY=1080 -nop4 -unattended -nosplash -multihome=127.0.0.1 -port=7911
    -DisablePlugins=AllToolsets,ModelContextProtocol,Fab -DisablePython -UserDir=<out>/User -abslog=<out>/game.log
    -LDAudioEventLog -LDBrawlShowPilot -LDBrawlShowWin -LDDevGrowthFixture
    -LDRecordGame=<out>/rec -LDRecordGameFps=30 -LDRecordGameWidth=1920
  ```
- `-LDBrawlInputProbe`: plays the host's seat with mouse and key events only, through Slate's own hit test: the lobby's switch and
  start, the pick page (reroll, family, card by click and by key, skip), the build page (swap a delivery, bag a card, sell it),
  walking, Q/W/E, dash, F, watching with the arrows, the settle's button and Space, and the results' way back. Each control logs
  `LD_BRAWL_INPUT ok=` or `no_effect=`; Alt is held a quarter second before its digit, because the engine counts a key as held only
  from the next input frame (the 1.1.0 run pressed both at once, which picked the card as a plain digit does); the end is `LD_BRAWL_INPUT_DONE ... missing=`. The pilot calls the controller directly and
  cannot see a button that does not take the pointer.
- `-LDBrawlUIPreview`: over the real arena and the real six rows, a scripted minute (`LDBrawlHud::PreviewView`) replays a pick
  with the reveal, a duel, the table, the championship intro and duel, and the crown, looping (every second minute ends on a draw
  and a title by standing); F is pressed every 15 s,
  caught and whiffed in turn. Only the client's read of
  the board is replaced; the server is untouched.

## Parry slot (F)

The duel parry belongs to claude/brawl-combat (`BRAWL_COMBAT.md`); the HUD only reads the own owner view
(`FLDCombatOwnerView::bDuelParry`, `DuelParryReadyAtMs`, `DuelParryUntilMs`, `DuelActLockUntilMs`, brawl only). The F slot is
painted by `LDBrawlHud` above the classic strip's rightmost slot (`ULDHUD::RightmostActionSlotBox`), because the strip's right
side already carries the hand count and the build key. It shows 架 on ink, the key band "F 架招" (orange when ready), the
cooldown draining from the top with its seconds, a white frame while the window is open, 收招 in live red during the act lock
(a thrown E or a whiffed parry; the red band runs out to the left with the time left), a red frame as a press is refused, and 架住 / 架空 for a beat after a window closes.

Sounds reuse existing cues with the same meaning, so no new asset was needed: a whiff plays `LockoutOn`, the slot ready again
plays `UISlotReady`; a catch is silent here because the world already plays `SelfParry` from the `CardParry` effect. A window
that closes into the act lock is a whiff; one that closes with no lock within 0.15 s is a catch.

## Portraits

`ULDBrawlPortraits` (client only, 淫人王 only) takes one half-length picture a seat in the match's first pick: every body stands
in its look and its family's stance 300 m over the arena under its own three lamps, and after 3 s each is shot alone, a quarter
second apart (`LD_BRAWL_PORTRAIT seat= taken= ms=`, 36 to 67 ms each in a real match). `Compose` exposes it by the body's bright
parts and cuts it out by scene depth. The plates show the head (`PlateBox`), the reveal shows both fighters half-length; until a
picture exists both keep the seat's drawn avatar, and the classic mode never asks for one.

## Hitches in recordings

The engines on this machine share one zenserver. Another worktree starting an engine shuts it down and starts it again, and a
running game waits: the 2.7 s frame of 2026-12-24 10:54:19 UTC is brawl-duel's launch at 10:54:16. Check
`LogZenServiceInstance` in both logs before looking for the cause in the game.

Still open for combat moments: a dash dodge (`SelfDash` already sounds), a heavy hit's hitstop and a shove are world effects
owned by the combat thread; nothing extra is painted for them on the HUD.

## Tests

`LDBrawlHudTests.cpp`: `Lockdown.Rules.Brawl.HudModel`, `.HudMoments`, `.HudTies`, `.HudEdge`, `.HudParry`, `.Music`; `LDBrawlShowTests.cpp`:
`.Staging`, `.Crowd`, `.AudioGate`, `.HudResults`.

## Real-match check (2026-12-24)

A real client (claude/brawl 3e1ffebb6) ran from the lobby with `-LDBrawlUIProbe`: the sign and rule line in the room, then four
rounds in the arena with real knock-outs (the seat was idle, so it lost every duel): reveal, pick countdown with the foe's
build, 3-2-1 and the bell, 被击倒, 这一场输了, 等另外两场 with live scores, the strip, the short settle. The fifth round never
ended: two idle seats tie every ball at the cap and the board has no tie limit (reported to the main thread), so the
championship and the crown were only seen through `-LDBrawlUIPreview`. The F slot was only seen in the preview: in the real run
the DUEL.* switches were off, so the owner view had no parry.


Later the same day, on claude/brawl e2e7b5051: a real first round ended in a settle whose table already counted it, in the same
order as the server's `LD_BRAWL_ROUND_END`, and the skip (sent by the probe through `ULDUIRoot::SkipBrawlSettle`) ended it
after 3 s instead of 8 (`LD_BRAWL_SETTLE_SKIP`). The Space press and the mouse click themselves were not tried. The rulings
3 and 5 to 9 were seen only in the preview.

A whole match on claude/brawl-show (merged with claude/brawl 38fe394aa), recorded with `-LDBrawlShowPilot -LDBrawlShowWin`: seen in
its frames were the family pick, the edge's clock and 栏杆落了, 破绽, 架住, a watched ring-out with the loser down, the settle, the
championship card while the placement duels ran, the crown and the results with the 后街排行 moves. Not seen: a ring-out of the own
body, the refused parry's red frame, the settle skipped by a real key or click. No sound was listened to.
