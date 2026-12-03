/* Offline tests: kerbs on a height-scaled course (track.c), surface room probe, the dive
 * (dive.c through ai_block_offset), the mirror zoom (mirror.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../src/core.h"
#include "../src/track.h"
static double smooth01(double t) { t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * (3.0 - 2.0 * t); }

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)
static void nolog(const char *f, ...) { (void)f; }
static void plog(const char *f, ...) { va_list a; va_start(a, f); printf("   log: "); vprintf(f, a); printf("\n"); va_end(a); }

/* ---- a test course: a straight 200 m along x, sloping up 6 % along x and banked 3 % across;
 * across z: grass -8..-6, kerb -6..-5 (raised lip 0.08 m on its middle row), road -5..5,
 * kerb 5..6.2 (three rows: ridge 0.10 m), grass 6.2..9.  One sector per 20 m, cells of 20 m. */
#define NX 11        /* x stations per sector (2 m apart) */
static float ground(float x, float z) { return 3.0f + 0.06f * x + 0.03f * z; }
static const float ZS[] = { -8, -6, -5.5f, -5, 0, 5, 5.6f, 6.2f, 9 };
static const float LIP[] = { 0, 0, 0.08f, 0, 0, 0, 0.10f, 0, 0 };
/* strip k between ZS[k] and ZS[k+1]: surface */
static int SURF[] = { 3, 1, 1, 0, 0, 1, 1, 3 };

typedef struct { TrRunway r; TrSector *sec; TrCellMap *map; } Course;

static int g_weld = 1;     /* 0: kerbs are separate meshes, their own copies of the edge vertices */
static Course *build(void)
{
    int nSec = 10, nz = 9, nVs = NX * nz, nTs = (NX - 1) * (nz - 1) * 2;
    Course *c = calloc(1, sizeof *c);
    c->sec = calloc(nSec, sizeof(TrSector));
    for (int s = 0; s < nSec; s++) {
        TrVertex *v = calloc(nVs * 2, sizeof(TrVertex));
        TrTri *t = calloc(nTs, sizeof(TrTri));
        for (int a = 0; a < NX; a++) for (int b = 0; b < nz; b++) {
            TrVertex *p = &v[a * nz + b];
            p->x = s * 20.0f + a * 2.0f; p->z = ZS[b];
            p->y = ground(p->x, p->z) + LIP[b];
            v[nVs + a * nz + b] = *p;                       /* the kerb mesh's own copy */
        }
        int n = 0;
        for (int a = 0; a < NX - 1; a++) for (int b = 0; b < nz - 1; b++) {
            int v00 = a * nz + b, v10 = (a + 1) * nz + b, v01 = a * nz + b + 1, v11 = (a + 1) * nz + b + 1;
            int o = (!g_weld && SURF[b] == 1) ? nVs : 0;
            t[n].v[0] = v00 + o; t[n].v[1] = v10 + o; t[n].v[2] = v11 + o; t[n].attr = SURF[b]; n++;
            t[n].v[0] = v00 + o; t[n].v[1] = v11 + o; t[n].v[2] = v01 + o; t[n].attr = SURF[b]; n++;
        }
        c->sec[s].verts = v; c->sec[s].tris = t;
    }
    /* cell map: x bounds 0,20,..,200 ; z bounds -10, 10 -> 10 cells, each lists its sector's tris */
    int nxb = nSec + 1, nzb = 2;
    c->map = calloc(1, sizeof(TrCellMap) + (nxb + nzb) * sizeof(float));
    c->map->nx = nxb; c->map->nz = nzb;
    for (int i = 0; i < nxb; i++) c->map->bounds[i] = i * 20.0f;
    c->map->bounds[nxb] = -10; c->map->bounds[nxb + 1] = 10;
    c->map->cells = calloc(nSec, sizeof(uint16_t *));
    for (int s = 0; s < nSec; s++) {
        uint16_t *p = calloc(nTs + 3, sizeof(uint16_t));
        p[0] = nTs; p[1] = s; for (int k = 0; k < nTs; k++) p[2 + k] = k; p[2 + nTs] = 0;
        c->map->cells[s] = p;
    }
    c->r.sectorCount = nSec; c->r.sectors = c->sec; c->r.triMap = c->map; c->r.pointMap = c->map;
    return c;
}
/* the game's scaling: every vertex the triMap reaches, y *= s */
static void game_scale(Course *c, float s)
{
    for (int i = 0; i < (int)c->r.sectorCount; i++) for (int k = 0; k < NX * 9 * 2; k++) c->sec[i].verts[k].y *= s;
}
static float vy(Course *c, int s, int a, int b)
{
    /* a kerb row reads the kerb mesh's copy when unwelded */
    int kerbOnly = (b == 2 || b == 6) || ((b == 1 || b == 7) && SURF[b == 1 ? 0 : 7] != 0) ;
    (void)kerbOnly;
    return c->sec[s].verts[(!g_weld && (b == 1 || b == 2 || b == 6 || b == 7) ? NX * 9 : 0) + a * 9 + b].y;
}

static void test_kerbs(void)
{
  for (int variant = 0; variant < 4; variant++) {
    int runoff = variant & 1; g_weld = !(variant & 2);
    /* runoff 1: paved run-off (road code) behind both kerbs: both kerb edges are road edges;
     * weld 0: the kerbs are separate meshes (their own copies of the edge vertices) */
    SURF[0] = SURF[7] = runoff ? 0 : 3;
    printf("== kerbs: smooth ramps (%s behind the kerbs, %s)\n", runoff ? "paved run-off" : "grass",
           g_weld ? "kerbs share the road's vertices" : "kerbs are separate meshes");
    float S[] = { 1.85f, 1.0f, 3.0f };
    for (int q = 0; q < 3; q++) {
        float s = S[q], ramp = 0.6f;
        Course *c = build();
        game_scale(c, s);
        /* keep a copy of the scaled heights */
        static float y0[10][NX * 9 * 2];
        for (int i = 0; i < 10; i++) for (int k = 0; k < NX * 9 * 2; k++) y0[i][k] = c->sec[i].verts[k].y;
        KerbStats st;
        float maxSlope = 0.3f;
        CHECK(kerb_smooth(&c->r, ramp, maxSlope, 1.0f, &st), "readable");
        float roadMoved = 0, edgeMoved = 0, over = 0, under = 0, peakKept = 1e9f, slopeMax0 = 0, slopeMax1 = 0;
        for (int sec = 0; sec < 10; sec++) for (int a2 = 0; a2 < NX; a2++) {
            float x = sec * 20.0f + a2 * 2.0f;
            for (int b = 0; b < 9; b++) {
                int kerbRow = (b == 1 || b == 2 || b == 6 || b == 7);
                float now = vy(c, sec, a2, b), was = y0[sec][(!g_weld && kerbRow ? NX * 9 : 0) + a2 * 9 + b];
                int edgeRow = (b == 3 || b == 5) || (runoff && (b == 1 || b == 7));
                if (!kerbRow && !edgeRow) roadMoved = fmaxf(roadMoved, fabsf(now - was));
                if (edgeRow) edgeMoved = fmaxf(edgeMoved, fabsf(now - was));
                if (kerbRow && !edgeRow) {
                    /* the road under it and its distance from the nearest road edge */
                    float zEdge = b <= 2 ? ZS[3] : ZS[5];
                    float d = fabsf(ZS[b] - zEdge);
                    if (runoff) d = fminf(d, fabsf(ZS[b] - (b <= 2 ? ZS[1] : ZS[7])));
                    float road = s * ground(x, zEdge);
                    float lip0 = was - road, lip1 = now - road;
                    float peak = s * (b <= 2 ? LIP[2] : LIP[6]);
                    float rampEff = fmaxf(ramp, 1.5f * peak / maxSlope);
                    float curve = peak * (float)smooth01(d / rampEff);
                    if (lip1 > fmaxf(curve, 0) + 0.004f + s * 0.03f * d) over = fmaxf(over, lip1 - curve);
                    if (now < was - 1e-6f && lip1 < -0.004f - s * 0.03f * d) under = fmaxf(under, -lip1);
                    slopeMax0 = fmaxf(slopeMax0, lip0 / d); slopeMax1 = fmaxf(slopeMax1, lip1 / d);
                    if (d >= rampEff) peakKept = fminf(peakKept, now / was);
                    if (lip1 / d > maxSlope * 1.5f + 1e-3f) over = fmaxf(over, lip1 - maxSlope * 1.5f * d);
                }
            }
        }
        printf("   scale %.2f: %d kerb tris, %d kerb verts (%d on road edges), %d lowered, %d unreadable; "
               "steepest rise %.0f%% -> %.0f%% (log says %.0f%% -> %.0f%%)\n",
               s, st.nKerbTris, st.nKerbVerts, st.nShared, st.nAdjust, st.nSkipped,
               slopeMax0 * 100, slopeMax1 * 100, st.slopeBefore * 100, st.slopeAfter * 100);
        CHECK(roadMoved < 1e-6f, "road moved %f", roadMoved);
        CHECK(edgeMoved < 1e-6f, "road edge moved %f", edgeMoved);
        CHECK(over < 0.01f, "kerb above the curve by %f", over);
        CHECK(under < 1e-6f, "kerb pushed below the road %f", under);
        CHECK(slopeMax1 <= slopeMax0 + 1e-6f, "steeper after");
        if (runoff == 0) CHECK(peakKept > 0.999f || peakKept > 1e8f, "kerb top beyond the ramp lowered");
    }
  }
  SURF[0] = SURF[7] = 3; g_weld = 1;
}

static void test_room(void)
{
    printf("== surface and room\n");
    Course *c = build();
    CHECK(tr_surface_at(&c->r, 50, 0, ground(50, 0)) == 0, "road");
    CHECK(tr_surface_at(&c->r, 50, 5.3f, ground(50, 5.3f)) == 1, "kerb");
    CHECK(tr_surface_at(&c->r, 50, 7.0f, ground(50, 7.0f)) == 3, "grass");
    CHECK(tr_surface_at(&c->r, 50, 9.5f, 0) == -1, "nothing beyond");
    CHECK(tr_surface_at(&c->r, 250, 0, 0) == -1, "off the map");
    /* from z = 1 (a car 1 m right of centre if +z is right): room to +z ends at the kerb's
     * outer edge 6.2 (kerbs are track), to -z at -6 */
    float rp = tr_room(&c->r, 50, 1.0f, 0, 1, ground(50, 1), 9, 0.25f);
    float rm = tr_room(&c->r, 50, 1.0f, 0, -1, ground(50, 1), 9, 0.25f);
    printf("   room from z=1: +z %.2f m (expect ~5.2), -z %.2f m (expect ~7.0)\n", rp, rm);
    CHECK(fabsf(rp - 5.2f) < 0.2f && fabsf(rm - 7.0f) < 0.2f, "room");
}

/* ---- the dive: an AI car 8 m behind you entering a left-hander ---- */
static AiCore K;
static int dive_case(double roomIn, double roomOut, double B, double A, double R, unsigned ep, double closing,
                     double *wantOut)
{
    memset(&K, 0, sizeof K);
    ai_default_config(&K.cfg); K.log = nolog;
    K.nCars = 2; K.player = 0; K.eng = 1.0; K.now = 100000;
    K.car[0].seen = 1; K.car[0].D = 1000;
    AiCar *c = &K.car[1];
    c->seen = 1; c->isAI = 1; c->D = 992; c->gapValid = 1; c->gapPrev = -8.0; c->closingKmh = -closing;
    c->slipUntil = K.now + 2000; c->roomL = roomIn; c->roomR = roomOut; c->roomT = K.now;
    c->hValid = 1; c->hx = 1; c->hy = 0; c->lpx = 0; c->lpy = 0;
    c->turning = 1; c->episode = ep; c->angS = 0.2; c->angPeak = 0.2; c->blockT = K.now;
    K.ch[1].hasId = 1; K.ch[1].A = A; K.ch[1].B = B; K.ch[1].C = 0.5; K.ch[1].R = R;
    /* v: look-ahead turning left (heading +x, target up-left); player straight ahead 8 m */
    double off = 0;
    for (int f = 0; f < 40; f++) {               /* 1 s at 40 Hz */
        K.now += 25; c->roomT = K.now;
        /* the AI car has moved off its line by its offset: you are that much the other way */
        double nx = -6.0 / 30.594, ny = 30.0 / 30.594, o = c->blockOff + c->wideOff;
        off = ai_block_offset(&K, 1, 30.0, 6.0, 7.845 - o * nx, 1.569 - o * ny, 0.0, 0.0, 0);
        c->lpx = 0; c->lpy = 0;                  /* keep the heading fixed */
    }
    *wantOut = off;
    return c->diveMove;
}

static void test_dive(void)
{
    printf("== the dive\n");
    double w;
    int counts[5][3]; memset(counts, 0, sizeof counts);
    const double prof[3][3] = { { 0.15, 0.15, 0.2 }, { 0.5, 0.5, 0.5 }, { 0.9, 0.85, 0.9 } };  /* B, A, R */
    const char *pn[3] = { "timid", "average", "bold" };
    for (int p = 0; p < 3; p++) {
        int n[5] = { 0 };
        for (unsigned ep = 1; ep <= 400; ep++) n[dive_case(3.0, 0.5, prof[p][0], prof[p][1], prof[p][2], ep, 5, &w)]++;
        printf("   %-7s wide inside room (3 m): clean %3d hold %3d of 400\n", pn[p], n[1], 400 - n[1]);
        counts[1][p] = n[1];
        memset(n, 0, sizeof n);
        for (unsigned ep = 1; ep <= 400; ep++) n[dive_case(1.4, 0.5, prof[p][0], prof[p][1], prof[p][2], ep, 5, &w)]++;
        printf("   %-7s tight inside (1.4 m):    risky %3d hold %3d\n", pn[p], n[3], 400 - n[3]);
        counts[3][p] = n[3];
        memset(n, 0, sizeof n);
        for (unsigned ep = 1; ep <= 400; ep++) n[dive_case(0.3, 3.0, prof[p][0], prof[p][1], prof[p][2], ep, 8, &w)]++;
        printf("   %-7s room only outside (3 m): outside %3d hold %3d\n", pn[p], n[2], 400 - n[2]);
        counts[2][p] = n[2];
    }
    CHECK(counts[1][0] > 0 && counts[3][0] > 0 && counts[2][0] > 0, "every driver can make every move");
    CHECK(counts[1][2] > counts[1][0] && counts[3][2] > counts[3][0] && counts[2][2] > counts[2][0], "bold commits more");
    /* no room at all: hold */
    int m = dive_case(0.4, 0.4, 0.95, 0.95, 0.9, 7, 10, &w);
    CHECK(m == 0, "no room: hold (got %d)", m);
    /* line: a clean inside dive ends left of you by about a car width, never past the room */
    for (unsigned ep = 1; ep < 200; ep++) {
        int mv = dive_case(3.0, 0.5, 0.9, 0.9, 0.95, ep, 5, &w);
        if (mv == 1) {
            printf("   clean dive line after 1 s: %+.2f m (you at 0, room 3.0 m beside you)\n", w);
            CHECK(w > 1.2 && w < 2.6, "clean line %f", w);
            break;
        }
    }
    for (unsigned ep = 1; ep < 400; ep++) {
        int mv = dive_case(1.2, 0.3, 0.95, 0.95, 0.5, ep, 5, &w);
        if (mv == 3) {
            printf("   risky dive line after 1 s: %+.2f m (room 1.2 m: two wheels over the edge)\n", w);
            CHECK(w > 1.0 && w < 2.4, "risky line %f", w);
            break;
        }
    }
    for (unsigned ep = 1; ep < 400; ep++) {
        int mv = dive_case(0.3, 3.0, 0.9, 0.9, 0.9, ep, 8, &w);
        if (mv == 2) {
            printf("   outside line after 1 s: %+.2f m (room outside 3.0 m)\n", w);
            CHECK(w < -1.2 && w > -2.6, "outside line %f", w);
            break;
        }
    }
    /* racecraft: brake-point error spread */
    double sumGood = 0, sumPoor = 0, maxPoor = 0; int ng = 0, np = 0;
    for (unsigned ep = 1; ep <= 300; ep++) {
        if (dive_case(3.0, 0.5, 0.9, 0.9, 0.95, ep, 5, &w) == 1) { sumGood += fabs(K.car[1].evMult - 1.0 - 0.03 * 1.45); ng++; }
        if (dive_case(3.0, 0.5, 0.9, 0.9, 0.05, ep, 5, &w) == 1) { double e = fabs(K.car[1].evMult - 1.0 - 0.03 * 0.55); sumPoor += e; np++; if (e > maxPoor) maxPoor = e; }
    }
    printf("   brake-point error: good racecraft %.3f%%, poor %.3f%% (worst %.1f%%)\n",
           ng ? sumGood / ng * 100 : 0, np ? sumPoor / np * 100 : 0, maxPoor * 100);
    CHECK(np && ng && sumPoor / np > 3 * (sumGood / ng + 1e-4), "poor racecraft misjudges more");
    /* completion: the car gets past -> finished */
    dive_case(3.0, 0.5, 0.9, 0.9, 0.9, 3, 5, &w);
    if (K.car[1].diveMove) {
        K.log = plog;
        K.car[1].D = 1006; K.car[1].gapPrev = 6.0;
        ai_block_offset(&K, 1, 30.0, 6.0, -6.0, 0.0, 0.0, 0.0, 0);
        CHECK(K.car[1].diveMove == 0 && K.divesWon == 1, "completion");
    }
}

static void test_mirror(void)
{
    printf("== mirror zoom\n");
    static AiCore k; memset(&k, 0, sizeof k); ai_default_config(&k.cfg); k.log = nolog;
    MirrorZoom z; memset(&z, 0, sizeof z); mirror_reset(&z);
    double tanH0 = 0.7 * 1.098 / 1.3 * (240.0 / 64.0) * (448.0 / 640.0) * (4.0 / 3.0);
    printf("   game's mirror: %.0f deg across\n", 2 * atan(tanH0) * 57.2958);
    float pos[3][2]; int valid[3] = { 1, 1, 1 };
    double m = 1;
    /* you drive along +x at 50 m/s; nobody behind for 2 s */
    for (int f = 0; f < 120; f++) {
        pos[0][0] = f * 50.0f / 60; pos[0][1] = 0; pos[1][0] = pos[0][0] + 200; pos[1][1] = 0;
        pos[2][0] = pos[0][0] - 500; pos[2][1] = 0;
        m = mirror_zoom_step(&k, &z, tanH0, (const float (*)[2])pos, valid, 3, 0, 1.0 / 60);
    }
    printf("   nobody behind: x%.2f (%.0f deg)\n", m, 2 * atan(tanH0 / m) * 57.2958);
    CHECK(fabs(m - k.cfg.mirrorZoomIdle) < 0.05, "idle");
    /* a car appears 25 m (0.5 s) behind, in line */
    double prev = m, maxStep = 0;
    for (int f = 120; f < 240; f++) {
        pos[0][0] = f * 50.0f / 60; pos[2][0] = pos[0][0] - 25; pos[2][1] = 0.5f;
        m = mirror_zoom_step(&k, &z, tanH0, (const float (*)[2])pos, valid, 3, 0, 1.0 / 60);
        if (fabs(log(m / prev)) > maxStep) maxStep = fabs(log(m / prev)); prev = m;
    }
    printf("   car 25 m behind: x%.2f (%.0f deg), the car spans %.0f%% of the mirror's width (was %.0f%%)\n",
           m, 2 * atan(tanH0 / m) * 57.2958, 1.8 / 25 / (2 * tanH0 / m) * 100, 1.8 / 25 / (2 * tanH0) * 100);
    CHECK(m > 3.5, "zoomed in on a car 0.5 s back");
    CHECK(maxStep < k.cfg.mirrorZoomRate / 60 + 1e-6, "smooth closing in");
    /* it closes to 4 m behind and 2.5 m to the side: the view widens to keep it */
    for (int f = 240; f < 420; f++) {
        double t = (f - 240) / 180.0;
        pos[0][0] = f * 50.0f / 60; pos[2][0] = pos[0][0] - (float)(25 - 21 * t); pos[2][1] = (float)(0.5 + 2.0 * t);
        m = mirror_zoom_step(&k, &z, tanH0, (const float (*)[2])pos, valid, 3, 0, 1.0 / 60);
    }
    double tanNow = tanH0 / m, needed = (2.5 + 0.9) / 4.0;
    printf("   car 4 m behind, 2.5 m aside: x%.2f (%.0f deg); its far side at %.0f%% of the half width\n",
           m, 2 * atan(tanNow) * 57.2958, needed / tanNow * 100);
    CHECK(needed / tanNow < 1.0, "kept in view");
    CHECK(m >= 1.0, "never wider than the game's");
}

int main(int argc, char **argv)
{
    if (argc > 1) { double w; for (unsigned ep = 1; ep <= 6; ep++) { int m = dive_case(3.0, 0.5, atof(argv[1]), atof(argv[1]), 0.5, ep, 5, &w);
        printf("ep %u move %d bold %.2f w %.2f ev %.3f\n", ep, m, dive_boldness(&K, 1), w, K.car[1].evMult); } return 0; }
    test_kerbs();
    test_room();
    test_dive();
    test_mirror();
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
