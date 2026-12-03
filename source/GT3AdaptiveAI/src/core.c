/* GT3 Adaptive AI - controller core. Deterministic: depends only on game state
 * and game clock, so it behaves identically whenever the same race is re-simulated. */
#include "core.h"
#include <math.h>
#include <stdio.h>
static double lead_mul(AiCore *k);
#include <string.h>
#include <stdlib.h>

static double clampd(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
static void nolog(const char *f, ...) { (void)f; }

void ai_default_config(AiConfig *c)
{
    c->enabled = 1;
    c->finishTargeting = 1;
    c->finishGapMax = 1.0;
    c->finishDeadband = 0.3;
    c->rampLaps = 2.0;
    c->paceMax = 1.08;
    c->paceMin = 0.92;
    c->maxRatePerSec = 0.006;
    c->cornerMax = 1.08;
    c->cornerMin = 0.92;
    c->throttleCutGain = 1.5;
    c->timeScaleMax = 1.0;
    c->impactThreshold = 0.6;
    c->meterFinishBaseline = 1;
    c->overlay = 1;
    c->meterFullScale = 0.05;
    c->meterSmoothing = 1.5;
    c->pushThreshold = 0.005;
    c->blocking = 1;
    c->blockClosingKmh = 12.0;
    c->blockRange = 25.0;
    c->carWidth = 1.8;
    c->carLength = 4.5;
    c->blockSlew = 1.2;
    c->blockCommit = 2.0;
    c->gripLearning = 1;
    c->pressure = 1;
    c->personalities = 1;
    c->nemesis = 1;
    c->nemesisThreshold = 3.0;
    c->nemesisBoost = 0.02;
    c->opportunism = 1;
    c->pounceSeconds = 5.0;
    c->pounceBoost = 0.03;
    c->pounceMaxCars = 3;
    c->raceMaster = 1;
    c->raceMasterChance = 0.12;
    c->stints = 1;
    c->cleanRacing = 1;
    c->rivalOn = 1;
    c->pressureDist = 10.0;
    c->pressureTime = 1.5;
    c->pressureExitDist = 20.0;
    c->pressureCornerOver = 0.04;
    c->pressureMistakeChance = 0.5;
    c->pressureWide = 0.3;
    c->pressureBlockKmh = 25.0;
    c->pressureBlockCommit = 1.0;
    c->slipSeconds = 12.0;
    c->slipBoost = 0.02;
    c->slipGradeByDepth = 0;
    c->chaseCars = 3;
    c->chaseGain = 2.5;
    c->chaseGap = 0.5;
    c->chaseMax = 12.0;
    c->chaseRate = 2.0;
    c->chaseTimeScale = 0.0;          /* C1: no invisible straight-line speed */
    c->leadGrace = 3.0;
    c->behindRamp = 3.0;
    c->behindFadeAt = 0.6;
    c->calmSeconds = 10.0;
    c->tyreCost = 0.06;
    c->wearComp = -1.0;
    c->courseScaleY = 100;
    c->tyreGripExp = 1.0;
    c->director = 1;
    c->buildGap = 0.6; c->relaxGap = 2.0; c->attackGap = 1.2; c->attackBoost = 3.0;
    c->relaxSeconds = 15.0; c->relaxNeg = 2.0; c->mirrorRange = 40.0;
    c->shadow = 1; c->shadowGain = 0.6;
    c->battles = 1; c->battleGap = 0.6; c->battleHold = 3.0; c->battleBoost = 2.5; c->battleSeconds = 4.0;
    c->formAmp = 1.5; c->formCarry = 1.5;
    c->stewards = 1; c->victimBoost = 6.0; c->victimSeconds = 5.0; c->culpritPenalty = 8.0; c->culpritSeconds = 6.0;
    c->memory = 1; c->grudgeCarry = 0.6; c->gridFastBack = 1;
    c->tyreStrategy = 1; c->wearMatch = 1; c->wearMatchSpread = 0.15;
    c->pitLevelMin = 50.0; c->pitLevelMax = 70.0; c->stretchLevel = 96.0; c->pitLoss = 20.0;
    c->pushPace = 0.8; c->savePace = 0.8; c->pushWear = 1.35; c->saveWear = 0.75;
    c->wornMistakes = 2.0; c->wornPace = 0.35;
    c->tail = 1; c->tailGap = 3.0; c->tailGain = 1.0; c->tailMax = 6.0;
    c->hunt = 1; c->huntPct = 17.0; c->huntPerSecond = 0.6; c->huntFreeGap = 3.0; c->huntMax = 30.0;
    c->huntFadeStart = 40.0; c->huntFadeEnd = 10.0; c->huntRate = 3.0;
    c->huntCornerShare = 0.15; c->huntPhysShare = 1.0;
    c->antiGloat = 1; c->antiGloatMetres = 1000.0; c->antiGloatSeconds = 20.0;
    c->antiGloatOffCars = 5; c->antiGloatOffMetres = 100.0;
    c->mistakeScale = 0.8; c->hudIndicators = 0; c->trendWindow = 5.0; c->trendDeadband = 0.3;
    c->dive = 1; c->diveRange = 15.0; c->diveMargin = 0.3; c->diveRiskyMin = 0.6;
    c->diveSeconds = 5.0; c->diveExitHold = 1.5;
    c->kerbSmooth = 1; c->kerbRamp = 1.2; c->kerbMaxSlope = 0.2; c->kerbMaxLip = 1.0;
    c->kerbProfile = 2; c->kpRamp = 1.0; c->kpOuter = 0.1; c->kpTaper = 1.0; c->kpGap = 2.5;
    c->kpMaxH = 0.50; c->kpMaxW = 2.0; c->kpCell = 1.0; c->kpRow = 0.1; c->kpBright = 0.92; c->kpSat = 0.82; c->kpWear = 1.0; c->kpJoin = 0.3; c->kpJoinSlope = 0.6; c->kpRise = 7.5; c->kpAlong = 2.0;
    c->kerbVisual = 1; c->kerbPaint = 1; c->kerbTextures = 1; c->kerbPaintCell = 0.2; c->kerbPaintStripe = 0.6;
    c->kerbPaintDraw = 400.0; c->kerbPaintLift = 0.04;
    c->mirrorZoom = 1; c->mirrorZoomIdle = 1.8; c->mirrorZoomMax = 4.0; c->mirrorZoomRange = 60.0;
    c->mirrorFrame = 0.75; c->mirrorZoomTime = 0.35; c->mirrorZoomRate = 1.2;
    c->mirrorFixedZoom = 2.2;
    c->feed = 1; c->feedRate = 0.15; c->feedAheadShare = 0.6; c->feedMax = 6.0; c->feedSlew = 0.5;
    c->leaderRunaway = 5.0; c->leaderFeedMin = 0.25; c->rhythmPaceBand = 4.0;
    c->mistakeEcho = 3.0; c->raceMasterSpacing = 2; c->difficulty = -1.5;
    c->lock = 1; c->lockLaps = 10; c->lockCount = 3; c->lockRange = 1.5;
    c->pack = 1; c->packGap = 0.9; c->packRange = 20.0; c->packNeg = 2.0;
    c->ramZone = 30.0; c->ramClosing = 8.0; c->ramCut = 4.0;
    c->climbOnly = 1;
    c->engagePosition = 6;
    c->behindBoost = -10.0;
    c->engageRamp = 3.0;
}

void ai_reset(AiCore *k, int nCars, int totalLaps, double lapLen, double now)
{
    AiConfig cfg = k->cfg;
    void (*lg)(const char *, ...) = k->log ? k->log : nolog;
    if (k->nCars > 0 && k->player >= 0) mem_save(k);    /* the race just left, into memory */
    char mp[sizeof k->memPath]; memcpy(mp, k->memPath, sizeof mp);
    memset(k, 0, sizeof *k);
    k->cfg = cfg; k->log = lg;
    memcpy(k->memPath, mp, sizeof mp);
    k->nCars = nCars > AI_MAX_CARS ? AI_MAX_CARS : nCars;
    k->totalLaps = totalLaps;
    k->lapLen = lapLen > 1.0 ? lapLen : 1.0;
    k->now = k->lastTick = k->raceStartT = now;
    k->player = -1;
    k->rivalCar = -1;
    k->lastEventT = -1e9;
    k->pace = k->lastLogPace = 1.0;
    k->leadT = -1e9;
    k->eng = cfg.climbOnly ? 0.0 : 1.0;
    for (int i = 0; i < AI_MAX_CARS; i++) k->car[i].trim = 1.0;
    k->ov.rival = k->ov.gRival = -1; k->ov.meter = 0.5;
    k->contactT = k->offT = k->pitT = -1e9;
    dir_reset(k);
    k->log("race: %d cars, %d laps, lap length %.1f", k->nCars, totalLaps, lapLen);
}

void ai_mark_ai(AiCore *k, int i, double now)
{
    if (i < 0 || i >= k->nCars) return;
    k->car[i].isAI = 1;
    k->car[i].lastAITime = now;
}

static double tableAt(const float *t, double f)
{
    double x = clampd(f, 0.0, 0.99999) * AI_NB;
    int b = (int)x;
    double a = b ? t[b - 1] : 0.0;
    return a + (t[b] - a) * (x - b);
}

static void finishLap(AiCore *k, int i, double t)
{
    AiCar *c = &k->car[i];
    double lapT = t - c->crossT, lapD = c->D - c->crossD;
    int full = c->crossings > 0 && fabs(lapD - k->lapLen) < 0.1 * k->lapLen && lapT > 1000.0;
    int counts = (c->D - c->crossD) > 0.5 * k->lapLen;   /* ignore the grid-to-line crossing */
    if (counts) c->countedLaps++;
    if (full) {
        c->lastLap = lapT; c->sumLap += lapT; c->nLap++;
        if (c->bestLap <= 0 || lapT < c->bestLap) c->bestLap = lapT;
        if (!c->dirty) { c->sumClean += lapT; c->nClean++; c->lastClean = lapT; }
        dir_lap(k, i);
        ty_lap(k, i, i == k->player && (k->pitThisLap || k->playerPit));
        if (i == k->player && c->nLap % 5 == 0) ty_report(k);
        /* reference table: player keeps its last clean lap (or any lap until one exists),
         * AI keeps its last lap together with the pace factor it was driven at */
        if (!c->isAI ? (!c->dirty || !c->haveRef) : 1) {
            memcpy(c->ref, c->cur, sizeof c->ref);
            for (int b = 1; b < AI_NB; b++) if (c->ref[b] < c->ref[b - 1]) c->ref[b] = c->ref[b - 1];
            c->ref[AI_NB - 1] = (float)lapT;
            c->refLap = lapT; c->haveRef = 1;
            c->refPace = c->paceN ? c->paceAcc / c->paceN : k->pace;
        }
        if (i == k->player)
            k->log("player lap %d: %.3f s %s (avg %.3f, clean avg %.3f)", c->nLap, lapT / 1000.0,
                   c->dirty ? "UNCLEAN" : "clean", c->sumLap / c->nLap / 1000.0,
                   c->nClean ? c->sumClean / c->nClean / 1000.0 : 0.0);
        if (i == k->player) { lk_lap(k, lapT, c->dirty); rw_lap(k); }
    }
    if (k->totalLaps > 0 && c->countedLaps >= k->totalLaps && !c->finished) {
        c->finished = 1; c->finishT = t;
        if (i == k->player) k->log("player finished at %.3f s", (t - k->raceStartT) / 1000.0);
    }
    c->crossings++;
    c->crossT = t; c->crossD = c->D;
    c->dirty = 0;
    c->paceAcc = 0; c->paceN = 0;
    for (int b = 0; b < AI_NB; b++) c->cur[b] = 0;
}

void ai_sample(AiCore *k, int i, double now, int lapCounter, double lapStartMs,
               double lapDist, int courseOut)
{
    if (i < 0 || i >= k->nCars) return;
    AiCar *c = &k->car[i];
    double L = k->lapLen;
    if (!c->seen) {
        /* place every car within half a lap of car 0 so grid cars behind the
         * zero point are not counted a lap ahead */
        double refD = k->car[0].seen ? k->car[0].D : lapDist;
        c->D = lapDist + L * floor((refD - lapDist) / L + 0.5);
        c->lastLapDist = lapDist;
        c->lapCounter = lapCounter;
        c->crossT = now; c->crossD = c->D;
        c->markK = c->firstK = (long)floor(c->D / (L / AI_NB));
        c->markT[((c->markK % AI_RING) + AI_RING) % AI_RING] = now;
        c->seen = 1;
        c->lastT = now;
        c->startD = c->D; c->startT = now;
        return;
    }
    double dd = lapDist - c->lastLapDist;
    if (dd < -0.5 * L) dd += L; else if (dd > 0.5 * L) dd -= L;
    c->D += dd; c->lastLapDist = lapDist;

    /* rolling distance marks: time for the most recent full lap of distance */
    {
        double step = L / AI_NB, prevD = c->D - dd;
        while (c->D >= (c->markK + 1) * step) {
            c->markK++;
            /* interpolate the crossing time inside this step for a clean time base */
            double f = dd > 1e-6 ? ((c->markK * step) - prevD) / dd : 1.0;
            c->markT[((c->markK % AI_RING) + AI_RING) % AI_RING] = now - (1.0 - clampd(f, 0, 1)) * (now - c->lastT);
        }
    }
    /* time-at-distance for the current lap */
    double f = (c->D - c->crossD) / L;
    if (f >= 0 && f < 1.0) {
        int b = (int)(f * AI_NB);
        float el = (float)(now - c->crossT);
        for (int j = b; j < AI_NB && c->cur[j] < el; j++) c->cur[j] = el;
    }
    c->lastT = now;
    if (c->isAI) { c->paceAcc += k->pace; c->paceN++; }

    if (lapCounter != c->lapCounter) {
        if (lapCounter > c->lapCounter) finishLap(k, i, lapStartMs > 0 ? lapStartMs : now);
        c->lapCounter = lapCounter;
    }

    if (i == k->player) {
        if (courseOut && !k->pOut && !k->playerPit) rw_event(k, 1.0, "off course");
        k->pOut = courseOut; if (courseOut) k->offT = now;
    }
    if (i == k->player && courseOut && !c->dirty) {
        c->dirty = 1; k->log("player lap unclean: off course");
    }
    if (c->isAI) {
        if (courseOut && !c->wasOut) {
            c->offCooldownT = now + 3000.0;          /* no blocking right after an off */
            if (k->cfg.gripLearning && k->pace > 1.0 && c->trim > 0.95 && c->pLevel < 0.05) {
                c->trim -= 0.01;
                k->log("car %d ran off at pace %.3f: trim now %.2f", i, k->pace, c->trim);
            }
        }
        c->wasOut = courseOut;
        /* gap / closing speed to the player */
        if (k->player >= 0 && k->car[k->player].seen) {
            double gap = c->D - k->car[k->player].D;   /* >0: AI ahead */
            if (c->gapValid && now > c->gapT) {
                double v = -(gap - c->gapPrev) / ((now - c->gapT) / 1000.0) * 3.6;
                double a = clampd((now - c->gapT) / 300.0, 0.0, 1.0);
                c->closingKmh += (v - c->closingKmh) * a;
            }
            if (k->cfg.pressure) {
                double ag = fabs(gap), pdt = c->gapValid ? (now - c->gapT) / 1000.0 : 0.0;
                if (chr_always_pressure(k, i) && ag < 30.0 && !c->pressure) {
                    c->pressure = 1; k->log("car %d under pressure (nemesis)", i);
                }
                if (ag < k->cfg.pressureDist) {
                    if (c->nearStart <= 0) c->nearStart = now;
                    c->farStart = 0;
                    if (!c->pressure && now - c->nearStart >= k->cfg.pressureTime * 1000.0) {
                        c->pressure = 1;
                        k->log("car %d under pressure (%.1f m for %.1f s)", i, ag, (now - c->nearStart) / 1000.0);
                    }
                } else {
                    c->nearStart = 0;
                    if (c->pressure && ag > k->cfg.pressureExitDist) {
                        if (c->farStart <= 0) c->farStart = now;
                        if (now - c->farStart > 3000.0) { c->pressure = 0; k->log("car %d pressure off", i); }
                    } else c->farStart = 0;
                }
                c->pLevel = clampd(c->pLevel + (c->pressure ? pdt : -pdt), 0.0, 1.0);
                /* overtaken by the player while close: slipstream attack */
                if (c->gapValid && c->gapPrev > 0 && gap <= 0 && ag < 15.0 &&
                    (c->pressure || chr_always_pressure(k, i)) && chr_slip_attacks(k, i)) {
                    c->slipUntil = now + k->cfg.slipSeconds * 1000.0;
                    k->log("car %d overtaken: slipstream attack for %.0f s", i, k->cfg.slipSeconds);
                } else if (gap > k->cfg.carLength && c->slipUntil > now) c->slipUntil = 0;   /* re-passed you */
            }
            c->gapPrev = gap; c->gapT = now; c->gapValid = 1;
        }
    }
}

void ai_impact(AiCore *k, int i, double level) { ai_impact_ex(k, i, level, 1, -1); }

/* kind: 0 a wall, 1 a car (partner: the other car, -1 unknown), 2 a course object */
void ai_impact_ex(AiCore *k, int i, double level, int kind, int partner)
{
    if (i < 0 || i >= k->nCars || i != k->player) return;
    int v = -2;
    if (level >= 0.3) {
        /* the game reports a car-to-car hit as a wall/object crash as well: a "wall" crash
         * within 1.5 s of a car contact, or with an AI car within 12 m, is that same hit */
        int nearCar = 0;
        for (int j = 0; j < k->nCars; j++)
            if (j != i && k->car[j].isAI && k->car[j].seen && fabs(k->car[j].D - k->car[i].D) < 12.0) nearCar = 1;
        int sameHit = kind != 1 && (k->now - k->carContactT < 1500.0 || nearCar);
        if (sameHit) { v = -2; }
        else {
            k->contactT = k->now;
            if (kind == 1) k->carContactT = k->now;
            v = kind == 1 ? dir_contact(k, level, partner) : -1;    /* walls and objects: nobody's fault */
        }
        double l1 = k->car[i].nLap == 0 ? 0.25 : 1.0;  /* the opening-lap scrum counts a quarter */
        if (v == 1) k->aiFaultT = k->now;
        else if (v == 0) rw_event(k, 0.8 * l1, "you hit a car");
        else if (v == 2) rw_event(k, 0.15 * l1, "racing incident");
        else if (v == -1 && level >= k->cfg.impactThreshold) rw_event(k, 0.6 * l1, "hit the wall");
        /* the lap lock wants laps with no contact of yours: being hit by an AI car doesn't count */
        if (v == 0 || v == 2 || v == -1) k->lapContact = 1;
    }
    chr_player_impact(k, level);
    /* an AI car running into you (stewards' ruling) does not spoil your lap */
    int victim = k->now - k->aiFaultT < 3000.0;
    if (level >= k->cfg.impactThreshold && !k->car[i].dirty && !victim) {
        k->car[i].dirty = 1;
        k->log("player lap unclean: impact %.2f", level);
    }
}

#define MT(c, k) ((c)->markT[(((k) % AI_RING) + AI_RING) % AI_RING])

static double rollingLap(const AiCar *c)
{
    if (c->markK - c->firstK < AI_NB) return -1.0;
    return MT(c, c->markK) - MT(c, c->markK - AI_NB);
}

/* time at which car c was at absolute distance d; <0 if outside its history */
static double timeAt(const AiCore *k, const AiCar *c, double d)
{
    double step = k->lapLen / AI_NB;
    double x = d / step;
    long i = (long)floor(x);
    if (i < c->firstK || i <= c->markK - AI_RING + 1 || i > c->markK) return -1.0;
    double t0 = MT(c, i);
    double t1, d1;
    if (i + 1 <= c->markK) { t1 = MT(c, i + 1); d1 = (i + 1) * step; }
    else { t1 = k->now; d1 = c->D; }
    if (d1 <= i * step + 1e-6) return t0;
    return t0 + (t1 - t0) * clampd((d - i * step) / (d1 - i * step), 0.0, 1.0);
}

double ai_time_gap(AiCore *k, int ahead, int behind)
{
    AiCar *a = &k->car[ahead], *b = &k->car[behind];
    if (!a->seen || !b->seen) return -1.0;
    if (a->finished && b->finished) return (b->finishT - a->finishT) / 1000.0;
    double t = timeAt(k, a, b->D);
    if (t >= 0) return (k->now - t) / 1000.0;
    double rl = rollingLap(b);                 /* fallback: distance at the behind car's pace */
    if (rl <= 0) return -1.0;
    return (a->D - b->D) / k->lapLen * rl / 1000.0;
}

static void overlay_update(AiCore *k, double dt)
{
    AiOverlay *o = &k->ov;
    int p = k->player;
    if (p < 0 || !k->car[p].seen) { o->valid = 0; return; }
    AiCar *pc = &k->car[p];
    int lead = -1, second = -1, pos = 1;
    for (int i = 0; i < k->nCars; i++) {
        if (!k->car[i].seen) continue;
        if (i != p && k->car[i].D > pc->D) pos++;
        if (lead < 0 || k->car[i].D > k->car[lead].D) { second = lead; lead = i; }
        else if (second < 0 || k->car[i].D > k->car[second].D) second = i;
    }
    /* pushing: live pace on this lap vs your clean-lap average (same track section) */
    {
        double target = 0.0;
        if (pc->haveRef && pc->refLap > 0) {
            double f = (pc->D - pc->crossD) / k->lapLen;
            double avg = pc->nClean ? pc->sumClean / pc->nClean : pc->sumLap / (pc->nLap ? pc->nLap : 1);
            double refAt = tableAt(pc->ref, f) * avg / pc->refLap;
            double el = k->now - pc->crossT;
            if (f > 0.08 && f < 1.0 && refAt > 500.0 && !pc->dirty) {
                double gain = 1.0 - el / refAt, thr = k->cfg.pushThreshold;
                /* starts at threshold, full glow at twice the threshold */
                target = gain >= thr ? 0.35 + 0.65 * clampd((gain - thr) / thr, 0.0, 1.0) : 0.0;
            }
        }
        o->push += (target - o->push) * clampd(dt / 1.0, 0.0, 1.0);
    }
    /* indicators: pressured cars; rear slipstream straight from the game's own model:
     * a car is in your tow while its pair value from your wake is > 0, and stays listed
     * while its level fades (the game fades it over ~2 s) */
    o->nPressured = 0; o->pressuredCar = -1; o->slipCar = -1; o->slipGrade = 0;
    double bestV = 0.0;
    for (int i = 0; i < k->nCars; i++) {
        AiCar *c = &k->car[i];
        if (i == p || !c->isAI || !c->seen) continue;
        if (c->pressure) { o->nPressured++; o->pressuredCar = i; }
        int fromYou = c->slipPair > 0.0 || (c->slipPairT > 0 && k->now - c->slipPairT < 2500.0);
        if (!fromYou || c->slipLevel <= 0.02) continue;
        double v = k->cfg.slipGradeByDepth ? (c->slipPair > 0 ? c->slipPair : 0.01) * c->slipLevel : c->slipLevel;
        if (v > bestV) { bestV = v; o->slipCar = i; }
    }
    if (o->slipCar >= 0) o->slipGrade = bestV >= 0.67 ? 3 : bestV >= 0.34 ? 2 : 1;
    o->position = pos;
    o->lapsDown = 0;
    if (lead == p) {
        double g = second >= 0 ? ai_time_gap(k, p, second) : -1.0;
        o->gapToFirst = g >= 0 ? -g : 0.0;
    } else {
        o->lapsDown = (int)floor((k->car[lead].D - pc->D) / k->lapLen);
        double g = ai_time_gap(k, lead, p);
        o->gapToFirst = g >= 0 ? g : 0.0;
    }

    /* meter target: the car that decides the win - 1st, or 2nd when you are leading */
    int tgt = lead == p ? second : lead;
    if (tgt < 0) { o->rival = -1; o->valid = 1; return; }
    int leading = lead == p;
    double g = leading ? ai_time_gap(k, p, tgt) : ai_time_gap(k, tgt, p);   /* s, >= 0 */
    o->distToTarget = fabs(k->car[tgt].D - pc->D);
    {   /* OPENING / CLOSING: the shown distance, its average change over the last TrendWindow s */
        if (tgt != o->tRival || leading != o->tAhead) { o->nHist = 0; o->trend = 0; o->tRival = tgt; o->tAhead = leading; }
        o->hHist = (o->hHist + 1) % 64;
        o->dHist[o->hHist] = o->distToTarget; o->tHist[o->hHist] = k->now;
        if (o->nHist < 64) o->nHist++;
        double win = k->cfg.trendWindow > 0.5 ? k->cfg.trendWindow : 0.5;
        int j = o->hHist, n = 1;
        while (n < o->nHist) {
            int q = (j + 63) % 64;
            if (k->now - o->tHist[q] > win * 1000.0) break;
            j = q; n++;
        }
        double span = (k->now - o->tHist[j]) / 1000.0;
        if (span >= win * 0.6) {
            double v = (o->distToTarget - o->dHist[j]) / span;   /* m/s, + = opening */
            o->trend = v > k->cfg.trendDeadband ? 1 : v < -k->cfg.trendDeadband ? -1 : 0;
        }
    if (g < 0) { o->valid = 1; return; }
    if (tgt != o->gRival || leading != o->gAhead) {
        o->gRival = tgt; o->gAhead = leading; o->gPrev = g; o->gT = k->now; o->gapRate = 0;  /* new reference */
        o->rival = tgt; o->valid = 1; return;
    }
    double a = clampd(dt / k->cfg.meterSmoothing, 0.0, 1.0);
    double rate = dt > 0 ? clampd((g - o->gPrev) / dt, -0.5, 0.5) : 0.0;   /* + = gap opening */
    o->gPrev = g;
    o->gapRate += (rate - o->gapRate) * a;
    }

    /* pressure: how far you are from the rate the finish requires */
    double trem = -1.0;
    if (k->cfg.meterFinishBaseline && k->totalLaps > 0) {
        double pf = ai_project_finish(k, p);
        if (pf > 0) trem = (pf - k->now) / 1000.0;
        else if (k->now - pc->startT > 10000.0 && pc->D > pc->startD) {
            /* before the first full lap: remaining distance at your average speed so far */
            double v = (pc->D - pc->startD) / ((k->now - pc->startT) / 1000.0);
            double rem = (k->totalLaps - pc->countedLaps) * k->lapLen - (pc->D - pc->crossD);
            if (pc->crossings == 0) rem = k->totalLaps * k->lapLen - (pc->D - pc->startD);
            if (v > 1.0 && rem > 0) trem = rem / v;
        }
    }
    double need = trem > 5.0 ? g / trem : 0.0;   /* chasing: gap must shrink at g/trem; leading: may shrink at g/trem */
    double pres = leading ? (-o->gapRate - need) : (o->gapRate + need);
    o->paceRel = pres;
    /* adaptive scale: follows the typical size of the pressure in this race (20 s memory) */
    double ab = clampd(dt / 20.0, 0.0, 1.0);
    o->absAvg += (fabs(pres) - o->absAvg) * ab;
    double scale = 1.5 * o->absAvg;
    double floorS = k->cfg.meterFullScale * 0.4;
    if (scale < floorS) scale = floorS;
    o->meter = 0.5 + 0.5 * tanh(pres / scale);
    o->rival = tgt;
    o->valid = 1;
}

void ai_slip_sample(AiCore *k, int i, double pair, double level)
{
    if (i < 0 || i >= k->nCars) return;
    AiCar *c = &k->car[i];
    c->slipPair = pair; c->slipLevel = level;
    if (pair > 0.0) c->slipPairT = k->now;
}

double ai_project_finish(AiCore *k, int i)
{
    AiCar *c = &k->car[i];
    if (c->finished) return c->finishT;
    if (!c->haveRef || k->totalLaps <= 0) return -1.0;
    double f = (c->D - c->crossD) / k->lapLen;
    double refAt = tableAt(c->ref, f);
    double el = k->now - c->crossT;
    double r = 1.0;
    if (f > 0.1 && refAt > 500.0) r = clampd(el / refAt, 0.7, 1.6);
    double curRem = (c->refLap - refAt) * r;
    if (curRem < 0) curRem = 0;
    double pace;
    if (!c->isAI) {
        /* C3: judged on clean laps only (no contact / off / pit laps); live slowness only
         * counts when it isn't the aftermath of a contact, an off or a pit stop */
        double avg = c->nClean ? c->sumClean / c->nClean : (c->bestLap > 0 ? c->bestLap : c->refLap);
        double last = c->lastClean > 0 ? c->lastClean : avg;
        pace = 0.6 * avg + 0.4 * last;
        int calm = k->now - k->contactT > k->cfg.calmSeconds * 1000.0 && k->now - k->offT > k->cfg.calmSeconds * 1000.0 &&
                   !k->playerPit && k->now - k->pitT > k->cfg.calmSeconds * 1000.0 && !c->dirty;
        if (calm) pace *= 1.0 + (r - 1.0) * 0.5;    /* a genuinely slowing player is projected slower */
    } else {
        pace = c->refLap * (c->refPace > 0 ? c->refPace / k->pace : 1.0);
    }
    int after = k->totalLaps - c->countedLaps - 1;
    if (after < 0) after = 0;
    return k->now + curRem + after * pace;
}

double ai_player_delta(AiCore *k)
{
    if (k->player < 0) return -1e9;
    AiCar *c = &k->car[k->player];
    if (!c->haveRef || c->refLap <= 0) return -1e9;
    double f = (c->D - c->crossD) / k->lapLen;
    if (f < 0.05 || f > 0.97) return -1e9;
    return (k->now - c->crossT) - tableAt(c->ref, f);
}

static int cmpd(const void *a, const void *b)
{ double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }

/* Engagement: the player's position is sampled once a second. A rapid climb = the worst
 * position held in the last ClimbWindow s minus the current one >= ClimbPlaces. Each rapid
 * climb keeps the model engaged for ClimbHold s; it blends in and out over EngageRamp s.
 * The pace estimate keeps learning while disengaged, so it's ready the moment it engages. */
void ai_engage_step(AiCore *k, int pos, double dt)
{
    /* Position x progress, no cliffs:
     *   depth d = (place - EngageAtPosition) / BehindRamp, 0..1  (P6 0, P7 1/3, P8 2/3, P9+ 1)
     *   full model weight = 1 - d
     *   offset = BehindTopBoost x d x fade, fade = 1 - progress / BehindFadeAt (0 after that)
     * So the back of the field is slowed only early in the race; sitting in 7th late on gives
     * a stock field, never a slowed one. Everything blends over EngageRampSeconds. */
    const AiConfig *g = &k->cfg;
    double tgtE = 1.0, tgtB = 0.0;
    if (g->climbOnly && g->engagePosition > 0) {
        if (pos <= 0) { tgtE = k->eng; tgtB = k->behindPct; }
        else {
            double d = clampd((pos - g->engagePosition) / (g->behindRamp > 0.5 ? g->behindRamp : 0.5), 0.0, 1.0);
            double prog = 0.0;
            if (k->totalLaps > 0 && k->player >= 0)
                prog = clampd(k->car[k->player].D / (k->totalLaps * k->lapLen), 0.0, 1.0);
            double fade = g->behindFadeAt > 0.01 ? clampd(1.0 - prog / g->behindFadeAt, 0.0, 1.0) : 1.0;
            tgtE = 1.0 - d;
            tgtB = g->behindBoost * d * fade;
            int in = d < 0.999;
            if (in != k->inTop) {
                k->inTop = in;
                k->log("P%d: model weight %.2f, field offset %+.1f%% (race %.0f%% done)", pos, tgtE, tgtB, prog * 100.0);
            }
        }
    }
    double r = g->engageRamp > 0.05 ? dt / g->engageRamp : 1.0;
    k->eng += tgtE > k->eng ? (tgtE - k->eng < r ? tgtE - k->eng : r) : -(k->eng - tgtE < r ? k->eng - tgtE : r);
    double rb = r * (fabs(g->behindBoost) > 1.0 ? fabs(g->behindBoost) : 1.0);
    k->behindPct += tgtB > k->behindPct ? (tgtB - k->behindPct < rb ? tgtB - k->behindPct : rb)
                                         : -(k->behindPct - tgtB < rb ? k->behindPct - tgtB : rb);
}

double ai_engagement(AiCore *k) { return k->cfg.enabled ? k->eng : 0.0; }

static double model_scale(AiCore *k, int i, int cornerIdx);
double ai_boost_pct(AiCore *k, int i)
{
    if (!k->cfg.enabled) return 0.0;
    if (i >= 0 && i < k->nCars) return (model_scale(k, i, -1) * ai_time_scale(k, i) - 1.0) * 100.0;
    double s = clampd(k->pace, k->cfg.cornerMin, k->cfg.cornerMax);
    if (s > 1.0) s = 1.0 + (s - 1.0) * lead_mul(k);
    return (s - 1.0) * k->eng * 100.0 + k->behindPct;
}

double ai_boost_max_pct(AiCore *k)
{
    double m = k->cfg.paceMax < k->cfg.cornerMax ? k->cfg.paceMax : k->cfg.cornerMax;
    return (m - 1.0) * 100.0;
}

/* Chase: each of the ChaseCars cars directly behind you gets its own boost, growing with
 * its time gap to you: ChaseGain % per second beyond ChaseGap, capped at ChaseMax, slewed at
 * ChaseRate %/s. Applied to corner speed (and ChaseTimeScale of it to physics speed, so it
 * also gains on the straights). Runs from the start of the race, no calibration needed. */
/* positive common-pace multiplier around a lead change: 1 -> 0 over LeadGraceSeconds,
 * then 0 -> 1 over the same time */
static double lead_mul(AiCore *k)
{
    double gr = k->cfg.leadGrace;
    if (gr <= 0) return 1.0;
    double t = (k->now - k->leadT) / 1000.0;
    if (t < 0 || t >= 2 * gr) return 1.0;
    return t < gr ? 1.0 - t / gr : (t - gr) / gr;
}

static void chase_update(AiCore *k, double dt)
{
    const AiConfig *g = &k->cfg;
    int p = k->player, rank[AI_MAX_CARS];
    for (int i = 0; i < k->nCars; i++) rank[i] = 0;
    if (g->chaseCars > 0) {
        double pd = k->car[p].D;
        for (int i = 0; i < k->nCars; i++) {
            AiCar *c = &k->car[i];
            if (i == p || !c->isAI || !c->seen || c->finished || c->D >= pd) continue;
            int r = 1;                           /* 1 = directly behind you */
            for (int j = 0; j < k->nCars; j++)
                if (j != p && j != i && k->car[j].seen && k->car[j].D < pd && k->car[j].D > c->D) r++;
            rank[i] = r;
        }
    }
    int leading = k->ov.valid && k->ov.position == 1;
    /* side-by-side swaps for the lead flip position several times a second: one breather
     * per 20 s at most, so a lead battle doesn't keep the chasers' boost suppressed */
    if (leading && !k->wasLeading && g->leadGrace > 0 && k->now - k->raceStartT > 3000.0 &&
        k->now - k->leadT > 20000.0) {
        k->leadT = k->now;
        for (int i = 0; i < k->nCars; i++) k->car[i].chaseAtLead = k->car[i].chase;
        k->log("lead taken: opponents' boost fades out over %.1f s", g->leadGrace);
        if (g->director) { k->phase = 2; k->phaseT = k->now; k->attacker = -1; }   /* relax */
    }
    k->wasLeading = leading;
    int top2 = k->ov.valid && k->ov.position >= 1 && k->ov.position <= 2;
    if (top2) k->packT = k->now;
    int packOn = g->pack && (top2 || (k->packOn && k->now - k->packT < 8000.0));   /* no flicker at P2/P3 */
    if (packOn != k->packOn) {
        k->packOn = packOn;
        k->log(packOn ? "pack: you're P%d - every car behind you within %.0f s closes into a train (%.1f s apart)"
                      : "pack: off (P%d)", k->ov.position, g->packRange, g->packGap);
    }
    double since = (k->now - k->leadT) / 1000.0;
    for (int i = 0; i < k->nCars; i++) {
        AiCar *c = &k->car[i];
        if (i == p) continue;
        if (g->leadGrace > 0 && since < g->leadGrace) {   /* breather: straight fade to 0 */
            c->chase = c->chaseAtLead * (1.0 - since / g->leadGrace);
            continue;
        }
        double tgt = 0.0;
        if (rank[i] > 0 && rank[i] <= g->chaseCars && i != k->shadowCar && !packOn) {
            double gap = ai_time_gap(k, p, i), neg = 0.0;
            double gt = dir_gap_target(k, i, &neg);   /* director: mirror presence / released */
            if (gap > 0) tgt = clampd(g->chaseGain * (gap - gt), -neg, g->chaseMax) / 100.0;
        } else if (packOn && rank[i] > 0 && i != k->shadowCar) {
            /* the pack: a train behind you - the first car to the director's gap, each further
             * one PackGap behind the car directly in front of it */
            double toYou = ai_time_gap(k, p, i);
            if (toYou > 0 && toYou < g->packRange) {
                int j = p; double dj = k->car[p].D;    /* the car directly in front of i */
                for (int m = 0; m < k->nCars; m++)
                    if (m != i && k->car[m].seen && k->car[m].D > k->car[i].D && k->car[m].D < dj) { dj = k->car[m].D; j = m; }
                double gap = ai_time_gap(k, j, i), neg = g->packNeg, gt = g->packGap;
                if (j == p) gt = dir_gap_target(k, i, &neg), neg = neg > g->packNeg ? neg : g->packNeg;
                if (gap > 0) tgt = clampd(g->chaseGain * (gap - gt), -neg, g->chaseMax) / 100.0;
            }
        }
        if (tgt == 0.0 && g->tail && rank[i] > 0 && i != k->shadowCar && c->isAI && c->seen && !c->finished) {
            /* the tail: a car out of the chase / pack, the lapped ones too, closes up on the
             * car in front of it once it is more than TailGap s behind */
            int j = -1; double dj = 1e30;
            for (int m = 0; m < k->nCars; m++)
                if (m != i && k->car[m].seen && k->car[m].D > c->D && k->car[m].D < dj) { dj = k->car[m].D; j = m; }
            if (j >= 0) {
                double gap = ai_time_gap(k, j, i);
                if (gap < 0) {                          /* beyond the time history: by distance */
                    double lapS = k->car[p].nLap ? k->car[p].sumLap / k->car[p].nLap / 1000.0 : 100.0;
                    gap = (dj - c->D) / (k->lapLen / (lapS > 30 ? lapS : 30));
                }
                if (gap > g->tailGap) tgt = clampd(g->tailGain * (gap - g->tailGap), 0.0, g->tailMax) / 100.0;
            }
        }
        double step = g->chaseRate / 100.0 * dt;
        /* no-ram zone: right behind you and closing fast -> no boost, lift a little */
        if (i != p && c->isAI && c->D < k->car[p].D && k->car[p].D - c->D < g->ramZone && -c->closingKmh > g->ramClosing) {
            c->ramT = k->now;
            if (tgt > 0) tgt = 0;
        }
        double down = k->now - c->ramT < 600.0 ? 0.20 * dt : step;
        c->chase += clampd(tgt - c->chase, -down, step);
        if (fabs(c->chase) < 1e-4) c->chase = 0.0;
        int on = c->chase >= 0.02;
        if (on != c->chaseOn) {
            c->chaseOn = on;
            if (on) k->log("chase: car %d (P+%d behind you, %.2f s) boost rising to %+.0f%%", i, rank[i],
                           ai_time_gap(k, p, i), tgt * 100.0);
            else k->log("chase: car %d boost off", i);
        }
    }
}

/* every 5 s: where the player sits and how the cars around them are moving
 * (time gaps from the distance-mark history, speeds from the 4 Hz samples) */
static void chase_telemetry(AiCore *k)
{
    static double lastT = -1e9;
    if (k->now - lastT < 5000.0) return;
    lastT = k->now;
    int p = k->player, ord[AI_MAX_CARS], n = 0;
    for (int i = 0; i < k->nCars; i++) if (k->car[i].seen) ord[n++] = i;
    for (int a = 1; a < n; a++) {                 /* sort by distance, leader first */
        int v = ord[a], b = a - 1;
        while (b >= 0 && k->car[ord[b]].D < k->car[v].D) { ord[b + 1] = ord[b]; b--; }
        ord[b + 1] = v;
    }
    int pi = 0; while (pi < n && ord[pi] != p) pi++;
    char buf[512]; int o = 0;
    o += snprintf(buf + o, sizeof buf - o, "chase: P%d eng %.2f pace %.4f boost %+.1f%% |", pi + 1, k->eng, k->pace, ai_boost_pct(k, -1));
    for (int j = pi - 2; j <= pi + 3 && o < (int)sizeof buf - 40; j++) {
        if (j < 0 || j >= n || j == pi) continue;
        int i = ord[j];
        double g = j < pi ? ai_time_gap(k, i, p) : ai_time_gap(k, p, i);
        double dm = fabs(k->car[i].D - k->car[p].D);
        o += snprintf(buf + o, sizeof buf - o, " %s%d c%d %.2fs %.0fm %+.0fkmh%s", j < pi ? "A" : "B", j < pi ? pi - j : j - pi,
                      i, g, dm, k->car[i].closingKmh, k->car[i].pressure ? " P" : "");
    }
    k->log("%s", buf);
}

/* The hunt: while you lead, every AI car behind you in the race (lapped ones too) gets an
 * advantage of HuntPct %, growing by HuntPerSecond % per second of gap beyond HuntFreeGap, up
 * to HuntMax - mostly as physics speed (grip and power alike), a little as corner targets.
 * It fades out as a car comes within HuntFadeStart m of you, gone at HuntFadeEnd m, so the
 * last metres are a fair fight.  Anti-gloat mode: 1000 m or 20 s clear of 2nd -> every car
 * behind you at HuntMax until AntiGloatOffCars of them are within AntiGloatOffMetres of you. */
static double smooth01c(double t) { t = clampd(t, 0.0, 1.0); return t * t * (3.0 - 2.0 * t); }
static void hunt_update(AiCore *k, double dt)
{
    const AiConfig *g = &k->cfg;
    int p = k->player;
    double pD = k->car[p].D, L = k->lapLen > 100.0 ? k->lapLen : 1e9;
    int leading = g->hunt && k->ov.valid && k->ov.position == 1;
    if (g->antiGloat && leading) {
        double gap2 = -k->ov.gapToFirst;                 /* s to 2nd */
        if (!k->antiGloat && (k->ov.distToTarget >= g->antiGloatMetres || gap2 >= g->antiGloatSeconds)) {
            k->antiGloat = 1;
            k->log("anti-gloat: ON - you are %.0f m / %.1f s clear of 2nd; every car behind you at +%.0f%%",
                   k->ov.distToTarget, gap2, g->huntMax);
        }
        if (k->antiGloat) {
            int n = 0;
            for (int i = 0; i < k->nCars; i++) {
                AiCar *c = &k->car[i];
                if (i == p || !c->isAI || !c->seen || c->finished) continue;
                double d = pD - c->D;
                if (d > 0 && d <= g->antiGloatOffMetres) n++;
            }
            if (n >= g->antiGloatOffCars) {
                k->antiGloat = 0;
                k->log("anti-gloat: off - %d cars within %.0f m behind you", n, g->antiGloatOffMetres);
            }
        }
    } else if (k->antiGloat) {
        k->antiGloat = 0;
        k->log("anti-gloat: off (%s)", leading ? "disabled" : "you are not leading");
    }
    for (int i = 0; i < k->nCars; i++) {
        AiCar *c = &k->car[i];
        if (i == p) continue;
        double tgt = 0.0;
        if (leading && c->isAI && c->seen && !c->finished && c->D < pD) {
            double gap = ai_time_gap(k, p, i);
            if (gap < 0) {                               /* beyond the time history: by distance */
                double lapS = k->car[p].nLap ? k->car[p].sumLap / k->car[p].nLap / 1000.0 : 100.0;
                gap = (pD - c->D) / (k->lapLen / (lapS > 30 ? lapS : 30));
            }
            double h = g->huntPct + g->huntPerSecond * (gap > g->huntFreeGap ? gap - g->huntFreeGap : 0.0);
            if (k->antiGloat || h > g->huntMax) h = g->huntMax;
            double dm = fmod(pD - c->D, L), dPhys = dm < L - dm ? dm : L - dm;   /* on the track */
            double fade = g->huntFadeStart > g->huntFadeEnd
                        ? smooth01c((dPhys - g->huntFadeEnd) / (g->huntFadeStart - g->huntFadeEnd))
                        : (dPhys > g->huntFadeEnd ? 1.0 : 0.0);
            tgt = h / 100.0 * fade;
        }
        double up = g->huntRate / 100.0 * dt, down = up * 4.0;   /* fades fast as it reaches you */
        if (k->now - c->ramT < 600.0) { tgt = 0.0; down = 0.40 * dt; }  /* no-ram zone: gone in under 0.5 s */
        c->hunt += clampd(tgt - c->hunt, -down, up);
        if (c->hunt < 1e-4) c->hunt = 0.0;
        int on = c->hunt >= 0.02;
        if (on != c->huntOn) {
            c->huntOn = on;
            if (on) k->log("hunt: car %d %.1f s behind you - advantage rising to +%.0f%%", i, ai_time_gap(k, p, i), tgt * 100.0);
            else k->log("hunt: car %d advantage off (%.0f m from you)", i, fabs(pD - c->D));
        }
    }
}

void ai_tick(AiCore *k, double now)
{
    k->now = now;
    if (now - k->lastTick < 250.0) return;
    double dt = (now - k->lastTick) / 1000.0;
    k->lastTick = now;
    overlay_update(k, dt);
    chr_update(k, dt);
    if (!k->cfg.enabled) return;
    ai_engage_step(k, k->ov.valid ? k->ov.position : 0, dt);

    /* the human is the car the game's AI is not driving */
    if (k->player < 0) {
        int nAI = 0, cand = -1;
        for (int i = 0; i < k->nCars; i++) {
            if (k->car[i].isAI && now - k->car[i].lastAITime < 1000.0) nAI++;
            else if (k->car[i].seen && cand < 0) cand = i;
        }
        if (nAI > 0 && cand >= 0 && now - k->raceStartT > 1000.0) {
            k->player = cand; k->car[cand].isAI = 0;
            k->log("player is car %d, %d AI cars", cand, nAI);
        }
        return;
    }
    AiCar *p = &k->car[k->player];
    if (p->finished) return;
    chase_telemetry(k);
    chase_update(k, dt);
    hunt_update(k, dt);
    dir_tick(k, dt);
    rw_tick(k, dt);
    lk_tick(k, dt);
    double c = 1.0 - exp(-(double)p->nLap / k->cfg.rampLaps);   /* confidence grows with race length */
    double pMax = 1.0 + (k->cfg.paceMax - 1.0) * c;
    double pMin = 1.0 - (1.0 - k->cfg.paceMin) * (c > 0.5 ? c : 0.5);

    /* first clean lap: jump to the player's pace relative to the field average */
    if (!k->calibrated && (p->nClean > 0 || p->nLap >= 2)) {
        double pref = p->nClean > 0 ? p->sumClean / p->nClean : p->bestLap;   /* no clean lap by lap 2: best lap */
        double t[AI_MAX_CARS]; int n = 0, nAI = 0;
        for (int i = 0; i < k->nCars; i++) if (k->car[i].isAI) {
            nAI++;
            double rl = rollingLap(&k->car[i]);
            if (rl > 0) t[n++] = rl;
        }
        if (n > 0 && n * 2 >= nAI) {
            qsort(t, n, sizeof t[0], cmpd);
            double med = n & 1 ? t[n / 2] : 0.5 * (t[n / 2 - 1] + t[n / 2]);
            double ratio = med / pref;
            if (ratio > 1.0) k->pace = clampd(1.0 + (ratio - 1.0) * 0.7, 1.0, pMax);
            k->calibrated = 1;
            k->log("calibrated: field median %.3f s, player %s %.3f s, ratio %.4f -> pace %.4f",
                   med / 1000.0, p->nClean ? "clean avg" : "best lap", pref / 1000.0, ratio, k->pace);
        }
        return;
    }
    if (!k->calibrated) return;

    double maxStep = k->cfg.maxRatePerSec * dt;
    double step = 0.0;
    if (k->cfg.finishTargeting && k->totalLaps > 0) {
        double pp = ai_project_finish(k, k->player);
        double best = -1;
        for (int i = 0; i < k->nCars; i++) if (k->car[i].isAI && !k->car[i].finished) {
            double f = ai_project_finish(k, i);
            if (f > 0 && (best < 0 || f < best)) best = f;
        }
        if (pp > 0 && best > 0) {
            double target = pp + (k->cfg.finishGapMax - k->cfg.finishDeadband) * 1000.0;
            double err = (best - target) / 1000.0;             /* + : AI too slow */
            if (fabs(err) > k->cfg.finishDeadband) {
                double trem = clampd((best - now) / 1000.0, 20.0, 1e9);
                step = 1.5 * c * err / trem;
            }
        }
    } else if (p->nLap > 0) {
        /* endless / time races: match lap pace instead */
        double tgt = (p->nClean ? p->sumClean / p->nClean : p->bestLap);
        double t[AI_MAX_CARS]; int n = 0;
        for (int i = 0; i < k->nCars; i++)
            if (k->car[i].isAI && k->car[i].haveRef)
                t[n++] = k->car[i].refLap * k->car[i].refPace / k->pace;
        if (n) {
            qsort(t, n, sizeof t[0], cmpd);
            double err = (t[0] - tgt) / tgt;
            if (fabs(err) > 0.003) step = 0.5 * c * err;
        }
    }
    step = clampd(step, -maxStep, maxStep);
    if (step < 0 && k->cfg.hunt && k->ov.valid && k->ov.position == 1) step = 0.0;   /* you lead: never slower */
    /* C3: your contacts, offs and pit stops never slow the field */
    if (step < 0 && (k->now - k->contactT < k->cfg.calmSeconds * 1000.0 ||
                     k->now - k->offT < k->cfg.calmSeconds * 1000.0 ||
                     k->playerPit || k->now - k->pitT < k->cfg.calmSeconds * 1000.0)) step = 0.0;
    k->pace = clampd(k->pace * (1.0 + step), pMin, pMax);
    if (fabs(k->pace - k->lastLogPace) > 0.005) {
        k->log("pace %.4f (confidence %.2f, limits %.3f..%.3f)", k->pace, c, pMin, pMax);
        k->lastLogPace = k->pace;
    }
}

static unsigned hash3(unsigned a, unsigned b, unsigned c)
{
    unsigned h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 0x165667B1u) * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}
static double unit(unsigned h) { return (h & 0xFFFFFF) / (double)0x1000000; }

/* The whole speed model for AI car i, as a corner-speed factor (1 = stock GT3 AI).
 * cornerIdx < 0: no pressure overcooking (HUD / log readout). */
static double model_scale(AiCore *k, int i, int cornerIdx)
{
    AiCar *c = &k->car[i];
    int sh = 0;
    double ev = dir_corner_mult(k, i, &sh);       /* attack / battle / steward events */
    /* the field-wide pace fades out as the lap lock takes over (it governs the cars ahead) */
    double fp = 1.0 + (clampd(k->pace, k->cfg.cornerMin, k->cfg.cornerMax) - 1.0) * (1.0 - k->lockW);
    double s = sh ? dir_shadow_scale(k, i) : fp;
    s *= c->trim;
    if (c->pLevel > 0.0 && cornerIdx >= 0) {
        /* overcook some corners: same corners every replay (hash of car, corner, lap) */
        double u = unit(hash3((unsigned)i, (unsigned)cornerIdx, (unsigned)c->countedLaps));
        double over = u < k->cfg.pressureMistakeChance * chr_mistake_mult(k, i)
                      ? k->cfg.pressureCornerOver * chr_overspeed_mult(k, i) : 0.01;
        s *= 1.0 + over * c->pLevel;
    }
    if (c->slipUntil > k->now) s *= 1.0 + k->cfg.slipBoost;
    s *= chr_corner_mult(k, i);
    s *= 1.0 + c->chase;
    if (s > 1.0) s = 1.0 + (s - 1.0) * lead_mul(k);     /* breather after you take 1st */
    s = 1.0 + (s - 1.0) * k->eng + k->behindPct / 100.0;
    s *= ev;                                         /* stewards, attacks, AI battles: any position */
    s *= dir_form_mult(k, i);                        /* AI-vs-AI form: always on */
    /* worn tyres: the game already cuts their grip; the AI's corner targets follow it */
    if (c->grip > 0.05 && c->grip < 1.0) s *= pow(c->grip, k->cfg.tyreGripExp);
    s *= rw_corner_mult(k, i);                       /* reward feed + difficulty: any position */
    if (k->now - c->ramT < 600.0) s *= 1.0 - k->cfg.ramCut / 100.0;   /* no-ram zone: lift */
    s *= ty_pace_mult(k, i);                         /* push / save stint */
    s *= 1.0 + c->hunt * k->cfg.huntCornerShare;     /* the hunt: not faded by the breather or engagement */
    /* lap lock: a car ahead of you runs your consistent lap, never faster than your fastest */
    if (lk_ahead(k, i)) {
        double err = chr_error_mult(k, i);
        if (c->pLevel > 0.0 && cornerIdx >= 0) {     /* pressure overcooking stays a mistake */
            double u = unit(hash3((unsigned)i, (unsigned)cornerIdx, (unsigned)c->countedLaps));
            if (u < k->cfg.pressureMistakeChance * chr_mistake_mult(k, i))
                err *= 1.0 + k->cfg.pressureCornerOver * chr_overspeed_mult(k, i) * c->pLevel;
        }
        if (ev < 1.0) err *= ev;                     /* steward penalties still bite */
        s = lk_scale(k, i, s, err);
    }
    return s;
}

/* tyre wear multiplier for car i (car_tyre_wear hook): course-height compensation for every
 * car, plus the ledger for AI cars - each % of boost above the stock AI costs TyreCost more */
double dir_wear_mult(AiCore *k, int i)
{
    double m = k->cfg.wearComp >= 0 ? k->cfg.wearComp
             : (k->cfg.courseScaleY > 100 ? 100.0 / k->cfg.courseScaleY : 1.0);
    if (k->cfg.enabled && i >= 0 && i < k->nCars && k->car[i].isAI && i != k->player) {
        double b = (model_scale(k, i, -1) / dir_form_mult(k, i) / ty_pace_mult(k, i) - 1.0) * 100.0;   /* form, stint mode: priced apart */
        if (b > 0) m *= 1.0 + k->cfg.tyreCost * b;
        m *= ty_wear_mult(k, i);                    /* wear like yours; push / save stints */
    }
    return m;
}

double ai_corner_scale(AiCore *k, int i, int cornerIdx)
{
    if (!k->cfg.enabled || i < 0 || i >= k->nCars) return 1.0;
    return model_scale(k, i, cornerIdx);
}

double ai_throttle_cap(AiCore *k, int i)
{
    if (!k->cfg.enabled) return 1.0;
    double fpace = 1.0 + (k->pace - 1.0) * (1.0 - k->lockW);
    double cap = fpace >= 1.0 ? 1.0 : clampd(1.0 - (1.0 - fpace) * k->cfg.throttleCutGain, 0.75, 1.0);
    double cc = chr_throttle_cap(k, i);
    if (cc < cap) cap = cc;
    if (i >= 0 && i < k->nCars && k->car[i].chase > 0.005) cap = 1.0;   /* chasers never held back */
    if (i == k->shadowCar) cap = 1.0;                                  /* the shadow is pure pace */
    cap = 1.0 - (1.0 - cap) * k->eng;
    /* position offset below zero: slower out of corners and on the straights too */
    if (k->behindPct < 0) cap *= clampd(1.0 + k->behindPct / 100.0 * k->cfg.throttleCutGain, 0.75, 1.0);
    if (i >= 0 && i < k->nCars) cap *= dir_throttle(k, i);           /* steward penalty */
    if (i >= 0 && i < k->nCars) cap *= rw_throttle_mult(k, i);       /* reward feed + difficulty */
    if (i >= 0 && i < k->nCars) cap = lk_throttle(k, i, cap);        /* lap lock + ceiling */
    if (i >= 0 && i < k->nCars && k->car[i].hunt > 0.005) cap = 1.0; /* hunting: full throttle */
    if (i >= 0 && i < k->nCars && k->now - k->car[i].ramT < 600.0) cap *= 0.85;   /* no-ram zone: lift, always */
    return cap;
}

double ai_time_scale(AiCore *k, int i)
{
    if (!k->cfg.enabled) return 1.0;
    double ts = 0.0;
    if (k->cfg.timeScaleMax > 1.0 && k->pace > k->cfg.cornerMax)
        ts = clampd(k->pace / k->cfg.cornerMax, 1.0, k->cfg.timeScaleMax) - 1.0;
    if (i >= 0 && i < k->nCars) ts += k->car[i].chase * k->cfg.chaseTimeScale;
    if (ts > 0) ts *= lead_mul(k);
    double h = (i >= 0 && i < k->nCars) ? k->car[i].hunt * k->cfg.huntPhysShare : 0.0;
    double r = (1.0 + ts * k->eng) * (1.0 + h);
    if (i >= 0 && i < k->nCars && k->now - k->car[i].ramT < 600.0 && r > 1.0) r = 1.0;   /* no-ram zone: no physics boost */
    return r;
}

double ai_block_offset(AiCore *k, int i, double vx, double vy, double px, double py,
                       double ax, double ay, int aiBusy)
{
    if (i < 0 || i >= k->nCars) return 0.0;
    AiCar *c = &k->car[i];
    const AiConfig *g = &k->cfg;
    double now = k->now;
    double dts = clampd((now - c->blockT) / 1000.0, 0.0, 0.1);
    double press = c->pLevel;
    double step = dts * g->blockSlew * (1.0 + press);       /* faster moves under pressure */
    c->blockT = now;
    double vl = sqrt(vx * vx + vy * vy);

    /* heading from position deltas, and the turn the look-ahead point describes */
    if (!c->hValid) { c->lpx = ax; c->lpy = ay; c->hValid = 1; }
    else {
        double dx = ax - c->lpx, dy = ay - c->lpy, dl = sqrt(dx * dx + dy * dy);
        if (dl > 0.5 && dl < 50.0) {
            c->hx += (dx / dl - c->hx) * 0.5; c->hy += (dy / dl - c->hy) * 0.5;
            c->lpx = ax; c->lpy = ay;
        } else if (dl >= 50.0) { c->lpx = ax; c->lpy = ay; }
    }
    double hl = sqrt(c->hx * c->hx + c->hy * c->hy);
    double ang = 0.0;                                        /* + = turning left */
    if (hl > 0.5 && vl > 1e-3) ang = atan2(c->hx * vy - c->hy * vx, c->hx * vx + c->hy * vy);
    c->angS += (ang - c->angS) * clampd(dts / 0.2, 0.0, 1.0);
    double aa = fabs(c->angS);
    if (!c->turning && aa > 0.06) { c->turning = 1; c->angPeak = aa; c->episode++; }
    else if (c->turning) {
        if (aa > c->angPeak) c->angPeak = aa;
        if (aa < 0.03) c->turning = 0;
    }
    int turnSide = c->angS > 0.03 ? 1 : c->angS < -0.03 ? -1 : 0;   /* inside of this/next turn */

    double want = 0.0, wide = 0.0, diveWide = 0.0;
    if (g->enabled && k->player >= 0 && vl > 1e-3 && !aiBusy && now >= c->offCooldownT && c->gapValid) {
        double gap = c->gapPrev;                         /* >0: player behind */
        double lat = (vx * py - vy * px) / vl;           /* player's side, + = left normal */
        double playerLine = c->blockOff + lat;           /* player's offset from the AI's line */
        c->latToPlayer = lat; c->latT = now;
        double lim = g->carWidth * (1.0 + 0.5 * press);
        double commit = chr_block_commit(k, i, (g->blockCommit + (g->pressureBlockCommit - g->blockCommit) * press) * 1000.0);
        double closeLim = chr_block_closing(k, i, g->blockClosingKmh + (g->pressureBlockKmh - g->blockClosingKmh) * press);
        int slip = c->slipUntil > now && gap < 0 && gap > -60.0;
        if (fabs(gap) >= g->carLength) c->alongside = 0;

        if (fabs(gap) < g->carLength) {
            if (!c->alongside) { c->alongside = 1; c->alongBase = c->blockOff; }
            want = c->alongBase;                         /* alongside: hold, never squeeze */
            /* clean racing: you're on the inside of the turn -> leave you room */
            double room = chr_room_when_alongside(k, i);
            if (room > 0 && turnSide && (lat > 0 ? 1 : -1) == turnSide)
                want = clampd(c->alongBase - turnSide * room, -lim, lim);
        } else if (chr_pouncing(k, i) && gap < 0 && gap > -30.0 && !slip) {
            /* pounce on your mistake: take a line around you */
            want = clampd(playerLine + (playerLine >= 0 ? -1.0 : 1.0) * g->carWidth * 1.3, -lim, lim);
        } else if ((slip || c->diveMove) && dive_line(k, i, playerLine, turnSide, gap, -c->closingKmh, &want, &lim, &diveWide)) {
            /* the dive owns the line (dive.c) */
        } else if (slip) {
            /* slipstream attack: tuck in behind you, pull out to the inside when close */
            double aiClosing = -c->closingKmh;           /* + = AI catching you */
            if (-gap < 12.0 && aiClosing > 3.0) {
                int side = turnSide ? turnSide : (playerLine >= 0 ? -1 : 1);
                want = clampd(playerLine + side * g->carWidth * 1.1, -lim, lim);
            } else want = clampd(playerLine, -lim, lim);
        } else if (g->blocking && gap > 0 && gap < g->blockRange && c->closingKmh < closeLim) {
            if (press > 0.3 && turnSide && chr_covers_inside(k, i))
                want = turnSide * g->carWidth;           /* aggressive: cover the inside line */
            else
                want = clampd(playerLine, -g->carWidth, g->carWidth);
            int side = want > 0.2 ? 1 : want < -0.2 ? -1 : 0;
            if (side && side != c->blockSide) {
                if (c->blockSide && now - c->blockSideT < commit)
                    want = c->blockOff;                  /* no weaving */
                else { c->blockSide = side; c->blockSideT = now; }
            }
        }
        /* running wide on the exit of an overcooked corner: one wheel width outward */
        if (press > 0.0 && c->turning && c->angPeak > 0.08 && aa < 0.8 * c->angPeak &&
            unit(hash3((unsigned)i, c->episode, 77u)) < g->pressureMistakeChance * chr_mistake_mult(k, i))
            wide = -(c->angS > 0 ? 1.0 : -1.0) * g->pressureWide * press;
        /* race master "wide moment": twice the wheel width, no pressure needed */
        if (chr_force_wide(k, i) && c->turning && c->angPeak > 0.08 && aa < 0.8 * c->angPeak)
            wide = -(c->angS > 0 ? 1.0 : -1.0) * g->pressureWide * 2.0;
        if (diveWide != 0.0) { c->diveWideUntil = now + 2500.0; c->diveWide = diveWide; }
        if (c->diveWideUntil > now && fabs(c->diveWide) > fabs(wide)) wide = c->diveWide;
    }
    want *= k->eng; wide *= k->eng;                   /* stock line while disengaged */
    if (want == 0.0 && fabs(c->blockOff) < 0.05) c->blockSide = 0;
    if (c->diveMove) step *= 2.0;                    /* a lunge moves across quicker than a block */
    c->blockOff += clampd(want - c->blockOff, -step, step);
    c->wideOff += clampd(wide - c->wideOff, -dts * 0.6, dts * 0.6);
    return c->blockOff + c->wideOff;
}
