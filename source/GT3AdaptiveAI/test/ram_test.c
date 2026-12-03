/* Offline test (2026-12-02 d): an AI rear-end is not "hit the wall"; being hit keeps your lap a
 * lock candidate; the lock falls back to all laps in a busy pack; the no-ram zone. */
#include "../src/core.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>

static int nWall = 0, nLock = 0;
static void lg(const char *f, ...)
{
    char b[600]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a);
    if (strstr(b, "hit the wall")) nWall++;
    if (strstr(b, "lock:")) { nLock++; printf("   log: %s\n", b); }
}
AiCore K;
static int fails = 0;
#define CHECK(c, m) do { if (c) printf("   ok   %s\n", m); else { printf("   FAIL %s\n", m); fails++; } } while (0)

int main(void)
{
    ai_default_config(&K.cfg); K.log = lg;
    ai_reset(&K, 3, 40, 4000, 0); K.player = 0;
    for (int i = 0; i < 3; i++) { K.car[i].seen = 1; K.car[i].isAI = i != 0; K.car[i].nLap = 3; }
    K.car[0].D = 1000; K.car[1].D = 996; K.car[1].closingKmh = -25; K.car[2].D = 2000;

    printf("== AI rear-ends you; the game also reports a wall crash for the same hit\n");
    K.now = 10000; ai_impact_ex(&K, 0, 0.9, 1, 1); ai_impact_ex(&K, 0, 0.9, 0, -1);
    CHECK(nWall == 0, "no 'hit the wall' for the same hit");
    CHECK(rw_mistake_load(&K) < 0.01, "no mistake load for being hit");
    CHECK(!K.lapContact, "your lap stays a lock candidate");
    CHECK(!K.car[0].dirty, "your lap stays clean");

    printf("== a real wall, nobody near\n");
    K.car[1].D = 900; K.now = 20000; ai_impact_ex(&K, 0, 0.9, 0, -1);
    CHECK(nWall == 1, "'hit the wall' logged");
    CHECK(K.lapContact, "the lap is not a lock candidate");

    printf("== lock fallback: contact on every lap 2..10\n");
    ai_reset(&K, 3, 40, 4000, 0); K.player = 0;
    double laps[11] = { 0, 104, 95.4, 95.0, 97.0, 98.6, 93.4, 97.1, 95.9, 95.6, 98.5 };
    for (int n = 1; n <= 10; n++) { K.car[0].nLap = n; K.lapContact = n >= 2; lk_lap(&K, laps[n] * 1000.0, 1); }
    CHECK(K.lockFixed, "lock fixed at lap 10 from the closest laps");
    printf("   target %.3f s, ceiling %.3f s\n", K.lockT / 1000.0, K.lockFast / 1000.0);

    printf("== no-ram zone\n");
    ai_reset(&K, 2, 40, 4000, 0); K.player = 0;
    K.car[0].seen = K.car[1].seen = 1; K.car[1].isAI = 1; K.car[0].isAI = 0;
    K.car[0].D = 1000; K.car[1].D = 985; K.car[1].closingKmh = -20;   /* 15 m back, catching at 20 km/h */
    K.car[1].hunt = 0.17; K.car[1].chase = 0.08; K.car[1].ramT = 0;
    K.now = 30000; K.car[1].ramT = K.now;
    double before = 1.0;
    double s = ai_corner_scale(&K, 1, -1), cap = ai_throttle_cap(&K, 1);
    printf("   corner x%.3f, throttle cap %.2f while ramming\n", s, cap);
    CHECK(cap <= 0.86, "throttle lifted");
    (void)before;
    return fails ? 1 : 0;
}
