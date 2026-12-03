/* Offline tests for the character layer (character.c) on top of the controller. */
#include "../src/core.h"
#include <stdio.h>
#include <stdarg.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

static AiCore K;
static int quiet = 1;
static int nlog;
static char lastlog[256];
static void lg(const char *f, ...)
{
    va_list a; va_start(a, f); vsnprintf(lastlog, sizeof lastlog, f, a); va_end(a);
    nlog++;
    if (!quiet) printf("      log: %s\n", lastlog);
}
static unsigned fnv(const char *s) { unsigned h = 2166136261u; for (; *s; s++) { h ^= (unsigned char)*s; h *= 16777619u; } return h; }

static const char *MODELS[] = { "NISSAN SKYLINE GT-R V-SPEC", "HONDA NSX TYPE R", "MAZDA RX-7 SPIRIT R",
    "TOYOTA SUPRA RZ", "MITSUBISHI LANCER EVO VI", "SUBARU IMPREZA WRX", "PORSCHE 911 GT2",
    "ASTON MARTIN VANTAGE", "CHEVROLET CORVETTE Z06", "TVR GRIFFITH 500", "LOTUS ELISE", "BMW M3 GT" };

static void setup(int n)
{
    ai_default_config(&K.cfg); K.cfg.climbOnly = 0; K.log = lg;
    ai_reset(&K, n, 10, 4000, 0);
    for (int i = 0; i < n; i++) {
        chr_identity(&K, i, fnv(MODELS[i % 12]));
        if (i) K.car[i].isAI = 1;
    }
    K.player = 0;
}

/* advance all cars: player at Dp, AI i at Dp + gaps[i], lateral offsets */
static void step(double t, double Dp, const double *gaps, int n, int pOut)
{
    K.now = t;
    for (int i = 1; i < n; i++) ai_mark_ai(&K, i, t);
    ai_sample(&K, 0, t, 1 + (int)(Dp / 4000), 0, fmod(Dp, 4000), pOut); K.car[0].D = Dp;
    for (int i = 1; i < n; i++) {
        double D = Dp + gaps[i];
        ai_sample(&K, i, t, 1 + (int)(D / 4000), 0, fmod(D + 40000, 4000), 0); K.car[i].D = D;
        K.car[i].latToPlayer = 0.5; K.car[i].latT = t;
    }
    ai_tick(&K, t);
}

int main(void)
{
    printf("B1 personalities (32-car field, 12 models):\n");
    setup(32);
    int cnt[8] = {0};
    for (int i = 1; i < 32; i++) {
        const char *a = chr_archetype(&K, i);
        if (!strcmp(a, "RACER")) cnt[0]++; else if (!strcmp(a, "THE WALL")) cnt[1]++;
        else if (!strcmp(a, "HOTHEAD")) cnt[2]++; else if (!strcmp(a, "GENTLEMAN")) cnt[3]++;
        else if (!strcmp(a, "CLOSER")) cnt[4]++; else cnt[5]++;
        if (i <= 6) printf("    car %2d %-28s %-12s A%.2f B%.2f C%.2f R%.2f S%.2f\n", i, MODELS[i % 12], a,
                           K.ch[i].A, K.ch[i].B, K.ch[i].C, K.ch[i].R, K.ch[i].S);
    }
    printf("    archetypes: racer %d, the wall %d, hothead %d, gentleman %d, closer %d, fast starter %d\n",
           cnt[0], cnt[1], cnt[2], cnt[3], cnt[4], cnt[5]);
    setup(32);
    unsigned s1 = K.ch[5].seed; setup(32);
    printf("    same car, second race: %s\n", K.ch[5].seed == s1 ? "same personality (replay-safe)" : "DIFFERENT");
    printf("    blocking limit 12 km/h scaled: aggressive car %.1f, gentle car %.1f\n",
           chr_block_closing(&K, 1, 12.0) > chr_block_closing(&K, 2, 12.0) ? chr_block_closing(&K, 1, 12.0) : chr_block_closing(&K, 2, 12.0),
           chr_block_closing(&K, 1, 12.0) > chr_block_closing(&K, 2, 12.0) ? chr_block_closing(&K, 2, 12.0) : chr_block_closing(&K, 1, 12.0));

    printf("\nB2 nemesis (contacts with car 1, 2 m away):\n");
    for (int pass = 0; pass < 2; pass++) {
        setup(3);
        K.ch[1].C = pass ? 0.9 : 0.1;
        double gaps[3] = { 0, 2.0, 200.0 }, t = 0;
        int contacts = 0;
        for (int s = 0; s < 60 * 120 && !K.ch[1].nemesis; s++) {
            t += 1000.0 / 60; step(t, 1000 + t * 0.04, gaps, 3, 0);
            if (s % (60 * 6) == 60) { ai_impact(&K, 0, 0.7); contacts++; }
        }
        for (int s = 0; s < 30; s++) { t += 1000.0 / 60; step(t, 1000 + t * 0.04, gaps, 3, 0); }
        printf("    composure %.1f: nemesis after %d contacts of 0.7, 6 s apart (grudge %.2f), HUD nemesis car %d\n",
               K.ch[1].C, contacts, K.ch[1].grudge, K.ov.nemesisCar);
        K.totalLaps = 0;   /* isolate from stint profile */
        if (pass == 0) printf("    nemesis effects: corner x%.3f, block limit %s, slipstream attack %s\n",
                              chr_corner_mult(&K, 1) / (1.0 + 0.015 * (2 * K.ch[1].B - 1)),
                              chr_block_closing(&K, 1, 12) > 1e8 ? "none" : "normal", chr_slip_attacks(&K, 1) ? "always" : "no");
    }

    printf("\nB3 opportunism (cars 20, 40, 60, 80, 120 m behind; 300 m behind; 50 m ahead):\n");
    for (int sc = 0; sc < 4; sc++) {
        const char *nm[4] = { "ordinary bump (0.8, no speed lost)", "hit that costs 40% speed",
                              "you go off track", "tonight's log: bumps every 20 s" };
        setup(8);
        for (int i = 1; i < 8; i++) K.ch[i].A = 0.8;
        double gaps[8] = { 0, -20, -40, -60, -80, -120, -300, 50 }, t = 0, Dp = 1000;
        int ev = 0;
        for (int s = 0; s < 60 * (sc == 3 ? 120 : 4); s++) {
            t += 1000.0 / 60;
            double v = 50.0;
            if (sc == 1 && s >= 150 && s < 200) v = 25.0;
            Dp += v / 60;
            step(t, Dp, gaps, 8, sc == 2 && s > 150 && s < 170);
            if ((sc <= 1 && s == 150) || (sc == 3 && s % 1200 == 600)) ai_impact(&K, 0, 0.8);
            for (int i = 1; i < 8; i++) if (chr_pouncing(&K, i) && K.ch[i].pounceUntil - t > 4900) ev++;
        }
        int who[8], n = 0; for (int i = 1; i < 8; i++) if (K.ch[i].pounceUntil > 0) who[n++] = i;
        printf("    %-36s pounced:", nm[sc]);
        if (!n) printf(" none");
        for (int j = 0; j < n; j++) printf(" car%d(%+.0fm)", who[j], gaps[who[j]]);
        printf("   nemeses: %d\n", K.ov.nNemesis);
    }

    printf("\nB4 race master (31 AI cars, 30-lap race):\n");
    setup(32);
    K.totalLaps = 30;
    { double gaps[32], t = 0; int errs = 0, byCalm = 0, byNervous = 0, minSpacing = 99;
      int lastLap[32]; for (int i = 0; i < 32; i++) { gaps[i] = 40.0 * i + 200; lastLap[i] = -99; }
      quiet = 1;
      for (int s = 0; s < 60 * 60 * 40 && K.car[0].D < 30 * 4000; s++) {
          t += 1000.0 / 60;
          int before = nlog; step(t, 1000 + t * 0.05, gaps, 32, 0);
          if (nlog != before && strstr(lastlog, "race master")) {
              errs++;
              int c = atoi(strstr(lastlog, "car ") + 4);
              if (K.ch[c].C > 0.6) byCalm++;
              if (K.ch[c].C < 0.4) byNervous++;
              int lap = K.car[c].countedLaps;
              if (lastLap[c] > -99 && lap - lastLap[c] < minSpacing) minSpacing = lap - lastLap[c];
              lastLap[c] = lap;
          }
      }
      printf("    %d errors in 30 laps x 31 cars (%.1f per lap across the field); calm drivers %d, nervous %d\n",
             errs, errs / 30.0, byCalm, byNervous);
      printf("    minimum laps between two errors of the same car: %d (rule: 3)\n", minSpacing == 99 ? -1 : minSpacing); }

    printf("\nB5 stint profiles (corner multiplier at 10%%, 50%%, 90%% of the race):\n");
    setup(3);
    K.ch[1].S = 0.1; K.ch[1].B = 0.5; K.ch[2].S = 0.9; K.ch[2].B = 0.5;
    for (int i = 1; i < 3; i++) { K.car[i].seen = 1; K.car[i].startD = 0; }
    { const char *nm[3] = { "", "fast starter", "strong finisher" };
      for (int i = 1; i < 3; i++) {
          printf("    %-16s", nm[i]);
          for (double f = 0.1; f < 1.0; f += 0.4) { K.car[i].D = f * 40000; printf("  %.3f", chr_corner_mult(&K, i)); }
          printf("\n");
      } }

    printf("\nB6 clean racing (alongside, you on the inside of a left turn):\n");
    for (int pass = 0; pass < 2; pass++) {
        setup(2);
        K.ch[1].A = pass ? 0.95 : 0.1;
        K.car[1].gapValid = 1; K.car[1].gapPrev = 2.0; K.car[1].offCooldownT = 0;
        double t = 0, ax = 0, off = 0;
        for (int s = 0; s < 120; s++) {
            t += 1000.0 / 60; K.now = t; ax += 0.5;
            ai_sample(&K, 0, t, 1, 0, 1000.0, 0); K.car[0].D = 1000.0;
            ai_sample(&K, 1, t, 1, 0, 1002.0, 0); K.car[1].D = 1002.0;
            K.car[1].gapPrev = 2.0;
            off = ai_block_offset(&K, 1, 30 * cos(0.3), 30 * sin(0.3), -2.0, 1.5, ax, 0, 0);
        }
        printf("    aggression %.2f: moves %+.2f m (negative = away from you), room setting %.2f m\n",
               K.ch[1].A, off, chr_room_when_alongside(&K, 1));
    }

    printf("\nB7 rival (car 1 stays 15 m from you, car 2 at 15 m for half the time):\n");
    setup(3);
    { double t = 0;
      for (int s = 0; s < 60 * 60; s++) {
          t += 1000.0 / 60;
          double gaps[3] = { 0, 15, (s / 600) % 2 ? 15 : 300 };
          step(t, 1000 + t * 0.05, gaps, 3, 0);
      }
      printf("    rival after 60 s: car %d (car1 %.0f s near you, car2 %.0f s)\n", K.rivalCar, K.ch[1].rivalTime, K.ch[2].rivalTime); }
    return 0;
}
