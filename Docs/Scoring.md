# Scoring, XP, ranks and badges

This page explains how Dodge keeps score and how your profile grows. The rules are in
`Source/Dodge/DodgeScore.cpp`. The profile, XP, ranks, badges and leaderboard are in `Source/Dodge/DodgeProfile.cpp`.
The numbers in this page are set at the top of those two files.

## Dodges

A dodge scores when a weapon passes within 1.2 m of you without hitting. A weapon that passes further away scores
nothing. What a dodge is worth depends on what you were doing as the weapon passed:

| What you were doing | Base points | Callout |
|---|---|---|
| Standing or running (a sidestep) | 25 | NEAR MISS, CLOSE CALL |
| Roll, slide, low escape (L1), or a move that has just ended | 50 | DIVE ROLL, SLIDE UNDER, LOW ESCAPE, QUICK DODGE |
| A plain jump | 60 | AIR DODGE |
| Flip, backflip, somersault or flick, cartwheel | 75 | FRONT FLIP, BACKFLIP, AERIAL ESCAPE, CARTWHEEL |
| A two-button combo move | 125 | the combo's name, for example HURRICANE KICK |
| The taunt (R3), a showboat | 150 | the taunt's name |
| A standing dodge (hold L2, see below) | 60 | SWAY, MOONWALK, MATRIX LEAN, BOB AND WEAVE, TUCK HOP, LOW WEAVE |
| Super Speed, moving fast: it went through your afterimage | 30 flat (no closeness bonus) | TOO FAST |

**How close it was** multiplies those points:

- **PERFECT DODGE** (the weapon passed within 45 cm of your body): x2. It also counts as 2 links in your chain.
- **CLOSE CALL** (within 80 cm): x1.5.

**Several at once.** If you dodge two or more weapons within 0.35 s of each other, you get a bonus on top:

- DOUBLE DODGE: 150.
- TRIPLE DODGE: 375.
- BLADE STORM (four or more): 750.

These bonuses are multiplied by your chain multiplier, like dodges are.

## Standing dodges

Hold **L2** (Left Alt or V on the keyboard) and you plant your feet. The stick no longer walks you: each push is a
dodge done on the spot, the way you push against the way you face.

| Input, with L2 held | Dodge |
|---|---|
| Flick the stick to your left or right | SWAY: a boxer's slip, the head off the line |
| Hold it to the side | MOONWALK: you turn side-on and glide that way, 0.6 to 1.2 m, until you let go |
| Push it behind you | MATRIX LEAN: a deep lean back, under a high blade |
| Push it ahead | BOB AND WEAVE: a dip and a step under a high throw |
| Cross (Space) | TUCK HOP: a hop on the spot over the skimmer |
| Press L2 with the stick in the middle | the dodge that fits the blade coming: a hop for the skimmer, the lean (or the duck from behind) for the kunai, a sway or the LOW WEAVE for a shuriken, a 1.4 m moonwalk for the fuma |

Each one is light: after a short committed part you can go straight into the next (lean, sway, duck...), and
one asked for a moment early follows as soon as it can. Let go of L2 and you walk again. Focus is on R2 alone.

**UNTOUCHED.** A weapon that passes within 80 cm (a close call) while you do a standing dodge, with your feet
having moved less than 1 m, earns a style bonus on top of the dodge: **UNTOUCHED** (**SHIMMER** for the moonwalk,
which may travel up to 1.5 m). It is worth 40 points, plus up to 100 more the closer the weapon came (all 100 at
0 cm, none at 80 cm), times your multiplier and Gold.

**STILL x2, x3...** Style bonuses in a row build a streak: each one after the first is worth 25% more, up to double
at x5. Any other kind of dodge, a standing dodge that misses the bonus, a hit, or a chain that runs out ends the
streak. A streak of three or more (or a perfect one) is called out loud.

## The chain multiplier (x1 to x8)

Every dodge adds 1 to your **chain** (2 for a perfect dodge, 2 for a kick-back). As the chain grows, the
**multiplier** goes up, and it multiplies the points of every dodge and kick-back:

| Multiplier | x1 | x2 | x3 | x4 | x5 | x6 | x7 | x8 |
|---|---|---|---|---|---|---|---|---|
| Chain needed | 0 | 5 | 12 | 20 | 30 | 42 | 56 | 75 |

- **Keep it going.** You have 3.5 seconds after each dodge to make the next one. At higher multipliers you have a
  little less time: 2.45 s at x8. The timer pauses during the breathers between waves.
- **Go quiet** and the multiplier fades one tier at a time ("CHAIN FADING"), so a short pause costs a tier, not
  everything.
- **Get hit** and the chain breaks: back to x1 ("CHAIN BROKEN"). A shield that blocks the hit saves your chain.

## Other points

| Moment | Points |
|---|---|
| RETURN TO SENDER (a kicked-back weapon hits its ninja) | 400 x multiplier |
| DECOY (a weapon bursts one of your Shadow Clone doubles) | 50 (100 with Double Style) |
| THUNDER CLAP (each weapon it shatters; adds 1 to the chain if it breaks any) | 60 x multiplier |
| A Life power-up while your lives are full | 250 |
| WAVE CLEAR | 500 x the wave number (500, 1,000, 1,500) |
| UNTOUCHABLE (a wave with no hits) | 750 x the wave number |
| LEVEL CLEAR | 2,500 |
| LIFE BONUS | 1,250 for each life left |
| FLAWLESS (the whole level without a hit) | 5,000 |
| TIME BONUS (at the end, cleared or not) | 25 for each second survived |
| CHAIN BONUS (at the end, if your best chain was 5 or more) | 50 x your best chain |

**Gold power (Double Style):** while it is on, everything you earn from dodges, multi-dodges, kick-backs and power-ups
is doubled. Wave and end-of-round bonuses are not doubled.

**Shadow Clone:** for 10 seconds (more with perks), every new move (a roll, slide, flip, somersault, cartwheel,
flick, escape or combo) leaves a smoky double of you, frozen where the move began. Up to 3 stand at once; the oldest
goes first, and each lasts about 3 seconds. About half the throws go at a double instead of you. A weapon that passes
through one bursts it into smoke: a DECOY, 50 points (shown as a callout the first time each round).

**Super Speed:** for 8 seconds (more with perks), James runs about 1.7 times as fast and every dodge, flip and combo
plays a quarter quicker. Wind streaks and afterimages trail him. Run fast and nothing can touch you: while he runs
at more than about half his boosted speed, or is in any dodge move (not a stand dodge, the taunt or a hard landing), a
weapon or icicle that reaches him goes through a speed afterimage instead. That is **TOO FAST**: a dodge, 30 points
times the multiplier, one link of chain, no closeness bonus, no multi-dodge or skate bonus, so it pays less than any
perfect dodge. Stand still, plant your feet (stand mode) or barely move, and you are hit as usual.

**Still Water:** for 3 seconds (more with perks), every weapon in the air stops where it is, ringed with frost, and the
ninjas stop mid-throw. You move as normal, but a frozen weapon still hits you if you walk into it. Then time snaps back
and the weapons fly on. Dodging a weapon as it flies on scores as usual.

**Thunder Clap:** a stored charge, shown in the power-up cards with its button. Press the touchpad (G on the keyboard)
to shatter every weapon within 6 m of you (7.5 m with the perk) and stagger the two nearest ninjas for 2 seconds. You
can hold up to 3 charges; a new Thunder Clap only drops once your charges are spent.

**Cloud Step:** for 12 seconds (more with perks), you can jump once more in mid-air, off a puff of cloud (twice with the
perk). It keeps your flip going, or starts a short air flip.

**Ice Skates (level 2, The Frozen Pass, only):** for 10 seconds (more with perks), you skate: about 1.6 times your run
(capped at 1.8 times with Super Speed on top), with long, low-friction carving turns, and slides and rolls become long
ice carves. A pale scratch trails behind each blade. Holding L2 plants you as usual (a hockey stop); you skate again
when you let go. Every dodge while the skates are on scores a bonus on top of the dodge:

- **ON ICE:** 30 points, for any dodge.
- **CARVE:** 60 points instead, for a dodge in a roll, slide or low escape, or in the moonwalk glide.

Both are multiplied by how close it was (x1.5, x2), your multiplier and Gold, like the dodge itself. A close slide
on the skates at x4 is worth (75 + 90) x 4 = 660.

**Snow and ice (level 2):** the frozen pass is slippery. Let go of the stick at a run and you skid about 0.6 m to a
stop (a quarter of a metre on level 1); slides, rolls and the low escape go about a third farther and glide out at
the end. On the dark, glossy ice patches it is more again: about 1.1 m to stop, and slides go 60% farther. Standing
dodges stay planted on either. The tuning is in `Source/Dodge/DodgeSurface.cpp`.

**How often each power-up drops** (relative weights; the same kind never drops twice running):

| Power-up | Wave 1 | Waves 2 and 3 |
|---|---|---|
| Shield | 3 | 3 |
| Focus Surge | 2 | 2 |
| Smoke Bomb | 1 | 2 |
| Double Style | 2 | 2 |
| Kick Back | 2 | 3 |
| Shadow Clone | 1 | 2 |
| Super Speed | 2 | 2 |
| Still Water | 1 | 2 |
| Thunder Clap (none while you hold a charge) | 1 | 2 |
| Cloud Step | 1 | 2 |
| Ice Skates (level 2 only; none while you wear a pair) | 3 | 3 |
| Extra Life (only after you lose a life) | 3 | 3 |

## What a round is worth

These figures come from a simulation of the level, so they are only a guide:

- **A round lost in wave 1 or 2:** about 5,000 to 15,000.
- **A clear with a few hits, mostly sidesteps and rolls:** about 40,000 to 50,000 (grade B).
- **A clean clear with plenty of flips and combos:** about 55,000 to 65,000 (grade A).
- **A great clear with no hits and a multiplier of x7 or x8:** 75,000 or more (grade S).

## Grades

| Grade | You need |
|---|---|
| S | 75,000 or more, the level cleared, and every life kept |
| A | 50,000 or more, and the level cleared |
| B | 30,000 or more, and the level cleared |
| C | 10,000 or more, or the level cleared |
| D | anything else |

## Your profile

Up to 3 players can have profiles on one computer. The first one, PLAYER, is made for you. Your profile keeps your
level, rank, lifetime stats (rounds, dodges, best score, best chain, kick-backs, play time), badges, and your place on
the local top 10. It is saved at the end of each round and whenever you change profiles.

The save file is `Saved/SaveGames/DodgeProfile.sav`. A backup copy, `DodgeProfile_Backup.sav`, is loaded if the main
file is ever damaged. A damaged file is kept as `DodgeProfile.corrupt.sav`, never deleted.

### XP

At the end of each round you earn XP:

| For | XP |
|---|---|
| Score | 1 for every 15 points |
| Each dodge | 2 |
| Each perfect dodge | 5 more |
| Each RETURN TO SENDER | 20 |
| Each wave cleared | 100 |
| Clearing the level | 400 |
| Each star | 100 |
| Grade | S 600, A 400, B 200, C 100 |
| A new high score | 250 |
| Each new badge | 150 |

Each level needs 400 XP more than the one before it. Level 1 to 2 needs 1,000, level 2 to 3 needs 1,400, and so on.
The top level is 50. A clear earns about 4,000 to 7,000 XP. A round lost early earns a few hundred.

### Perks

Levelling up makes the power-ups better, one number at a time, up to level 30. At level 1 they are the game's base
values. The table lives in one place, `PerkSteps` in `Source/Dodge/DodgeProfile.cpp`
(`UDodgeProfileSubsystem::GetPerkLadder`, `GetPowerTuning`).

| Level | Perk | From | To |
|---|---|---|---|
| 1 | (base values) | | |
| 2 | Shield lasts | 12 s | 14 s |
| 4 | Power-ups wait on the floor | 9 s | 11 s |
| 6 | Double Style lasts | 10 s | 12 s |
| 8 | Kick Back kicks | 3 | 4 |
| 9 | Super Speed lasts | 8 s | 9.5 s |
| 10 | Focus Surge lasts | 6 s | 7.5 s |
| 11 | Cloud Step lasts | 12 s | 15 s |
| 12 | Smoke Bomb blinds for | 4 s | 5 s |
| 13 | Still Water lasts | 3 s | 3.5 s |
| 14 | Shadow Clone lasts | 10 s | 11.5 s |
| 15 | Shield lasts | 14 s | 16 s |
| 16 | Thunder Clap reaches | 6 m | 7.5 m |
| 17 | Ice Skates last | 10 s | 11.5 s |
| 18 | Kick Back lasts | 15 s | 20 s |
| 20 | Cloud Step jumps | 1 | 2 |
| 21 | Double Style lasts | 12 s | 14 s |
| 22 | Super Speed lasts | 9.5 s | 11 s |
| 24 | Power-ups wait on the floor | 11 s | 13 s |
| 25 | Thunder Clap charges | 1 | 2 |
| 26 | Still Water lasts | 3.5 s | 4 s |
| 27 | Focus Surge lasts | 7.5 s | 9 s |
| 28 | Ice Skates last | 11.5 s | 13 s |
| 29 | Shadow Clone lasts | 11.5 s | 13 s |
| 30 | Kick Back kicks | 4 | 5 |

The results screen shows PERK UNLOCKED (for example "SHIELD 12s -> 14s") when a level-up earns one. The profile page
shows every perk on a track, the next one, and each power-up's value now. Picking up a power-up that has a perk shows
it under the power-up's name. Extra Life has no perk.

### Levels

Clearing a level opens the next one. The profile keeps the highest level cleared (`HighestLevelCleared`). After a
clear the results screen offers NEXT LEVEL first, and on the title screen left and right on PLAY pick any open
level.

### Ranks

| From level | Rank |
|---|---|
| 1 | Initiate |
| 3 | Apprentice |
| 6 | Shadow |
| 10 | Blade Dancer |
| 15 | Wind Walker |
| 21 | Storm Rider |
| 28 | Kensei |
| 36 | Grandmaster |
| 45 | Legend |

### Badges

| Badge | How to earn it |
|---|---|
| First Steps | Finish your first round |
| Survivor | Clear Level 1 |
| Dance with Blades | Reach a 10-dodge chain |
| Whirlwind | Reach a 30-dodge chain |
| Eightfold Path | Reach the x8 multiplier |
| Hair's Breadth | Make 10 perfect dodges in one round |
| Acrobat | Make 25 acrobatic dodges in one round |
| Double Trouble | Dodge two weapons in one breath |
| Thread the Needle | Dodge three weapons in one breath |
| Special Delivery | Kick back 3 weapons in one round |
| Return to Sender | Kick back 25 weapons in all |
| Untouchable | Clear a level without a hit |
| Last Breath | Clear a level on your last life |
| Combo Artist | Dodge during all eight combo moves and a showboat (over any number of rounds) |
| Power Hungry | Collect 5 power-ups in one round |
| Rising Star | Score 25,000 in one round |
| Living Legend | Score 100,000 in one round |
| S Rank | Earn an S grade |
| A Thousand Cuts | Dodge 1,000 weapons in all |
| Dedicated | Play 25 rounds |

### The leaderboard

The leaderboard is the top 10 scores on this computer, from every profile. Each line shows the name, score, grade,
date and the player's level at the time, and a diamond with the hero's initial in the hero's colour. All three
heroes share one board.

## Practice scores nothing

PRACTICE on the title screen opens the practice setup: any level (even one you have not unlocked), the weapons
thrown, the throw rate, how many ninjas throw, the icicles, slow motion, no damage, unlimited Focus and the
close-call meter. Power-ups: POWER-UPS picks NONE, DROP IN (they appear on the floor as in a real round), ON DEMAND
(any one at once from the practice menu's GIVE POWER-UP) or BOTH (the default). DROP RATE sets how often they drop:
0.25x, 0.5x, 1x (a real round's rate, one every 8 to 12 seconds), 2x or 4x (at 2x up to two lie on the floor at once,
at 4x three). On the GIVE POWER-UP page, Triangle (Tab) or a click on a card's DROPS tag picks which ones can drop.

Nothing in practice counts. The callouts still name each dodge, but nothing adds up: no score, no XP, no grade, no
stats, no badges, no high score and no leaderboard entry, and practice never moves your level or perks. Practice never ends
either: lose every life and the hearts fill again. The close-call meter shows how near each weapon passed
(PERFECT under 45 cm, CLOSE under 80 cm, NEAR MISS under 130 cm), but only as a training aid.

The one thing practice keeps is the **move drills** list: each move and combo you do in practice is ticked off on
your profile for good. Drills give no XP and no badges. To play for real, choose PLAY LEVEL N FOR REAL from the
practice menu.

## Heroes

PLAY opens the hero page: James, Kaede or Tsuki. Left and right (the stick, the arrows or A and D), or the mouse over
a tab, show each one live, turning slowly; Cross, Enter or a click plays as them. The pick is remembered in your
profile. The practice setup has its own PLAY AS row, which is never remembered. The hero's art is on R3 (R on the
keyboard); T taunts for everyone, and R3 is still James's taunt, since he has no art.

**James, the Outsider (flow).** His chain fades 30% slower. A move that is not a sidestep and differs from his last two
moves is a FLOW link: it adds one more to the chain and shows FLOW after the move's name. His Kick Back is a kick:
crescent, martelo, chapa and queshada in turn. The blade's return scores RETURN TO SENDER.

**Kaede, the Still Blade (iaido).** Hold the art and she drops into her stance. She is rooted and turns in place with
the stick. Let go and she draws. Every blade (shuriken, kunai, skimmer) in an arc of 110 degrees in front of her, up
to about 2.2 m, is cut. So is any blade that enters the arc in the next 0.12 seconds.
- Each blade cut is a STEEL CUT: 80 points x the multiplier for each blade, counted as a dodge (an acrobatic one) and
  a link in the chain.
- A blade cut in its last 0.15 seconds before it would hit her is a PERFECT DRAW: it scores double and counts as two
  links.
- She cannot cut a fuma (too big), an icicle, or anything behind her.
- After the cut she resheathes for 0.6 seconds, rooted and open.
- She runs at 90%. Her air flips, flicks and leaping somersaults share a 1.5-second cooldown (the side somersault is
  free).
- Her Kick Back is a return cut: the blade flies home and scores RETURN CUT. A blade she has kicked back is still cut
  by a draw.

**Tsuki, the Fox of the Pass (rewind step).** Press the art and she snaps back to where she stood one second ago,
leaving a foxfire after-image. It recharges in 6 seconds. A weapon that passes within 0.4 seconds of the step is a FOX
STEP: an acrobatic dodge. Arriving gives no invulnerability, so she can step back into a blade. She has two lives, not
three. Her Kick Back is foxfire: the blade burns blue, homes in on its thrower and scores FOXFIRE.

**Stars and lives.** Stars count the lives lost, not the lives left, so Tsuki's two lives do not cap her at two stars.
Her life bonus at the end is smaller, because she has fewer lives to keep.

**Power-ups by hero.** Every power-up and perk works for every hero.
- Super Speed does not outrun a blade while Kaede is in her stance.
- Under Still Water, frozen blades can be cut, but a cut there is never a PERFECT DRAW.
- On Ice Skates, the stance stops Kaede dead, and Tsuki's rewind still works.
- Shadow Clone copies whichever hero is shown. Tsuki's after-image is not a decoy.
