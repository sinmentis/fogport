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
| Duel bar | top centre | my plate, name, family·record, life; the score knock `1 : 0` with pips; round title `第 n / N 回合`; in pick `选牌 N`; the ball clock `第 n 球` + seconds (red in the last 5 s); "这一场赢了 / 输了" when decided |
| Foe build | under the duel bar, pick window only | the foe's cards and actives (`LDResultBuild::Make`) |
| Standings strip | left | compact rank, name, record; "战绩 Tab 展开" |
| Table | centre, on Tab or for the whole settle stage | rank, seat, family, one mark per round (beat / lost), 胜 / 负 / 净击倒, my row in orange, 王 neon for the leader, "N 秒后进下一回合" |
| Others | under the duel bar once mine is decided | "等另外两场" with their live scores |
| Crown | full screen at the end | dimmed field, neon 淫人王, the champion's plate in bulb light, places row |

In a brawl world the classic score bug (top left), the minimap and the classic held scoreboard stand aside (`LDHUD.cpp`),
because the duel bar and the brawl table replace them. The 战况 link reads 战绩.

Lobby: when the host turns 淫人王 on, a neon 淫人王 sign lights on the room's right wall with
"五场循环赛 · 第一对第二打冠军战 · 约 10 分钟", and the rule line under the room count swaps from the classic badge line to
"六人循环斗牛 · 先拿 2 次击倒赢一场". Turned off, the room is exactly the classic one.

## Moments

`LDBrawlHud::FMoments::Observe` turns board changes into moments (each fires once and plays one cue):

| Moment | When | Lasts | Cue |
| --- | --- | --- | --- |
| Reveal | a new round's pick, incl. the first sample | 3.4 s | `BrawlReveal` |
| FinalIntro | pick of the placement round with me in ring 0 | 4.2 s | `BrawlFinalIntro` |
| BallLive | my ring's ball goes live (fallback: pick → fight) | 1.0 s | `BrawlBell` |
| ScoreFor / ScoreAgainst | a knock-out within the same duel | 1.5 s | `BrawlScoreFor` / `BrawlScoreAgainst` |
| DuelWon / DuelLost | my duel decided (overrides the score moment) | 2.6 / 2.2 s | `BrawlDuelWon` / `BrawlDuelLost` |
| Table | fight → settle | stage | `UIScoreboard` (existing) |
| Champion / Crowned | → over, someone else / me | stage | `BrawlChampion` / `BrawlCrowned` |

The last three seconds before a ball goes live count down big in the centre, with the existing `CountdownTick`.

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

## Dev capture

Development builds only (`WITH_DEV_AUTOMATION_TESTS`):

- `-LDBrawlUIProbe`: the host turns 淫人王 on and starts by itself, so the real arena can be captured with nobody at the keyboard.
- `-LDBrawlUIPreview`: over the real arena and the real six rows, a scripted minute (`LDBrawlHud::PreviewView`) replays a pick
  with the reveal, a 2:1 duel, the table, the championship intro and duel, and the crown, looping. Only the client's read of
  the board is replaced; the server is untouched.

## Reserved for combat (claude/brawl-combat, `BRAWL_COMBAT.md`)

The parry key F exists only in the brawl. Its slot is reserved right of the D slot of the ability bar, with its cooldown,
once the owner view carries the cooldown and the whiff stagger. Moments reserved for picture and sound: a parry caught
(the body's public `ReflectWindow` cue flag, `CardParry` effect), a parry whiffed, a dash dodge, a heavy hit's hitstop, a shove.

## Tests

`LDBrawlHudTests.cpp`: `Lockdown.Rules.Brawl.HudModel`, `.HudMoments`, `.Music`.
