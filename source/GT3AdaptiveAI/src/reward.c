/* GT3 Adaptive AI - reward feed, mistake echo, difficulty.
 *
 * RHYTHM: how well you are driving right now, 0..1.
 *   pace quality  = 1 at your best lap, 0 at RhythmPaceBand % slower (pit laps skipped),
 *                   averaged over about two laps;
 *   mistake load  = decaying sum of your own errors: off course 1.0, you hit a car 0.8,
 *                   wall / no-car contact 0.6, lost speed on your own 0.5, racing incident 0.3
 *                   (an AI car hitting you counts 0). Halves about once a lap.
 *   rhythm        = pace quality x exp(-mistake load), smoothed over 5 s.
 *
 * FEED: the cars ahead give the gap back. For every AI car ahead of you on the road (less
 *   than a lap ahead), the target is to close FeedRatePerLap of the gap in metres per lap
 *   (15 % at rhythm 1): the leader at the full rate, the others at FeedAheadShare of it.
 *   A leader more than LeaderRunawaySeconds ahead is always fed at LeaderFeedMin rhythm at
 *   least. Closed loop per car: the measured closing speed (m/s, 10 s smoothing) is compared
 *   with the target; the car's slowdown integrates the shortfall, slewed at FeedSlew %/s,
 *   capped at 1.5x the plain feed-forward share (gap share / lap) and at FeedMax %. Applied to corner speed and throttle. It never speeds a car up.
 *
 * MISTAKE ECHO: the race master's error chance is x (1 + MistakeEcho x your mistake load),
 *   so a nightmare drive brings a messier field. (character.c)
 *
 * DIFFICULTY: Difficulty % on every AI car at every position. */
#include "core.h"
#include <math.h>
#include <stdio.h>

static double clampd(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }

double rw_mistake_load(AiCore *k) { return 1.0 - exp(-k->errLoad); }

void rw_event(AiCore *k, double w, const char *what)
{
    if (w <= 0 || k->player < 0) return;
    if (what == k->lastEvWhat && k->now - k->lastEvT < 3000.0) return;   /* one scrape = one event */
    k->lastEvWhat = what; k->lastEvT = k->now;
    k->errLoad += w;
    k->log("rhythm: %s (+%.1f) - mistake load %.2f, rhythm %.2f", what, w, rw_mistake_load(k), k->rhythm);
}

static double playerLapS(AiCore *k)
{
    AiCar *p = &k->car[k->player];
    if (p->lastLap > 0) return p->lastLap / 1000.0;
    if (p->bestLap > 0) return p->bestLap / 1000.0;
    return 120.0;
}

void rw_lap(AiCore *k)
{
    AiCar *p = &k->car[k->player];
    if (k->pitThisLap) { k->pitThisLap = 0; k->log("rhythm: pit lap not judged"); return; }
    if (p->lastLap <= 0 || p->bestLap <= 0) return;
    double band = k->cfg.rhythmPaceBand > 0.1 ? k->cfg.rhythmPaceBand : 0.1;
    /* against your consistent pace (lap lock target) once known, else your best lap;
     * a lap at that pace or quicker scores 1 */
    double refL = k->lockT > 0 ? k->lockT : p->bestLap;
    double q = clampd(1.0 - (p->lastLap / refL - 1.0) * 100.0 / band, 0.0, 1.0);
    k->paceQ = p->nLap <= 1 ? q : 0.5 * k->paceQ + 0.5 * q;
    /* feed log, once a lap */
    char buf[400]; int o = 0;
    for (int i = 0; i < k->nCars && o < (int)sizeof buf - 40; i++)
        if (k->car[i].feed > 0.0005)
            o += snprintf(buf + o, sizeof buf - o, " c%d %.0fm -%.1f%%", i, k->car[i].D - p->D, k->car[i].feed * 100.0);
    k->log("rhythm: lap pace %.2f (avg %.2f), mistake load %.2f -> rhythm %.2f | feed:%s", q, k->paceQ,
           rw_mistake_load(k), k->rhythm, o ? buf : " none");
}

void rw_tick(AiCore *k, double dt)
{
    int p = k->player;
    if (p < 0 || !k->car[p].seen || dt <= 0) return;
    AiCar *pc = &k->car[p];
    double lap = playerLapS(k);
    if (k->playerPit) k->pitThisLap = 1;
    k->errLoad *= exp(-dt / (1.44 * lap));                      /* halves once a lap */
    /* a real loss of time: >= 1.0 s lost to your reference lap within 3 s (a spin, an off,
     * a big lock-up) - braking for a hairpin loses nothing against your own reference */
    {
        double d = ai_player_delta(k);
        if (d < -1e8 || k->playerPit) k->dN = 0;
        else {
            int n = (int)(sizeof k->dHist / sizeof k->dHist[0]);
            if (k->dN >= n) {
                double old = k->dHist[k->dI];
                if (d - old > 1000.0 && k->now - k->lostSpeedT > 6000.0) {
                    k->lostSpeedT = k->now;
                    k->lostFlag = 1;
                    if (k->now - k->aiFaultT > 4000.0 && k->now - k->contactT > 3000.0 && k->now - k->offT > 3000.0)
                        rw_event(k, 0.5, "lost time on your own");
                }
            }
            k->dHist[k->dI] = d; k->dI = (k->dI + 1) % n; if (k->dN < n) k->dN++;
        }
    }
    double q = pc->nLap > 0 ? k->paceQ : 0.6;                   /* first lap: neutral */
    double r = q * exp(-k->errLoad);
    k->rhythm += (r - k->rhythm) * clampd(dt / 5.0, 0.0, 1.0);

    /* leader among the AI, and the runaway rule */
    int lead = -1;
    for (int i = 0; i < k->nCars; i++)
        if (i != p && k->car[i].isAI && k->car[i].seen && (lead < 0 || k->car[i].D > k->car[lead].D)) lead = i;
    double leadGap = lead >= 0 && k->car[lead].D > pc->D ? ai_time_gap(k, lead, p) : -1.0;
    double vp = k->lapLen / lap;                                 /* your average speed, m/s */
    double slew = k->cfg.feedSlew / 100.0 * dt, fmax = k->cfg.feedMax / 100.0;

    for (int i = 0; i < k->nCars; i++) {
        AiCar *c = &k->car[i];
        if (i == p || !c->isAI || !c->seen) continue;
        double g = c->D - pc->D;                                 /* m, > 0: ahead of you */
        /* measured closing speed (m/s, + = you are closing), 6 s smoothing */
        if (c->feedValid && k->now > c->feedGapT) {
            double v = -(g - c->feedGapPrev) / ((k->now - c->feedGapT) / 1000.0);
            if (fabs(v) < 60.0) c->feedClose += (v - c->feedClose) * clampd(dt / 6.0, 0.0, 1.0);
        }
        int jump = c->feedValid && fabs(g - c->feedGapPrev) > 200.0;   /* lap wrap / reset */
        c->feedGapPrev = g; c->feedGapT = k->now; c->feedValid = 1;
        if (jump) c->feedClose = 0;
        double eff = 0.0;
        if (k->cfg.feed && g > 0 && g < k->lapLen && !c->finished && !pc->finished) {
            double share = i == lead ? 1.0 : k->cfg.feedAheadShare;
            double rh = k->rhythm;
            if (i == lead && leadGap > k->cfg.leaderRunaway && rh < k->cfg.leaderFeedMin) rh = k->cfg.leaderFeedMin;
            eff = share * rh;
        }
        double tgt;
        if (eff <= 0.0) tgt = 0.0;
        else {
            double want = k->cfg.feedRate * eff * g / lap;       /* m/s of closing wanted */
            /* integrate the shortfall (time constant ~20 s against the 6 s measurement smoothing) */
            tgt = c->feed + 0.05 * (want - c->feedClose) / (vp > 5.0 ? vp : 5.0) * dt;
            /* the loop may add at most half again the plain feed-forward share, so it
             * gives back the gap - it never makes up for time you are losing yourself */
            double ff = want / (vp > 5.0 ? vp : 5.0);
            if (tgt > 1.5 * ff) tgt = 1.5 * ff;
        }
        tgt = clampd(tgt, 0.0, fmax);
        c->feed += clampd(tgt - c->feed, -slew, slew);
        if (c->feed < 1e-5) c->feed = 0.0;
    }
    if (k->now - k->feedLogT > 30000.0 && lead >= 0 && k->car[lead].feed > 0.001) {
        k->feedLogT = k->now;
        k->log("feed: leader car %d %.0f m / %.1f s ahead, closing %.1f m/s, slowed %.1f%% (rhythm %.2f)", lead,
               k->car[lead].D - pc->D, leadGap, k->car[lead].feedClose, k->car[lead].feed * 100.0, k->rhythm);
    }
}

double rw_corner_mult(AiCore *k, int i)
{
    if (i < 0 || i >= k->nCars || i == k->player) return 1.0;
    return (1.0 - k->car[i].feed) * (1.0 + k->cfg.difficulty / 100.0);
}

double rw_throttle_mult(AiCore *k, int i)
{
    if (i < 0 || i >= k->nCars || i == k->player) return 1.0;
    double d = k->cfg.difficulty < 0 ? k->cfg.difficulty / 100.0 : 0.0;
    return clampd((1.0 - k->car[i].feed) * (1.0 + d), 0.7, 1.0);
}
