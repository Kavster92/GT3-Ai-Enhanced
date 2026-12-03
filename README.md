GT3[Ai]Enhanced - I spent 70 hours hallucinating into an ai chat window, ranting into thin air about tyre wear, stupid drivers and curbs so high you can physically lick the sun. I am unshowered, unfed and unwatered and have been since I started this. I've had more fun doing this project than any other job I've ever had. Please be kind, lets work together to breathe new life into what has got to be the smoothest and most precise control set for a driving game ever made. It just doesn't miss honestly bruv. (Work in progress)

TLDR:
New Ai model and curb drawing model for all cars all tracks. Has drivertars, nemesis and a dynamic strength control system for all cars on track, even if they are blue flaggers. The ai matches your pace, fights you for the lead, and can undercut you in the pits.

Test case:
3 x 40 lap races on Seattle circuit

Summary:
Holy shit it works.

------------------------------------------------------------------------------------------
==========================================================================================

An AI that wants to win, kerbs you can drive on a stretched circuit, Performance Points,
PP-matched grids and a full garage editor - for Gran Turismo 3 A-Spec on GT3-PC-ENHANCED
1.0.2b (gt3pc.exe).

CONTENTS
  1. What this is
  2. Install / uninstall
  3. The headline: kerbs that ignore the course Y scale
  4. The AI - why it is aggressive, and why that is the point
  5. Every AI feature, what it does, why it makes the racing better
  6. The HUD overlay
  7. Performance Points (PP) - the formula and where it lives in the game
  8. PP-matched opponent fields
  9. GT3 Garage Editor
 10. Game settings we discovered while building it (gt3pc.ini + the game's own behaviour)
 11. Recommended setup
 12. Logs, safety, performance
 13. Known limits
 14. Full settings reference (GT3AdaptiveAI.ini)


==========================================================================================
1. WHAT THIS IS
==========================================================================================
Stock GT3 AI drives a fixed line at a fixed pace. It doesn't attack, doesn't defend with
intent, doesn't remember you and doesn't care who wins. Once you're faster, the race is
over by lap 2.

GT3[Ai]Enhanced keeps the game's own AI driving every car in real time and adds a race
brain on top of it. That brain decides when each car pushes, attacks, defends, makes
mistakes, pits, holds a grudge or gives up a gap. On top of that sit a Performance Points
system that rates every car, grids built from cars rated against yours, kerbs rebuilt so
that height-scaled circuits stay drivable, and a standalone garage editor for the save.

Files
  ksuser.dll               Performance Points module. The game loads it; it then loads
                           GT3AdaptiveAI.dll and forwards the 8 ksuser exports.
  GT3AdaptiveAI.dll        Adaptive AI, kerbs, mirror, HUD overlay.
  GT3AdaptiveAI.ini        All settings: [AdaptiveAI] and [PerformancePoints].
  GT3AdaptiveAI_grid.txt   Grid memory (written by the mod after each race).
  GT3GarageEditor.exe      Standalone save/garage editor.
  GT3AdaptiveAI_source.zip Source (src/, test/, dist/build.sh).

No game file is modified. Everything is hooked in memory at start-up.


==========================================================================================
2. INSTALL / UNINSTALL
==========================================================================================
Requirements: GT3-PC-ENHANCED 1.0.2b, US data (data_US).

Install
  Copy ksuser.dll, GT3AdaptiveAI.dll, GT3AdaptiveAI.ini and GT3GarageEditor.exe into the
  folder that contains gt3pc.exe (bin). Start the game as usual.

  IMPORTANT: never copy GT3AdaptiveAI.dll over ksuser.dll. ksuser.dll is the PP module;
  overwriting it removes PP from car names and the matched grids.

Uninstall
  PP only, no AI:   delete ksuser.dll, rename GT3AdaptiveAI.dll to ksuser.dll.
  Everything:       delete ksuser.dll and GT3AdaptiveAI.dll.
  Each feature also has its own on/off switch in the ini.


==========================================================================================
3. THE HEADLINE: KERBS THAT IGNORE THE COURSE Y SCALE
==========================================================================================
The problem
  GT3-PC-ENHANCED can stretch every circuit vertically (gt3pc.ini [Game] CourseScaleY).
  At 185 % the hills, crests and compressions become dramatic - but the game multiplies
  EVERY height of the driving surface, and it bakes that into the course when it loads.
  A 10 cm kerb lip became a 18.5 cm step, its face 1.85x steeper. Kerbs on the racing line
  turned into launch ramps and suspension breakers; the AI hit them on every lap.

What the kerb modifier does
  When a course loads, after the game has applied its height scale, every kerb on every
  track is rebuilt from its road edge as a modern, smooth, F1-style kerb:
  - The road surface and the kerb's edge on the road never move. The circuit keeps its
    full stretched elevation; only the kerb profile is rebuilt.
  - Height: the original kerb's own height at that spot (median over +-3 m), capped at
    KerbProfileMaxHeightMetres (0.5 m). One coherent height, no random spikes.
  - Rise: a smooth, flat-tangent curve starting out on the road, never steeper than
    5 cm per 20 cm (25 %). A taller kerb gets a longer ramp (KerbProfileRiseFactor 7.5).
  - Flat on top across the kerb, following the ground, so banked kerbs stay level with
    their surroundings; the same smooth fall behind it; ends taper; gaps up to 2.5 m are
    joined so separate kerb "pillows" become one kerb.
  - The old scaled kerb is removed: pushed just beneath the new one, or flattened to its
    own foot where no new kerb is built. No trenches, no steps left behind.
  - Raised concrete platforms behind kerbs (Seattle's rims) are met at their own height and
    the kerb runs over them to the barrier (3 m at most).
  - The cars drive on the new kerb (wheel contacts follow its profile) AND it is drawn:
    the visible kerb matches the driven kerb exactly.
  - The wheel-contact surface is smoothed: where two kerbs meet the higher one counts,
    kerb ends ramp down for the wheels, the surface may climb no faster than 0.6 per metre
    from the real ground around it, never more than 0.42 m above it, and contact slope is
    capped. Checked with a physics scan of every wheel contact over every kerb (Seattle:
    max contact slope 4.21 -> 0.70, max lift 0.55 -> 0.37 m, no up-step over 0.14 m) - no
    invisible spikes that launch a car.

How it looks
  - Each track's OWN kerb textures are used (found offline from the textures the
    original kerb geometry uses, colour-checked): Tokyo R246, Apricot Hill, Deep Forest,
    Grand Valley, Laguna Seca, Midfield, Monaco, Rome, Route 11, Route 5 (wet and dry),
    Seattle, Trial Mountain, and their reverses.
  - At every race load each kerb gets ONE look for its whole length: the texture as the
    course lays it, its red/white halves as regular blocks, or a light/dark pair
    alternating, in blocks or checks of 1-3 m, mirrored or not. It changes corner to
    corner and race to race, never inside one kerb.
  - Colours twice as long along the kerb (KerbPaintLengthScale 2) - less dazzle at speed.
  - Race wear on top: rubber streaks along the line, dirt patches, light grime.
  - Tracks without a found kerb texture get flat red / white / blue paint.
  - Drawn up to 400 m from your car (KerbPaintDrawMetres) so nothing pops in.
  - Drawn 4 cm above the driven profile (KerbPaintLiftMetres) so it never flickers
    against the surface beneath; behind kerbs with raised rims (Seattle) the paint's top
    and back rows sit above the highest ground nearby.

Seattle specifics
  Seattle's kerb tops are separate layers that look like road edges. They are detected,
  moved to the kerb's foot and turned to face the road. The railway/tram crossing before
  the final sector and the raised pit divider are left exactly as the game made them.
  Paint stops 25 cm onto a platform so the pavement shows. Checked with a smoothness scan
  of the finished surface: steps over the limit reduced from 1,066 to 333 (the rest are
  mostly kerb ends at tyre walls).

Why it matters
  Height scaling is the most dramatic thing the enhanced port offers - and without this,
  it ruins the kerbs. With it you get the stretched circuit AND kerbs you can attack,
  the AI can use them, and the dive (section 5) can treat a kerb as usable road.

Switches
  KerbProfile=2 (0 off, 1 height-scaled courses only, 2 always), KerbTextures=1,
  KerbPaint=1, KerbVisual=1. See section 14 for every value.


==========================================================================================
4. THE AI - WHY IT IS AGGRESSIVE, AND WHY THAT IS THE POINT
==========================================================================================
This AI is extremely aggressive. It is built to want to win.

- It dive-bombs. When you leave a gap at turn-in, the car behind will go for it - cleanly
  if the gap is big, with two wheels on the grass if it's brave enough.
- It hunts. The moment you lead, every car behind you gets a large pace advantage and
  chases you down at full throttle.
- It refuses to let you cruise. Build a 20 s or 1 km lead and ANTI-GLOAT MODE switches on:
  the whole field comes after you at maximum until five cars are back within 100 m.
- It punishes mistakes. Go off or lose speed and the cars behind smell blood and pounce.
- It holds grudges. Hit the same car repeatedly and it becomes your nemesis - in this race
  and, through grid memory, in the next one.
- It hits back. Rear-end an AI car and the stewards give IT a boost to come straight back
  at you.

Why this is more fun
  A race is only a race if the other cars want the win as much as you do. A passive AI
  turns every event into a time trial with obstacles. An AI that attacks makes every
  lap a question: did I leave the inside open? Is he close enough to dive? Can I hold
  him off until the straight? Your position is never safe, so every corner matters.

Why it is still fair
  Aggression is not cheating, and the system is built around that line:
  - No invisible straight-line speed while chasing (ChaseStraightShare=0): chase pace
    comes from later braking and faster corners - things you can see.
  - Boost costs tyres. Every % of AI boost burns AI tyre life in the game's own wear model.
    A car that chased you hard for five laps fades or has to pit.
  - The stewards penalise an AI that rear-ends you (-8 % and 85 % throttle for 6 s).
  - The no-ram zone: any AI car within 30 m behind you closing faster than 8 km/h loses
    every boost and lifts, so the pack and the hunt don't punt you under braking.
  - Clean racing: alongside you on the inside, it leaves room and never squeezes.
  - Your own crashes never slow the field down, and the field is never secretly slowed
    late in a race - no sandbagging exploit, no "hit a car and the AI goes soft".
  - Drive clean and consistent and the cars ahead give the gap back (the reward feed).
  - The hunt fades out inside the last metres (40 m -> 10 m), so the final pass is a fair
    fight between two cars.

Replayability
  - Every AI car has a fixed personality from its model and grid slot (THE WALL, HOTHEAD,
    GENTLEMAN, CLOSER, FAST STARTER, RACER): learn who brakes late, who defends, who
    fades.
  - Grudges, nemeses and form carry between races (GT3AdaptiveAI_grid.txt): the car you
    punted last race remembers.
  - AI cars race each other: form waves, battles, AI-on-AI passes. The order reshuffles
    without you.
  - Every driver has its own pit level and push/save strategy: races split on tyre
    strategy, undercuts are real.
  - Kerb looks change every race load.
  - PP-matched grids mean every race is close regardless of the car you pick, so every
    car in your garage is a fresh challenge.
  - Everything is seeded from car, lap and distance, so a replay of a race behaves the
    same.

  In the first long test (Seattle, 40 laps, 15 cars): 205 player position changes, led
  11 laps, 77 % of the race in the top 3, and the last lap went P1 -> P12 -> P6.
  That is the kind of race this mod is for.

If it is too much
  Difficulty (-1.5 default; lower = easier), HuntMaxPct, HuntPct, AntiGloat=0, Dive=0,
  AiMistakeScale (higher = more AI errors), Stewards, Pressure, Nemesis. Every feature
  has a switch.


==========================================================================================
5. EVERY AI FEATURE, WHAT IT DOES, WHY IT MAKES THE RACING BETTER
==========================================================================================
All pace is applied through the AI's own decisions (corner target speed, throttle,
lateral line). Physics speed is only used for the hunt / anti-gloat (and TimeScaleAssist
if you turn it on).

---- 5.1 ENGAGEMENT BY POSITION x RACE PROGRESS ----
What: In P1-P6 the full model runs. In P7, P8, P9+ the field is slowed by up to -10 %
  early on, and that slowdown fades to nothing by 60 % of the race. Never a cliff.
Why: Starting from the back is winnable, but sitting in 7th to keep the field slow and
  then sweeping past in the last laps doesn't work. (The old version had a P6/P7 cliff:
  -10 % to full pace in 3 s - an exploit.)
Keys: EngageOnlyInTop, EngageAtPosition 6, BehindTopBoost -10, BehindRampPlaces 3,
  BehindFadeAtRaceFraction 0.6, EngageRampSeconds 3.

---- 5.2 CALM WINDOW ----
What: Your contacts, offs and pit stops never slow the field; those laps are left out of
  your measured pace, and nothing slows for 10 s after them.
Why: Logs showed the field slowing after every crash - hit a car and the AI went soft.
  Your mistakes are now opportunities for the AI, not gifts to you.
Keys: CalmSeconds 10.

---- 5.3 CHASE ----
What: The 3 cars directly behind you gain 2.5 % per second of gap beyond the director's
  target, up to +12 %, corner speed only.
Why: The cars behind keep coming. Corner-only means you see HOW they gain (later braking,
  faster entries), never a car in the same PP rating that mysteriously pulls you on a
  straight.
Keys: ChaseCars 3, ChaseGainPerSecond 2.5, ChaseMaxBoost 12, ChaseBoostRatePerSecond 2,
  ChaseStraightShare 0, LeadGraceSeconds 3.

---- 5.4 THE DIRECTOR: BUILD-UP / PEAK / RELAX ----
What: Modelled on the Left 4 Dead AI Director. Build-up: chasers sit 0.6 s behind (in
  your mirror). Peak: the nearest chaser within 1.2 s attacks in the braking zone at the
  end of one of the two longest straights (found from the racing line), +3 % and pulls
  out to pass. Relax: after the attack, chasers drop back to 2 s for 15 s.
Why: Constant pressure is just difficulty; waves are drama. You get the slow build of a
  car filling your mirror, a real attack at a real overtaking spot, and a breath before
  the next one.
Keys: Director, DirectorBuildGap 0.6, DirectorAttackGap 1.2, DirectorAttackBoost 3,
  DirectorRelaxGap 2.0, DirectorRelaxDrop 2, DirectorRelaxSeconds 15.

---- 5.5 THE DIVE ----
What: At turn-in, the car attacking from within 15 m measures the room you leave on each
  side by walking the track surface (kerbs count as track; grass, gravel and sand don't):
    CLEAN DIVE        inside room >= car width + 0.3 m: late-braking move up the inside
    AROUND THE OUTSIDE outside room and it is quicker
    RISKY DIVE        0.6-1.0 car width inside: two wheels off
    HOLD              otherwise
  Every driver can try every move. Boldness (bravery, aggression, a grudge, the last lap)
  decides how often and into how small a gap. Racecraft decides how well: brake point
  late-and-right, too late and runs wide, or too early and never gets alongside; and how
  accurate the line is. The grass does the punishing; contact goes to the stewards.
  Offline: a bold driver went for 91 % of clean openings vs 59 % for a timid one.
Why: Overtakes stop being "faster car drives past". They become moves - committed,
  sometimes desperate, sometimes botched. Leaving the door open has a cost.
HUD: <MODEL> DIVES INSIDE / AROUND THE OUTSIDE / LUNGES.
Keys: Dive, DiveRangeMetres 15, DiveMarginMetres 0.3, DiveRiskyMinWidths 0.6,
  DiveSeconds 5, DiveExitHoldSeconds 1.5.

---- 5.6 THE HUNT ----
What: Whenever you lead, every AI car behind you (lapped ones too) gets +17 %, plus
  0.6 %/s for every second it is more than 3 s back, up to +30 %. Mostly as physics speed
  (grip and power alike), a little as corner speed; full throttle, no breather. It fades
  from 40 m behind you to nothing at 10 m. The field is never slowed while you lead.
Why: Leading should be the hardest place on the grid, not a cruise. The fade means the
  car arrives on your bumper fast, but the actual pass is a fair fight.
Keys: Hunt, HuntPct 17, HuntPctPerSecond 0.6, HuntFreeGapSeconds 3, HuntMaxPct 30,
  HuntFadeStartMetres 40, HuntFadeEndMetres 10, HuntRatePctPerSecond 3,
  HuntCornerShare 0.15, HuntPhysicsShare 1.0.

---- 5.7 ANTI-GLOAT ----
What: 1,000 m or 20 s clear of 2nd: the HUD shows ANTI-GLOAT MODE ACTIVE and every car
  behind runs at the hunt maximum until 5 of them are within 100 m of you.
Why: A runaway lead is a dead race. This brings the whole pack back into play.
Keys: AntiGloat, AntiGloatMetres 1000, AntiGloatSeconds 20, AntiGloatOffCars 5,
  AntiGloatOffMetres 100.

---- 5.8 THE PACK ----
What: From P2 up, every AI car within 20 s behind you closes into a train: the first at
  the director's gap, each next one 0.9 s behind the car in front.
Why: Leading or running 2nd means a queue of cars waiting for one mistake. One lock-up
  and you can lose three places.
Keys: Pack, PackGapSeconds 0.9, PackRangeSeconds 20, PackMaxSlowdown 2.

---- 5.9 NO-RAM ZONE ----
What: An AI car within 30 m behind you closing faster than 8 km/h loses every boost at
  once (chase, hunt, physics) and lifts (-4 % corner speed, 85 % throttle) until it stops
  closing.
Why: The first versions of the pack and hunt ran into the back of the player under
  braking (126 AI rear-ends in one 40-lap race). Aggressive, not dirty.
Keys: NoRamZoneMetres 30, NoRamClosingKmh 8, NoRamLiftPct 4.

---- 5.10 THE TAIL ----
What: A car behind you more than 3 s behind the car ahead of it, and not in the chase or
  pack, speeds up 1 %/s per second over, up to +6 %.
Why: The back of the field closes up and keeps racing instead of falling asleep.
Keys: Tail, TailGapSeconds 3, TailGainPctPerSecond 1, TailMaxPct 6.

---- 5.11 LAP LOCK ----
What: The cars AHEAD of you run your consistent pace. Your first 3 contact-free laps
  (laps 2-10, no off, no pit) within 1.5 s of each other set the target (their middle
  time); the fastest of them is a ceiling a car ahead may never beat. Blends in over 10
  laps. If no such set exists by lap 10, your 3 closest laps are used. A naturally slower
  car ahead is lifted 4 % at most.
Why: The race is set by how YOU drive, not by a hidden number. Cars ahead are catchable
  at your real pace, and a leader can't disappear with laps you could never drive.
Keys: LapLock, LapLockLaps 10, LapLockCount 3, LapLockRangeSeconds 1.5.

---- 5.12 RHYTHM AND THE REWARD FEED ----
What: Rhythm (0..1) = your lap pace vs your consistent pace (4 % band) x a penalty for
  your own mistakes (off 1.0, you hit a car 0.8, wall 0.6, lost >1 s on your own 0.5,
  racing incident 0.3; an AI car hitting you counts nothing; lap-1 contacts count a
  quarter). Mistakes fade by half each lap.
  Feed: every AI car ahead gives back up to 15 % of its gap (in metres) per lap x your
  rhythm: the leader the full rate, others 60 %. A leader more than 5 s up the road is
  always fed a little. Capped at 6 %, smooth, never more than 1.5x the plain share.
Why: Clean, consistent driving is rewarded with visible progress - "hunting the cars
  ahead". A messy drive earns nothing. You feel the gap come down because you earned it.
Keys: Feed, FeedRatePerLap 15, FeedAheadShare 0.6, FeedMax 6, FeedRatePerSecond 0.5,
  LeaderRunawaySeconds 5, LeaderFeedMin 0.25, RhythmPaceBand 4.

---- 5.13 MISTAKE ECHO AND THE RACE MASTER ----
What: Rare unforced AI errors anywhere in the field: lock-up, bogged exit, wide moment,
  and the "big moment" (overcooks a corner entry by 12 % and runs wide). Chance 0.12 per
  car per lap (x its nerves), at most one per car every 2 laps, never while alongside
  you. Multiplied by up to 4 when you're having a nightmare drive; cars within ~3 s of
  you err 1.5x as often so you see it. Overall scale x0.8.
Why: The AI is not a robot on rails. It makes the kinds of mistakes humans make, more of
  them when the race is chaotic, and you get chances to capitalise.
Keys: RaceMaster, RaceMasterChance 0.12, RaceMasterSpacingLaps 2, MistakeEcho 3,
  AiMistakeScale 0.8.

---- 5.14 PRESSURE ----
What: A car within 10 m of you for 1.5 s gets erratic: overcooks about half the corners
  (+4 % entry) and runs up to a wheel width wide; blocks aggressively (covers the inside,
  up to 25 km/h closing, side changes after 1 s). After you pass it: slipstream attack for
  12 s - tucks in for the tow, pulls out to the inside within 12 m, +2 % corner speed.
Why: Being chased is stressful for the AI too. Pressure creates errors - yours and
  theirs - and a passed car fights back instead of giving up.
Keys: Pressure, PressureDistance 10, PressureSeconds 1.5, PressureReleaseDistance 20,
  PressureCornerOverspeed 0.04, PressureMistakeChance 0.5, PressureRunWide 0.3,
  PressureBlockClosingKmh 25, PressureBlockCommitSeconds 1.0, SlipstreamAttackSeconds 12,
  SlipstreamAttackBoost 0.02.

---- 5.15 BLOCKING ----
What: An AI car ahead, with you 4.5-25 m behind and closing slower than 12 km/h, moves up
  to one car width (1.8 m) toward your side. Commits to one side for 2 s (no weaving),
  holds its line once you're alongside, never blocks while recovering, in the pit lane or
  for 3 s after going off.
Why: Passing has to be earned. Defence is legal and readable: one move, no weaving, no
  squeezing.
Keys: Blocking, BlockClosingKmh 12, BlockRange 25, BlockMaxOffset 1.8, CarLength 4.5,
  BlockLateralSpeed 1.2, BlockCommitSeconds 2.0.

---- 5.16 CHARACTER LAYER ----
Built from research into GRID, GT Sophy, Forza Drivatar and Grand Prix 4 AI.
  Personalities: fixed traits per car model + grid slot (aggression, bravery, composure,
    racecraft, stamina) -> THE WALL, HOTHEAD, GENTLEMAN, CLOSER, FAST STARTER, RACER. Same
    car, same driver, every race.
  Nemesis: repeated contact with one car builds a grudge (~5 hard contacts for a hothead,
    ~13 for a calm driver). Over the threshold: +2 % pace, always pressuring you,
    slipstream attack after every pass, blocks at any closing speed.
  Opportunism: you go off, lose a lot of speed or take an impact that costs 25 %+ of your
    speed -> the 3 nearest cars within 150 m pounce for 5 s (+3 %, a line around you).
  Stint profiles: fast starters fade, strong finishers wake up in the last 20 %.
  Clean racing: alongside you on the inside of a turn, the AI leaves up to half a car
    width (aggressive drivers less).
  Rival: the car you spend most time within ~2 s of becomes your rival and finishes strong.
Why: Drivers become characters. You learn the field. Races write their own stories.
Keys: Personalities, Nemesis, NemesisThreshold 3.0, NemesisBoost 0.02, Opportunism,
  PounceSeconds 5, PounceBoost 0.03, PounceMaxCars 3, StintProfiles, CleanRacing, Rival.

---- 5.17 STEWARDS ----
What: You rear-end an AI car (gap >= 2 m, closing > 6 km/h): IT gets +6 % for 5 s and
  comes straight back at you. An AI car rear-ends you: it is penalised -8 % and 85 %
  throttle for 6 s. Side-by-side contact = racing incident, no penalty. Wall hits are
  never stewarded; the car you actually touched is named, not the nearest.
Why: Consequences you can see and learn, both ways - instead of hidden corrections. Using
  an AI car as a brake costs you the place.
Keys: Stewards, StewardVictimBoost 6, StewardVictimSeconds 5, StewardPenalty 8,
  StewardPenaltySeconds 6.

---- 5.18 GRID MEMORY ----
What: Grudges, nemeses and form per car model are saved after each race to
  GT3AdaptiveAI_grid.txt. A model starts the next race with 60 % of its grudge.
Why: Stories across races. Delete the file to reset.
Keys: GridMemory, GrudgeCarry 0.6.

---- 5.19 AI vs AI ----
What: Each AI car's pace drifts +-1.5 % over a 1.5-4 min cycle, plus a per-model form of
  up to +-1.5 % carried between races. An AI car stuck within 0.6 s of another for 3 s
  attacks it (+2.5 % for 4 s, then 8 s cooldown).
Why: The field reshuffles on its own. Third place matters because the cars are racing
  each other, not queueing.
Keys: AIBattles, FormWave 1.5, FormCarry 1.5, BattleGap 0.6, BattleHoldSeconds 3,
  BattleBoost 2.5, BattleSeconds 4.

---- 5.20 THE SHADOW ----
What: One AI car (the nearest when your first clean lap is in) races your best clean
  sectors: each lap it corrects its corner speed per 1/128 of the lap toward your best
  time there. It learns only from clean sectors and only their times.
Why: A rival strong where you're strong and weak where you're weak - you vs you.
Keys: Shadow, ShadowGain 0.6.

---- 5.21 TYRES: THE RUBBER BAND IS MADE OF RUBBER ----
What:
  - Boost costs tyre wear: every % of AI boost adds 6 % wear in the game's own wear model
    (+10 % boost = 1.6x wear). AI corner speed follows its real tyre grip.
  - Wear compensation for the course height scale (auto: 100 / CourseScaleY; 185 % ->
    x0.54) for every car.
  - Per-driver pit level on the tyre gauge (0 new .. 127 gone), 50-70 by character
    (careful early, brave late). Stretches to the flag if it can stay under 96; never
    stops on the last lap unless the tyres would pass 118.
  - Wear match: each lap every AI car's wear is scaled to your rate x a personal factor
    (+-15 %), so it stops about as often as you.
  - Push / save: in long races each car works out its stops and whether pushing (+0.8 %
    pace, x1.35 wear) or saving (-0.8 %, x0.75) costs less against a 20 s stop. Character
    tips the choice.
  - Worn tyres: lap-lock target grows by 0.35 x lost grip; past orange (gauge 64) mistakes
    grow up to x3 at 110.
Why: Catch-up speed used to come from nowhere. Now it has a price that changes the rest of
  the race: a car that hunted you after your stop burns its tyres doing it, strategies
  diverge, undercuts work, and the last laps are decided on tyre state.
Keys: TyreCostPerBoostPct 0.06, TyreGripExponent 1.0, TyreWearCompensation -1,
  TyreStrategy, WearMatch, WearMatchSpread 0.15, PitLevelMin 50, PitLevelMax 70,
  StretchLevel 96, PitLossSeconds 20, PushPacePct 0.8, SavePacePct 0.8, PushWear 1.35,
  SaveWear 0.75, WornMistakes 2, WornPace 0.35.

---- 5.22 FINISH TARGETING, CALIBRATION, GRIP LEARNING ----
  Calibration: on your first clean lap, your time is compared with the field median; if
    you're faster, the field is raised to your pace at once.
  Finish targeting: every 0.25 s it projects your finish and every AI car's, and steers the
    field so the best AI car finishes 0.7-1.0 s behind you; authority grows each lap. It
    fades out as the lap lock takes over, and never slows the field while you lead.
  Grip learning: a boosted AI car that runs off loses 1 % corner speed (floor 95 %).
Keys: FinishTargeting, FinishGapMax 1.0, FinishDeadband 0.3, RampLaps 2, PaceMax 1.08,
  PaceMin 0.92, MaxPaceRatePerSec 0.006, CornerSpeedMax/Min, ThrottleCutGain 1.5,
  TimeScaleAssistMax 1.0, GripLearning, UncleanImpactLevel 0.6.

---- 5.23 DIFFICULTY ----
What: -1.5 % corner speed and throttle on every AI car at every position, on top of
  everything else. 0 = neutral; negative = easier; positive = harder.
Keys: Difficulty -1.5.

---- 5.24 REAR-VIEW MIRROR ----
What: The game's mirror covers ~128 degrees, so a car 0.5 s back is a dot. MirrorZoom=2
  (default): one fixed narrower view, 2.2 = ~86 degrees. MirrorZoom=1: follows the nearest
  car behind within 60 m (x1.8 idle, up to x4 = ~55 degrees), widens quickly for a car
  alongside. 0 = the game's view. Shape/aspect is unchanged.
Why: The mirror is the stage for the director and the dive. You feel hunted because you
  can SEE it.
Keys: MirrorZoom 2, MirrorFixedZoom 2.2, MirrorZoomIdle 1.8, MirrorZoomMax 4.0,
  MirrorZoomRangeMetres 60, MirrorFrame 0.75, MirrorZoomSeconds 0.35, MirrorZoomRate 1.2.


==========================================================================================
6. THE HUD OVERLAY
==========================================================================================
Drawn in the column directly beneath the circuit map, in the game's own sw_12 HUD font,
in one blue -> teal -> green colour set (blue = slowing / gap opening, green = attacking /
gap closing).

Default (HudIndicators=0): distance row + AI meter.
  TO 1ST  184 m  CLOSING        distance to 1st (2nd's distance behind you when you lead;
                                +1 LAP when lapped). OPENING / CLOSING / HOLDING from the
                                change over the last 5 s.
  %SPEED AI BOOST     +6        AI pace change vs stock AI for the car that decides the
  [        |######    ]         win; centre-zero bar, scale auto +-10 / +-30 %.
  ANTI-GLOAT MODE ACTIVE        replaces the meter while anti-gloat is on.
  Green breathing glow (0.175 Hz) when the field is at max adaptive pace / you're pushing.

HudIndicators=1 adds: <MODEL> UNDER PRESSURE / MULTIPLE CARS PRESSURISED, NEMESIS:,
  SMELLS BLOOD, REAR SLIPSTREAM ACTIVE: WEAK/MEDIUM/STRONG (from the game's own slipstream
  model), RIVAL: <MODEL> (ARCHETYPE), SHADOW:, STEWARDS:, <MODEL> TYRES nn% WORN, and the
  dive / attack lines.

Only on your own car's HUD, hidden in replays. Overlay settings are re-read live about 1 s
after you save the ini. Nudge with OverlayOffsetX/Y, OverlayWidth.


==========================================================================================
7. PERFORMANCE POINTS (PP) - THE FORMULA AND WHERE IT LIVES IN THE GAME
==========================================================================================
The formula
  Inputs come from the game's own SetupCarSpec and gear_chart_with_sheet for the car AS
  FITTED (parts and settings), recalculated live.

  Pe = 0.65 x peak PS + 0.35 x mean PS over 70-100 % of the rev limit
  PP = 770 x (Pe / kg)^0.36
         x (tyre grip mu / 1.50)
         x (1 + 0.15 x downforce at 200 km/h / weight)
         x drive layout (FF 0.97, FR/RR 1.00, MR 1.01, 4WD 0.98-1.06)
         x min(1, gearing top speed / drag-limited top speed)^0.25
  rounded to the nearest 5.

  The weights were fitted to minimise the PP spread inside the game's own 284 hand-built
  opponent fields - i.e. PP agrees with how Polyphony grouped cars.
  Reference: MX-5 ~360, RX-7 RZ ~440, NSX-R ~450, GT500 600-680, Le Mans 735-780,
  F1 1265-1385.

  Effective power (not just peak) rewards a usable power band; the gearing factor stops a
  car with too-short gears being rated on power it can't use.

Where it is integrated (all E8 call-site retargets, verified against bytes and the
build stamp before anything is changed)
  " ###PP" appended to car names at every display path:
  - getName2 at 8 sites: garage list, data logger, race banner, the 4 race result boards,
    current car (full name)
  - getName1 at 3 sites: garage trade list, current car, focused car
  - getRegulatedCarFullName and make_license_car_name: results / licence screens
  Field building: assignCars -> setupEntryCar (opponent selection, section 8).
  Event rules: the game's own check_regulation.
Not yet: dealer / used-car lists (different name path).

Logs: GT3PerformancePoints.log, GT3PerformancePoints_cars.txt (every race preset + PP).


==========================================================================================
8. PP-MATCHED OPPONENT FIELDS
==========================================================================================
What it does
  Every race, every computer car outside your PP window (Window 15 below .. WindowAbove 5
  above) is replaced by a race preset inside the window. Pool: all 734 ENEMY_CARS presets,
  rated at race load (well under a millisecond).
  - Not enough cars? Only the LOWER side widens, in 10 PP steps up to WindowMax 50, then the
    closest cars not above +5 are used. No opponent is ever more than 5 PP quicker.
  - Presets within 250 PP are tuned with real parts, one part at a time: tyres,
    lightweight, muffler, ROM, port polish, intercooler, engine balance, displacement,
    NA tune, turbo - or downgraded / removed for faster cars.
  - The event's theme is kept first (allowed cars, drivetrain, aspiration, tuning; rally
    events keep rally cars on dirt tyres), dropped only if it leaves too few cars.
  - A car the race already picked stays if it is inside the window.
  - Seeded per event + your PP; restarts rebuild.
  - Starting grid by PP: the AI cars line up slowest at the front, fastest at the back;
    you keep the place the game gives you (GridFastestAtBack=1 in [AdaptiveAI]; 0 = the
    game's order). You have to fight through the quick cars, not just the slow ones.

Example from the log: player 750 PP -> a field of R390 GT1, Speed 12, Caribra Touring Car,
Viper GTS-R, GT-ONE, Zonda Race Car, Corvette C5R, etc., all 735-755 PP.

Why: Every race is close from the start, with any car. The adaptive AI then decides the
drama; PP decides the fairness.

Keys ([PerformancePoints]): Enabled, ShowInNames, MatchEntries, Window 15, WindowMax 50,
  WindowAbove 5, KeepEventTheme, AllowTuning, KeepOriginalIfInWindow.


==========================================================================================
9. GT3 GARAGE EDITOR (GT3GarageEditor.exe)
==========================================================================================
A standalone Windows editor for the GT3-PC-ENHANCED save. It replicates the game's own
logic for creating cars, fitting parts, resetting settings and working out gear ratios,
so anything it produces is what the game itself would produce.

Opening
  Opens your save automatically when started from bin.

Credits and day
  Type new values for both.

Adding cars
  Any of the game's 244 cars, in any colour the game offers for that model, in any
  quantity. Options: new engine (as bought from a dealer), fit the best parts, or own every
  part so you can fit them in-game. New cars go to the top of the list, as in the game.

Garage actions
  Remove, duplicate, make current car. Search; multi-select.

Car tab
  Colour, odometer, engine wear, oil, dirt. Buttons: new engine, engine run-in, oil
  change, car wash.

Parts tab
  Only the parts the game offers for that car. Tick = owned; double-click = fit now.
  Buttons: fit best, own all parts, restore stock. "Fit best" leaves the body alone and
  adds no racing modification. Fitting a part resets that part's settings to its
  defaults, as the game does.

Settings tab
  Final drive, gear auto level, individual gear ratios (fully customisable gearbox only),
  ride height, springs, dampers, camber, toe, anti-roll bars, LSD, brake balance,
  downforce, 4WD split, traction control, stability control (ASM). Every value is clamped
  to that part's own limits; changing final drive / top speed recalculates the ratios the
  way the PC game does.

Saving
  - Close the game first: it warns if gt3pc.exe is running (the game would overwrite your
    changes on its next save).
  - Every save first backs up the previous one to bin\GarageEditorBackups\<date-time>\.
  - Updates the money and car count shown in the launcher's save list.

Verified
  - Load + save with no changes = byte-identical file.
  - Car creation, parts and settings checked against 1,118 stock cars in a real garage:
    all match what the game produced, including owned parts.
  - Gear ratios match the PC game. The only differences found were 12 cars carried over
    from a PS2 save (F1 cars, Pikes Peak Escudo, Panoz): the PS2 rounds float maths
    differently, and reproducing that rounding gives their exact values.
  - Add car, fit parts, change money, remove car, save -> loads back cleanly.

Notes
  Save format: 0x40-byte header, byte-inverted body, CRC32 over the inverted body.
  Car / part / colour tables are built in from the US database files. If you mod the
  game's database (new cars), the editor needs a rebuild.


==========================================================================================
10. GAME SETTINGS WE DISCOVERED WHILE BUILDING IT
==========================================================================================
gt3pc.ini [Game] (GT3-PC-ENHANCED's own options) and how they interact with the mod:

  CourseScaleY (e.g. 185)
    Scales every height of the course's driving surface about its origin, baked in at
    course load. The drawn course is scaled by a matrix instead, so the visual mesh stays
    unscaled in memory. It scales kerbs into steps (fixed by section 3), and it inflates
    tyre wear through the vertical-load term of the wear formula - hence the mod's auto
    wear compensation of 100 / CourseScaleY.
  CourseScaleZ
    Horizontal course scale (100 = stock).
  TireWearPlayer / TireWearEnemies (e.g. 20 / 70)
    Applied inside the game's own wear step. The mod's multipliers (height compensation,
    boost tyre cost, wear match) multiply on top; nothing overrides anything. With
    WearMatch=1 the AI's wear is matched to yours each lap, which cancels the effect of the
    player/enemy split on the AI.
  RaceCars (e.g. 15)
    Grid size. The mod and PP matching work on any field size.
  SurfaceGripTA (e.g. 1.10)
    Surface grip multiplier.
  RevCut=realistic, ShiftBehavior=realistic
    Realistic rev limiter and shifting.
  StartingCredits / StartingCreditsCustom, BuyNotForSale
    Economy options (the garage editor covers the rest).

The game's own behaviour, found in its code and logs:
  - The game calls every AI car into the pits at ONE race-wide grip level. The AI slides far
    less than a human, so it ran most of a race on one set. The mod now forces / blocks the
    game's pit call per car (per-driver pit levels).
  - AI pit entry only exists through that tyre check; the AI has no other pit logic.
  - The game reports a car-to-car hit as a wall/object crash as well. The mod merges these,
    otherwise every rear-end also counted as "you hit the wall".
  - Kerbs are surface code 1 (13 = remapped 1); off-track surfaces are 2, 3, 4 and 6.
  - Every physics kerb vertex has visual copies at the identical position in the course
    model (up to 16 per vertex: LODs and overlay passes) - which is what allows the drawn
    kerb to be rebuilt to match the driven one.
  - The rear-view mirror is ~128 degrees wide; its aspect is correct, its width is the
    distortion.
  - The game's slipstream: a car is in your tow within 1 s of travel behind you (55 m at
    200 km/h), within your car's width, above 100 km/h; builds in 0.5 s, fades over 2 s,
    full tow = half drag.
  - The game's tyre gauge: 0 new .. 127 gone; yellow ~32, orange ~48-64, red above.
  - PS2 and PC round gear-ratio float maths differently (seen in PS2-origin saves).

Design lessons from the race logs:
  - A field-wide "finish targeting" pace controller worked AGAINST the fun: it sat pinned
    at -8 % while cars were 0.1 s behind - the battle happened in spite of it. Replaced by
    lap lock, director, per-car chase and the tyre ledger.
  - Invisible straight-line speed is the one advantage players see and resent; corner
    speed is not noticed.
  - Any rule that slows the field after your contact is an exploit.
  - Any position cliff (P6 vs P7) is an exploit.
  - The best racing came from PP-matched cars close together, not from pace control.


==========================================================================================
11. RECOMMENDED SETUP (the configuration it was built and raced on)
==========================================================================================
gt3pc.ini [Game]
  CourseScaleY=185      CourseScaleZ=100      RaceCars=15
  TireWearPlayer=20     TireWearEnemies=70    SurfaceGripTA=1.10
  RevCut=realistic      ShiftBehavior=realistic
GT3AdaptiveAI.ini: defaults as shipped.
Race long: the lap lock, tyre strategy and grid memory come into their own over 10+ laps;
40 laps at Seattle is the reference race.


==========================================================================================
12. LOGS, SAFETY, PERFORMANCE
==========================================================================================
Logs (next to gt3pc.exe, rewritten each launch)
  GT3AdaptiveAI.log: race setup, every lap (clean / unclean), calibration, and lines for
  kerbs:, mirror:, dive:, director:, shadow, stewards:, memory:, rhythm:, feed:, lock:,
  pack:, tail:, tyres:, hunt:, anti-gloat:, lap summary (mirror seconds, AI-on-AI passes,
  attacks, dives), and "perf 10 s" (hook cost, kerb paint ms/frame).
  GT3PerformancePoints.log, GT3PerformancePoints_cars.txt.

Safety
  The mod checks gt3pc.exe's build stamp and every hook site before changing anything. Any
  mismatch (another GT3-PC-ENHANCED version) -> it does nothing and logs why.

Performance
  Constant work per car per physics step, a controller at 4 Hz; hook cost about 1-10 ms per
  10 s. Kerb paint cost is logged per frame.


==========================================================================================
13. KNOWN LIMITS
==========================================================================================
  - The dive is AI-vs-player only (not AI vs AI yet).
  - PP is not shown in dealer / used-car lists.
  - Time-limited / endless races (no lap count): pace matching only.
  - Kerb textures on the listed tracks; others get flat paint.
  - A few odd kerb spots remain where course layers overlap (e.g. Seattle near the pits) and
    on wide kerb-coded pavements (Rome, Trial Mountain, Monaco), which are left as they are.
  - Distances assume course units are metres.


==========================================================================================
14. FULL SETTINGS REFERENCE (GT3AdaptiveAI.ini, shipped defaults)
==========================================================================================
[AdaptiveAI]
Enabled=1
Engagement      EngageOnlyInTop=1 EngageAtPosition=6 BehindTopBoost=-10 BehindRampPlaces=3
                BehindFadeAtRaceFraction=0.6 EngageRampSeconds=3 CalmSeconds=10
Chase           ChaseCars=3 ChaseGainPerSecond=2.5 ChaseFreeGap=0.5 ChaseMaxBoost=12
                ChaseBoostRatePerSecond=2 ChaseStraightShare=0 LeadGraceSeconds=3
Director        Director=1 DirectorBuildGap=0.6 DirectorAttackGap=1.2 DirectorAttackBoost=3
                DirectorRelaxGap=2.0 DirectorRelaxDrop=2 DirectorRelaxSeconds=15
                MirrorRangeMetres=40
Tyre ledger     TyreCostPerBoostPct=0.06 TyreGripExponent=1.0 TyreWearCompensation=-1
Shadow          Shadow=1 ShadowGain=0.6
AI vs AI        AIBattles=1 FormWave=1.5 FormCarry=1.5 BattleGap=0.6 BattleHoldSeconds=3
                BattleBoost=2.5 BattleSeconds=4
Stewards        Stewards=1 StewardVictimBoost=6 StewardVictimSeconds=5 StewardPenalty=8
                StewardPenaltySeconds=6
Grid memory     GridMemory=1 GrudgeCarry=0.6
Starting grid   GridFastestAtBack=1
Finish target   FinishTargeting=1 FinishGapMax=1.0 FinishDeadband=0.3 RampLaps=2
                PaceMax=1.08 PaceMin=0.92 MaxPaceRatePerSec=0.006
Pace applied    CornerSpeedMax=1.08 CornerSpeedMin=0.92 ThrottleCutGain=1.5
                TimeScaleAssistMax=1.0 GripLearning=1
Pressure        Pressure=1 PressureDistance=10 PressureSeconds=1.5 PressureReleaseDistance=20
                PressureCornerOverspeed=0.04 PressureMistakeChance=0.5 PressureRunWide=0.3
                PressureBlockClosingKmh=25 PressureBlockCommitSeconds=1.0
                SlipstreamAttackSeconds=12 SlipstreamAttackBoost=0.02 SlipstreamGradeByDepth=0
Character       Personalities=1 Nemesis=1 NemesisThreshold=3.0 NemesisBoost=0.02
                Opportunism=1 PounceSeconds=5 PounceBoost=0.03 PounceMaxCars=3
                RaceMaster=1 RaceMasterChance=0.12 StintProfiles=1 CleanRacing=1 Rival=1
Clean lap       UncleanImpactLevel=0.6
Blocking        Blocking=1 BlockClosingKmh=12 BlockRange=25 BlockMaxOffset=1.8 CarLength=4.5
                BlockLateralSpeed=1.2 BlockCommitSeconds=2.0
HUD             Overlay=1 MeterFinishBaseline=1 MeterFullScale=0.05 MeterSmoothing=1.5
                PushGlowThreshold=0.005 PushGlowHz=0.175 OverlayOffsetX=0 OverlayOffsetY=0
                OverlayWidth=0 HudIndicators=0 TrendWindowSeconds=5 TrendDeadbandMps=0.3
Kerbs (legacy)  KerbSmooth=1 KerbRampMetres=1.2 KerbMaxSlope=0.2 KerbMaxLipMetres=1.0
Kerbs (draw)    KerbVisual=1 KerbPaint=1 KerbPaintCellMetres=0.2 KerbPaintStripeShare=0.6
                KerbPaintDrawMetres=400 KerbPaintLengthScale=2.0 KerbPaintLiftMetres=0.04
Kerbs (profile) KerbProfile=2 KerbProfileRampMetres=1.0 KerbProfileRiseFactor=7.5
                KerbProfileOuterMetres=0.1 KerbProfileTaperMetres=1.0
                KerbProfileJoinGapMetres=2.5 KerbProfileMaxHeightMetres=0.50
                KerbProfileMaxWidthMetres=2.0 KerbCheckMetres=1.0 KerbProfileRowMetres=0.1
                KerbPaintBrightness=0.92 KerbPaintSaturation=0.82 KerbPaintWear=1.0
                KerbTextures=1
Dive            Dive=1 DiveRangeMetres=15 DiveMarginMetres=0.3 DiveRiskyMinWidths=0.6
                DiveSeconds=5 DiveExitHoldSeconds=1.5
Mirror          MirrorZoom=2 MirrorFixedZoom=2.2 MirrorZoomIdle=1.8 MirrorZoomMax=4.0
                MirrorZoomRangeMetres=60 MirrorFrame=0.75 MirrorZoomSeconds=0.35
                MirrorZoomRate=1.2
Feed / rhythm   Feed=1 FeedRatePerLap=15 FeedAheadShare=0.6 FeedMax=6 FeedRatePerSecond=0.5
                LeaderRunawaySeconds=5 LeaderFeedMin=0.25 RhythmPaceBand=4
Mistakes        MistakeEcho=3 RaceMasterSpacingLaps=2 AiMistakeScale=0.8
Difficulty      Difficulty=-1.5
Lap lock        LapLock=1 LapLockLaps=10 LapLockCount=3 LapLockRangeSeconds=1.5
Pack            Pack=1 PackGapSeconds=0.9 PackRangeSeconds=20 PackMaxSlowdown=2
No-ram          NoRamZoneMetres=30 NoRamClosingKmh=8 NoRamLiftPct=4
Tyre strategy   TyreStrategy=1 WearMatch=1 WearMatchSpread=0.15 PitLevelMin=50
                PitLevelMax=70 StretchLevel=96 PitLossSeconds=20 PushPacePct=0.8
                SavePacePct=0.8 PushWear=1.35 SaveWear=0.75 WornMistakes=2 WornPace=0.35
Tail            Tail=1 TailGapSeconds=3 TailGainPctPerSecond=1 TailMaxPct=6
Hunt            Hunt=1 HuntPct=17 HuntPctPerSecond=0.6 HuntFreeGapSeconds=3 HuntMaxPct=30
                HuntFadeStartMetres=40 HuntFadeEndMetres=10 HuntRatePctPerSecond=3
                HuntCornerShare=0.15 HuntPhysicsShare=1.0
Anti-gloat      AntiGloat=1 AntiGloatMetres=1000 AntiGloatSeconds=20 AntiGloatOffCars=5
                AntiGloatOffMetres=100

[PerformancePoints]
Enabled=1 ShowInNames=1 MatchEntries=1 Window=15 WindowMax=50 WindowAbove=5
KeepEventTheme=1 AllowTuning=1 KeepOriginalIfInWindow=1

The ini itself carries a comment on every key.

------------------------------------------------------------------------------------------
GT3[Ai]Enhanced - KavalierKavir's. Built on GT3-PC-ENHANCED 1.0.2b.
