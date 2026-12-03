/* Offline test: reward feed, rhythm, mistake echo, victim laps, fixed mirror, hairpin braking. */
#include "../src/core.h"
#include <stdio.h>
#include <stdarg.h>
#include <math.h>
#include <string.h>

static int quiet = 1, nLost = 0, nRM = 0;
static void lg(const char *f, ...)
{
    char b[600]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a);
    if (strstr(b, "lost time on your own")) nLost++;
    if (strstr(b, "race master:")) nRM++;
    if (!quiet || strstr(b, "rhythm: lap") ) { if (!quiet) printf("   log: %s\n", b); }
}
AiCore K;

/* speed factor along the lap: a hairpin at 50 % (speed down to 35 %), a chicane at 80 % */
static double prof(double f)
{
    double h = 1.0 - 0.65 * exp(-pow((f - 0.5) / 0.015, 2)) - 0.4 * exp(-pow((f - 0.8) / 0.01, 2));
    return h;
}

/* mode: 0 clean consistent player, 1 messy player (off + 2 s every lap), feedOn */
static void race(int mode, int feedOn, int laps, double *gapOut, double *rhythmOut, int verbose)
{
    const int N = 6; const double L = 5120.0;
    /* AI stock laps: leader-to-be 97.5 s, the rest 100..102 s; player 100 s */
    double base[6] = { 0, 97.5, 100.5, 101.0, 101.5, 102.0 };
    double D[6]; int lap[6]; double ls[6];
    ai_default_config(&K.cfg); K.log = lg; quiet = 1;
    K.cfg.feed = feedOn; K.cfg.finishTargeting = 0;   /* isolate the feed */
    ai_reset(&K, N, laps, L, 0.0);
    for (int i = 0; i < N; i++) { D[i] = -(N - i) * 8.0; lap[i] = 0; ls[i] = 0; }
    D[0] = -N * 8.0 - 30.0;
    if (mode == 2) { base[1] = 100.0; D[1] = 800.0; }   /* leader 800 m up the road, same stock pace */
    double norm = 0; for (int s = 0; s < 1000; s++) norm += 1.0 / prof(s / 1000.0); norm /= 1000.0;
    double t = 0, dt = 1000.0 / 60.0, offUntil = -1;
    int lastLapSeen = 0;
    nLost = 0; nRM = 0;
    while (lap[0] <= laps && t < 7200e3) {
        t += dt;
        for (int i = 0; i < N; i++) {
            if (i) ai_mark_ai(&K, i, t);
            double f = fmod(D[i] + 10 * L, L) / L;
            double lt;
            if (i == 0) lt = 100.0;
            else {
                lt = base[i] / (1.0 + (ai_corner_scale(&K, i, 0) - 1.0) * 0.7);
                lt /= (1.0 - (1.0 - ai_throttle_cap(&K, i)) * 0.3);
            }
            double v = L / lt * prof(f) * norm;
            if (t < 4000) v *= t / 4000.0;
            int out = 0;
            if (i == 0 && mode == 1) {
                if (lap[0] >= 2 && f > 0.3 && f < 0.31 && offUntil < t - 20000) offUntil = t + 2500;
                if (t < offUntil) { v *= 0.2; out = 1; }
            }
            D[i] += v * dt / 1000.0;
            int nl = (int)floor(D[i] / L) + 1;
            if (nl > lap[i]) { lap[i] = nl; ls[i] = t; }
            ai_sample(&K, i, t, lap[i], ls[i], fmod(D[i] + 10 * L, L), out);
        }
        ai_tick(&K, t);
        if (lap[0] != lastLapSeen) {
            lastLapSeen = lap[0];
            int lead = 1; for (int i = 2; i < N; i++) if (D[i] > D[lead]) lead = i;
            if (verbose && lap[0] >= 2)
                printf("   lap %2d: leader car %d %+6.0f m (%5.1f s), feed %4.1f%%, rhythm %.2f, mistake load %.2f, P%d\n",
                       lap[0] - 1, lead, D[lead] - D[0], ai_time_gap(&K, lead, 0), K.car[lead].feed * 100.0, K.rhythm,
                       rw_mistake_load(&K), K.ov.position);
        }
    }
    int lead = 1; for (int i = 2; i < N; i++) if (D[i] > D[lead]) lead = i;
    *gapOut = D[lead] - D[0]; *rhythmOut = K.rhythm;
}

int main(void)
{
    double g0, g1, g2, r0, r1, r2;
    printf("== clean, consistent player (100 s laps), leader 2.5 s/lap faster, 20 laps\n");
    printf("-- feed OFF\n"); race(0, 0, 20, &g0, &r0, 1);
    printf("-- feed ON\n");  race(0, 1, 20, &g1, &r1, 1);
    printf("   hairpin braking flagged as a mistake: %d times (want 0)\n", nLost);
    printf("== leader starts 800 m ahead, same stock pace as you (clean, consistent)\n");
    printf("-- feed OFF\n"); race(2, 0, 12, &g0, &r0, 1);
    printf("-- feed ON (target: gap x0.85 per lap)\n"); race(2, 1, 12, &g0, &r0, 1);
    printf("== messy player (off course and ~2 s lost every lap), feed ON\n");
    race(1, 1, 20, &g2, &r2, 1);
    int rmMessy = nRM;
    race(0, 1, 20, &g1, &r1, 0); int rmClean = nRM;
    printf("== summary\n");
    printf("   leader gap after 20 laps: feed off %+.0f m, clean feed on %+.0f m, messy feed on %+.0f m\n", g0, g1, g2);
    printf("   final rhythm: clean %.2f, messy %.2f\n", r1, r2);
    printf("   AI race-master errors in the race: clean drive %d, messy drive %d\n", rmClean, rmMessy);

    /* victim: an AI car runs into the back of you -> lap stays clean */
    {
        ai_default_config(&K.cfg); K.log = lg; quiet = 1;
        ai_reset(&K, 2, 5, 4000, 0); K.player = 0; K.car[1].isAI = 1;
        K.car[0].seen = K.car[1].seen = 1; K.car[0].D = 1000; K.car[1].D = 996; K.car[1].closingKmh = -20;
        K.now = 10000; ai_impact(&K, 0, 0.9);
        printf("== AI hits you from behind: your lap %s, mistake load %.2f (want clean, 0)\n",
               K.car[0].dirty ? "UNCLEAN" : "clean", rw_mistake_load(&K));
        K.now = 30000; K.car[1].D = 1004; K.car[1].closingKmh = 20; K.car[1].stewardNext = 0;
        ai_impact(&K, 0, 0.9);
        printf("   you hit it from behind: your lap %s, mistake load %.2f (want unclean, >0)\n",
               K.car[0].dirty ? "UNCLEAN" : "clean", rw_mistake_load(&K));
    }
    /* fixed mirror */
    {
        MirrorZoom z; memset(&z, 0, sizeof z); ai_default_config(&K.cfg); K.cfg.mirrorZoom = 2;
        float pos[2][2] = { { 0, 0 }, { -25, 0 } }; int valid[2] = { 1, 1 };
        double tanH0 = tan(64.0 / 57.2958);
        double m = mirror_zoom_step(&K, &z, tanH0, (const float (*)[2])pos, valid, 2, 0, 0.016);
        printf("== mirror fixed: x%.2f -> %.0f deg across (game 128)\n", m, 2 * atan(tanH0 / m) * 57.2958);
    }
    return 0;
}
