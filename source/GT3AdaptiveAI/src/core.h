/* GT3 Adaptive AI - portable controller core (no Windows / game dependencies).
 * All times in milliseconds of game clock, distances in course units (metres). */
#ifndef GT3AI_CORE_H
#define GT3AI_CORE_H

#define AI_MAX_CARS 32
#define AI_NB 128           /* time-at-distance buckets per lap */
#define AI_RING (2 * AI_NB) /* distance-mark history: two laps */

typedef struct {
    int    enabled;
    int    finishTargeting;     /* aim to finish just behind the player's projected finish */
    double finishGapMax;        /* s: AI should finish at most this far behind the player */
    double finishDeadband;      /* s: no correction inside this window */
    double rampLaps;            /* player laps for full adaptation authority */
    double paceMax;             /* max AI pace factor (1.08 = 8% quicker in corners) */
    double paceMin;             /* min AI pace factor when the player slows */
    double maxRatePerSec;       /* max pace-factor change per second (seamless) */
    double cornerMax, cornerMin;
    double throttleCutGain;     /* throttle cap = 1 - (1-pace)*gain when pace < 1 */
    double timeScaleMax;        /* optional physics assist above cornerMax (1.0 = off) */
    double impactThreshold;     /* 0..1 crash level that makes a lap unclean */
    int    blocking;
    double blockClosingKmh;     /* block only if closing speed below this */
    double blockRange;          /* m behind the AI where blocking applies */
    double carWidth;            /* m: max lateral move from the AI's line */
    double carLength;           /* m: overlap = no further move toward player */
    double blockSlew;           /* m/s lateral offset rate */
    double blockCommit;         /* s: no change of side within this time */
    int    gripLearning;        /* per-car trim down if a car runs off while boosted */
    /* pressure: erratic behaviour once an AI car has been close to you for a while */
    int    pressure;
    double pressureDist;        /* m: closer than this ... */
    double pressureTime;        /* s: ... for longer than this switches pressure on */
    double pressureExitDist;    /* m: further than this for 3 s switches it off */
    double pressureCornerOver;  /* extra corner entry speed on a mistake corner (0.04 = 4%) */
    double pressureMistakeChance; /* share of corners overcooked under pressure */
    double pressureWide;        /* m: run wide on corner exit (one wheel width) */
    double pressureBlockKmh;    /* blocking allowed up to this closing speed under pressure */
    double pressureBlockCommit; /* s: side-change lockout under pressure */
    double slipSeconds;         /* s: slipstream attack after being overtaken */
    double slipBoost;           /* corner speed boost while attacking (0.02 = 2%) */
    int    slipGradeByDepth;    /* 0: grade by the game's slipstream level (its actual effect);
                                   1: grade by depth into your wake (game's pair value) */
    int    overlay;             /* HUD overlay on/off */
    double meterFullScale;      /* relative pace (s gained per s) for a full / empty meter */
    double meterSmoothing;      /* s */
    double pushThreshold;       /* live lap this much faster than your clean average = pushing */
    int    meterFinishBaseline; /* 1: 50% = on course to catch 1st / hold the lead at the finish; 0: 50% = equal pace */
    /* character layer (character.c) */
    int    personalities;       /* B1: per-car traits */
    int    nemesis;             /* B2 */
    double nemesisThreshold;    /* grudge points to become a nemesis */
    double nemesisBoost;        /* nemesis pace (0.02 = +2%) */
    int    opportunism;         /* B3 */
    double pounceSeconds, pounceBoost;
    int    pounceMaxCars;       /* nearest cars behind that pounce */
    int    raceMaster;          /* B4 */
    double raceMasterChance;    /* per lap, average driver */
    int    stints;              /* B5 */
    int    cleanRacing;         /* B6 */
    /* engagement: the adaptive model acts only while the player is climbing the order fast */
    int    climbOnly;           /* 1: model only in the top engagePosition; 0: always engaged */
    int    engagePosition;      /* full model while the player is in this place or better */
    double behindBoost;         /* %: every AI car's speed while the player is outside it */
    double engageRamp;          /* s: blend in / out time */
    int    rivalOn;             /* B7 */
    /* chase: the cars directly behind you are pushed to close the gap, per car */
    int    chaseCars;           /* how many cars behind you chase (0 = off) */
    double chaseGain;           /* % boost per second of gap */
    double chaseGap;            /* s: no boost inside this gap */
    double chaseMax;            /* % cap */
    double chaseRate;           /* % per second the boost may change */
    double chaseTimeScale;      /* share of the boost also applied as physics speed (straights) */
    double leadGrace;           /* s: on taking 1st, every AI boost fades to 0 over this time,
                                   then builds back (common pace over the same time again) */
    /* ---- redesign (director.c) ---- */
    double behindRamp;          /* places over which BehindTopBoost phases in (P7 1/3 ... P9 full) */
    double behindFadeAt;        /* race fraction at which BehindTopBoost has faded to 0 */
    double calmSeconds;         /* s after a contact / off / pit in which the field never slows */
    double tyreCost;            /* extra AI tyre wear per 1 % of boost (0.06 = +6 %) */
    double wearComp;            /* tyre wear multiplier for every car; <0 = auto (100 / course Y scale) */
    int    courseScaleY;        /* % (set from the game) */
    double tyreGripExp;         /* AI corner speed x grip^exp (game's wear grip, 0..1) */
    int    director;            /* build-up / peak / relax pacing */
    double buildGap, relaxGap;  /* s: chase targets (mirror presence / released) */
    double attackGap;           /* s: a chaser this close entering an attack zone attacks */
    double attackBoost;         /* % during the attack */
    double relaxSeconds;        /* s */
    double relaxNeg;            /* %: how far a relaxing chaser may drop below its pace */
    double mirrorRange;         /* m: "in your mirror" */
    int    shadow;              /* one AI car drives your best clean sectors */
    double shadowGain;          /* per-lap correction share */
    int    battles;             /* AI-vs-AI attacks */
    double battleGap, battleHold, battleBoost, battleSeconds;
    double formAmp;             /* % in-race form waves per car */
    double formCarry;           /* % max persistent form per car model */
    int    stewards;
    double victimBoost, victimSeconds, culpritPenalty, culpritSeconds;
    /* ---- the dive (dive.c), kerbs (track.c), mirror zoom (mirror.c) ---- */
    int    dive;                /* the car behind lunges inside / outside at a corner */
    double diveRange;           /* m: only this close behind you */
    double diveMargin;          /* m: room beyond a car width for a clean move */
    double diveRiskyMin;        /* car widths of room for the risky dive (two wheels off) */
    double diveSeconds;         /* s: a move gives up after this */
    double diveExitHold;        /* s: the move lasts this long past the corner's exit */
    int    kerbSmooth;          /* kerbs: smooth ramps up to their top (1 on height-scaled courses, 2 always) */
    double kerbRamp;            /* m in from the road edge to the kerb's full height (at least) */
    double kerbMaxSlope;        /* steepest rise of the ramp (0.3 = 30 %): taller kerbs get longer ramps */
    int    kerbProfile;         /* F1 kerbs: 0 off, 1 on height-scaled courses, 2 always */
    double kpRamp, kpOuter, kpTaper, kpGap, kpMaxH, kpMaxW, kpCell, kpRow, kpBright, kpSat, kpWear, kpJoin, kpJoinSlope, kpRise, kpAlong;   /* kpAlong: kerb colours this many times longer along (KerbPaintLengthScale) */
    int    kerbVisual;          /* the drawn kerbs follow the ramps */
    int    kerbPaint;           /* checks / stripes over the reshaped kerbs */
    int    kerbTextures;        /* 1: the course's own kerb textures, one look per kerb, new each race */
    double kerbPaintCell, kerbPaintStripe, kerbPaintDraw, kerbPaintLift;
    double kerbMaxLip;          /* m: a kerb part higher than this above the road is left as is */
    int    mirrorZoom;          /* adaptive rear-view mirror zoom */
    double mirrorZoomIdle;      /* zoom with nobody behind (1 = the game's) */
    double mirrorZoomMax;       /* tightest zoom */
    double mirrorZoomRange;     /* m behind you that the mirror follows */
    double mirrorFrame;         /* the car followed is kept within this share of the half width */
    double mirrorZoomTime;      /* s: smoothing */
    double mirrorZoomRate;      /* max zoom change, natural-log units per second */
    int    memory;              /* persistent grid memory */
    int    gridFastBack;        /* GridFastestAtBack: AI cars by PP, slowest at the front, fastest at the back */
    double grudgeCarry;         /* share of a grudge carried into the next race */
    double mirrorFixedZoom;     /* MirrorZoom=2: one fixed zoom (narrower view), no following */
    /* ---- reward feed, AI mistakes, difficulty (reward.c) ---- */
    int    feed;                /* clean, consistent driving slows the cars ahead of you */
    double feedRate;            /* share of the gap (m) the cars ahead give back per lap at full rhythm */
    double feedAheadShare;      /* cars ahead other than the leader: this share of the leader's rate */
    double feedMax;             /* % max slowdown per car */
    double feedSlew;            /* % per second the feed may change */
    double leaderRunaway;       /* s: a leader further ahead than this is always fed ... */
    double leaderFeedMin;       /* ... at least at this rhythm, however you drive */
    double rhythmPaceBand;      /* % slower than your best lap at which pace quality reaches 0 */
    double mistakeEcho;         /* AI error chance x (1 + echo x your mistake load) */
    int    raceMasterSpacing;   /* laps between two errors of one car */
    double difficulty;          /* % on every AI car's speed, any position (-2 = 2 % easier) */
    /* ---- lap lock + pack (lock.c) ---- */
    int    lock;                /* cars ahead of you run at your consistent lap time */
    int    lockLaps;            /* consistent laps are looked for in your first N laps; model blends in over them */
    int    lockCount;           /* how many consistent laps */
    double lockRange;           /* s: they must lie within this range */
    int    pack;                /* every AI car behind you closes into a train behind you */
    double packGap;             /* s: each pack car's target gap to the car in front of it */
    double packRange;           /* s: cars further behind you than this are left alone */
    double packNeg;
    double ramZone;             /* m: an AI car this close behind you ... */
    double ramClosing;          /* ... closing faster than this (km/h) loses its boosts and lifts */
    double ramCut;              /* % corner speed it gives up while it does */             /* %: how far a pack car may drop below its pace to keep its gap */
    /* ---- tyres (tyres.c) and the tail of the field ---- */
    int    tyreStrategy;        /* AI pit stops by its own plan (per driver), push / save stints */
    int    wearMatch;           /* AI tyre wear per lap follows yours (x its driver's factor) */
    double wearMatchSpread;     /* drivers' wear factor spread around 1 (0.15 = 0.85 .. 1.15) */
    double pitLevelMin, pitLevelMax;   /* gauge level (0 green, 32 yellow, 64 orange, 127 red) drivers pit at */
    double stretchLevel;        /* a car that reaches the flag below this level doesn't stop */
    double pitLoss;             /* s: what a stop costs (set from yours once you've stopped) */
    double pushPace, savePace;  /* % corner speed in a push / save stint */
    double pushWear, saveWear;  /* tyre wear multiplier in a push / save stint */
    double wornMistakes;        /* extra mistake chance per unit of wear past orange */
    double wornPace;            /* lap time per unit of grip lost (lap lock: cars ahead slow as they wear) */
    int    tail;                /* cars far behind (out of chase / pack range, lapped) close back up */
    double tailGap;             /* s: gap to the car in front from which a car is helped */
    double tailGain;            /* % per second beyond TailGap */
    double tailMax;             /* % at most */
    /* ---- the hunt: while you lead, every car behind you gets an unfair advantage ---- */
    int    hunt;
    double huntPct;             /* % from the first second you lead */
    double huntPerSecond;       /* % more per second of gap beyond huntFreeGap */
    double huntFreeGap;         /* s */
    double huntMax;             /* % at most (also in anti-gloat mode) */
    double huntFadeStart;       /* m: the advantage starts fading this close behind you */
    double huntFadeEnd;         /* m: gone this close */
    double huntRate;            /* %/s slew */
    double huntCornerShare;     /* share of it on the AI's corner targets (the rest: physics speed) */
    double huntPhysShare;       /* share as physics speed (grip and power alike) */
    int    antiGloat;
    double antiGloatMetres;     /* on at this distance to 2nd ... */
    double antiGloatSeconds;    /* ... or this time gap */
    int    antiGloatOffCars;    /* off once this many cars are ... */
    double antiGloatOffMetres;  /* ... within this distance behind you */
    double mistakeScale;        /* every AI error chance x this */
    int    hudIndicators;       /* 0: the HUD shows only the distance row and the meter */
    double trendWindow;         /* s: OPENING / CLOSING from the distance change over this */
    double trendDeadband;       /* m/s: HOLDING inside this */
} AiConfig;

/* per-car character state */
typedef struct {
    int      hasId; unsigned seed;
    double   A, B, C, R, S;     /* aggression, bravery, composure, racecraft, stamina (0..1) */
    int      archetype;
    double   grudge, lastContactT; int nemesis;
    double   pounceUntil;
    double   rivalTime;
    int      errType;           /* scheduled race-master error: 1 lock-up, 2 bogged exit, 3 wide, 4 big moment */
    double   errHardUntil;      /* big moment: overcooked corner entry until */
    double   errAtD, errUntil, wideUntil;
    int      errLap, lastErrLap;
} AiChar;

typedef struct {
    int    valid;
    int    position;            /* player's race position, 1 = leading */
    int    lapsDown;            /* >0: whole laps behind the leader */
    double gapToFirst;          /* s behind 1st (if leading: s ahead of 2nd, negative) */
    int    rival;               /* car the meter tracks: 1st, or 2nd when you lead; -1 none */
    double distToTarget;        /* m to 1st (or 2nd's distance behind when leading) */
    double gapRate;             /* smoothed d(time gap)/dt, + = gap opening */
    int    trend;               /* +1 opening, -1 closing, 0 holding */
    double dHist[64], tHist[64]; int nHist, hHist, tRival, tAhead;   /* distance samples for the trend */
    double paceRel;             /* smoothed pressure: + = you need to pick up the pace */
    double absAvg;              /* running mean |pressure| for the adaptive scale */
    double meter;               /* 0..1, 0.5 = on target */
    int    nPressured;          /* AI cars currently under pressure */
    int    pressuredCar;        /* the one when nPressured == 1 */
    int    slipCar;             /* AI car in your rear slipstream, -1 none */
    int    slipGrade;           /* 1 weak, 2 medium, 3 strong */
    int    nNemesis, nemesisCar;    /* nearest nemesis */
    int    pounceCar;               /* nearest car pouncing on your mistake */
    int    rivalCar;                /* rival of the race */
    double push;                /* 0..1 smoothed: how hard the player is pushing */
    double gPrev; int gRival; int gAhead; double gT;
} AiOverlay;

typedef struct {
    int    seen;
    int    isAI;
    double lastAITime;
    /* distance tracking */
    double D;                   /* unwrapped distance */
    double lastT;               /* time of previous sample */
    double startD, startT;      /* first sample */
    double lastLapDist;
    int    lapCounter;
    double crossT, crossD;      /* last line crossing */
    int    crossings;
    int    countedLaps;         /* laps that count towards the race distance */
    double lastLap;             /* last valid full-lap time */
    double sumLap;  int nLap;
    double sumClean; int nClean;
    double bestLap, lastClean;
    int    dirty;
    /* time-at-distance tables */
    float  cur[AI_NB];
    float  ref[AI_NB];
    double refLap; int haveRef;
    double refPace;             /* AI: mean pace factor during the ref lap */
    double paceAcc; int paceN;
    int    finished; double finishT;
    /* blocking state (AI cars) */
    double gapPrev, gapT; int gapValid;
    double closingKmh;
    double ramT;                /* last time it was closing too fast right behind you (no-ram zone) */
    double blockOff, blockT; int blockSide; double blockSideT;
    double offCooldownT;
    int    wasOut;
    double trim;                /* grip-learning trim */
    /* pressure state */
    int    pressure; double pLevel, nearStart, farStart;
    double slipUntil;
    double hx, hy, lpx, lpy; int hValid;    /* heading from position deltas */
    double angS, angPeak, wideOff; int turning; unsigned episode;
    double latToPlayer, latT;   /* player's lateral offset from this car's heading line */
    double slipPair;            /* game: this car's slipstream from YOUR wake (0 = not in it) */
    double slipLevel;           /* game: this car's slipstream level 0..1 (drag reduction factor) */
    double chase;               /* chase boost, fraction (0.10 = +10 %) */
    double chaseAtLead;         /* chase when the player took the lead */
    int    chaseOn;
    double slipPairT;           /* last time slipPair > 0 */
    int    alongside; double alongBase;   /* clean racing: line when you came alongside */
    /* redesign state */
    double wear, grip;          /* game tyre state: wear 0..1 of the max, grip multiplier */
    float  bestSeg[AI_NB];      /* player: best clean time per segment (ms) */
    float  shadowTrim[AI_NB];   /* shadow: corner-speed trim per segment */
    double closeT;              /* AI battles: time spent within battleGap of the car ahead */
    double battleUntil, battleNext;
    double evUntil, evMult;     /* steward / attack event: corner-speed multiplier until */
    double stewardNext;
    int    order;               /* last position by distance (AI pass counting) */
    /* the dive */
    double roomL, roomR, roomT; /* m of road beside YOU, left / right of this car's line; when measured */
    int    diveMove, diveSide, diveTurned;
    unsigned diveEp;
    double diveUntil, diveErrLat, diveExitT;
    double diveWide, diveWideUntil;  /* run wide on the exit of a failed lunge */
    double formPhase, formPeriod, formBase;
    double feed;                /* reward feed: slowdown fraction (0.02 = 2 % slower) */
    double lockTrim, capTrim;   /* lap lock: speed trim to your lap time; ceiling at your fastest */
    double feedGapPrev, feedGapT, feedClose; int feedValid;   /* measured closing to you, m/s */
    double markT[AI_RING];      /* time at absolute distance marks k*L/AI_NB (ring) */
    long   markK;               /* index of the last mark passed */
    long   firstK;              /* first mark recorded */
    /* tyres (tyres.c) */
    double wearMaxW;            /* most worn wheel, 0..1 of the max wear */
    double tyRawAcc, tyRaw;     /* the game's own wear this lap (avg wheel, 0..1) / per lap (EMA) */
    double tyMaxLap0, tyRate;   /* most-worn wheel at the lap's start / its wear per lap (EMA) */
    double tyMatch;             /* wear multiplier that matches your wear rate */
    double tyThrLevel, tyStretch, tyFactor;   /* driver: pit level, stretch level, wear factor */
    int    tyMode;              /* +1 push, 0, -1 save */
    int    tyStops, tyPlan, inPit, tyPitWant, tyPitLap;
    double tyPitWear;
    double hunt;                /* 0..: the hunt's current advantage (fraction) */
    int    huntOn;
} AiCar;

typedef struct {
    AiConfig cfg;
    AiCar  car[AI_MAX_CARS];
    int    nCars;
    int    totalLaps;
    double lapLen;
    double now, lastTick, raceStartT;
    int    player;              /* -1 if none */
    int    calibrated;
    double pace;                /* common AI pace factor */
    double lastLogPace;
    AiOverlay ov;
    AiChar ch[AI_MAX_CARS];
    int    rivalCar;
    double pSpeed, pSpeedSlow, pPrevD, pPrevT, lastEventT;
    int    pOut, pOutPrev;
    double impactT, impactV;    /* last player impact and speed before it */
    double leadT; int wasLeading;   /* when the player last took 1st */
    double behindPct;           /* signed %: position x progress offset (blended) */
    double contactT, offT;      /* player's last contact / off-track */
    int    playerPit; double pitT;
    /* director */
    int    phase;               /* 0 build-up, 1 peak, 2 relax */
    double phaseT; int attacker;
    float  zoneA[4], zoneB[4]; int nZones;
    double mirrorAcc, mirrorLap;
    int    peaks, passesLap, passesRace;
    /* shadow */
    int    shadowCar; int shadowLaps;
    /* stewards (HUD) */
    int    stewCar, stewGood; double stewUntil;   /* stewGood: 1 = AI penalised, 0 = your fault */
    int    memSaved;
    int    divesTried, divesWon;
    /* memory */
    char   memPath[260];
    unsigned nameHash[AI_MAX_CARS];
    /* reward (reward.c) */
    double errLoad;             /* your recent mistakes, decaying (~half per lap) */
    double paceQ;               /* your lap pace quality 0..1 */
    double rhythm;              /* smoothed reward 0..1 = paceQ x exp(-errLoad) */
    double aiFaultT;            /* last steward ruling against an AI car */
    double lostSpeedT;          /* last self-inflicted loss of time */
    double dHist[12]; int dN, dI;   /* your time delta to your reference lap, last 3 s */
    const char *lastEvWhat; double lastEvT;   /* one event of a kind per 3 s */
    int    lostFlag;            /* set by rw_tick on a real loss of time; consumed by chr_update */
    int    pitThisLap;
    double feedLogT;
    /* lap lock (lock.c) */
    double lapCand[64]; int lapCandNo[64], nCand;   /* your clean laps (ms) and their numbers */
    double lockT, lockFast;     /* target lap (middle of the range) and your fastest consistent lap, ms */
    int    lockFixed;           /* 1: the consistent laps were found */
    int    lapContact;
    double carContactT;         /* last car-to-car contact of yours */
    double lapAll[64]; int lapAllNo[64], nAll;   /* every non-pit lap 2..LockLaps (fallback) */          /* any contact on your current lap */
    double lockW;               /* blend 0..1 over LockLaps */
    double lockLogT;
    int    packOn; double packT;
    double eng;                 /* full-model weight 0..1 (blended) */
    double behind;              /* behind-the-top weight 0..1 (blended) */
    int    inTop;
    /* tyres: the race's wear curve (DynamicsConductor::wear), your wear */
    int    twValid; double twX0, twX1, twX2, twX3, twPitGrip;
    double pitLossM;            /* s, measured from your stops (0: unknown) */
    double pitLapSum; int pitLapN;
    int    antiGloat;           /* anti-gloat mode active */
    double huntLogT;
    void (*log)(const char *fmt, ...);
} AiCore;

void   ai_default_config(AiConfig *c);
void   ai_reset(AiCore *k, int nCars, int totalLaps, double lapLen, double now);
void   ai_mark_ai(AiCore *k, int i, double now);
/* call once per physics step per car */
void   ai_sample(AiCore *k, int i, double now, int lapCounter, double lapStartMs,
                 double lapDist, int courseOut);
void   ai_impact(AiCore *k, int i, double level);
void   ai_impact_ex(AiCore *k, int i, double level, int kind, int partner);
/* game slipstream state for car i: pair = its value from the player's wake, level = its build-up */
void   ai_slip_sample(AiCore *k, int i, double pair, double level);
void   ai_tick(AiCore *k, double now);        /* call every step; self-limits to 4 Hz */
double ai_corner_scale(AiCore *k, int i, int cornerIdx);
double ai_throttle_cap(AiCore *k, int i);
double ai_time_scale(AiCore *k, int i);
double ai_engagement(AiCore *k);
/* HUD: how much faster (+) or slower (-) than stock car i is driving, in % of corner speed
 * (common pace x per-car trim x character x slipstream attack, after engagement).
 * i < 0: the field's common pace only. */
double ai_boost_pct(AiCore *k, int i);
double ai_boost_max_pct(AiCore *k);      /* common pace at its ceiling, % */
void   ai_engage_step(AiCore *k, int playerPos, double dt);   /* from ai_tick (4 Hz) */              /* 0 = stock GT3 AI, 1 = full adaptive model */
/* lateral line offset (blocking, pressure, slipstream): v = AI->look-ahead target vector,
 * p = player - AI position, a = AI position (same plane).
 * returns offset in metres, + = left normal of v, to add to the target. */
double ai_block_offset(AiCore *k, int i, double vx, double vy, double px, double py,
                       double ax, double ay, int aiBusy);
double ai_project_finish(AiCore *k, int i);
/* your elapsed time minus your reference lap's at this distance (ms); -1e9 if unknown */
double ai_player_delta(AiCore *k);
/* time gap: how long ago car `ahead` passed the point where car `behind` is now (s), <0 if unknown */
double ai_time_gap(AiCore *k, int ahead, int behind);

/* ---- redesign (director.c) ---- */
void   dir_reset(AiCore *k);
void   dir_tick(AiCore *k, double dt);                 /* 4 Hz, after chase */
void   dir_course(AiCore *k, int n, const float *x, const float *y);   /* racing-line nodes */
double dir_gap_target(AiCore *k, int i, double *neg);  /* chase gap target (s), allowed negative % */
double dir_corner_mult(AiCore *k, int i, int *shadow); /* events, battles; *shadow=1 -> use dir_shadow */
double dir_shadow_scale(AiCore *k, int i);
double dir_form_mult(AiCore *k, int i);
double dir_throttle(AiCore *k, int i);
void   dir_lap(AiCore *k, int i);                      /* from finishLap, before cur is reset */
int    dir_contact(AiCore *k, double level, int partner);           /* player contact: 1 AI at fault, 0 you, 2 incident,
                                                          -1 no car near (wall), -2 already ruled */
double dir_wear_mult(AiCore *k, int i);                /* tyre-wear multiplier for this car */
void   mem_load(AiCore *k, int i, unsigned nameHash);
void   mem_save(AiCore *k);
const char *dir_phase_name(AiCore *k);

/* ---- reward feed, mistake echo, difficulty (reward.c) ---- */
void   rw_event(AiCore *k, double weight, const char *what);   /* your mistake */
void   rw_lap(AiCore *k);                     /* your lap completed (from finishLap) */
void   rw_tick(AiCore *k, double dt);         /* 4 Hz */
double rw_corner_mult(AiCore *k, int i);      /* feed x difficulty */
double rw_throttle_mult(AiCore *k, int i);
double rw_mistake_load(AiCore *k);            /* 0..1: how badly you're driving right now */

/* ---- lap lock + pack (lock.c) ---- */
void   lk_lap(AiCore *k, double lapMs, int dirty);    /* your lap completed (from finishLap) */
void   lk_tick(AiCore *k, double dt);                 /* 4 Hz */
int    lk_ahead(AiCore *k, int i);                    /* car i is locked (ahead of you, lock known) */
double lk_scale(AiCore *k, int i, double sOld, double errMult);   /* final corner-speed factor */
double lk_throttle(AiCore *k, int i, double capOld);

/* ---- the mirror zoom (mirror.c) ---- */
typedef struct {
    double logZ, vel, idle;
    int    target; double targetD;
    double hx, hy, px, py; int hValid, posValid;
} MirrorZoom;
void   mirror_reset(MirrorZoom *z);
double mirror_zoom_step(AiCore *k, MirrorZoom *z, double tanH0, const float (*pos)[2],
                        const int *valid, int n, int me, double dt);

/* ---- the dive (dive.c) ---- */
int    dive_line(AiCore *k, int i, double playerLine, int turnSide, double gap, double aiClosing,
                 double *want, double *lim, double *wide);
double dive_boldness(AiCore *k, int i);
double dive_racecraft(AiCore *k, int i);
const char *dive_move_name(int m);

/* ---- tyres (tyres.c) ---- */
double ty_level_frac(AiCore *k, double level);
double ty_frac_level(AiCore *k, double frac);
double ty_wear_mult(AiCore *k, int i);
double ty_pace_mult(AiCore *k, int i);
double ty_lap_factor(AiCore *k, int i);
double ty_mistake_mult(AiCore *k, int i);
void   ty_lap(AiCore *k, int i, int pitLap);
int    ty_pit_now(AiCore *k, int i);
void   ty_pit_state(AiCore *k, int i, int inPit);
void   ty_report(AiCore *k);

/* ---- character layer (character.c), built on the controller above ---- */
void        chr_identity(AiCore *k, int i, unsigned seed);   /* from the car model name */
void        chr_update(AiCore *k, double dt);                /* 4 Hz, from ai_tick */
void        chr_player_impact(AiCore *k, double level);
double      chr_corner_mult(AiCore *k, int i);
double      chr_error_mult(AiCore *k, int i);           /* only the race-master error part */
double      chr_throttle_cap(AiCore *k, int i);
double      chr_block_closing(AiCore *k, int i, double kmh);
double      chr_block_commit(AiCore *k, int i, double ms);
double      chr_mistake_mult(AiCore *k, int i);
double      chr_overspeed_mult(AiCore *k, int i);
int         chr_covers_inside(AiCore *k, int i);
int         chr_slip_attacks(AiCore *k, int i);
int         chr_always_pressure(AiCore *k, int i);
int         chr_force_wide(AiCore *k, int i);
double      chr_room_when_alongside(AiCore *k, int i);       /* m to leave when you're on the inside */
int         chr_pouncing(AiCore *k, int i);
const char *chr_archetype(AiCore *k, int i);

#endif
