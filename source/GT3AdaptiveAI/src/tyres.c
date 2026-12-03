/* GT3 Adaptive AI - tyres: wear like yours, a pit stop by each driver's own plan, push and
 * save stints, and pace / mistakes that follow the wear.
 *
 * WHAT THE GAME DOES: every car's wheels wear by their slip x load x the tyre's wear rate x
 *   the enhanced settings' TireWearPlayer / TireWearEnemies % (car_tyre_wear).  The wear runs
 *   through the race's wear curve (x0 new, x1 "good", x2 terminal, x3 max) to a grip factor;
 *   the gauge colour is the wheel's level: green -> yellow (x1) -> orange (x2) -> red (x3).
 *   A computer car is called in (car_tyre_check) the moment any wheel's grip drops below
 *   the race's single pitGrip - the same point for every car, whatever is left of the race.
 *   The AI slides far less than a human, so at the same % its tyres last much longer.
 *
 * WEAR MATCH: each AI car's wear per lap is servoed to yours (the game's own wear before
 *   this mod's multipliers, measured lap by lap, the pit laps left out), times its driver's
 *   factor (WearMatchSpread: 0.85 .. 1.15) and its stint mode.  So the field wears like you
 *   do, and TireWearEnemies no longer decides it (TireWearPlayer still sets yours).
 *
 * THE PIT CALL: replaced for computer cars (the game's call is kept for damage / service).
 *   Each driver pits when its most worn wheel reaches its own gauge level, PitLevelMin ..
 *   PitLevelMax (64 = the gauge turning orange): bold drivers late, careful ones early.
 *   Near the end a car that can reach the flag below StretchLevel stays out; nobody stops on
 *   the last lap unless a tyre is gone.
 *
 * PUSH / SAVE: at each lap's end every car compares three plans for the rest of the race
 *   from its own wear rate and the laps left: SAVE (slower PushPace %, wear x SaveWear),
 *   NORMAL and PUSH (faster, wear x PushWear): stops needed x PitLoss s against pace x laps
 *   left; aggressive drivers lean to push, composed ones to save; a switch needs a 3 s gain.
 *
 * PACE AND MISTAKES: corner speed x grip^TyreGripExp (core.c); the lap lock's lap-time
 *   target grows by WornPace x the grip lost, so a locked car ahead slows as it wears;
 *   mistakes x (1 + WornMistakes x wear past orange). */
#include "core.h"
#include <math.h>
#include <stdio.h>

static double clampd(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
static unsigned hash3(unsigned a, unsigned b, unsigned c)
{
    unsigned h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 0x165667B1u) * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}
static double unit(unsigned h) { return (h & 0xFFFFFF) / (double)0x1000000; }

/* gauge level (0 .. 127) -> wear as a fraction of the max (x3) */
double ty_level_frac(AiCore *k, double L)
{
    if (!k->twValid) return L / 127.0;
    double x1 = k->twX1, x2 = k->twX2, x3 = k->twX3, w;
    if (L < 32) w = x1 * L / 32.0;
    else if (L < 64) w = x1 + (L - 32) / 32.0 * (x2 - x1);
    else w = x2 + (L - 64) / 64.0 * (x3 - x2);
    return w / x3;
}
/* wear fraction -> gauge level */
double ty_frac_level(AiCore *k, double f)
{
    if (!k->twValid) return f * 127.0;
    double w = f * k->twX3, x1 = k->twX1, x2 = k->twX2, x3 = k->twX3;
    if (w < 0) return 0;
    if (w < x1) return 32.0 * w / x1;
    if (w < x2) return 32.0 + 32.0 * (w - x1) / (x2 - x1);
    return clampd(64.0 + 64.0 * (w - x2) / (x3 - x2), 64.0, 127.0);
}

static int ty_on(AiCore *k) { return k->cfg.enabled && k->twValid; }

/* the driver's tyre character, once per race */
static void ty_identity(AiCore *k, int i)
{
    AiCar *c = &k->car[i];
    if (c->tyMatch <= 0) c->tyMatch = 1.0;
    if (c->tyThrLevel > 0) return;
    AiChar *h = &k->ch[i];
    const AiConfig *g = &k->cfg;
    if (!h->hasId) {                              /* no personality yet: the middle, not kept */
        c->tyFactor = 1.0;
        return;
    }
    double u = unit(hash3((unsigned)i, k->ch[i].hasId ? 0xA11u : 0x5u, (unsigned)(h->A * 1000)));
    double late = clampd(0.45 * h->B + 0.30 * (1.0 - h->C) + 0.25 * u, 0.0, 1.0);   /* bold, nervous: later */
    c->tyThrLevel = g->pitLevelMin + (g->pitLevelMax - g->pitLevelMin) * late;
    c->tyStretch = g->stretchLevel + 12.0 * (late - 0.5);
    double v = unit(hash3((unsigned)i, 0x7E3u, (unsigned)(h->C * 1000)));
    c->tyFactor = 1.0 + g->wearMatchSpread * (2.0 * v - 1.0);        /* some drivers are harder on tyres */
}
static double thr_level(AiCore *k, AiCar *c) { return c->tyThrLevel > 0 ? c->tyThrLevel : 0.5 * (k->cfg.pitLevelMin + k->cfg.pitLevelMax); }
static double str_level(AiCore *k, AiCar *c) { return c->tyThrLevel > 0 ? c->tyStretch : k->cfg.stretchLevel; }

/* wear multiplier for car i on top of the course compensation and the boost ledger */
double ty_wear_mult(AiCore *k, int i)
{
    if (!ty_on(k) || i < 0 || i >= k->nCars || i == k->player || !k->car[i].isAI) return 1.0;
    AiCar *c = &k->car[i];
    double m = (k->cfg.wearMatch && c->tyMatch > 0) ? c->tyMatch : 1.0;
    if (k->cfg.tyreStrategy) m *= c->tyMode > 0 ? k->cfg.pushWear : c->tyMode < 0 ? k->cfg.saveWear : 1.0;
    return m;
}

/* corner-speed multiplier of the stint mode */
double ty_pace_mult(AiCore *k, int i)
{
    if (!ty_on(k) || !k->cfg.tyreStrategy || i < 0 || i >= k->nCars || i == k->player) return 1.0;
    int m = k->car[i].tyMode;
    return m > 0 ? 1.0 + k->cfg.pushPace / 100.0 : m < 0 ? 1.0 - k->cfg.savePace / 100.0 : 1.0;
}

/* lap-time factor (+ = slower) of worn tyres and the stint mode: for the lap lock's target */
double ty_lap_factor(AiCore *k, int i)
{
    if (!ty_on(k) || i < 0 || i >= k->nCars) return 0.0;
    AiCar *c = &k->car[i];
    double f = 0.0;
    if (c->grip > 0.05 && c->grip < 1.0) f += k->cfg.wornPace * (1.0 / c->grip - 1.0);
    if (k->cfg.tyreStrategy) f -= (ty_pace_mult(k, i) - 1.0) * 0.8;
    return f;
}

/* mistakes: worn tyres past orange */
double ty_mistake_mult(AiCore *k, int i)
{
    if (!ty_on(k) || i < 0 || i >= k->nCars) return 1.0;
    double o = ty_level_frac(k, 64), r = ty_level_frac(k, 110);
    double over = clampd((k->car[i].wearMaxW - o) / (r - o > 1e-3 ? r - o : 1e-3), 0.0, 1.5);
    return 1.0 + k->cfg.wornMistakes * over;
}

static double laps_left(AiCore *k, int i)
{
    if (k->totalLaps <= 0) return -1.0;
    AiCar *c = &k->car[i];
    double into = k->lapLen > 1 ? fmod(c->D - c->crossD, k->lapLen) / k->lapLen : 0.0;
    if (into < 0) into = 0;
    return clampd(k->totalLaps - c->countedLaps - into, 0.0, 1000.0);
}

/* stops needed for the rest of the race at wear rate r per lap */
static int stops_needed(AiCore *k, int i, double r)
{
    AiCar *c = &k->car[i];
    double R = laps_left(k, i);
    if (R <= 0 || r <= 1e-5) return 0;
    double thr = ty_level_frac(k, thr_level(k, c)), fin = ty_level_frac(k, str_level(k, c));
    double fresh = k->twX0 / k->twX3;                          /* a new set (x0 <= 0) */
    if (c->wearMaxW + r * R <= fin) return 0;                  /* reaches the flag on these */
    double first = thr - c->wearMaxW; if (first < 0) first = 0;
    double rest = R * r - first - (fin - thr);                 /* the last stint may stretch */
    double usable = thr - fresh;
    if (usable < 1e-3) usable = 1e-3;
    int n = (int)ceil(rest / usable - 1e-9);
    return n < 1 ? 1 : n;
}

/* at the end of each of car i's laps */
void ty_lap(AiCore *k, int i, int pitLap)
{
    if (!ty_on(k) || i < 0 || i >= k->nCars) return;
    AiCar *c = &k->car[i];
    if (c->tyPitWant) { pitLap = 1; c->tyPitWant = 0; }         /* it stopped on this lap */
    const AiConfig *g = &k->cfg;
    ty_identity(k, i);
    /* wear per lap of the most worn wheel, and the game's own (avg wheel) */
    double dMax = c->wearMaxW - c->tyMaxLap0;
    c->tyMaxLap0 = c->wearMaxW;
    double raw = c->tyRawAcc; c->tyRawAcc = 0.0;
    if (!pitLap && dMax > 0 && dMax < 0.5) c->tyRate = c->tyRate > 0 ? c->tyRate + 0.35 * (dMax - c->tyRate) : dMax;
    if (!pitLap && raw > 0 && raw < 0.5) c->tyRaw = c->tyRaw > 0 ? c->tyRaw + 0.35 * (raw - c->tyRaw) : raw;
    int p = k->player;
    if (i == p) {
        /* your pit stops set the stop's cost */
        if (pitLap) { k->pitLapSum += c->lastLap; k->pitLapN++; }
        else if (k->pitLapN && c->nClean > 0) {
            double ref = c->sumClean / c->nClean;
            double loss = (k->pitLapSum - k->pitLapN * ref) / 1000.0;
            if (loss > 5 && loss < 90) {
                k->pitLossM = k->pitLossM > 0 ? 0.5 * (k->pitLossM + loss) : loss;
                k->log("tyres: your stop cost %.1f s - the AI plans with that now", k->pitLossM);
            }
            k->pitLapSum = 0; k->pitLapN = 0;
        }
        return;
    }
    if (!c->isAI) return;
    /* wear match: this car's own wear per lap -> yours x its factor */
    if (g->wearMatch && p >= 0 && k->car[p].tyRaw > 0 && c->tyRaw > 0) {
        double want = k->car[p].tyRaw * c->tyFactor / c->tyRaw;
        /* the raw rate is the game's own (before this scale), so the factor can jump: Cobras wear 5x */
        c->tyMatch = clampd(c->tyMatch + 0.8 * (clampd(want, 0.05, 6.0) - c->tyMatch), 0.05, 6.0);
    }
    /* push / save: the cheapest plan for the rest of the race */
    if (g->tyreStrategy && c->tyRate > 0 && k->totalLaps > 0) {
        double R = laps_left(k, i), lapS = (c->nLap ? c->sumLap / c->nLap : 100000.0) / 1000.0;
        double loss = k->pitLossM > 0 ? k->pitLossM : g->pitLoss;
        double base = c->tyRate / (c->tyMode > 0 ? g->pushWear : c->tyMode < 0 ? g->saveWear : 1.0);
        double cost[3]; int st[3];
        double mult[3] = { g->saveWear, 1.0, g->pushWear }, pace[3] = { g->savePace, 0.0, -g->pushPace };
        for (int m = 0; m < 3; m++) {
            st[m] = stops_needed(k, i, base * mult[m]);
            cost[m] = st[m] * loss + R * lapS * pace[m] / 100.0 * 0.8;
        }
        cost[2] -= 8.0 * (k->ch[i].A - 0.5);         /* aggressive drivers like to push */
        cost[0] -= 8.0 * (k->ch[i].C - 0.5);         /* composed ones to save */
        int best = 1;
        for (int m = 0; m < 3; m++) if (cost[m] < cost[best] - 1e-9) best = m;
        int cur = c->tyMode + 1;
        if (best != cur && cost[best] < cost[cur] - 3.0) {
            static const char *MN[3] = { "SAVE", "normal", "PUSH" };
            k->log("tyres: car %d -> %s for the rest (%.0f laps left: %d / %d / %d stops for save / normal / push, "
                   "%.1f%%/lap, pit at level %.0f)", i, MN[best], R, st[0], st[1], st[2], base * 100.0, c->tyThrLevel);
            c->tyMode = best - 1;
        }
        c->tyPlan = st[c->tyMode + 1];
    }
}

/* the pit call for computer car i: 1 come in now, 0 stay out, -1 the game decides */
int ty_pit_now(AiCore *k, int i)
{
    if (!ty_on(k) || !k->cfg.tyreStrategy || i < 0 || i >= k->nCars || i == k->player || !k->car[i].isAI) return -1;
    AiCar *c = &k->car[i];
    ty_identity(k, i);
    if (c->inPit) return 0;
    double f = c->wearMaxW, R = laps_left(k, i);
    double gone = ty_level_frac(k, 118);
    if (f >= gone && (R < 0 || R > 0.3)) return 1;               /* a tyre is finished */
    if (R >= 0 && R <= 1.0) return 0;                            /* never on the last lap */
    /* the last 6 laps: a stop costs more than old tyres do - only if they would not make the flag */
    if (R > 0 && R <= 6.0 && c->tyRate > 0) return f + c->tyRate * R > gone ? 1 : 0;
    if (R > 0 && c->tyRate > 0 && f + c->tyRate * R <= ty_level_frac(k, str_level(k, c))) return 0;   /* reaches the flag */
    return f >= ty_level_frac(k, thr_level(k, c)) ? 1 : 0;
}

/* pit lane in / out, from the hooks */
void ty_pit_state(AiCore *k, int i, int inPit)
{
    if (i < 0 || i >= k->nCars) return;
    AiCar *c = &k->car[i];
    if (inPit == c->inPit) return;
    c->inPit = inPit;
    if (inPit) {
        c->tyPitWear = c->wearMaxW; c->tyPitLap = c->countedLaps + 1; c->tyPitWant = 1;
    } else if (c->wearMaxW < c->tyPitWear - 0.05) {             /* new tyres fitted */
        c->tyStops++;
        c->tyMaxLap0 = c->wearMaxW;
        if (i != k->player && ty_on(k))
            k->log("tyres: car %d stop %d on lap %d at %.0f%% worn (gauge %.0f, its pit level %.0f), plan %d more, %s",
                   i, c->tyStops, c->tyPitLap, c->tyPitWear * 100.0, ty_frac_level(k, c->tyPitWear), c->tyThrLevel,
                   c->tyPlan > 0 ? c->tyPlan - 1 : 0, c->tyMode > 0 ? "PUSH" : c->tyMode < 0 ? "SAVE" : "normal");
        else if (i == k->player && ty_on(k))
            k->log("tyres: your stop %d on lap %d at %.0f%% worn (gauge %.0f)", c->tyStops, c->tyPitLap,
                   c->tyPitWear * 100.0, ty_frac_level(k, c->tyPitWear));
    }
}

/* every 5 laps: the field's tyres */
void ty_report(AiCore *k)
{
    if (!ty_on(k) || k->player < 0) return;
    char buf[900]; int o = 0;
    AiCar *p = &k->car[k->player];
    for (int i = 0; i < k->nCars && o < (int)sizeof buf - 60; i++) {
        AiCar *c = &k->car[i];
        if (i == k->player || !c->isAI || !c->seen) continue;
        o += snprintf(buf + o, sizeof buf - o, " c%d %.0f%%/%.0f %.1f%%/l x%.2f %s%d", i, c->wearMaxW * 100.0, c->tyThrLevel,
                      c->tyRate * 100.0, c->tyMatch, c->tyMode > 0 ? "P" : c->tyMode < 0 ? "S" : "N", c->tyStops);
    }
    k->log("tyres: you %.0f%% (gauge %.0f) %.1f%%/lap, game wear %.2f%%/lap | worn%%/pit level, %%/lap, wear match, mode+stops:%s",
           p->wearMaxW * 100.0, ty_frac_level(k, p->wearMaxW), p->tyRate * 100.0, p->tyRaw * 100.0, buf);
}
