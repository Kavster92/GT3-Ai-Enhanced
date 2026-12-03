#include <stdarg.h>
/* Offline: a 40-lap race of tyre wear, pit calls and stint modes (tyres.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../src/core.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)
static int verbose;
static void lg(const char *f, ...) { if (!verbose) return; va_list a; va_start(a, f); printf("   "); vprintf(f, a); printf("\n"); va_end(a); }

static AiCore K;

int main(int argc, char **argv)
{
    verbose = argc > 1;
    memset(&K, 0, sizeof K);
    ai_default_config(&K.cfg); K.log = lg;
    int N = 15, L = 40;
    K.nCars = N; K.player = 0; K.totalLaps = L; K.lapLen = 3863.0;
    K.twValid = 1; K.twX0 = -6000; K.twX1 = 40000; K.twX2 = 70000; K.twX3 = 100000;
    printf("== wear curve: orange (level 64) at %.0f%%, pit levels %.0f..%.0f = %.0f%%..%.0f%%\n",
           ty_level_frac(&K, 64) * 100, K.cfg.pitLevelMin, K.cfg.pitLevelMax,
           ty_level_frac(&K, K.cfg.pitLevelMin) * 100, ty_level_frac(&K, K.cfg.pitLevelMax) * 100);
    double rawRate[16];
    srand(7);
    for (int i = 0; i < N; i++) {
        AiCar *c = &K.car[i];
        c->seen = 1; c->isAI = i != 0; c->grip = 1.0;
        c->wearMaxW = K.twX0 / K.twX3; c->tyMaxLap0 = c->wearMaxW;
        K.ch[i].hasId = 1;
        K.ch[i].A = rand() / (double)RAND_MAX; K.ch[i].B = rand() / (double)RAND_MAX;
        K.ch[i].C = rand() / (double)RAND_MAX; K.ch[i].R = 0.5;
        /* the game's own wear per lap: you slide, the AI barely does */
        rawRate[i] = i == 0 ? 0.036 : 0.008 + 0.006 * (rand() / (double)RAND_MAX);
    }
    int stops[16] = { 0 }, lastLapStop = 0, stopLap[16][8];
    double stopLevel[16][8];
    int modeSeen[3] = { 0 };
    for (int lap = 0; lap < L; lap++) {
        for (int q = 0; q < 4; q++) {                      /* quarter laps */
            for (int i = 0; i < N; i++) {
                AiCar *c = &K.car[i];
                c->countedLaps = lap; c->crossD = lap * K.lapLen; c->D = c->crossD + q * 0.25 * K.lapLen;
                double raw = rawRate[i] / 4.0;
                double m = i == 0 ? 1.0 : ty_wear_mult(&K, i);
                c->tyRawAcc += raw;
                double avgW = c->wearMaxW / 1.15;
                avgW += raw * m;
                c->wearMaxW = avgW * 1.15;
                c->grip = 1.0 - 0.3 * fmax(0, c->wearMaxW);
                if (i == 0) {                                /* you stop at orange */
                    if (ty_frac_level(&K, c->wearMaxW) >= 60 && L - lap > 2) {
                        ty_pit_state(&K, 0, 1); c->wearMaxW = K.twX0 / K.twX3; ty_pit_state(&K, 0, 0); stops[0]++;
                    }
                    continue;
                }
                int want = ty_pit_now(&K, i);
                if (want == 1) {
                    ty_pit_state(&K, i, 1);
                    if (stops[i] < 8) { stopLap[i][stops[i]] = lap + 1; stopLevel[i][stops[i]] = ty_frac_level(&K, c->wearMaxW); }
                    c->wearMaxW = K.twX0 / K.twX3;
                    ty_pit_state(&K, i, 0);
                    stops[i]++;
                    if (lap >= L - 1) lastLapStop++;
                }
            }
        }
        for (int i = 0; i < N; i++) {                      /* lap ends */
            AiCar *c = &K.car[i];
            c->nLap++; c->sumLap += 98000.0; c->lastLap = 98000.0; c->nClean = c->nLap; c->sumClean = c->sumLap;
            c->countedLaps = lap + 1; c->crossD = (lap + 1) * K.lapLen; c->D = c->crossD;
            ty_lap(&K, i, 0);
            if (i) modeSeen[K.car[i].tyMode + 1]++;
        }
    }
    printf("== 40 laps: you stop %d times\n", stops[0]);
    double sumMatch = 0; int nm = 0, maxS = 0, minS = 99;
    for (int i = 1; i < N; i++) {
        AiCar *c = &K.car[i];
        printf("   car %2d: game wear %.1f%%/lap -> match x%.2f (factor %.2f), pit level %.0f, %d stops", i, rawRate[i] * 100,
               c->tyMatch, c->tyFactor, c->tyThrLevel, stops[i]);
        for (int s = 0; s < stops[i] && s < 8; s++) printf(" [lap %d gauge %.0f]", stopLap[i][s], stopLevel[i][s]);
        printf(" %s\n", c->tyMode > 0 ? "PUSH" : c->tyMode < 0 ? "SAVE" : "normal");
        sumMatch += c->tyMatch * rawRate[i] / (rawRate[0] * c->tyFactor); nm++;
        if (stops[i] > maxS) maxS = stops[i];
        if (stops[i] < minS) minS = stops[i];
        for (int s = 0; s < stops[i] && s < 8; s++)
            CHECK(stopLevel[i][s] >= K.cfg.pitLevelMin - 2 && stopLevel[i][s] <= 120, "car %d stopped at gauge %.0f", i, stopLevel[i][s]);
    }
    printf("   wear match: AI per lap / (yours x factor) = %.2f on average; stops %d..%d; modes save/normal/push %d/%d/%d car-laps\n",
           sumMatch / nm, minS, maxS, modeSeen[0], modeSeen[1], modeSeen[2]);
    CHECK(fabs(sumMatch / nm - 1.0) < 0.1, "wear match off");
    CHECK(lastLapStop == 0, "a stop on the last lap");
    CHECK(maxS >= 1 && maxS - minS >= 1, "stops should vary by driver");
    CHECK(modeSeen[0] > 0 && modeSeen[2] > 0, "push and save both used");
    /* level <-> frac */
    for (double Lv = 0; Lv <= 127; Lv += 16) CHECK(fabs(ty_frac_level(&K, ty_level_frac(&K, Lv)) - Lv) < 1e-6, "level map %.0f", Lv);
    /* mistakes grow past orange */
    K.car[3].wearMaxW = ty_level_frac(&K, 50); double m1 = ty_mistake_mult(&K, 3);
    K.car[3].wearMaxW = ty_level_frac(&K, 100); double m2 = ty_mistake_mult(&K, 3);
    printf("   mistakes: gauge 50 x%.2f, gauge 100 x%.2f\n", m1, m2);
    CHECK(m1 == 1.0 && m2 > 1.5, "worn mistakes");
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
