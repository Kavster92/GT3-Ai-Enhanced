/* GT3 Adaptive AI - character layer, built on top of the adaptive controller (core.c).
 * Behaviours from the racing-AI research:
 *   B1 personalities   - per-car traits that scale the existing behaviours
 *   B2 nemesis         - grudge from repeated contact with you
 *   B3 opportunism     - cars behind pounce on your mistakes
 *   B4 race master     - rare unforced errors across the field
 *   B5 stint profiles  - fast starters, steady drivers, strong finishers
 *   B6 clean racing    - leave room when you're alongside on the inside
 *   B7 rival           - the car you race longest gets a strong finish
 * Everything is seeded from car identity, lap and distance: replays behave the same. */
#include "core.h"
#include <math.h>
#include <string.h>

static double clampd(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
static unsigned hash3(unsigned a, unsigned b, unsigned c)
{
    unsigned h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 0x165667B1u) * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}
static double unit(unsigned h) { return (h & 0xFFFFFF) / (double)0x1000000; }

enum { AR_RACER, AR_WALL, AR_HOTHEAD, AR_GENTLEMAN, AR_CLOSER, AR_STARTER, AR_COUNT };
static const char *ARCH[AR_COUNT] = { "RACER", "THE WALL", "HOTHEAD", "GENTLEMAN", "CLOSER", "FAST STARTER" };

static AiChar *ch(AiCore *k, int i)
{
    AiChar *h = &k->ch[i];
    if (!h->hasId) chr_identity(k, i, hash3((unsigned)i, 0x5EEDu, 1u));
    return h;
}

void chr_identity(AiCore *k, int i, unsigned seed)
{
    if (i < 0 || i >= AI_MAX_CARS) return;
    AiChar *h = &k->ch[i];
    h->hasId = 1;
    h->seed = hash3(seed, (unsigned)i, 0xC4A2u);   /* car model + grid slot */
    h->A = unit(hash3(h->seed, 1, 0));
    h->B = unit(hash3(h->seed, 2, 0));
    h->C = unit(hash3(h->seed, 3, 0));
    h->R = unit(hash3(h->seed, 4, 0));
    h->S = unit(hash3(h->seed, 5, 0));
    h->archetype = AR_RACER;
    if (h->A > 0.65 && h->R > 0.6)      h->archetype = AR_WALL;
    else if (h->B > 0.65 && h->C < 0.4) h->archetype = AR_HOTHEAD;
    else if (h->A < 0.35 && h->C > 0.6) h->archetype = AR_GENTLEMAN;
    else if (h->S > 0.75)               h->archetype = AR_CLOSER;
    else if (h->S < 0.25)               h->archetype = AR_STARTER;
    h->lastErrLap = -10;
}

const char *chr_archetype(AiCore *k, int i)
{
    if (i < 0 || i >= AI_MAX_CARS) return "";
    return ARCH[ch(k, i)->archetype];
}

static int on(const AiCore *k) { return k->cfg.enabled; }

/* ---------------- per-car multipliers used by the controller ---------------- */

static double raceFraction(AiCore *k, int i)
{
    AiCar *c = &k->car[i];
    if (k->totalLaps <= 0) return -1.0;
    return clampd((c->D - c->startD) / (k->totalLaps * k->lapLen), 0.0, 1.0);
}

double chr_corner_mult(AiCore *k, int i)
{
    if (!on(k) || i < 0 || i >= k->nCars) return 1.0;
    AiChar *h = ch(k, i);
    double m = 1.0;
    if (k->cfg.personalities) m *= 1.0 + 0.015 * (2.0 * h->B - 1.0);           /* bravery: +-1.5% */
    double f = raceFraction(k, i);
    if (f >= 0) {
        if (k->cfg.stints) {
            if (h->S < 0.3)      m *= 1.0 + 0.015 * (1.0 - 2.0 * f);            /* fast starter, fades */
            else if (h->S > 0.7) m *= f < 0.8 ? 0.995 : 1.02;                    /* strong finisher */
        }
        if (k->cfg.rivalOn && i == k->rivalCar && f >= 0.8 && h->S <= 0.7) m *= 1.02;
    }
    if (h->nemesis) m *= 1.0 + k->cfg.nemesisBoost;
    if (h->pounceUntil > k->now) m *= 1.0 + k->cfg.pounceBoost;
    if (h->errType == 1 && h->errUntil > k->now) m *= 1.06;                      /* lock-up */
    return m;
}

double chr_error_mult(AiCore *k, int i)
{
    if (!on(k) || i < 0 || i >= k->nCars) return 1.0;
    AiChar *h = ch(k, i);
    double m = 1.0;
    if (h->errType == 1 && h->errUntil > k->now) m *= 1.06;
    if (h->errType == 4 && h->errHardUntil > k->now) m *= 1.12;
    return m;
}

double chr_throttle_cap(AiCore *k, int i)
{
    if (!on(k) || i < 0 || i >= k->nCars) return 1.0;
    AiChar *h = ch(k, i);
    if (h->errType == 2 && h->errUntil > k->now) return 0.6;                    /* bogged exit */
    return 1.0;
}

double chr_block_closing(AiCore *k, int i, double kmh)
{
    AiChar *h = ch(k, i);
    if (h->nemesis) return 1e9;
    return k->cfg.personalities ? kmh * (0.6 + 0.8 * h->A) : kmh;
}

double chr_block_commit(AiCore *k, int i, double ms)
{
    return k->cfg.personalities ? ms * (1.5 - ch(k, i)->A) : ms;
}

double chr_mistake_mult(AiCore *k, int i)
{
    double m = k->cfg.personalities ? 0.4 + 1.2 * (1.0 - ch(k, i)->C) : 1.0;   /* calm 0.4x .. nervous 1.6x */
    return m * ty_mistake_mult(k, i) * (k->cfg.mistakeScale > 0 ? k->cfg.mistakeScale : 1.0);   /* worn tyres; global scale */
}

double chr_overspeed_mult(AiCore *k, int i)
{
    return k->cfg.personalities ? 0.5 + ch(k, i)->B : 1.0;
}

int chr_covers_inside(AiCore *k, int i)
{
    AiChar *h = ch(k, i);
    return h->nemesis || !k->cfg.personalities || h->R > 0.4;
}

int chr_slip_attacks(AiCore *k, int i)
{
    AiChar *h = ch(k, i);
    return h->nemesis || !k->cfg.personalities || h->A > 0.3;
}

int chr_always_pressure(AiCore *k, int i) { return ch(k, i)->nemesis; }

int chr_force_wide(AiCore *k, int i)
{
    AiChar *h = ch(k, i);
    return (h->errType == 3 || h->errType == 4) && h->wideUntil > k->now;
}

double chr_room_when_alongside(AiCore *k, int i)
{
    if (!k->cfg.cleanRacing) return 0.0;
    AiChar *h = ch(k, i);
    double a = k->cfg.personalities ? h->A : 0.5;
    return k->cfg.carWidth * 0.5 * (1.0 - a);                                  /* the wall leaves little */
}

int chr_pouncing(AiCore *k, int i) { return ch(k, i)->pounceUntil > k->now; }

/* ---------------- events ---------------- */

static int nearestAI(AiCore *k, double maxGap)
{
    int p = k->player, best = -1; double bd = maxGap;
    for (int i = 0; i < k->nCars; i++) {
        AiCar *c = &k->car[i];
        if (i == p || !c->isAI || !c->seen) continue;
        double d = fabs(c->D - k->car[p].D);
        if (d < bd && (k->now - c->latT > 500.0 || fabs(c->latToPlayer) < 3.0)) { bd = d; best = i; }
    }
    return best;
}

static void pounce(AiCore *k, const char *why)
{
    if (!k->cfg.opportunism || k->now - k->lastEventT < 8000.0) return;
    k->lastEventT = k->now;
    int n = 0, p = k->player;
    /* only the nearest few cars behind you, within 150 m */
    for (int pick = 0; pick < k->cfg.pounceMaxCars; pick++) {
        int bi = -1; double bg = -150.0;
        for (int i = 0; i < k->nCars; i++) {
            AiCar *c = &k->car[i];
            if (i == p || !c->isAI || !c->seen) continue;
            AiChar *h = ch(k, i);
            double gap = c->D - k->car[p].D;                     /* < 0: behind you */
            if (gap < 0 && gap > bg && h->pounceUntil <= k->now && (!k->cfg.personalities || h->A > 0.2)) {
                bg = gap; bi = i;
            }
        }
        if (bi < 0) break;
        k->ch[bi].pounceUntil = k->now + k->cfg.pounceSeconds * 1000.0; n++;
    }
    if (n) k->log("player %s: %d car%s pounce", why, n, n > 1 ? "s" : "");
}

void chr_player_impact(AiCore *k, double level)
{
    if (!on(k) || k->player < 0) return;
    /* GT3's crash level reads 0.5-1.0 on ordinary contact, so an impact only counts as a
     * mistake if it actually costs you speed (checked in chr_update) */
    if (level >= 0.6 && k->now - k->impactT > 1500.0) { k->impactT = k->now; k->impactV = k->pSpeed > k->pSpeedSlow ? k->pSpeed : k->pSpeedSlow; }
    if (!k->cfg.nemesis || level < 0.3) return;
    int i = nearestAI(k, 6.0);
    if (i < 0) return;
    AiChar *h = ch(k, i);
    if (k->now - h->lastContactT < 5000.0) return;               /* one scrape = one contact */
    h->lastContactT = k->now;
    h->grudge += level * (k->cfg.personalities ? 1.5 - h->C : 1.0);
    k->log("contact with car %d (%s): grudge %.2f / %.2f", i, ARCH[h->archetype], h->grudge, k->cfg.nemesisThreshold);
    if (!h->nemesis && h->grudge >= k->cfg.nemesisThreshold) {
        h->nemesis = 1;
        k->log("car %d is now your NEMESIS", i);
    }
}

/* ---------------- 4 Hz update ---------------- */

void chr_update(AiCore *k, double dt)
{
    AiOverlay *o = &k->ov;
    o->nNemesis = 0; o->nemesisCar = -1; o->pounceCar = -1; o->rivalCar = k->rivalCar;
    if (!on(k) || k->player < 0 || !k->car[k->player].seen || dt <= 0) return;
    int p = k->player;
    AiCar *pc = &k->car[p];

    /* your speed, for mistake detection and the rival window */
    if (k->pPrevT > 0 && k->now > k->pPrevT) {
        double v = (pc->D - k->pPrevD) / ((k->now - k->pPrevT) / 1000.0);
        k->pSpeed = v;
        k->pSpeedSlow += (v - k->pSpeedSlow) * clampd(dt / 2.0, 0.0, 1.0);
        /* a real loss of time against your own reference lap (reward.c), not hard braking */
        if (k->lostFlag) { k->lostFlag = 0; pounce(k, "lost time"); }
        if (k->impactT > 0 && k->now - k->impactT < 1500.0 && k->impactV > 15.0 && v < 0.75 * k->impactV) {
            pounce(k, "impact (lost speed)"); k->impactT = 0;
        }
    }
    k->pPrevD = pc->D; k->pPrevT = k->now;
    if (k->pOut && !k->pOutPrev) pounce(k, "went off");
    k->pOutPrev = k->pOut;

    double bestRival = 0, nearNem = 1e9, nearPounce = 1e9;
    double win = k->pSpeed * 2.0 > 30.0 ? k->pSpeed * 2.0 : 30.0;     /* about 2 s */
    for (int i = 0; i < k->nCars; i++) {
        AiCar *c = &k->car[i];
        if (i == p || !c->isAI || !c->seen) continue;
        AiChar *h = ch(k, i);
        double gap = c->D - pc->D, ag = fabs(gap);

        /* B2: grudges fade slowly; nemesis stays for the race */
        h->grudge = h->grudge > 0 ? h->grudge - 0.03 * dt : 0;
        if (h->nemesis) { o->nNemesis++; if (ag < nearNem) { nearNem = ag; o->nemesisCar = i; } }
        if (h->pounceUntil > k->now && ag < nearPounce) { nearPounce = ag; o->pounceCar = i; }

        /* B7: time spent within ~2 s of you */
        if (k->cfg.rivalOn && ag < win) h->rivalTime += dt;
        if (h->rivalTime > bestRival) bestRival = h->rivalTime;

        /* B4: race master - schedule at most one error per car per 3 laps */
        if (k->cfg.raceMaster && c->countedLaps != h->errLap) {
            h->errLap = c->countedLaps;
            /* mistake echo: a messy drive from you brings a messier field; cars racing
             * near you (within ~3 s) err a little more often, so you see it */
            double chance = k->cfg.raceMasterChance * chr_mistake_mult(k, i)
                          * (1.0 + k->cfg.mistakeEcho * rw_mistake_load(k));
            if (fabs(c->D - pc->D) < 3.0 * (k->pSpeedSlow > 20.0 ? k->pSpeedSlow : 40.0)) chance *= 1.5;
            if (chance > 0.6) chance = 0.6;
            int spacing = k->cfg.raceMasterSpacing > 0 ? k->cfg.raceMasterSpacing : 1;
            if (c->countedLaps - h->lastErrLap >= spacing &&
                unit(hash3(h->seed, (unsigned)c->countedLaps, 99u)) < chance) {
                h->errType = 1 + (int)(hash3(h->seed, (unsigned)c->countedLaps, 97u) % 4u);
                h->errAtD = c->crossD + k->lapLen * (0.15 + 0.7 * unit(hash3(h->seed, (unsigned)c->countedLaps, 98u)));
                h->errUntil = h->wideUntil = 0;
                h->lastErrLap = c->countedLaps;
            }
        }
        if (h->errType && h->errUntil <= 0 && h->wideUntil <= 0 && c->D >= h->errAtD) {
            if (ag < k->cfg.carLength * 1.5) h->errAtD = c->D + 50.0;          /* never beside you */
            else {
                static const char *nm[5] = { "", "lock-up", "bogged exit", "wide moment", "big moment (overcooked, runs wide)" };
                if (h->errType == 1) h->errUntil = k->now + 3000.0;
                else if (h->errType == 2) h->errUntil = k->now + 1200.0;
                else if (h->errType == 3) { h->wideUntil = k->now + 6000.0; h->errUntil = h->wideUntil; }
                else { h->errHardUntil = k->now + 2500.0; h->wideUntil = k->now + 5000.0; h->errUntil = h->wideUntil; }
                k->log("race master: car %d %s (%s, %.0f m from you, your mistake load %.2f)", i, nm[h->errType],
                       ARCH[h->archetype], c->D - pc->D, rw_mistake_load(k));
            }
        }
        if (h->errType && h->errUntil > 0 && h->errUntil <= k->now) { h->errType = 0; h->errUntil = h->wideUntil = h->errHardUntil = 0; }
    }

    /* B7: rival = longest time near you (20 s minimum, switch only if clearly ahead) */
    if (k->cfg.rivalOn && bestRival >= 20.0) {
        int cur = k->rivalCar, bi = -1;
        for (int i = 0; i < k->nCars; i++)
            if (i != p && k->car[i].isAI && k->ch[i].rivalTime == bestRival) { bi = i; break; }
        if (bi >= 0 && bi != cur && (cur < 0 || bestRival > 1.2 * k->ch[cur].rivalTime)) {
            k->rivalCar = bi;
            k->log("rival of the race: car %d (%s)", bi, ARCH[ch(k, bi)->archetype]);
        }
    }
    o->rivalCar = k->rivalCar;
}
