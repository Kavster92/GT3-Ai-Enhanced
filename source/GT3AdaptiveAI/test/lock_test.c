/* Offline test: lap lock (cars ahead run your consistent lap, never faster than your fastest)
 * and the pack (cars behind close into a train once you're P2). */
#include "../src/core.h"
#include <stdio.h>
#include <stdarg.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

static int verbose = 0;
static void lg(const char *f, ...)
{
    char b[600]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a);
    if (verbose || strstr(b, "lock:") || strstr(b, "pack:")) printf("   log: %s\n", b);
}
AiCore K;
static double prof(double f)
{ return 1.0 - 0.6 * exp(-pow((f - 0.5) / 0.015, 2)) - 0.4 * exp(-pow((f - 0.8) / 0.01, 2)) - 0.3 * exp(-pow((f - 0.2) / 0.02, 2)); }

int main(void)
{
    const int N = 8; const double L = 5120.0;
    /* stock AI laps: car 1 (leader) much faster than you; cars 2..7 behind, spread out */
    double base[8] = { 0, 95.0, 99.5, 100.0, 100.5, 101.0, 101.5, 102.0 };
    /* your laps: 1 standing start, 2 contact, 3 98.2, 4 101.5, 5 98.9, 6 off, 7 98.6, then 98.5 */
    double plap[40] = { 0, 104.0, 99.0, 98.2, 101.5, 98.9, 99.5, 98.6 };
    for (int l = 8; l < 40; l++) plap[l] = 98.5;
    double D[8], ls[8], lastCross[8]; int lap[8];
    ai_default_config(&K.cfg); K.log = lg;
    if (getenv("NODIR")) K.cfg.director = 0;   /* pack-only check: no attacks */
    ai_reset(&K, N, 100, L, 0.0);
    D[0] = 0; for (int i = 1; i < N; i++) D[i] = -12.0 * i;
    D[1] = getenv("LEAD") ? -300.0 : 300.0;           /* the leader starts 300 m up the road (LEAD: you lead) */
    D[4] = -200.0;                                    /* so you run 2nd behind it */
    for (int i = 0; i < N; i++) { lap[i] = 0; ls[i] = 0; lastCross[i] = 0; }
    double norm = 0; for (int s = 0; s < 2000; s++) norm += 1.0 / prof(s / 2000.0); norm /= 2000.0;
    double t = 0, dt = 1000.0 / 60.0;
    double leaderLaps[40] = { 0 }; int nl1 = 0;
    printf("== lap lock: leader stock 95.0 s, you ~98.5 s; your laps: 2 contact, 4 slow, 6 off\n");
    while (lap[0] < 22 && t < 3600e3) {
        t += dt;
        for (int i = 0; i < N; i++) {
            if (i) ai_mark_ai(&K, i, t);
            double f = fmod(D[i] + 10 * L, L) / L, lt;
            if (i == 0) lt = plap[lap[0] < 40 ? (lap[0] < 1 ? 1 : lap[0]) : 39];
            else {
                lt = base[i] / (1.0 + (ai_corner_scale(&K, i, 0) - 1.0) * 0.7);
                lt /= (1.0 - (1.0 - ai_throttle_cap(&K, i)) * 0.3);
            }
            double v = L / lt * prof(f) * norm;
            if (t < 4000) v *= t / 4000.0;
            int out = (i == 0 && lap[0] == 6 && f > 0.4 && f < 0.41);
            D[i] += v * dt / 1000.0;
            int nl = (int)floor(D[i] / L) + 1;
            if (nl > lap[i]) {
                if (i == 1 && lap[i] >= 1 && nl1 < 40) leaderLaps[nl1++] = (t - lastCross[1]) / 1000.0;
                lap[i] = nl; ls[i] = t; lastCross[i] = t;
            }
            if (i == 0 && lap[0] == 2 && f > 0.3 && f < 0.3005) ai_impact(&K, 0, 0.4);   /* lap 2 contact */
            ai_sample(&K, i, t, lap[i], ls[i], fmod(D[i] + 10 * L, L), out);
        }
        ai_tick(&K, t);
    }
    printf("   leader lap times:");
    for (int a = 0; a < nl1; a++) printf(" %.1f", leaderLaps[a]);
    printf("\n");
    double mn = 1e9; for (int a = 10; a < nl1; a++) if (leaderLaps[a] < mn) mn = leaderLaps[a];
    printf("   after lap 10: leader's fastest lap %.2f s (ceiling %.2f s), target %.2f s\n", mn, K.lockFast / 1000.0, K.lockT / 1000.0);
    printf("   leader %+.0f m ahead of you at the end\n", D[1] - D[0]);
    /* the pack behind you */
    printf("== pack behind you (P%d): time gaps to the car in front\n", K.ov.position);
    int ord[8], n = 0; for (int i = 0; i < N; i++) ord[n++] = i;
    for (int a = 1; a < n; a++) { int v = ord[a], b = a - 1; while (b >= 0 && D[ord[b]] < D[v]) { ord[b + 1] = ord[b]; b--; } ord[b + 1] = v; }
    for (int a = 1; a < n; a++)
        printf("   P%d car %d: %.2f s behind car %d%s  chase %+.1f%% scale %.3f thr %.2f\n", a + 1, ord[a], ai_time_gap(&K, ord[a - 1], ord[a]), ord[a - 1], ord[a] == 0 ? " (you)" : "",
               K.car[ord[a]].chase * 100, ord[a] ? ai_corner_scale(&K, ord[a], -1) : 0, ord[a] ? ai_throttle_cap(&K, ord[a]) : 0);
    printf("   packOn %d pos %d eng %.2f behindPct %.1f pace %.3f\n", K.packOn, K.ov.position, K.eng, K.behindPct, K.pace);
    return 0;
}
