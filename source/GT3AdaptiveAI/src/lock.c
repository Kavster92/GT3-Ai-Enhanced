/* GT3 Adaptive AI - lap lock and the pack.
 *
 * LAP LOCK: your consistent pace sets the pace of every AI car ahead of you.
 *   Candidates: your laps 2..LockLaps with no contact at all, no off, no pit stop.
 *   The first LockCount candidates (not necessarily consecutive) lying within LockRange s
 *   of each other fix the target: the middle (median) lap time; the fastest of them is
 *   your "fastest consistent lap". Until then the target is provisional (median / fastest
 *   of the candidates so far). If none are found by lap LockLaps, the tightest set of
 *   candidates is used (or all clean laps if there are fewer).
 *   The model blends in over your first LockLaps laps (weight = laps done / LockLaps).
 *   Per car ahead: a lap-time servo compares its time over the last quarter lap with your
 *   reference lap's profile scaled to the target (plus its reward feed) and trims its
 *   corner speed and throttle (time constant ~15 s). A naturally slower car ahead is lifted
 *   by 4 % at most, so it stays catchable.
 *   CEILING: a car ahead of you is never allowed to run faster than your fastest consistent
 *   lap: a second servo only takes speed away when it does. Positive events (stewards'
 *   victim boost, AI battles, slipstream attacks) don't lift it past that either.
 *   A car behind you in the order is free (chase / pack).
 *
 * THE PACK (core.c chase_update): once you're in 2nd place or leading (off again after 8 s
 *   outside the top 2), every AI car
 *   behind you within PackRange s closes into a train: the first one to the director's gap
 *   behind you, each further one to PackGap s behind the car in front of it, waiting for
 *   your mistake (the pounce). */
#include "core.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static double clampd(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
static int cmpd(const void *a, const void *b)
{ double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }

/* best set of n candidates: the earliest set (by its last lap) within range, else (if
 * forced) the tightest set; returns 1 and the median / fastest */
static int pick(AiCore *k, int n, double range, int forced, double *med, double *fast, int *nos)
{
    int N = k->nCand;
    if (N < n) {
        if (!forced || N == 0) return 0;
        double t[64]; for (int a = 0; a < N; a++) t[a] = k->lapCand[a];
        qsort(t, N, sizeof t[0], cmpd);
        *med = (N & 1) ? t[N / 2] : 0.5 * (t[N / 2 - 1] + t[N / 2]); *fast = t[0];
        for (int a = 0; a < 3; a++) nos[a] = a < N ? k->lapCandNo[a] : 0;
        return 1;
    }
    /* sets ending at candidate e (earliest e first): choose n-1 others before e within range */
    double bestSpan = 1e18; int bi[8] = { 0 };
    for (int e = n - 1; e < N; e++) {
        /* candidates before e, sorted by closeness to lap e: take the tightest n-1 */
        int idx[64], m = 0;
        for (int a = 0; a < e; a++) idx[m++] = a;
        for (int a = 1; a < m; a++) {            /* sort by |t - t_e| */
            int v = idx[a], b = a - 1;
            while (b >= 0 && fabs(k->lapCand[idx[b]] - k->lapCand[e]) > fabs(k->lapCand[v] - k->lapCand[e])) { idx[b + 1] = idx[b]; b--; }
            idx[b + 1] = v;
        }
        int set[8]; set[0] = e; for (int a = 0; a < n - 1; a++) set[a + 1] = idx[a];
        double lo = 1e18, hi = -1e18;
        for (int a = 0; a < n; a++) { double t = k->lapCand[set[a]]; if (t < lo) lo = t; if (t > hi) hi = t; }
        double span = hi - lo;
        if (span <= range * 1000.0) { for (int a = 0; a < n; a++) bi[a] = set[a]; bestSpan = span; break; }
        if (forced && span < bestSpan) { bestSpan = span; for (int a = 0; a < n; a++) bi[a] = set[a]; }
    }
    if (bestSpan > 1e17) return 0;
    double t[8]; for (int a = 0; a < n; a++) { t[a] = k->lapCand[bi[a]]; nos[a] = k->lapCandNo[bi[a]]; }
    qsort(t, n, sizeof t[0], cmpd);
    *med = (n & 1) ? t[n / 2] : 0.5 * (t[n / 2 - 1] + t[n / 2]);
    *fast = t[0];
    return 1;
}

void lk_lap(AiCore *k, double lapMs, int dirty)
{
    const AiConfig *g = &k->cfg;
    AiCar *p = &k->car[k->player];
    int no = p->nLap;
    int contact = k->lapContact, pit = k->pitThisLap || k->playerPit;
    k->lapContact = 0;
    if (!g->lock || k->lockFixed) return;
    int n = g->lockCount < 1 ? 1 : g->lockCount > 8 ? 8 : g->lockCount;
    if (no >= 2 && no <= g->lockLaps && !pit && k->nAll < 64) { k->lapAll[k->nAll] = lapMs; k->lapAllNo[k->nAll] = no; k->nAll++; }
    if (no >= 2 && no <= g->lockLaps && !dirty && !contact && !pit && k->nCand < 64) {
        k->lapCand[k->nCand] = lapMs; k->lapCandNo[k->nCand] = no; k->nCand++;
        k->log("lock: lap %d %.3f s is a candidate (%d so far)", no, lapMs / 1000.0, k->nCand);
    } else if (no <= g->lockLaps)
        k->log("lock: lap %d not counted (%s)", no, no < 2 ? "standing start" : pit ? "pit" : contact ? "contact" : "off / unclean");
    double med, fast; int nos[8] = { 0 };
    if (pick(k, n, g->lockRange, 0, &med, &fast, nos)) {
        k->lockT = med; k->lockFast = fast; k->lockFixed = 1;
        k->log("lock: FIXED on laps %d, %d, %d: cars ahead of you run %.3f s laps (middle), never faster than %.3f s",
               nos[0], nos[1], nos[2], med / 1000.0, fast / 1000.0);
    } else if (no >= g->lockLaps && k->nCand < n && k->nAll >= n) {
        /* not enough contact-free laps (a busy pack): use the closest set of all your laps */
        double sv[64]; int sn[64], sN = k->nCand; for (int a = 0; a < sN; a++) { sv[a] = k->lapCand[a]; sn[a] = k->lapCandNo[a]; }
        for (int a = 0; a < k->nAll; a++) { k->lapCand[a] = k->lapAll[a]; k->lapCandNo[a] = k->lapAllNo[a]; }
        k->nCand = k->nAll;
        if (pick(k, n, g->lockRange, 1, &med, &fast, nos)) {
            k->lockT = med; k->lockFast = fast; k->lockFixed = 1;
            k->log("lock: only %d contact-free laps by lap %d - FIXED on your closest laps %d, %d, %d: %.3f s (fastest %.3f s)",
                   sN, g->lockLaps, nos[0], nos[1], nos[2], med / 1000.0, fast / 1000.0);
        } else { k->nCand = sN; for (int a = 0; a < sN; a++) { k->lapCand[a] = sv[a]; k->lapCandNo[a] = sn[a]; } }
    } else if (no >= g->lockLaps && pick(k, n, g->lockRange, 1, &med, &fast, nos)) {
        k->lockT = med; k->lockFast = fast; k->lockFixed = 1;
        k->log("lock: no %d laps within %.1f s by lap %d - FIXED on the closest set: %.3f s (fastest %.3f s)",
               n, g->lockRange, g->lockLaps, med / 1000.0, fast / 1000.0);
    } else if (k->nCand > 0) {
        double t[64]; for (int a = 0; a < k->nCand; a++) t[a] = k->lapCand[a];
        qsort(t, k->nCand, sizeof t[0], cmpd);
        int m = k->nCand;
        k->lockT = (m & 1) ? t[m / 2] : 0.5 * (t[m / 2 - 1] + t[m / 2]); k->lockFast = t[0];
        k->log("lock: provisional target %.3f s (fastest %.3f s)", k->lockT / 1000.0, k->lockFast / 1000.0);
    }
}

int lk_ahead(AiCore *k, int i)
{
    if (!k->cfg.lock || k->player < 0 || i == k->player || k->lockT <= 0) return 0;
    AiCar *c = &k->car[i];
    return c->isAI && c->seen && !c->finished && c->D > k->car[k->player].D;
}

#define MT(c, m) ((c)->markT[(((m) % AI_RING) + AI_RING) % AI_RING])

/* car i's time over its last quarter lap / the time your reference lap needs for the same
 * stretch, scaled to a lap of T ms; <0 if unknown */
static double seg_ratio(AiCore *k, int i, double T)
{
    AiCar *c = &k->car[i], *p = &k->car[k->player];
    int n = AI_NB / 4;
    if (!p->haveRef || p->refLap <= 0 || c->markK - c->firstK < n + 1) return -1.0;
    double act = MT(c, c->markK) - MT(c, c->markK - n);
    double exp_ = 0;
    for (long m = c->markK - n; m < c->markK; m++) {
        int b = (int)(((m % AI_NB) + AI_NB) % AI_NB);
        exp_ += p->ref[b] - (b ? p->ref[b - 1] : 0.0f);
    }
    exp_ *= T / p->refLap;
    if (exp_ < 100.0 || act <= 0) return -1.0;
    return act / exp_;
}

void lk_tick(AiCore *k, double dt)
{
    const AiConfig *g = &k->cfg;
    int p = k->player;
    if (p < 0 || dt <= 0) return;
    double L = g->lockLaps > 0 ? g->lockLaps : 1;
    double wt = clampd(k->car[p].nLap / L, 0.0, 1.0);
    k->lockW += clampd(wt - k->lockW, -dt / 5.0, dt / 5.0);
    for (int i = 0; i < k->nCars; i++) {
        AiCar *c = &k->car[i];
        if (i == p || !c->isAI) continue;
        if (c->lockTrim <= 0) c->lockTrim = 1.0;
        if (c->capTrim <= 0) c->capTrim = 1.0;
        if (!lk_ahead(k, i)) {                    /* behind you: free, trims relax */
            c->capTrim += clampd(1.0 - c->capTrim, -dt * 0.02, dt * 0.02);
            c->lockTrim += clampd(1.0 - c->lockTrim, -dt * 0.005, dt * 0.005);
            continue;
        }
        /* lap-time servo to the target (plus the reward feed's share) */
        /* worn tyres and a save stint make the target slower, a push stint quicker: a locked
         * car ahead fades on old tyres as it would on its own (tyres.c) */
        double r = seg_ratio(k, i, k->lockT * (1.0 + c->feed) * (1.0 + ty_lap_factor(k, i)));
        if (r > 0 && k->lockW > 0.01)
            c->lockTrim = clampd(c->lockTrim * exp(0.06 * log(clampd(r, 0.8, 1.25)) * dt), 0.85, 1.04);   /* a slow car is lifted 4 % at most */
        /* ceiling: never quicker than your fastest consistent lap */
        double rf = seg_ratio(k, i, k->lockFast);
        if (rf > 0 && rf < 1.0) c->capTrim = clampd(c->capTrim * exp(0.08 * log(rf) * dt), 0.80, 1.0);
        else c->capTrim += clampd(1.0 - c->capTrim, 0.0, dt * 0.004);
    }
    if (k->now - k->lockLogT > 30000.0 && k->lockT > 0) {
        k->lockLogT = k->now;
        char buf[400]; int o = 0;
        for (int i = 0; i < k->nCars && o < (int)sizeof buf - 40; i++)
            if (lk_ahead(k, i))
                o += snprintf(buf + o, sizeof buf - o, " c%d x%.3f%s", i, k->car[i].lockTrim * k->car[i].capTrim,
                              k->car[i].capTrim < 0.995 ? " (capped)" : "");
        k->log("lock: target %.3f s%s, max %.3f s, model %.0f%% | ahead:%s", k->lockT / 1000.0,
               k->lockFixed ? "" : " (provisional)", k->lockFast / 1000.0, k->lockW * 100.0, o ? buf : " none");
    }
}

/* corner speed: blend the old model with the lock over LockLaps, then the ceiling */
double lk_scale(AiCore *k, int i, double sOld, double errMult)
{
    if (!lk_ahead(k, i)) return sOld;
    AiCar *c = &k->car[i];
    double w = k->lockW;
    double sLk = c->lockTrim * errMult;
    if (c->grip > 0.05 && c->grip < 1.0) sLk *= pow(c->grip, k->cfg.tyreGripExp);
    double s = pow(sOld > 0.3 ? sOld : 0.3, 1.0 - w) * pow(sLk, w);
    return s * c->capTrim;
}

double lk_throttle(AiCore *k, int i, double capOld)
{
    if (!lk_ahead(k, i)) return capOld;
    AiCar *c = &k->car[i];
    double w = k->lockW;
    double g = k->cfg.throttleCutGain;
    double thr = c->lockTrim >= 1.0 ? 1.0 : clampd(1.0 - (1.0 - c->lockTrim) * g, 0.75, 1.0);
    double ceil_ = clampd(1.0 - (1.0 - c->capTrim) * g, 0.75, 1.0);   /* the ceiling, from lap 1 */
    return (capOld * (1.0 - w) + thr * w) * ceil_;
}
