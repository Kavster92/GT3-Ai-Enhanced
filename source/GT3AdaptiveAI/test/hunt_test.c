/* hunt / anti-gloat / trend: synthetic field, player leading */
#include <stdarg.h>
#include <stdio.h>
#include <math.h>
#include "../src/core.h"
static void lg(const char *f, ...) { va_list a; va_start(a, f); printf("    "); vprintf(f, a); printf("\n"); va_end(a); }
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)
int main(void)
{
    static AiCore K; AiCore *k = &K;
    ai_default_config(&k->cfg); k->log = lg;
    ai_reset(k, 7, 20, 4000.0, 0.0);
    k->player = 0;
    for (int i = 0; i < 7; i++) { k->car[i].seen = 1; k->car[i].isAI = i != 0; k->car[i].lastAITime = 1e12; }
    /* player 1200 m clear of the field (anti-gloat), cars 1..6 spread behind */
    double v = 50.0, t = 0;
    for (int step = 0; step < 400; step++) {
        t += 250.0;
        k->car[0].D = 10000 + v * t / 1000.0;
        for (int i = 1; i < 7; i++) k->car[i].D = k->car[0].D - 1200 - 20 * i;
        ai_tick(k, t);
    }
    CHECK(k->antiGloat == 1, "anti-gloat on at 1200 m");
    CHECK(fabs(k->car[1].hunt - k->cfg.huntMax / 100.0) < 0.01, "car 1 at max hunt (%.3f)", k->car[1].hunt);
    printf("  far: hunt car1 %.3f, time scale %.3f, boost %+.1f%%, trend %d\n", k->car[1].hunt, ai_time_scale(k, 1), ai_boost_pct(k, 1), k->ov.trend);
    CHECK(k->ov.trend == 0, "steady gap -> HOLDING");
    /* the field closes in: car 1 at 10 m, five cars within 100 m -> anti-gloat off, car 1 faded */
    for (int step = 0; step < 120; step++) {
        t += 250.0;
        k->car[0].D = 10000 + v * t / 1000.0;
        double back = 1200 - (1200 - 10) * (step + 1) / 120.0;
        for (int i = 1; i < 7; i++) k->car[i].D = k->car[0].D - back - 12 * (i - 1);
        ai_tick(k, t);
        if (step == 60) { printf("  closing: trend %d\n", k->ov.trend); CHECK(k->ov.trend == -1, "gap shrinking -> CLOSING"); }
    }
    for (int step = 0; step < 20; step++) { t += 250.0; k->car[0].D = 10000 + v * t / 1000.0;
        for (int i = 1; i < 7; i++) k->car[i].D = k->car[0].D - 10 - 12 * (i - 1); ai_tick(k, t); }
    CHECK(k->antiGloat == 0, "anti-gloat off with 5 cars within 100 m");
    printf("  near: car1 (10 m) %.3f car2 (22 m) %.3f car6 (70 m) %.3f\n", k->car[1].hunt, k->car[2].hunt, k->car[6].hunt);
    /* fade 40 m -> 10 m (2026-12-02 d, was 15 -> 3) */
    CHECK(k->car[1].hunt < 0.01, "car 1 at 10 m faded out");
    CHECK(k->car[2].hunt < 0.12 && k->car[2].hunt > 0.0, "car 2 at 22 m partly faded");
    CHECK(k->car[4].hunt > 0.16, "car 4 at 46 m full (%.3f)", k->car[4].hunt);
    /* car 1 at 2 m: none */
    for (int step = 0; step < 20; step++) { t += 250.0; k->car[0].D = 10000 + v * t / 1000.0; k->car[1].D = k->car[0].D - 2; ai_tick(k, t); }
    CHECK(k->car[1].hunt == 0.0, "car 1 at 2 m: no advantage (%.3f)", k->car[1].hunt);
    /* you lose the lead: off */
    for (int step = 0; step < 40; step++) { t += 250.0; k->car[0].D = 10000 + v * t / 1000.0; k->car[1].D = k->car[0].D + 30; ai_tick(k, t); }
    CHECK(k->car[2].hunt == 0.0, "not leading: hunt off (%.3f)", k->car[2].hunt);
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
