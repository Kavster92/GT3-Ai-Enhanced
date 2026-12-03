/* GT3 Adaptive AI - redesign layer: Director pacing, mirror presence, tyre ledger readout,
 * the Shadow, AI-vs-AI battles and form, stewards, persistent grid memory.
 * Portable and deterministic (game clock + hashes only), like core.c. */
#include "core.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static double clampd(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
static unsigned hash3(unsigned a, unsigned b, unsigned c)
{
    unsigned h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 0x165667B1u) * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}
static double unit(unsigned h) { return (h & 0xFFFFFF) / (double)0x1000000; }
static const char *PH[3] = { "build-up", "peak", "relax" };
const char *dir_phase_name(AiCore *k) { return PH[k->phase < 0 || k->phase > 2 ? 0 : k->phase]; }

void dir_reset(AiCore *k)
{
    k->shadowCar = -1; k->attacker = -1; k->phase = 0; k->phaseT = k->now;
    k->stewCar = -1; k->nZones = 0;
    for (int i = 0; i < AI_MAX_CARS; i++) {
        AiCar *c = &k->car[i];
        for (int b = 0; b < AI_NB; b++) { c->shadowTrim[b] = 1.0f; c->bestSeg[b] = 0.0f; }
        c->evMult = 1.0; c->order = -1;
        c->grip = 1.0;
    }
}

/* lap distance of car i measured from its last line crossing, 0..lapLen */
static double lapPos(AiCore *k, int i)
{
    double d = k->car[i].D - k->car[i].crossD;
    return clampd(d, 0.0, k->lapLen);
}

/* ---------------- course: attack zones from the racing line ----------------
 * Straights = runs where the heading turns less than 0.06 rad per 30 m. The attack zone of
 * a straight is its braking zone: 120 m before its end to 40 m after. The two longest
 * straights of 150 m or more are used. Distances are arc length along the line, scaled to
 * the race's lap length, node 0 = start line. */
void dir_course(AiCore *k, int n, const float *x, const float *y)
{
    k->nZones = 0;
    if (n < 20 || n > 20000) return;
    double *s = (double *)malloc(sizeof(double) * (n + 1)), *h = (double *)malloc(sizeof(double) * n);
    unsigned char *st = (unsigned char *)malloc(n);
    if (!s || !h || !st) { free(s); free(h); free(st); return; }
    s[0] = 0;
    for (int j = 0; j < n; j++) {
        int m = (j + 1) % n;
        double dx = x[m] - x[j], dy = y[m] - y[j];
        s[j + 1] = s[j] + sqrt(dx * dx + dy * dy);
        h[j] = atan2(dy, dx);
    }
    double L = s[n];
    if (L < 100.0) { free(s); free(h); free(st); return; }
    double sc = k->lapLen / L;
    for (int j = 0; j < n; j++) {
        int m = j; double run = 0;
        while (run < 30.0 / sc && run < L) { run += s[m + 1] - s[m]; m = (m + 1) % n; if (m == j) break; }
        double t = h[m] - h[j];
        while (t > M_PI) t -= 2 * M_PI; while (t < -M_PI) t += 2 * M_PI;
        st[j] = fabs(t) < 0.06;
    }
    /* runs of straight nodes (circular): start at a non-straight node */
    int j0 = 0; while (j0 < n && st[j0]) j0++;
    if (j0 == n) { free(s); free(h); free(st); return; }    /* an oval with no corners */
    double bestL[2] = { 0, 0 }, bestE[2] = { 0, 0 };
    for (int q = 0; q < n; q++) {
        int j = (j0 + q) % n;
        if (!st[j]) continue;
        int a = j; double len = 0; int cnt = 0;
        while (st[j] && cnt < n) { len += s[j + 1] - s[j]; j = (j + 1) % n; cnt++; q++; }
        len *= sc;
        double end = s[j] * sc;                                  /* braking point */
        (void)a;
        if (len > bestL[0]) { bestL[1] = bestL[0]; bestE[1] = bestE[0]; bestL[0] = len; bestE[0] = end; }
        else if (len > bestL[1]) { bestL[1] = len; bestE[1] = end; }
    }
    for (int z = 0; z < 2; z++) {
        if (bestL[z] < 150.0) continue;
        double a = bestE[z] - 120.0, b = bestE[z] + 40.0;
        if (a < 0) a += k->lapLen;
        if (b > k->lapLen) b -= k->lapLen;
        k->zoneA[k->nZones] = (float)a; k->zoneB[k->nZones] = (float)b; k->nZones++;
        k->log("director: attack zone %d at %.0f..%.0f m (straight %.0f m)", k->nZones, a, b, bestL[z]);
    }
    if (!k->nZones) k->log("director: no straight of 150 m+, timed attacks only");
    free(s); free(h); free(st);
}

static int inZone(AiCore *k, int i)
{
    double d = lapPos(k, i);
    for (int z = 0; z < k->nZones; z++) {
        double a = k->zoneA[z], b = k->zoneB[z];
        if (a <= b ? (d >= a && d <= b) : (d >= a || d <= b)) return z + 1;
    }
    return 0;
}

/* ---------------- director / mirror ---------------- */
double dir_gap_target(AiCore *k, int i, double *neg)
{
    (void)i;
    *neg = 0.0;
    if (!k->cfg.director) return k->cfg.chaseGap;
    if (k->phase == 2) { *neg = k->cfg.relaxNeg; return k->cfg.relaxGap; }
    return k->cfg.buildGap;                       /* in your mirror */
}

static void set_phase(AiCore *k, int ph, const char *why)
{
    if (k->phase == ph) return;
    k->phase = ph; k->phaseT = k->now;
    k->log("director: %s (%s)", PH[ph], why);
}

static void director(AiCore *k)
{
    int p = k->player;
    AiCar *pc = &k->car[p];
    /* the chaser: nearest AI car behind you */
    int ch = -1; double best = 1e9;
    for (int i = 0; i < k->nCars; i++) {
        AiCar *c = &k->car[i];
        if (i == p || !c->isAI || !c->seen || c->finished) continue;
        double g = pc->D - c->D;
        if (g > 0 && g < best) { best = g; ch = i; }
    }
    double gap = ch >= 0 ? ai_time_gap(k, p, ch) : -1.0;
    double ph = (k->now - k->phaseT) / 1000.0;
    if (k->eng < 0.5) { if (k->phase != 0) set_phase(k, 0, "model off"); k->attacker = -1; return; }
    switch (k->phase) {
    case 0: {                                     /* build-up: shadow you, in your mirror */
        int zone = ch >= 0 ? inZone(k, ch) : 0;
        int timed = !k->nZones && ph > 25.0;
        if (ch >= 0 && gap > 0 && gap < k->cfg.attackGap && (zone || timed) && ph > 4.0) {
            k->attacker = ch; k->peaks++;
            k->car[ch].evMult = 1.0 + k->cfg.attackBoost / 100.0;
            k->car[ch].evUntil = k->now + 1000.0;
            k->car[ch].slipUntil = k->now + 3000.0;           /* attack line: pull out to pass */
            k->phase = 1; k->phaseT = k->now;
            k->log("director: peak - car %d attacks %s (%.2f s behind you)", ch,
                   zone ? (zone == 1 ? "in zone 1" : "in zone 2") : "(timed)", gap);
        }
        break; }
    case 1: {                                     /* peak: the attack */
        int a = k->attacker;
        if (a < 0 || !k->car[a].seen) { set_phase(k, 2, "attacker gone"); break; }
        AiCar *c = &k->car[a];
        if (c->D > pc->D) { c->evUntil = k->now; k->attacker = -1; set_phase(k, 2, "attacker passed you"); break; }
        int still = k->nZones ? inZone(k, a) : ph < 6.0;
        if (still || ph < 2.0) { c->evUntil = k->now + 600.0; c->slipUntil = k->now + 1500.0; }
        else { c->evUntil = k->now; k->attacker = -1; set_phase(k, 2, "attack held off"); }
        break; }
    default:                                      /* relax: released, out of the mirror */
        if (ph > k->cfg.relaxSeconds) set_phase(k, 0, "build-up again");
        break;
    }
}

/* ---------------- AI vs AI: form waves and battles ---------------- */
double dir_form_mult(AiCore *k, int i)
{
    if (!k->cfg.battles || i == k->player || i < 0 || i >= k->nCars || !k->car[i].isAI) return 1.0;
    AiCar *c = &k->car[i];
    if (c->formPeriod <= 0) {
        unsigned h = hash3(k->nameHash[i] ? k->nameHash[i] : (unsigned)i, (unsigned)i, 0xF0A3u);
        c->formPeriod = 90.0 + 150.0 * unit(h);
        c->formPhase = 2.0 * M_PI * unit(h >> 7);
    }
    double t = (k->now - k->raceStartT) / 1000.0;
    return 1.0 + (k->cfg.formAmp * sin(2.0 * M_PI * t / c->formPeriod + c->formPhase) + c->formBase) / 100.0;
}

static void battles(AiCore *k, double dt)
{
    int n = 0, ord[AI_MAX_CARS];
    for (int i = 0; i < k->nCars; i++) if (k->car[i].seen) ord[n++] = i;
    for (int a = 1; a < n; a++) {
        int v = ord[a], b = a - 1;
        while (b >= 0 && k->car[ord[b]].D < k->car[v].D) { ord[b + 1] = ord[b]; b--; }
        ord[b + 1] = v;
    }
    /* AI-on-AI passes since the last tick (cars within 200 m, both AI) */
    for (int a = 0; a < n; a++) for (int b = a + 1; b < n; b++) {
        int i = ord[a], j = ord[b];                   /* i now ahead of j */
        if (!k->car[i].isAI || !k->car[j].isAI || i == k->player || j == k->player) continue;
        if (k->car[i].order >= 0 && k->car[j].order >= 0 && k->car[i].order > k->car[j].order &&
            k->car[i].D - k->car[j].D < 200.0) { k->passesLap++; k->passesRace++; }
    }
    for (int a = 0; a < n; a++) k->car[ord[a]].order = a;
    if (!k->cfg.battles) return;
    for (int a = 1; a < n; a++) {
        int i = ord[a], j = ord[a - 1];
        AiCar *c = &k->car[i];
        if (i == k->player || j == k->player || !c->isAI || i == k->shadowCar || c->finished) { c->closeT = 0; continue; }
        double g = ai_time_gap(k, j, i);
        if (g > 0 && g < k->cfg.battleGap) c->closeT += dt; else c->closeT = 0;
        if (c->closeT >= k->cfg.battleHold && k->now >= c->battleNext) {
            c->battleUntil = k->now + k->cfg.battleSeconds * 1000.0;
            c->battleNext = c->battleUntil + 8000.0;
            c->closeT = 0;
        }
    }
}

/* ---------------- shadow ---------------- */
static void pick_shadow(AiCore *k)
{
    int p = k->player, bi = -1; double bd = 1e9;
    for (int i = 0; i < k->nCars; i++) {
        AiCar *c = &k->car[i];
        if (i == p || !c->isAI || !c->seen || i == k->rivalCar) continue;
        double d = fabs(c->D - k->car[p].D);
        if (d < bd) { bd = d; bi = i; }
    }
    if (bi < 0) return;
    k->shadowCar = bi; k->shadowLaps = 0;
    double base = clampd(k->pace, k->cfg.cornerMin, k->cfg.cornerMax);
    for (int b = 0; b < AI_NB; b++) k->car[bi].shadowTrim[b] = (float)base;
    k->log("shadow: car %d now races your best clean sectors", bi);
}

double dir_shadow_scale(AiCore *k, int i)
{
    double f = lapPos(k, i) / k->lapLen;
    int b = (int)(clampd(f, 0.0, 0.99999) * AI_NB);
    return k->car[i].shadowTrim[b];
}

void dir_lap(AiCore *k, int i)
{
    AiCar *c = &k->car[i];
    if (i == k->player && !c->dirty) {
        double ideal = 0;
        for (int b = 0; b < AI_NB; b++) {
            double seg = c->cur[b] - (b ? c->cur[b - 1] : 0.0f);
            if (seg > 0 && (c->bestSeg[b] <= 0 || seg < c->bestSeg[b])) c->bestSeg[b] = (float)seg;
            ideal += c->bestSeg[b];
        }
        k->log("your best-sector lap: %.3f s", ideal / 1000.0);
    }
    if (i == k->player) {
        double aw = 0; int an = 0;
        for (int j = 0; j < k->nCars; j++) if (k->car[j].isAI && k->car[j].seen) { aw += k->car[j].wear; an++; }
        k->log("lap summary: mirror %.0f s, AI-on-AI passes %d, attacks %d, dives %d (%d passed), director %s, tyres worn: you %.0f%%, AI avg %.0f%%",
               k->mirrorAcc / 1000.0, k->passesLap, k->peaks, k->divesTried, k->divesWon, PH[k->phase], c->wear * 100.0,
               an ? aw / an * 100.0 : 0.0);
        k->mirrorAcc = 0; k->passesLap = 0; k->peaks = 0; k->divesTried = 0; k->divesWon = 0;
    }
    if (i == k->shadowCar && !c->dirty && k->car[k->player].bestSeg[AI_NB - 1] > 0) {
        AiCar *pc = &k->car[k->player];
        double lapS = 0, lapP = 0;
        for (int b = 0; b < AI_NB; b++) {
            double seg = c->cur[b] - (b ? c->cur[b - 1] : 0.0f);
            double ps = pc->bestSeg[b];
            if (seg <= 0 || ps <= 0) continue;
            lapS += seg; lapP += ps;
            double r = seg / ps;                         /* > 1: the shadow was slower here */
            double t = c->shadowTrim[b] * (1.0 + k->cfg.shadowGain * (r - 1.0));
            c->shadowTrim[b] = (float)clampd(t, 0.90, 1.15);
        }
        k->shadowLaps++;
        k->log("shadow lap %d: %.3f s vs your best sectors %.3f s", k->shadowLaps, lapS / 1000.0, lapP / 1000.0);
    }
}

/* ---------------- stewards ---------------- */
/* track distance between two cars on the lap, whatever lap each is on (lapped cars) */
static double lap_sep(AiCore *k, int a, int b)
{
    double d = fmod(fabs(k->car[a].D - k->car[b].D), k->lapLen);
    return d < k->lapLen - d ? d : k->lapLen - d;
}
/* signed: > 0 when car a is ahead of car b on the lap */
static double lap_gap(AiCore *k, int a, int b)
{
    double d = fmod(k->car[a].D - k->car[b].D, k->lapLen);
    if (d > 0.5 * k->lapLen) d -= k->lapLen;
    if (d < -0.5 * k->lapLen) d += k->lapLen;
    return d;
}
int dir_contact(AiCore *k, double level, int partner)
{
    if (!k->cfg.stewards || k->player < 0) return -2;
    int p = k->player, bi = -1; double bd = 8.0;
    if (partner >= 0 && partner < k->nCars && partner != p && k->car[partner].isAI && k->car[partner].seen &&
        lap_sep(k, partner, p) < 15.0)
        bi = partner;                                /* the car the game says you touched */
    else
    for (int i = 0; i < k->nCars; i++) {
        AiCar *c = &k->car[i];
        if (i == p || !c->isAI || !c->seen) continue;
        double d = lap_sep(k, i, p);
        if (d < bd) { bd = d; bi = i; }
    }
    if (bi < 0) return -1;
    AiCar *c = &k->car[bi];
    if (k->now < c->stewardNext) return -2;
    c->stewardNext = k->now + 5000.0;
    double gap = lap_gap(k, bi, p);                  /* > 0: the AI car is ahead of you on the road */
    double cl = c->closingKmh;                       /* > 0: you were closing on it */
    if (gap >= 2.0 && cl > 6.0) {                    /* you ran into the back of it */
        c->evMult = 1.0 + k->cfg.victimBoost / 100.0;
        c->evUntil = k->now + k->cfg.victimSeconds * 1000.0;
        c->slipUntil = c->evUntil;                   /* and it comes straight back at you */
        k->stewCar = bi; k->stewGood = 0; k->stewUntil = k->now + 5000.0;
        k->log("stewards: you hit car %d from behind (%.0f km/h closing, impact %.2f) - it gets +%.0f%% for %.0f s",
               bi, cl, level, k->cfg.victimBoost, k->cfg.victimSeconds);
        return 0;
    } else if (gap <= -2.0 && cl < -6.0) {           /* it ran into the back of you */
        c->evMult = 1.0 - k->cfg.culpritPenalty / 100.0;
        c->evUntil = k->now + k->cfg.culpritSeconds * 1000.0;
        k->stewCar = bi; k->stewGood = 1; k->stewUntil = k->now + 5000.0;
        k->log("stewards: car %d hit you from behind (%.0f km/h, impact %.2f) - penalised %.0f%% for %.0f s",
               bi, -cl, level, k->cfg.culpritPenalty, k->cfg.culpritSeconds);
        return 1;
    }
    k->log("stewards: racing incident with car %d (gap %.1f m, %.0f km/h)", bi, gap, cl);
    return 2;
}

double dir_corner_mult(AiCore *k, int i, int *shadow)
{
    AiCar *c = &k->car[i];
    *shadow = k->cfg.shadow && i == k->shadowCar && k->shadowCar >= 0;
    double m = 1.0;
    if (c->evUntil > k->now) m *= c->evMult;
    if (c->battleUntil > k->now) m *= 1.0 + k->cfg.battleBoost / 100.0;
    return m;
}

double dir_throttle(AiCore *k, int i)
{
    AiCar *c = &k->car[i];
    return (c->evUntil > k->now && c->evMult < 1.0) ? 0.85 : 1.0;
}

/* ---------------- 4 Hz ---------------- */
void dir_tick(AiCore *k, double dt)
{
    int p = k->player;
    if (p < 0 || !k->car[p].seen) return;
    /* mirror presence: any car within MirrorRange behind you */
    for (int i = 0; i < k->nCars; i++) {
        AiCar *c = &k->car[i];
        if (i == p || !c->seen) continue;
        double g = k->car[p].D - c->D;
        if (g > 0 && g < k->cfg.mirrorRange) { k->mirrorAcc += dt * 1000.0; break; }
    }
    if (k->cfg.director) director(k);
    battles(k, dt);
    if (k->cfg.shadow && k->shadowCar < 0 && k->calibrated && k->car[p].nClean > 0) pick_shadow(k);
    if (k->car[p].finished && !k->memSaved) mem_save(k);
}

/* ---------------- persistent grid memory ----------------
 * GT3AdaptiveAI_grid.txt: one line per car model: hash grudge nemesis form races */
typedef struct { unsigned h; double grudge, form; int nemesis, races; } MemRow;
static int mem_read(const char *path, MemRow *rows, int max)
{
    FILE *f = path[0] ? fopen(path, "r") : NULL;
    if (!f) return 0;
    int n = 0; char line[160];
    while (n < max && fgets(line, sizeof line, f)) {
        MemRow r;
        if (sscanf(line, "%x %lf %d %lf %d", &r.h, &r.grudge, &r.nemesis, &r.form, &r.races) == 5) rows[n++] = r;
    }
    fclose(f);
    return n;
}

void mem_load(AiCore *k, int i, unsigned nameHash)
{
    if (i < 0 || i >= AI_MAX_CARS) return;
    k->nameHash[i] = nameHash;
    if (!k->cfg.memory) return;
    static MemRow rows[512]; static int n = -1; static double loadedFor = -1;
    if (loadedFor != k->raceStartT) { n = mem_read(k->memPath, rows, 512); loadedFor = k->raceStartT; }
    for (int r = 0; r < n; r++) if (rows[r].h == nameHash) {
        AiChar *h = &k->ch[i];
        h->grudge = rows[r].grudge * k->cfg.grudgeCarry;
        if (h->grudge >= k->cfg.nemesisThreshold) h->nemesis = 1;
        k->car[i].formBase = clampd(rows[r].form, -k->cfg.formCarry, k->cfg.formCarry);
        if (h->grudge > 0.3 || h->nemesis)
            k->log("memory: car %d remembers you from %d race%s (grudge %.2f%s)", i, rows[r].races,
                   rows[r].races == 1 ? "" : "s", h->grudge, h->nemesis ? ", NEMESIS" : "");
        return;
    }
}

void mem_save(AiCore *k)
{
    if (!k->cfg.memory || !k->memPath[0] || k->memSaved) return;
    k->memSaved = 1;
    static MemRow rows[512];
    int n = mem_read(k->memPath, rows, 512);
    static unsigned char touched[512];
    memset(touched, 0, sizeof touched);
    int saved = 0;
    for (int i = 0; i < k->nCars; i++) {
        if (!k->car[i].isAI || !k->nameHash[i]) continue;
        unsigned hh = k->nameHash[i];
        int r = 0; while (r < n && rows[r].h != hh) r++;
        if (r == n) { if (n >= 512) continue; rows[n].h = hh; rows[n].grudge = 0; rows[n].nemesis = 0; rows[n].form = 0; rows[n].races = 0; n++; }
        AiChar *h = &k->ch[i];
        if (!touched[r]) {                    /* first car of this model: this race's state */
            touched[r] = 1;
            rows[r].grudge = h->grudge; rows[r].nemesis = h->nemesis;
            /* form: slow random walk per model, one step per race */
            double step = (unit(hash3(hh, (unsigned)rows[r].races, 0xF012u)) - 0.5) * k->cfg.formCarry;
            rows[r].form = clampd(rows[r].form * 0.7 + step, -k->cfg.formCarry, k->cfg.formCarry);
            rows[r].races++;
            saved++;
        } else {                              /* duplicates of the model: keep the worst grudge */
            if (h->grudge > rows[r].grudge) rows[r].grudge = h->grudge;
            rows[r].nemesis |= h->nemesis;
        }
    }
    FILE *f = fopen(k->memPath, "w");
    if (!f) return;
    for (int r = 0; r < n; r++)
        fprintf(f, "%08x %.3f %d %.3f %d\n", rows[r].h, rows[r].grudge, rows[r].nemesis, rows[r].form, rows[r].races);
    fclose(f);
    k->log("memory: %d car models saved", saved);
}
