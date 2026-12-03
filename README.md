GT3[Ai]Enhanced - I spent 70 hours hallucinating into an ai chat window, ranting into thin air about tyre wear, stupid drivers and curbs so high you can physically lick the sun. I am unshowered, unfed and unwatered and have been since I started this. I've had more fun doing this project than any other job I've ever had. Please be kind, lets work together to breathe new life into what has got to be the smoothest and most precise control set for a driving game ever made. It just doesn't miss honestly bruv. (Work in progress)
------------------------------------------------------------------------------------------
For Gran Turismo 3 A-Spec on GT3-PC-ENHANCED 1.0.2b

An AI that actually wants to win. Kerbs that stay drivable on height-scaled circuits.
Performance Points on every car, grids matched to yours, and a full garage editor.

NEW IN THIS RELEASE: KERBS THAT IGNORE THE COURSE Y SCALE
  CourseScaleY makes every circuit dramatically taller - and used to turn every kerb into
  a scaled-up step (185 % = a 1.85x steeper kerb face). Now every kerb on every track is
  rebuilt at course load, on top of the stretched terrain:
  - road and road edges untouched, full stretched elevation kept;
  - the original kerb's own height (capped at 0.5 m), reached with a smooth rise of at
    most 5 cm per 20 cm, flat top following the ground, smooth fall, tapered ends,
    gaps joined;
  - the old scaled kerb is removed (no steps, no trenches); platforms met at their height;
  - driven AND drawn - what you see is what your wheels hit;
  - each track's own kerb textures, one look per kerb, re-mixed every race load, with race
    wear; drawn out to 400 m;
  - Seattle: kerb layers rebuilt from the foot, railway crossing and pit divider left
    stock.
  Switch: KerbProfile (0 off / 1 scaled courses / 2 always).

THE AI: EXTREMELY AGGRESSIVE, BY DESIGN
  The stock AI drives a line. This one races. It dive-bombs gaps you leave at turn-in,
  hunts you down the moment you lead (+17 % up to +30 %), sends the whole field after you
  if you build a 20 s lead (ANTI-GLOAT MODE), queues behind you in a pack waiting for one
  mistake, pounces when you go off, and holds grudges - across races.
  That is what makes it fun: your position is never safe, every corner is a decision, and
  every win is earned against cars that want it as much as you do.

  It stays fair: no invisible straight-line speed while chasing; every % of AI boost costs
  AI tyre wear; stewards penalise AI cars that rear-end you; a no-ram zone stops the pack
  punting you under braking; your crashes never slow the field; clean, consistent driving
  is rewarded by the cars ahead giving back the gap; the hunt fades out in the last 10 m
  so the final pass is a fair fight.

AI FEATURES
  - Director: build-up / peak / relax waves, attacks at real overtaking spots
  - The dive: clean dive / around the outside / risky lunge / hold, chosen from the room
    you leave, boldness and racecraft
  - Hunt, anti-gloat, the pack, the tail, chase (corner speed only)
  - Lap lock: cars ahead run your consistent pace, never faster than your best clean lap
  - Rhythm + reward feed: drive clean, close the gap
  - Mistake echo + race master: human-like AI errors, more in chaotic races
  - Pressure, blocking (one move, no weaving, no squeezing), slipstream attacks
  - Personalities (THE WALL, HOTHEAD, GENTLEMAN, CLOSER, FAST STARTER, RACER), nemesis,
    pounce, rivals, stint profiles, clean racing
  - Stewards both ways
  - Grid memory: grudges, nemeses and form carry into the next race
  - AI vs AI battles and form waves - the field reshuffles on its own
  - The Shadow: one car races your own best sectors
  - Tyre strategy: per-driver pit levels, wear matched to yours, push/save per lap,
    worn tyres slow and unsettle the AI
  - Adaptive / narrowed rear-view mirror (128 -> ~86 degrees)
  - HUD in the game's own font: distance + trend, AI boost meter, ANTI-GLOAT, optional
    indicator lines

PERFORMANCE POINTS
  PP = 770 x (effective power / weight)^0.36 x tyre grip x downforce x layout x gearing,
  rounded to 5, from the game's own car spec for the car as fitted. Weights fitted to the
  game's 284 hand-built opponent fields. Shown as " ###PP" in the garage, trade list,
  current car, race banner, result boards, data logger and licence screens.

PP-MATCHED GRIDS
  Every opponent is rebuilt from the game's 734 race presets into your window (-15 / +5 PP,
  never above +5), tuned with real parts where needed, respecting the event's rules.
  Every race is close, with any car.

GT3 GARAGE EDITOR (GT3GarageEditor.exe)
  Add any of the 244 cars in any factory colour, remove / duplicate / set current, edit
  credits and day, odometer / engine / oil / dirt, own and fit parts, and edit every
  setting within its part's limits. Replicates the game's own car and gear-ratio logic
  (verified on 1,118 cars), byte-identical round trip, automatic backup on every save.

REPLAYABILITY
  Persistent grudges and form, fixed driver personalities, AI-vs-AI racing, diverging tyre
  strategies, PP-matched grids for every car in your garage and kerb looks that change
  every race. In the reference 40-lap Seattle race: 205 position changes, and the last lap
  went P1 -> P12 -> P6.

INSTALL
  Copy ksuser.dll, GT3AdaptiveAI.dll, GT3AdaptiveAI.ini and GT3GarageEditor.exe next to
  gt3pc.exe. Never copy GT3AdaptiveAI.dll over ksuser.dll. No game file is modified; the mod
  checks the exe build and every hook site and does nothing on a mismatch.
  Recommended gt3pc.ini: CourseScaleY=185, RaceCars=15, TireWearPlayer=20,
  TireWearEnemies=70, SurfaceGripTA=1.10, RevCut/ShiftBehavior=realistic.

KNOWN LIMITS
  Dive is vs the player only; no PP in dealer lists; kerb textures on 12 track families
  (others flat paint); a few overlapping-layer kerb spots left stock.

Full documentation: GT3AiEnhanced README.txt
