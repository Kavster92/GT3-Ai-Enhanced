/* Offline simulation of the controller: synthetic race, no game needed. */
#include "../src/core.h"
#include <stdio.h>
#include <stdarg.h>
#include <math.h>

static int quiet = 0;
static void lg(const char *f, ...) { if (quiet) return; va_list a; va_start(a, f); printf("   log: "); vprintf(f, a); printf("\n"); va_end(a); }

AiCore K;
int chaseOverride = -1, traceLead = 0;

/* returns finish gap (best AI - player) in seconds */
static double race(int laps, double playerLap, int slowLap, double slowExtra, int verbose)
{
    const int N = 8; const double L = 4000.0, zero = 60.0;
    double base[8] = {0, 101, 100, 102.5, 99.5, 103, 101.5, 100.5};
    double D[8], fin[8]; int lap[8]; double lapStart[8];
    ai_default_config(&K.cfg); K.cfg.climbOnly = 0; K.log = lg; quiet = !verbose;
    if (chaseOverride >= 0) K.cfg.chaseCars = chaseOverride;
    ai_reset(&K, N, laps, L, 0.0);
    for (int i = 0; i < N; i++) { D[i] = -i * 8.0 - 20.0; lap[i] = 0; fin[i] = -1; lapStart[i] = 0; }
    D[0] = -N * 8.0 - 20.0;               /* player starts last */
    double t = 0, dt = 1000.0 / 60.0;
    while (t < 3600e3) {
        t += dt;
        int done = 1;
        for (int i = 0; i < N; i++) {
            if (fin[i] >= 0) continue;
            done = 0;
            if (i) ai_mark_ai(&K, i, t);
            double lt;
            if (i == 0) {
                int curLap = (int)floor((D[0] + zero) / L);
                lt = playerLap + (curLap == slowLap ? slowExtra : 0);
            } else lt = base[i] / (1.0 + (ai_corner_scale(&K, i, 0) - 1.0) * 0.7) / ai_time_scale(&K, i);
            if (i && K.pace < 1) lt /= (1.0 - (1.0 - ai_throttle_cap(&K, i)) * 0.3);
            double v = L / lt;  /* m/s average */
            if (t < 4000) v *= t / 4000.0;   /* standing start */
            D[i] += v * dt / 1000.0;
            int nl = (int)floor((D[i] + zero) / L) + 1;
            if (nl > lap[i]) { lap[i] = nl; lapStart[i] = t; if (nl - 1 >= laps) fin[i] = t; }
            double ld = fmod(D[i] + 10 * L, L);
            ai_sample(&K, i, t, lap[i], lapStart[i], ld, 0);
        }
        ai_tick(&K, t);
        if (traceLead && t - K.leadT > -2000 && t - K.leadT < 9000 && fmod(t, 500.0) < dt)
            printf("   t+%.1f s  P%d  car-behind boost: ", (t - K.leadT) / 1000.0, K.ov.position), printf("%+.1f%%  field %+.1f%%\n", ai_boost_pct(&K, K.ov.rival), ai_boost_pct(&K, -1));
        if (done) break;
    }
    double best = 1e18; for (int i = 1; i < N; i++) if (fin[i] < best) best = fin[i];
    double gap = (best - fin[0]) / 1000.0;
    printf("laps=%2d playerLap=%.1f slowLap=%d(+%.0fs): player %.2f s, best AI %.2f s, gap %+.2f s, final pace %.4f\n",
           laps, playerLap, slowLap, slowExtra, fin[0] / 1000.0, best / 1000.0, gap, K.pace);
    return gap;
}

static void blockTest(void)
{
    ai_default_config(&K.cfg); K.cfg.climbOnly = 0; K.log = lg; quiet = 1;
    ai_reset(&K, 2, 5, 4000, 0);
    K.player = 0; K.car[1].isAI = 1;
    /* AI ahead by 15 m, player 1.5 m to the left, closing slowly (6 km/h) */
    double t = 0, gap = 15.0, closing = 6.0 / 3.6;
    printf("block test (closing 6 km/h, player 1.5 m left, 15 m behind):\n");
    for (int s = 0; s < 240; s++) {
        t += 1000.0 / 60;
        gap -= closing / 60.0;
        K.now = t;
        ai_sample(&K, 0, t, 1, 0, 1000.0, 0);
        K.car[0].D = 1000.0; K.car[1].D = 1000.0 + gap;
        ai_sample(&K, 1, t, 1, 0, 1000.0 + gap, 0); K.car[1].D = 1000.0 + gap;
        double lat = 1.5 - K.car[1].blockOff;            /* player stays on his own line */
        double off = ai_block_offset(&K, 1, 30.0, 0.0, -gap, lat, t * 0.03, 0, 0);
        if (s % 40 == 39) printf("  t=%.2fs gap=%.1fm closing=%.1fkm/h offset=%.2fm\n", t / 1000, gap, K.car[1].closingKmh, off);
    }
    printf("block test (closing 20 km/h):\n");
    ai_reset(&K, 2, 5, 4000, 0); K.player = 0; K.car[1].isAI = 1;
    t = 0; gap = 20.0; closing = 20.0 / 3.6;
    for (int s = 0; s < 120; s++) {
        t += 1000.0 / 60; gap -= closing / 60.0; K.now = t;
        ai_sample(&K, 0, t, 1, 0, 1000.0, 0); K.car[0].D = 1000.0;
        ai_sample(&K, 1, t, 1, 0, 1000.0 + gap, 0); K.car[1].D = 1000.0 + gap;
        double off = ai_block_offset(&K, 1, 30.0, 0.0, -gap, 1.5, t * 0.03, 0, 0);
        if (s % 30 == 29) printf("  t=%.2fs gap=%.1fm closing=%.1fkm/h offset=%.2fm\n", t / 1000, gap, K.car[1].closingKmh, off);
    }
    printf("block test (player 4 m left -> capped at car width):\n");
    ai_reset(&K, 2, 5, 4000, 0); K.player = 0; K.car[1].isAI = 1; t = 0; gap = 12;
    double off = 0;
    for (int s = 0; s < 300; s++) {
        t += 1000.0 / 60; K.now = t;
        ai_sample(&K, 0, t, 1, 0, 1000.0, 0); K.car[0].D = 1000.0;
        ai_sample(&K, 1, t, 1, 0, 1000.0 + gap, 0); K.car[1].D = 1000.0 + gap;
        off = ai_block_offset(&K, 1, 30.0, 0.0, -gap, 4.0 - K.car[1].blockOff, t * 0.03, 0, 0);
    }
    printf("  settled offset %.2f m (car width %.1f)\n", off, K.cfg.carWidth);
}

/* chase/lead test: 5-lap race, AI starts `start` m ahead (negative = behind), player speed
 * factor vs AI. Prints meter, trend and distance at 25%, 50%, 75% of the race. */
static void meterTest(const char *name, double start, double pf)
{
    ai_default_config(&K.cfg); K.cfg.climbOnly = 0; K.log = lg; quiet = 1;
    ai_reset(&K, 2, 5, 4000, 0);
    double Dp = 100, Da = 100 + start, t = 0;
    int lp = 0, la = 0, mark = 1; double sp = 0, sa = 0;
    printf("  %-34s", name);
    for (int s = 0; s < 60 * 1200; s++) {
        t += 1000.0 / 60;
        ai_mark_ai(&K, 1, t);
        double vp = (fmod(Dp, 1000) < 400 ? 40 : 70) * pf, va = (fmod(Da, 1000) < 400 ? 40 : 70);
        Dp += vp / 60; Da += va / 60;
        int nlp = (int)(Dp / 4000), nla = (int)(Da / 4000);
        if (nlp != lp) { lp = nlp; sp = t; }
        if (nla != la) { la = nla; sa = t; }
        ai_sample(&K, 0, t, lp, sp, fmod(Dp, 4000), 0);
        ai_sample(&K, 1, t, la, sa, fmod(Da, 4000), 0);
        ai_tick(&K, t);
        if (Dp > 5 * 4000 + 100) break;
        double frac = (Dp - 100) / 20000.0;
        if (mark <= 3 && frac >= mark * 0.25) {
            printf(" | %3.0f%% %-7s %5.0fm", K.ov.meter * 100,
                   K.ov.trend > 0 ? "OPENING" : K.ov.trend < 0 ? "CLOSING" : "HOLDING", K.ov.distToTarget);
            mark++;
        }
    }
    printf("\n");
}

/* player laps at 100 s, then a lap at the given time: report the glow during that lap */
static void pushTest(double fastLap)
{
    ai_default_config(&K.cfg); K.cfg.climbOnly = 0; K.log = lg; quiet = 1;
    ai_reset(&K, 2, 10, 4000, 0);
    double D = 10, t = 0, maxPush = 0, endPush = 0; int lap = 1;
    while (lap <= 5) {
        t += 1000.0 / 60; ai_mark_ai(&K, 1, t);
        double lt = lap == 4 ? fastLap : 100.0;
        double v = (fmod(D, 1000) < 400 ? 0.7 : 1.2) * 4000.0 / lt / 0.98;   /* corners+straights */
        D += v / 60;
        int nl = 1 + (int)(D / 4000);
        if (nl != lap) lap = nl;
        ai_sample(&K, 0, t, lap, t, fmod(D, 4000), 0);
        ai_sample(&K, 1, t, lap, t, fmod(D + 50, 4000), 0);
        ai_tick(&K, t);
        if (lap == 4 && K.ov.push > maxPush) maxPush = K.ov.push;
        if (lap == 4) endPush = K.ov.push;
    }
    printf("  lap at %.1f s vs 100.0 avg (%.1f%% quicker): glow max %.2f, at lap end %.2f\n",
           fastLap, (100.0 / fastLap - 1) * 100, maxPush, endPush);
}

/* pressure: AI drives along +x at 30 m/s; `turn(t)` gives the look-ahead angle (rad, + = left).
 * gapFn(t) = AI distance ahead of the player (m); player lateral = latP (m, + = left). */
typedef double (*fnt)(double);
static double pressRun(fnt gapFn, fnt turn, double latP, double T, double printEvery, const char *tag)
{
    double t0 = K.now, t = K.now, ax = 0, off = 0, next = printEvery;
    while (t - t0 < T * 1000) {
        t += 1000.0 / 60; K.now = t; ax += 0.5;
        double gap = gapFn((t - t0) / 1000.0);
        ai_sample(&K, 0, t, 1, 0, 1000.0, 0); K.car[0].D = 1000.0;
        ai_sample(&K, 1, t, 1, 0, 1000.0 + gap, 0); K.car[1].D = 1000.0 + gap;
        double a = turn((t - t0) / 1000.0);
        double vx = 30 * cos(a), vy = 30 * sin(a);
        /* player relative position in the AI frame: behind/ahead by gap, lateral latP */
        double px = -gap, py = latP - K.car[1].blockOff;
        off = ai_block_offset(&K, 1, vx, vy, px, py, ax, 0, 0);
        if (printEvery > 0 && (t - t0) / 1000.0 >= next) {
            printf("    %-22s t=%4.1fs gap=%6.1fm turn=%+.2f press=%.2f block=%+.2fm wide=%+.2fm total=%+.2fm\n",
                   tag, (t - t0) / 1000, gap, a, K.car[1].pLevel, K.car[1].blockOff, K.car[1].wideOff, off);
            next += printEvery;
        }
    }
    return off;
}
static double g8(double t) { (void)t; return 8.0; }
static double g14(double t) { (void)t; return 14.0; }
static double straight(double t) { (void)t; return 0.0; }
static double leftTurn(double t) { return t < 3.0 ? 0.0 : 0.25; }
static double turnThenExit(double t) { return t < 1.0 ? 0.0 : t < 3.0 ? 0.30 : t < 5.0 ? 0.30 * (5.0 - t) / 2.0 : 0.0; }
static double slipGap(double t) { return t < 3.0 ? 8.0 - 3.0 * t : -1.0 - 1.5 * (t - 3.0) + (t > 8 ? 2.5 * (t - 8.0) : 0); }

static void pressureTest(void)
{
    ai_default_config(&K.cfg); K.log = lg; quiet = 0;
    printf("pressure trigger (AI 8 m ahead, then 14 m):\n");
    ai_reset(&K, 2, 5, 4000, 0); K.player = 0; K.car[1].isAI = 1;
    pressRun(g8, straight, 0.0, 1.4, 0, ""); printf("    after 1.4 s at 8 m: pressure %d\n", K.car[1].pressure);
    pressRun(g8, straight, 0.0, 0.3, 0, ""); printf("    after 1.7 s at 8 m: pressure %d\n", K.car[1].pressure);
    ai_reset(&K, 2, 5, 4000, 0); K.player = 0; K.car[1].isAI = 1;
    pressRun(g14, straight, 0.0, 3.0, 0, ""); printf("    3 s at 14 m: pressure %d\n", K.car[1].pressure);

    printf("cover the inside (pressure on, player 1.2 m to the RIGHT, left turn from t=3 s):\n");
    ai_reset(&K, 2, 5, 4000, 0); K.player = 0; K.car[1].isAI = 1;
    pressRun(g8, leftTurn, -1.2, 6.0, 1.0, "block");
    printf("run wide on exit (no player behind: 14 m ahead after pressure built at 8 m):\n");
    int wides = 0;
    for (int e = 0; e < 200; e++) {
        ai_reset(&K, 2, 5, 4000, 0); K.player = 0; K.car[1].isAI = 1; quiet = 1;
        pressRun(g8, straight, 0.0, 2.0, 0, "");
        K.car[1].episode = e;
        double mx = 0, t0 = K.now;
        double t = t0, ax = 0;
        for (int s2 = 0; s2 < 6 * 60; s2++) {
            t += 1000.0 / 60; K.now = t; ax += 0.5;
            double tt = (t - t0) / 1000.0, a = turnThenExit(tt);
            ai_sample(&K, 0, t, 1, 0, 1000.0, 0); K.car[0].D = 1000.0;
            ai_sample(&K, 1, t, 1, 0, 1008.0, 0); K.car[1].D = 1008.0;
            K.car[1].gapPrev = 30.0;           /* player out of blocking range */
            ai_block_offset(&K, 1, 30 * cos(a), 30 * sin(a), -30, 0, ax, 0, 0);
            if (K.car[1].wideOff < mx) mx = K.car[1].wideOff;
        }
        if (mx < -0.05) wides++;
        if (e < 6) printf("    corner %d: max outward %.2f m%s\n", e, -mx, mx < -0.05 ? "  (ran wide)" : "");
    }
    printf("    %d of 200 corners run wide (setting 50%%)\n", wides);
    quiet = 0;
    printf("slipstream attack (player passes at 2.7 s, AI tucks in, then closes from t=8 s):\n");
    ai_reset(&K, 2, 5, 4000, 0); K.player = 0; K.car[1].isAI = 1;
    pressRun(g8, straight, 0.0, 2.0, 0, "");
    pressRun(slipGap, straight, 1.0, 11.0, 1.0, "slip");
}

/* indicators: car 1 close ahead (pressure); car 2 behind, in/out of your wake per the game's
 * model: level += 2/s while in the wake, -= 0.5/s after (DynParams 10/5, 10/20) */
static double lvl2;
static void indRun(double g1, int inWake, double T, double printEvery)
{
    double t0 = K.now, t = t0, next = printEvery;
    while (t - t0 < T * 1000) {
        t += 1000.0 / 60; K.now = t;
        ai_mark_ai(&K, 1, t); ai_mark_ai(&K, 2, t);
        ai_sample(&K, 0, t, 1, 0, 1000.0, 0); K.car[0].D = 1000.0;
        ai_sample(&K, 1, t, 1, 0, 1000.0 + g1, 0); K.car[1].D = 1000.0 + g1;
        ai_sample(&K, 2, t, 1, 0, 980.0, 0); K.car[2].D = 980.0;
        lvl2 += inWake ? 2.0 / 60 : -0.5 / 60; if (lvl2 > 1) lvl2 = 1; if (lvl2 < 0) lvl2 = 0;
        ai_slip_sample(&K, 2, inWake ? 0.6 : 0.0, lvl2);
        ai_tick(&K, t);
        if (printEvery > 0 && (t - t0) / 1000.0 >= next - 1e-9) {
            static const char *gn[4] = { "-", "WEAK", "MEDIUM", "STRONG" };
            printf("    %s t=%.2fs level=%.2f  slipstream: %s\n", inWake ? "in wake " : "left it ",
                   (t - t0) / 1000.0, lvl2, K.ov.slipCar >= 0 ? gn[K.ov.slipGrade] : "off");
            next += printEvery;
        }
    }
}
static void indicatorTest(void)
{
    ai_default_config(&K.cfg); K.cfg.climbOnly = 0; K.log = lg; quiet = 1; lvl2 = 0;
    ai_reset(&K, 3, 5, 4000, 0); K.player = 0; K.car[1].isAI = K.car[2].isAI = 1; K.calibrated = 1;
    printf("indicators:\n");
    indRun(60, 0, 2.0, 0);
    printf("    car 1 far: pressured=%d\n", K.ov.nPressured);
    indRun(6, 0, 2.0, 0);
    printf("    car 1 at 6 m for 2 s: pressured=%d (car %d)\n", K.ov.nPressured, K.ov.pressuredCar);
    indRun(6, 1, 0.75, 0.25);
    indRun(6, 0, 2.5, 0.5);
}

int main(void)
{
    printf("push glow test (threshold 0.5%%):\n");
    pushTest(100.0); pushTest(99.7); pushTest(99.4); pushTest(99.0); pushTest(98.0); pushTest(101.0);
    printf("\n");
    printf("overlay meter test (AI 200 m ahead; ~1%% faster = catch at the flag):\n");
    meterTest("you same pace", 200, 1.0);
    meterTest("you 1% faster (just short)", 200, 1.01);
    meterTest("you 1.8% faster (catch at 75%)", 200, 1.018);
    meterTest("you 4% faster (can ease off)", 200, 1.04);
    meterTest("you 3% slower (losing)", 200, 0.97);
    meterTest("leading by 200 m, same pace", -200, 1.0);
    meterTest("leading, AI 3% faster (danger)", -200, 0.97);
    meterTest("leading, AI 1% faster (holds)", -200, 0.99);
    printf("\n");
    race(5, 96.0, -1, 0, 1);
    printf("\n");
    race(3, 96.0, -1, 0, 0);
    race(10, 96.0, -1, 0, 0);
    race(20, 96.0, -1, 0, 0);
    race(10, 96.0, 5, 12, 0);
    race(10, 100.0, -1, 0, 0);
    race(10, 104.0, -1, 0, 0);
    printf("\n");
    blockTest();
    printf("\n");
    pressureTest();
    printf("\n");
    indicatorTest();
    return 0;
}
