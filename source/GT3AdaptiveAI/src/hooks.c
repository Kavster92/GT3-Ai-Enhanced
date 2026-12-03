/* GT3 Adaptive AI - in-game hooks for GT3-PC-ENHANCED 1.0.2b (gt3pc.exe, 32-bit).
 * Hooks are installed by rewriting incremental-link jump thunks (E9 rel32), each
 * verified against this exact build. Nothing on disk is changed. */
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "core.h"
#include "track.h"

#define HOOK __attribute__((force_align_arg_pointer, cdecl))

/* ---- build identity ---- */
#define EXE_TIMESTAMP   0x6b010c5fu
#define EXE_IMAGESIZE   0x04540000u

/* ---- RaceCarState / DynCarState / AIDriver / DynamicsConductor offsets (from gt3pc.pdb) ---- */
#define RCS_DC          0x0004
#define RCS_AI          0x0EC8
#define RCS_ST          0x0F84
#define RCS_SIZE        0x1718
#define RCS_LAP         0x13B8   /* st.lap (short) */
#define RCS_LAPDIST     0x1368   /* st.lapDistance (float) */
#define RCS_COURSEOUT   0x1463   /* st.courseOut (u8) */
#define RCS_TIMESCALE   0x14A8   /* st.timeScale (float) */
#define RCS_LAPSTART    0x14B4   /* st.lapStartTime (ms) */
#define RCS_CRASHLEVEL  0x16C8
#define RCS_SLIPLEVEL   0x14B0   /* st slipstream level 0..1 (car_slipstream_update) */
#define DC_SLIP         0x2E3D8  /* float slip[32][32]: [receiver][leader] (dc_get_slip) */
#define AI_RECOVER      0x80
#define AI_PIT          0x85
#define AI_THROTTLE     0xA0
#define DC_CARS         0x00CC
#define DC_COURSE       0x2E3CC
#define DC_LAPS         0x3B085
#define DC_CLOCK        0x3B0C4
#define DC_CARCOUNT     0x3B0C8
#define DC_WEARCURVE    0x0088   /* WearCurve (car_wheel_grip): +0x18 = max wear */
#define RCS_WEAR        0x1084   /* float wear per wheel, stride 0xA4 (car_tyre_wear) */
#define RCS_WGRIP       0x103C   /* float wear grip multiplier per wheel (car_wear_grip) */
#define RCS_MODE        0x14B8   /* car mode: 2 pit-in (car_mode_pit_in), 4 pit-out */
#define RCS_PITFLAGS    0x14B9   /* 0x10: on pit-lane ground (car_ground_contact) */
#define DYN_FLAGS       0x0535   /* DynCarState::flags (= RCS_PITFLAGS from the car) */
#define DYN_FLAG_PIT_CALL 0x08   /* car_tyre_check: called in (4 = tyres due) */
#define RVA_COURSESCALE 0x7B6D74 /* settings: int course scale % [X, Y, Z] */
#define ST_POS          0x0000
#define CD_RUNWAY       0x0070   /* CourseData::runway */
#define PS2_MIRROR      0x20384  /* RacePS2Base::mirror (MirrorView): x, y, w, h, zoom */

static const char *car_name(int idx);
static const char *car_name_ex(int idx, int raw);
static unsigned g_raceGen;
static void pp_names_extend(void);
typedef void  (__cdecl *fn_ai_drive)(void *);
typedef float (__cdecl *fn_corner)(void *, int);
typedef float (__cdecl *fn_look)(void *, void *, int, int, float *, float *, float);
typedef void  (__cdecl *fn_rcs)(void *);
typedef void  (__cdecl *fn_crash)(void *, float, int, int);

static fn_ai_drive o_ai_drive;
static fn_corner   o_corner;
static fn_look     o_look;
static fn_rcs      o_apply, o_timescale;
static fn_crash    o_crash;

static AiCore K;

/* ---- self-profiling: time spent in the mod's hooks, logged every 10 s ---- */
static LARGE_INTEGER g_qpf;
static volatile unsigned g_profHits;   /* wheel contacts the F1 kerb profile shaped */
static double g_paintMs, g_paintMax; static unsigned g_paintFrames, g_paintStrips;   /* kerb paint draw cost */
static double g_pfSum[3], g_pfMax[3]; static long g_pfN[3]; static DWORD g_pfT;
static const char *g_pfName[3] = { "physics hooks", "AI line hooks", "HUD overlay" };
static double pf_now(void) { LARGE_INTEGER c; QueryPerformanceCounter(&c); return c.QuadPart * 1000.0 / g_qpf.QuadPart; }
static void lg(const char *fmt, ...);
static void pf_add(int k, double ms)
{
    g_pfSum[k] += ms; g_pfN[k]++; if (ms > g_pfMax[k]) g_pfMax[k] = ms;
    DWORD now = GetTickCount();
    DWORD t = g_pfT;
    if (!t) { InterlockedCompareExchange((LONG *)&g_pfT, (LONG)now, 0); return; }
    if (now - t >= 10000 && (DWORD)InterlockedCompareExchange((LONG *)&g_pfT, (LONG)now, (LONG)t) == t) {
        lg("perf 10 s: %s %.3f ms total (max %.3f ms/call), %s %.3f ms (max %.3f), %s %.3f ms (max %.3f); kerb profile under %u wheel contacts; "
           "kerb paint %.2f ms/frame (max %.2f), %u strips/frame within %.0f m",
           g_pfName[0], g_pfSum[0], g_pfMax[0], g_pfName[1], g_pfSum[1], g_pfMax[1],
           g_pfName[2], g_pfSum[2], g_pfMax[2], g_profHits,
           g_paintFrames ? g_paintMs / g_paintFrames : 0.0, g_paintMax, g_paintFrames ? g_paintStrips / g_paintFrames : 0u, K.cfg.kerbPaintDraw);
        g_profHits = 0; g_paintMs = g_paintMax = 0; g_paintFrames = g_paintStrips = 0;
        memset(g_pfSum, 0, sizeof g_pfSum); memset(g_pfMax, 0, sizeof g_pfMax); memset(g_pfN, 0, sizeof g_pfN);
    }
}

/* ---- HUD overlay: native race HUD font + fill primitives ---- */
#define THISCALL __attribute__((thiscall))
#define HOOKT __attribute__((force_align_arg_pointer, thiscall))
#define RVA_FONT          0x3155970   /* class Font g_002F1968: the game's HUD font */
#define FONT_FACE         0x3144      /* Font::face */
#define FONT_SCALES       0x315C      /* styleScale, scale, offset, size (8 floats) */
#define RD_LAPTIME        0x0214      /* RaceDisplay::lapTime (RaceTimeDisplay) */
#define RD_DISPLAYCAR     0xA812
#define RD_REPLAY         0x000C
#define WO_X 0x0C
#define WO_Y 0x0E
#define WO_W 0x10
#define WO_H 0x12
#define WO_ALX 0x14
#define WO_ALY 0x15
#define WO_EN 0x16
#define RD_MINIMAP 0x20   /* RaceDisplay::miniMap (RaceMiniMap : RaceDisplayObjectBase) */
#define MM_SX 0x18
#define MM_SY 0x1C
#define MM_W  0x20
#define MM_H  0x22

typedef void (THISCALL *fn_font_s)(void *, const char *);
typedef void (THISCALL *fn_font_u)(void *, unsigned);
typedef void (THISCALL *fn_font_i)(void *, int);
typedef void (THISCALL *fn_font_v)(void *);
typedef void (THISCALL *fn_font_pos)(void *, float, float, float);
typedef unsigned (__cdecl *fn_hud_color)(int, unsigned);
typedef void (__cdecl *fn_pgl_color)(unsigned);
typedef void (__cdecl *fn_pgl_color4f)(float, float, float, float);
typedef void (__cdecl *fn_gfx_enable)(int);
typedef void (__cdecl *fn_blend)(int, float);
typedef void (__cdecl *fn_fill)(int, int, int, int);
typedef int  (__cdecl *fn_align)(int, int, int);
typedef float (__cdecl *fn_alignf)(float, float, int);
typedef void (THISCALL *fn_tdraw)(void *);
typedef void (THISCALL *fn_rd3)(void *, void *);

static char *g_font;
static fn_font_s f_select, f_puts;
static fn_font_u f_setColor;
static fn_font_i f_setAlign;
static fn_font_v f_flush;
static fn_font_pos f_setPos3;
static fn_hud_color f_hudColor;
static fn_pgl_color f_pglColor;
static fn_pgl_color4f f_pglColor4f;
static fn_gfx_enable f_gfxEnable;
static fn_blend f_blend;
static fn_fill f_fill;
static fn_align f_align;
static fn_alignf f_alignf;
static fn_tdraw o_tdraw;
static fn_rd3 o_rd3;
static char *g_drawDisplay;          /* RaceDisplay currently drawing its 2D pass */
static int   g_ovX, g_ovY, g_ovW = 0;
static double g_meterShown = 0.5, g_meterT, g_glowHz = 0.175;
static char  g_iniPath[MAX_PATH];
static FILETIME g_iniTime;
static DWORD g_iniCheck;
static double ini_d(const char *path, const char *key, double def);
static void lg(const char *fmt, ...);

/* live tuning: re-read the overlay settings whenever the ini is saved (checked once a second) */
static void overlay_reload(void)
{
    DWORD now = GetTickCount();
    if (now - g_iniCheck < 1000) return;
    g_iniCheck = now;
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExA(g_iniPath, GetFileExInfoStandard, &fa)) return;
    if (CompareFileTime(&fa.ftLastWriteTime, &g_iniTime) == 0) return;
    g_iniTime = fa.ftLastWriteTime;
    AiConfig *c = &K.cfg;
    c->overlay        = (int)ini_d(g_iniPath, "Overlay", c->overlay);
    c->meterFullScale = ini_d(g_iniPath, "MeterFullScale", c->meterFullScale);
    c->meterSmoothing = ini_d(g_iniPath, "MeterSmoothing", c->meterSmoothing);
    c->pushThreshold  = ini_d(g_iniPath, "PushGlowThreshold", c->pushThreshold);
    c->meterFinishBaseline = (int)ini_d(g_iniPath, "MeterFinishBaseline", c->meterFinishBaseline);
    g_glowHz          = ini_d(g_iniPath, "PushGlowHz", g_glowHz);
    g_ovX             = (int)ini_d(g_iniPath, "OverlayOffsetX", g_ovX);
    g_ovY             = (int)ini_d(g_iniPath, "OverlayOffsetY", g_ovY);
    g_ovW             = (int)ini_d(g_iniPath, "OverlayWidth", g_ovW);
    if (c->meterFullScale < 0.005) c->meterFullScale = 0.005;
    if (c->meterSmoothing < 0.1) c->meterSmoothing = 0.1;
    if (g_ovW < 0) g_ovW = 0;
    lg("overlay settings loaded: offset %d,%d width %d", g_ovX, g_ovY, g_ovW);
}
static char  *g_dc;
static double g_lastClock = -1;
static int    g_active;
static FILE  *g_log;

static void lg(const char *fmt, ...)
{
    if (!g_log) return;
    va_list a; va_start(a, fmt);
    fprintf(g_log, "[%8.2f] ", (K.now - K.raceStartT) / 1000.0);
    vfprintf(g_log, fmt, a);
    fputc('\n', g_log); fflush(g_log);
    va_end(a);
}

static int car_index(char *rcs, char **dcOut)
{
    if (!rcs) return -1;
    char *dc = *(char **)(rcs + RCS_DC);
    if (!dc) return -1;
    ptrdiff_t d = rcs - (dc + DC_CARS);
    if (d < 0 || d % RCS_SIZE) return -1;
    int i = (int)(d / RCS_SIZE);
    if (i >= AI_MAX_CARS) return -1;
    if (dcOut) *dcOut = dc;
    return i;
}

static double lap_length(char *dc)
{
    char *course = *(char **)(dc + DC_COURSE);
    if (!course) return 0;
    char *a = *(char **)(course + 4);     if (!a) return 0;
    char *b = *(char **)(a + 0x70);       if (!b) return 0;
    return *(float *)(b + 0x18);           /* RaceCourse::getLapLength */
}

/* new race / replay / restart detection, once per physics step */
static void check_race(char *dc)
{
    double clk = *(unsigned *)(dc + DC_CLOCK) / 3.0;   /* DynamicsConductor::lapTime units: ms */
    int n = *(int *)(dc + DC_CARCOUNT);
    if (dc != g_dc || clk + 1.0 < g_lastClock || n != K.nCars) {
        g_dc = dc;
        int laps = *(unsigned char *)(dc + DC_LAPS);
        ai_reset(&K, n, laps, lap_length(dc), clk);
        g_raceGen++;                              /* the names are re-read for the new race */
        pp_names_extend();
        {
            int ys = *(int *)((char *)GetModuleHandleA(NULL) + RVA_COURSESCALE + 4);
            K.cfg.courseScaleY = (ys >= 10 && ys <= 1000) ? ys : 100;
            double m = K.cfg.wearComp >= 0 ? K.cfg.wearComp : (K.cfg.courseScaleY > 100 ? 100.0 / K.cfg.courseScaleY : 1.0);
            lg("course height scale %d%%: tyre wear x%.2f for every car", K.cfg.courseScaleY, m);
        }
    }
    g_lastClock = clk;
    K.now = clk;
    if (K.totalLaps == 0) {                       /* rules may be filled in after the first step */
        int laps = *(unsigned char *)(dc + DC_LAPS);
        if (laps > 0) { K.totalLaps = laps; lg("race length: %d laps", laps); }
    }
}

HOOK static void h_ai_drive(void *ai)
{
    char *dc; int i = car_index((char *)ai - RCS_AI, &dc);
    if (i >= 0 && dc == g_dc) ai_mark_ai(&K, i, K.now);
    o_ai_drive(ai);
}

HOOK static float h_corner(void *ai, int idx)
{
    float v = o_corner(ai, idx);
    int i = car_index((char *)ai - RCS_AI, NULL);
    if (i >= 0 && K.car[i].isAI) v *= (float)ai_corner_scale(&K, i, idx);
    return v;
}

/* the course's road surface of the race running (DynamicsConductor -> RaceCourse -> CourseData) */
static TrRunway *live_runway(void)
{
    if (!g_dc) return NULL;
    char *course = *(char **)(g_dc + DC_COURSE);  if (!course) return NULL;
    char *cd = *(char **)(course + 4);             if (!cd) return NULL;
    TrRunway *r = *(TrRunway **)(cd + CD_RUNWAY);
    return tr_valid(r) ? r : NULL;
}

/* the dive: the room you leave on each side of car i's line, measured on the road under
 * you (kerbs are track; grass, gravel, sand and no road are not), 10 times a second while
 * i is attacking close behind you */
static void dive_room(int i, double vx, double vy, const float *pp)
{
    AiCar *c = &K.car[i];
    if (!K.cfg.dive || c->slipUntil <= K.now || !c->gapValid || c->gapPrev >= 0 ||
        -c->gapPrev > K.cfg.diveRange + 10.0 || K.now - c->roomT < 100.0) return;
    TrRunway *r = live_runway();
    double l = sqrt(vx * vx + vy * vy);
    if (!r || l < 1e-3) return;
    /* the game's ground plane (x, y) is the runway's (x, -z); heights are pos[2] */
    float nx = (float)(-vy / l), nz = (float)(-(vx / l));       /* left normal of v, as runway x, z */
    float x = pp[0], z = -pp[1], y = pp[2];
    double half = K.cfg.carWidth * 0.5;
    double L = tr_room(r, x, z, nx, nz, y, 9.0f, 0.25f) - half;
    double R = tr_room(r, x, z, -nx, -nz, y, 9.0f, 0.25f) - half;
    c->roomL = L > 0 ? L : 0; c->roomR = R > 0 ? R : 0; c->roomT = K.now;
}

HOOK static float h_look(void *lines, void *st, int line, int seg, float *ox, float *oy, float dist)
{
    float r = o_look(lines, st, line, seg, ox, oy, dist);
    double t0 = pf_now();
    char *rcs = (char *)st - RCS_ST;
    int i = car_index(rcs, NULL);
    if (i < 0 || !K.car[i].isAI || K.player < 0 || !ox || !oy) { pf_add(1, pf_now() - t0); return r; }
    char *prcs = g_dc + DC_CARS + K.player * RCS_SIZE;
    float *ap = (float *)(rcs + RCS_ST + ST_POS), *pp = (float *)(prcs + RCS_ST + ST_POS);
    char *ai = rcs + RCS_AI;
    int busy = ai[AI_RECOVER] || ai[AI_PIT] || rcs[RCS_COURSEOUT];
    double vx = *ox, vy = *oy;
    dive_room(i, vx, vy, pp);
    double off = ai_block_offset(&K, i, vx, vy, pp[0] - ap[0], pp[1] - ap[1], ap[0], ap[1], busy);
    if (off != 0.0) {
        double l = sqrt(vx * vx + vy * vy);
        if (l > 1e-3) { *ox += (float)(-vy / l * off); *oy += (float)(vx / l * off); }
    }
    pf_add(1, pf_now() - t0);
    return r;
}

HOOK static void h_apply(void *rcs)
{
    int i = car_index((char *)rcs, NULL);
    float *thr = (float *)((char *)rcs + RCS_AI + AI_THROTTLE);
    if (i >= 0 && K.car[i].isAI) {
        double cap = ai_throttle_cap(&K, i);
        if (cap < 1.0 && *thr > 0.0f) {
            float keep = *thr;
            *thr = (float)(keep * cap);
            o_apply(rcs);
            *thr = keep;
            return;
        }
    }
    o_apply(rcs);
}

/* ---- kerbs: RaceCourse::load -> pc_course_scale_apply(course, cd) ----
 * the course's heights are scaled in place there; kerbs are put back to their own
 * profile on the scaled ground right after (track.c) */
typedef void (__cdecl *fn_scale_apply)(const void *, void *);
static fn_scale_apply o_scale_apply;
#define CD_MODEL04      0x0004   /* CourseData::model04 (the course as drawn) */
static KerbMesh g_kp, g_kpOld; static const void *g_kpCd; static int g_kpLog;
#include "kerbtex_table.h"
static void *g_ktImg[8]; static const void *g_ktRegs[8]; static int g_ktN; static unsigned g_ktSeed;
/* the course's own kerb textures for this course (g_kerbTex): the model is matched by its
 * parts, packets, images and their VRAM blocks; each texture must wrap (CLAMP: repeat) */
static const KerbTexCourse *kerb_tex_find(void *ms, KpTexPlan *tp)
{
    unsigned char *m = (unsigned char *)ms;
    unsigned short nParts = *(unsigned short *)(m + 0x10), nPk = *(unsigned short *)(m + 0x12), nImg = *(unsigned short *)(m + 0x16);
    unsigned char **tex = *(unsigned char ***)(m + 0x2C), ***sets = *(unsigned char ****)(m + 0x34);
    if (!tex || nImg == 0 || nImg > 256) return NULL;
    unsigned vram = 0;
    for (int i = 0; i < nImg; i++) if (tex[i]) vram += *(unsigned short *)(tex[i] + 0x12);
    for (size_t q = 0; q < sizeof g_kerbTex / sizeof g_kerbTex[0]; q++) {
        const KerbTexCourse *e = &g_kerbTex[q];
        if (e->nParts != nParts || e->nPackets != nPk || e->nImg != nImg || e->vram != vram) continue;
        memset(tp, 0, sizeof *tp); g_ktN = 0;
        for (int k = 0; k < e->n; k++) {
            int img = e->t[k].img, id = e->t[k].id;
            unsigned char *im = sets && sets[0] ? sets[0][img] : tex[img];
            if (!im || id < 1 || id > *(unsigned short *)(im + 0x14)) continue;
            unsigned char *regs = *(unsigned char **)(im + 0x18) + (id - 1) * 0x28;
            unsigned long long clamp = *(unsigned long long *)(regs + 0x20);
            if (clamp & 0xF) continue;                          /* not repeating: left out */
            g_ktImg[g_ktN] = im; g_ktRegs[g_ktN] = regs;
            tp->tex[g_ktN].axis = e->t[k].axis; tp->tex[g_ktN].al = e->t[k].al; tp->tex[g_ktN].ac = e->t[k].ac;
            tp->tex[g_ktN].cls = e->t[k].cls; g_ktN++;
        }
        tp->nTex = g_ktN;
        return g_ktN ? e : NULL;
    }
    return NULL;
}
static KerbProfile g_prof, g_profOld; static const void *g_profRw; static volatile int g_profOn;
HOOK static void h_scale_apply(const void *course, void *cd)
{
    o_scale_apply(course, cd);
    /* the last course's paint: no longer drawn; freed one load later (a frame may still hold it) */
    g_kpCd = NULL;
    kerb_mesh_free(&g_kpOld); g_kpOld = g_kp; memset(&g_kp, 0, sizeof g_kp);
    g_profOn = 0; g_profRw = NULL;
    kp_free(&g_profOld); g_profOld = g_prof; memset(&g_prof, 0, sizeof g_prof);
    TrRunway *r = cd ? *(TrRunway **)((char *)cd + CD_RUNWAY) : NULL;
    int ys = *(int *)((char *)GetModuleHandleA(NULL) + RVA_COURSESCALE + 4);
    int scaled = ys >= 10 && ys <= 1000 && ys != 100;
    if (r && (K.cfg.kerbProfile == 2 || (K.cfg.kerbProfile == 1 && scaled))) {
        /* the F1 kerbs: built on the course as scaled; physics through the wheel contacts,
         * the drawn kerbs kept under it, the checks painted over it */
        char *exe = (char *)GetModuleHandleA(NULL);
        int xs = *(int *)(exe + RVA_COURSESCALE), zs = *(int *)(exe + RVA_COURSESCALE + 8);
        float sy = (float)(scaled ? ys / 100.0 : 1.0);
        float cellM = (float)(K.cfg.kpCell >= 0.1 ? K.cfg.kpCell : 1.0);
        int perCell = (int)(cellM / 0.5f + 0.5f); if (perCell < 1) perCell = 1;
        /* which course (the kerb texture table's fingerprint): Seattle gets its own fixes */
        KpTexPlan tpId; const KerbTexCourse *ktId = NULL;
        { void *ms0 = *(void **)((char *)cd + CD_MODEL04); if (ms0) ktId = kerb_tex_find(ms0, &tpId); }
        int seattle = ktId && strstr(ktId->name, "seattle") != NULL;
        KpCfg kc = { (float)K.cfg.kpRamp, cellM / perCell, (float)K.cfg.kpTaper, (float)K.cfg.kpGap,
                     (float)K.cfg.kerbMaxLip, 0.5f, (float)K.cfg.kpMaxH, (float)K.cfg.kpOuter, (float)K.cfg.kpMaxW,
                     (float)K.cfg.kpJoin, (float)K.cfg.kpJoinSlope, sy, (float)K.cfg.kpRise, seattle ? KP_SEATTLE : 0 };
        double t0 = pf_now();
        if (!kp_build(r, &kc, &g_prof)) { lg("kerbs: F1 profile - the course's road data could not be read; kerbs as they are"); return; }
        double t1 = pf_now();
        lg("kerbs: F1 profile - %d kerbs, %.0f m (%d joined over gaps, %d doubled edges dropped, %d two-sided, "
           "%d kerb top edges against platforms skipped), each as high as the old kerb there (highest %.3f m), "
           "%d stations meet a platform and run on to its barrier, widest %.2f m; rise from at least %.1f m out on "
           "the road, at most 5 cm per 20 cm; %.0f ms",
           g_prof.nCh, g_prof.lenSum, g_prof.nJoins, g_prof.nDup, g_prof.nFacing, g_prof.nTopEdge,
           g_prof.Hmax, g_prof.nPlat, g_prof.maxW, K.cfg.kpRamp, t1 - t0);
        if (seattle) lg("kerbs: Seattle fixes - %d kerb top edges moved to the kerb's foot to face the road, %d stations at the railway "
                        "crossing / pit divider left as the game made them, old kerbs flattened only to their own edges; %d kerbs run on over a "
                        "gutter to their platform, %d wrapped kerb ends trimmed so the next block joins on", g_prof.nMoved, g_prof.nFlat, g_prof.nGutter, g_prof.nTrim);
        if (g_prof.nCh == 0) return;
        KerbOut ko;
        int nc = kp_clamp(&g_prof, r, &ko);
        void *ms = *(void **)((char *)cd + CD_MODEL04);
        if ((xs == 100 || xs == 0) && (zs == 100 || zs == 0)) {
            if (K.cfg.kerbVisual && ms && nc) {
                int nPk = 0, nMiss = 0;
                int n = kerb_visual(ms, 0, &ko, sy, &nPk, &nMiss);
                lg("kerbs: old kerbs removed - %d vertices brought under the new kerbs or flattened where none is built - drawn: %d positions in %d packets (%d not found)",
                   nc, n, nPk, nMiss);
            }
            if (K.cfg.kerbPaint) {
                /* the game's own kerb colours (the red / white / blue kerb texture), x brightness */
                /* x brightness, and toward grey by 1 - saturation (not dazzling) */
                double b = K.cfg.kpBright, sat = K.cfg.kpSat < 0 ? 0 : K.cfg.kpSat > 1 ? 1 : K.cfg.kpSat;
                static const int base[3][3] = { { 180, 35, 33 }, { 205, 205, 205 }, { 0, 92, 230 } };
                unsigned pal[3];
                for (int ci = 0; ci < 3; ci++) {
                    double gy = 0.30 * base[ci][0] + 0.59 * base[ci][1] + 0.11 * base[ci][2], v[3];
                    for (int q = 0; q < 3; q++) { v[q] = (gy + (base[ci][q] - gy) * sat) * b; if (v[q] > 255) v[q] = 255; if (v[q] < 0) v[q] = 0; }
                    pal[ci] = 0x80000000u | ((unsigned)v[2] << 16) | ((unsigned)v[1] << 8) | (unsigned)v[0];
                }
                KpTexPlan tp; const KerbTexCourse *kt = NULL;
                if (K.cfg.kerbTextures && ms) kt = kerb_tex_find(ms, &tp);
                if (kt) {
                    LARGE_INTEGER q; QueryPerformanceCounter(&q);
                    g_ktSeed = (unsigned)q.QuadPart ^ (unsigned)(q.QuadPart >> 32) ^ GetTickCount() * 2654435761u;
                    kp_tex_plan(&tp, g_ktSeed);
                    tp.along = (float)K.cfg.kpAlong;
                }
                if (kt ? kp_paint_build_tex(&g_prof, r, sy, (float)K.cfg.kpRow, (float)K.cfg.kerbPaintLift, (float)K.cfg.kpWear, &tp, &g_kp)
                       : kp_paint_build(&g_prof, r, sy, cellM, (float)K.cfg.kpRow, (float)K.cfg.kerbPaintLift, pal,
                                        (float)K.cfg.kpWear, &g_kp)) {
                    g_kpCd = cd; g_kpLog = 0;
                    if (kt) lg("kerbs: textured with the course's own kerb textures (%s, %d of %d usable), one look per kerb, race seed %08x - %d pieces, %d vertices in %d strips; %.0f ms",
                               kt->name, g_ktN, kt->n, g_ktSeed, g_kp.nPoly, g_kp.nV, g_kp.nCh, pf_now() - t1);
                    else lg("kerbs: paint (saturation %.2f, brightness %.2f, wear %.2f) - %d pieces, checks of %.0f cm, %d vertices in %d strips, drawn within %.0f m; %.0f ms",
                       K.cfg.kpSat, K.cfg.kpBright, K.cfg.kpWear, g_kp.nPoly, cellM * 100.0, g_kp.nV, g_kp.nCh, K.cfg.kerbPaintDraw, pf_now() - t1);
                } else { kerb_mesh_free(&g_kp); lg("kerbs: paint - out of memory, none"); }
            }
        } else lg("kerbs: course width / length scaled (%d%% / %d%%) - drawn kerbs and paint left alone", xs, zs);
        kerb_out_free(&ko);
        g_profRw = r; g_profOn = 1;
        return;                                      /* the old ramps are not made */
    }
    if (!r || !(K.cfg.kerbSmooth == 2 || (K.cfg.kerbSmooth == 1 && scaled))) return;
    KerbStats st; KerbOut ko;
    if (!kerb_smooth_ex(r, (float)K.cfg.kerbRamp, (float)K.cfg.kerbMaxSlope, (float)K.cfg.kerbMaxLip, &st, &ko)) {
        lg("kerbs: the course's road data could not be read - kerbs left as they are");
        return;
    }
    {   /* the drawn course: the same ramps, then the paint over them */
        char *exe = (char *)GetModuleHandleA(NULL);
        int xs = *(int *)(exe + RVA_COURSESCALE), zs = *(int *)(exe + RVA_COURSESCALE + 8);
        float sy = (float)(scaled ? ys / 100.0 : 1.0);
        void *ms = *(void **)((char *)cd + CD_MODEL04);
        if ((xs != 100 && xs != 0) || (zs != 100 && zs != 0)) {
            lg("kerbs: course width / length scaled (%d%% / %d%%) - drawn kerbs and paint left alone", xs, zs);
        } else {
            if (K.cfg.kerbVisual && ms) {
                int nPk = 0, nMiss = 0;
                double t0 = pf_now();
                int n = kerb_visual(ms, 0, &ko, sy, &nPk, &nMiss);
                lg("kerbs: drawn course reshaped - %d positions in %d packets follow the %d lowered kerb vertices (%d not found) in %.0f ms",
                   n, nPk, ko.nMv, nMiss, pf_now() - t0);
            }
            if (K.cfg.kerbPaint) {
                if (kerb_paint_build(&ko, sy, (float)K.cfg.kerbPaintCell, (float)K.cfg.kerbPaintStripe,
                                     (float)K.cfg.kerbPaintLift, &g_kp)) {
                    g_kpCd = cd; g_kpLog = 0;
                    lg("kerbs: paint - %d kerb triangles -> %d painted cells, %d vertices in %d strips, drawn within %.0f m",
                       ko.nTri, g_kp.nPoly, g_kp.nV, g_kp.nCh, K.cfg.kerbPaintDraw);
                } else { kerb_mesh_free(&g_kp); lg("kerbs: paint - out of memory, none"); }
            }
        }
    }
    kerb_out_free(&ko);
    lg("kerbs: course height %d%% - %d kerb triangles, %d kerb vertices (%d on the road edge, %d edge segments): "
       "%d lowered onto smooth ramps (at least %.2f m, at most %.0f%% steep), %d not readable; highest kerb %.2f m; "
       "steepest rise (90th pct) %.0f%% -> %.0f%%", ys, st.nKerbTris, st.nKerbVerts, st.nShared, st.nSegs,
       st.nAdjust, K.cfg.kerbRamp, K.cfg.kerbMaxSlope * 100.0, st.nSkipped, st.maxLip,
       st.slopeBefore * 100.0, st.slopeAfter * 100.0);
    if (st.nKerbVerts)
        lg("kerbs: profile before (raised vertices by distance in from the road edge, mean height): "
           "<0.1 m %d (%.2f m), 0.1-0.3 m %d (%.2f), 0.3-0.6 m %d (%.2f), 0.6-1 m %d (%.2f), >1 m %d (%.2f)",
           st.bandN[0], st.bandLip[0], st.bandN[1], st.bandLip[1], st.bandN[2], st.bandLip[2],
           st.bandN[3], st.bandLip[3], st.bandN[4], st.bandLip[4]);
}

/* ---- the kerb paint: drawn with the course (course_draw_parts, the main view and the
 * mirror), just before pc_course_draw_end takes the course's scale off the matrix, with
 * the game's own immediate VU1 strip (pgl_draw_strip): untextured, unlit, no culling ---- */
#define RVA_PGLCTX      0x3174D60   /* g_pglCtx (GsContext) */
#define RVA_RENDERCTX   0x3159528   /* g_002F4230 (RenderContext) */
#define RVA_GETVRAM     0x2348B0    /* RenderContext::getVram */
#define RVA_LOADTEX1    0x233D10    /* VramAllocator::loadTex1(Tex1Image *) */
#define RVA_SETTEXREGS  0x252290    /* gfx_set_texture_regs(GsTexRegs *) */
#define RVA_TEXSELTEX   0x31773CC   /* g_texselTex (texmat_select's current texture) */
typedef void (*fn_strip)(const void *, const void *, const void *, const void *, int);
typedef void (*fn_cd)(const void *);
typedef void (*fn_parts)(void *, const unsigned short *, int);
static fn_cd o_cdend; static fn_parts o_parts; static int g_inParts;
HOOK static void h_parts(void *cd, const unsigned short *list, int n)
{
    g_inParts++;
    o_parts(cd, list, n);
    g_inParts--;
}
HOOK static void h_cdend(const void *cd)
{
    if (g_inParts > 0 && cd && cd == g_kpCd && g_kp.nCh > 0 && K.cfg.kerbPaint && g_dc && K.player >= 0) {
        char *exe = (char *)GetModuleHandleA(NULL);
        unsigned char *c = (unsigned char *)(exe + RVA_PGLCTX);
        fn_strip strip = (fn_strip)(exe + 0x252A30);
        float *pp = (float *)(g_dc + DC_CARS + K.player * RCS_SIZE + RCS_ST + ST_POS);
        float px = pp[0], pz = -pp[1], R = (float)K.cfg.kerbPaintDraw;
        if (c[3] == 0 && *(unsigned *)(c + 8) != 0 && px == px && pz == pz) {   /* list 0, a program */
            unsigned short prim = *(unsigned short *)(c + 4);
            unsigned char tg = c[6], cg = c[7], lf = c[0x20], tm = c[0x28];
            unsigned prog = *(unsigned *)(c + 8), p2 = prog;
            if (prog == 0x32A || prog == 0x334) p2 = 0x320;               /* the culling variants: off */
            if (prog == 0x348 || prog == 0x352) p2 = 0x33E;
            c[6] = 0; c[7] = 0; c[0x20] = lf & 0x7F; c[0x28] = 0; *(unsigned *)(c + 8) = p2;
            int nd = 0, bound = -1;
            double tp0 = pf_now();
            typedef void *(THISCALL *fn_getvram)(void *);
            typedef int (THISCALL *fn_load)(void *, void *);
            typedef void (*fn_regs)(const void *);
            void *vram = g_kp.uv ? ((fn_getvram)(exe + RVA_GETVRAM))(exe + RVA_RENDERCTX) : NULL;
            for (int i = 0; i < g_kp.nCh; i++) {
                const KerbChunk *k = &g_kp.ch[i];
                float dx = k->cx - px, dz = k->cz - pz, rr = R + k->r;
                if (dx * dx + dz * dz > rr * rr || k->n < 3) continue;
                if (g_kp.uv) {
                    if (k->tex < 0 || k->tex >= g_ktN || !vram) continue;
                    if (k->tex != bound) {
                        ((fn_load)(exe + RVA_LOADTEX1))(vram, g_ktImg[k->tex]);
                        ((fn_regs)(exe + RVA_SETTEXREGS))(g_ktRegs[k->tex]);
                        bound = k->tex;
                    }
                    strip(&g_kp.xyz[k->first * 3], NULL, &g_kp.rgba[k->first], &g_kp.uv[k->first * 2], k->n);
                } else
                strip(&g_kp.xyz[k->first * 3], NULL, &g_kp.rgba[k->first], NULL, k->n);
                nd++;
            }
            if (bound >= 0) *(int *)(exe + RVA_TEXSELTEX) = 0;     /* the next part's texture: selected again */
            { double dt = pf_now() - tp0; g_paintMs += dt; if (dt > g_paintMax) g_paintMax = dt; g_paintFrames++; g_paintStrips += (unsigned)nd; }
            *(unsigned short *)(c + 4) = prim; c[6] = tg; c[7] = cg; c[0x20] = lf; c[0x28] = tm;
            *(unsigned *)(c + 8) = prog;
            if (g_kpLog < 3 && nd > 0) {
                g_kpLog++;
                lg("kerbs: paint drawn - %d strips near you%s (program %#x -> %#x, prim %#x, light flags %#x)", nd, g_kp.uv ? ", textured" : "", prog, p2, prim, lf);
            }
        }
    }
    o_cdend(cd);
}

/* ---- the F1 kerbs under the wheels: runway_query_contacts(Runway *, RunwayContact[4])
 * fills each wheel's road height and plane; where the profile covers the point, its height
 * and slope replace them ---- */
typedef void (*fn_contacts)(void *, void *);
static fn_contacts o_contacts;
HOOK static void h_contacts(void *r, void *c)
{
    o_contacts(r, c);
    if (!g_profOn || r != g_profRw || !c) return;
    double t0 = pf_now();
    for (int k = 0; k < 4; k++) {
        unsigned char *q = (unsigned char *)c + k * 0x34;
        if (*(int *)(q + 0x0C) < 0) continue;                 /* no road under it */
        float x = *(float *)q, z = *(float *)(q + 8), h0 = *(float *)(q + 0x10);
        float *n = (float *)(q + 0x1C);
        if (!(n[1] != 0.0f) || h0 != h0) continue;
        float sc = -n[1];                                     /* the game's scale (signed) */
        float g0x = n[0] / sc, g0z = n[2] / sc;
        int onKerb = TR_KERB(q[0x31]);
        float h, gx, gz, u, s;
        if (!kp_height(&g_prof, x, z, h0, g0x, g0z, onKerb, &h, &gx, &gz, &u, &s)) continue;
        float ns = 1.0f / sqrtf(gx * gx + 1.0f + gz * gz);
        if (sc < 0) ns = -ns;
        n[0] = gx * ns; n[2] = gz * ns; n[1] = -ns;
        *(float *)(q + 0x28) = (h - gx * x - gz * z) * ns;   /* d */
        *(float *)(q + 0x10) = h;                             /* height */
        *(float *)(q + 0x04) = h;                             /* y */
        g_profHits++;
    }
    pf_add(0, pf_now() - t0);
}

/* ---- the rear-view mirror: RacePS2Base::drawMirror(GSBuffer *, int sub) ---- */
typedef void (THISCALL *fn_mirror)(void *, void *, int);
static fn_mirror o_mirror;
static MirrorZoom g_mz;
static LARGE_INTEGER g_mzT;
static double g_mzShown = 1.0, g_mzRace = -1; static DWORD g_mzLog;
HOOKT static void h_mirror(void *self, void *gs, int sub)
{
    if (!K.cfg.mirrorZoom || sub || !g_dc || K.player < 0 || K.nCars <= 0 || K.nCars > AI_MAX_CARS) {
        o_mirror(self, gs, sub); return;
    }
    if (g_mzRace != K.raceStartT) { g_mzRace = K.raceStartT; mirror_reset(&g_mz); g_mzT.QuadPart = 0; g_mzLog = 0; }
    float *mv = (float *)((char *)self + PS2_MIRROR);
    float zoom0 = mv[4], w = mv[2], h = mv[3];
    if (!(zoom0 > 0.05f && zoom0 < 20.0f) || !(w > 1.0f) || !(h > 1.0f)) { o_mirror(self, gs, sub); return; }
    LARGE_INTEGER t; QueryPerformanceCounter(&t);
    double dt = g_mzT.QuadPart ? (double)(t.QuadPart - g_mzT.QuadPart) / (double)g_qpf.QuadPart : 0.0;
    g_mzT = t;
    /* the game's own view across: the frustum's 0.7 (224 / 320) x 1.098 tall half-height
     * over the zoom, times the rectangle's shape on a 4:3 screen (640 x 448 design units) */
    double wide = w > h ? w / h : h / w;
    double tanH0 = 0.7 * 1.098 / zoom0 * wide * (448.0 / 640.0) * (4.0 / 3.0);
    float pos[AI_MAX_CARS][2]; int valid[AI_MAX_CARS];
    for (int j = 0; j < K.nCars; j++) {
        float *p = (float *)(g_dc + DC_CARS + j * RCS_SIZE + RCS_ST + ST_POS);
        pos[j][0] = p[0]; pos[j][1] = p[1];
        valid[j] = K.car[j].seen && p[0] == p[0] && p[1] == p[1];
    }
    double m = mirror_zoom_step(&K, &g_mz, tanH0, (const float (*)[2])pos, valid, K.nCars, K.player, dt);
    g_mzShown = m;
    DWORD now = GetTickCount();
    if (now - g_mzLog > 30000) {
        g_mzLog = now;
        lg("mirror: game zoom %.2f (%.0f deg across), now x%.2f (%.0f deg), following car %d at %.0f m",
           zoom0, 2.0 * atan(tanH0) * 57.2958, m, 2.0 * atan(tanH0 / m) * 57.2958, g_mz.target, g_mz.targetD);
    }
    mv[4] = (float)(zoom0 * m);
    o_mirror(self, gs, sub);
    mv[4] = zoom0;
}

/* racing line nodes -> director attack zones (once per race) */
static int g_courseDone;
static double g_courseFor = -1;
static void course_zones(char *dc)
{
    if (g_courseFor != K.raceStartT) { g_courseFor = K.raceStartT; g_courseDone = 0; }
    if (g_courseDone) return;
    char *lines = NULL;
    for (int i = 0; i < K.nCars && !lines; i++) {
        char *rcs = dc + DC_CARS + i * RCS_SIZE;
        char *cl = *(char **)(rcs + RCS_AI + 8);
        if (cl && *(char **)(cl + 4)) lines = *(char **)(cl + 4);
    }
    if (!lines) return;
    char *L = *(char **)(lines + 8);               /* line 0: the racing line */
    g_courseDone = 1;
    if (!L) return;
    int n = *(int *)L;
    if (n < 20 || n > 20000) { lg("director: racing line has %d nodes, zones off", n); return; }
    float *x = (float *)malloc(n * sizeof(float)), *y = (float *)malloc(n * sizeof(float));
    if (!x || !y) { free(x); free(y); return; }
    for (int q = 0; q < n; q++) { float *nd = (float *)(L + 4 + q * 40); x[q] = nd[1]; y[q] = nd[2]; }
    dir_course(&K, n, x, y);
    free(x); free(y);
}

static void h_timescale_body(void *p);
HOOK static void h_timescale(void *p)
{
    double t0 = pf_now();
    h_timescale_body(p);
    pf_add(0, pf_now() - t0);
}
static void h_timescale_body(void *p)
{
    char *rcs = (char *)p, *dc;
    int i = car_index(rcs, &dc);
    if (i < 0 || !g_active) { o_timescale(p); return; }
    if (i == 0 || dc != g_dc) check_race(dc);
    if (!K.ch[i].hasId && (strncmp(car_name_ex(i, 1), "CAR ", 4) != 0 || K.now - K.raceStartT > 3000.0)) {
        /* personality from the car model (FNV-1a), once its name can be read */
        unsigned h = 2166136261u;
        const char *nm = car_name_ex(i, 1);     /* the model's own name (PP changes with tuning) */
        for (const char *q = nm; *q; q++) { h ^= (unsigned char)*q; h *= 16777619u; }
        chr_identity(&K, i, h);
        lg("grid: car %d = %s%s", i, car_name(i), i == K.player ? " (you)" : "");
        mem_load(&K, i, h);                     /* grudges and form from earlier races */
    }
    {   /* tyre state, as the game itself uses it; the race's wear curve (WearCurve) */
        const float *wc = (const float *)(dc + DC_WEARCURVE);
        float mx = wc[6];
        K.twValid = mx > 1.0f && wc[2] > 0.0f && wc[4] > wc[2] && mx > wc[4];
        if (K.twValid) { K.twX0 = wc[0]; K.twX1 = wc[2]; K.twX2 = wc[4]; K.twX3 = mx; K.twPitGrip = wc[8]; }
        double w = 0, g = 0, wm = -1e9;
        for (int q = 0; q < 4; q++) {
            float a = *(float *)(rcs + RCS_WEAR + q * 0xA4);
            w += a; if (a > wm) wm = a;
            g += *(float *)(rcs + RCS_WGRIP + q * 0xA4);
        }
        K.car[i].wear = mx > 1.0f ? w / 4.0 / mx : 0.0;
        K.car[i].wearMaxW = mx > 1.0f ? wm / mx : 0.0;
        g /= 4.0;
        K.car[i].grip = (g > 0.05 && g <= 1.5) ? g : 1.0;
        int pitAll = (rcs[RCS_PITFLAGS] & 0x10) || rcs[RCS_MODE] == 2 || rcs[RCS_MODE] == 3 || rcs[RCS_MODE] == 4;
        ty_pit_state(&K, i, pitAll);
    }
    if (i == K.player) {                        /* pit lane: never counted against you */
        int pit = (rcs[RCS_PITFLAGS] & 0x10) || rcs[RCS_MODE] == 2 || rcs[RCS_MODE] == 3 || rcs[RCS_MODE] == 4;
        if (pit != K.playerPit) {
            K.playerPit = pit; K.pitT = K.now;
            if (pit) { K.car[i].dirty = 1; lg("player in the pit lane: lap excluded, field not slowed"); }
            else lg("player left the pit lane");
        }
    }
    if (!g_courseDone && K.nCars > 0) course_zones(dc);
    ai_sample(&K, i, K.now, *(short *)(rcs + RCS_LAP), (double)*(unsigned *)(rcs + RCS_LAPSTART),
              *(float *)(rcs + RCS_LAPDIST), rcs[RCS_COURSEOUT] != 0);
    if (K.player >= 0 && i != K.player && K.car[i].isAI)
        ai_slip_sample(&K, i, *(float *)(dc + DC_SLIP + (i * 32 + K.player) * 4),
                       *(float *)(rcs + RCS_SLIPLEVEL));
    if (i == 0) ai_tick(&K, K.now);
    double ts = K.car[i].isAI ? ai_time_scale(&K, i) : 1.0;
    if (ts != 1.0) {
        float *t = (float *)(rcs + RCS_TIMESCALE), keep = *t;
        *t = (float)(keep * ts);
        o_timescale(p);
        *t = keep;
    } else o_timescale(p);
}

/* car_tyre_wear: let the game wear the tyres, then scale this step's wear per car
 * (course-height compensation for everyone; the tyre ledger for boosted AI cars) */
static fn_rcs o_wear;
HOOK static void h_wear(void *p)
{
    char *rcs = (char *)p;
    int i = car_index(rcs, NULL);
    if (i < 0 || !g_active || K.nCars <= 0) { o_wear(p); return; }
    float before[4];
    for (int w = 0; w < 4; w++) before[w] = *(float *)(rcs + RCS_WEAR + w * 0xA4);
    o_wear(p);
    {   /* the game's own wear this step (avg wheel, of the max): the wear match measures it */
        float mx = *(float *)(g_dc ? g_dc + DC_WEARCURVE + 0x18 : rcs);
        double raw = 0;
        for (int w = 0; w < 4; w++) { double d = *(float *)(rcs + RCS_WEAR + w * 0xA4) - before[w]; if (d > 0) raw += d; }
        if (g_dc && mx > 1.0f) K.car[i].tyRawAcc += raw / 4.0 / mx;
    }
    double m = dir_wear_mult(&K, i);
    if (m != 1.0)
        for (int w = 0; w < 4; w++) {
            float *a = (float *)(rcs + RCS_WEAR + w * 0xA4);
            float d = *a - before[w];
            if (d > 0) *a = before[w] + (float)(d * m);
        }
}

/* car_tyre_check: the computer cars' pit call by their own plan (tyres.c).  The game calls
 * a car in when a wheel's grip falls below the race's one pitGrip; for an AI car that point
 * is moved for this call only (in: above any grip, out: below any), so the game's own call
 * (pit lane enabled, the car's driver, the race mode, damage service) does the rest. */
static fn_rcs o_tycheck;
static int g_pitCallLog[AI_MAX_CARS];
HOOK static void h_tycheck(void *p)
{
    char *rcs = (char *)p;
    int i = car_index(rcs, NULL);
    if (i < 0 || !g_active || !g_dc || K.nCars <= 0) { o_tycheck(p); return; }
    int want = ty_pit_now(&K, i);
    if (want < 0) { o_tycheck(p); return; }
    float *pg = (float *)(g_dc + DC_WEARCURVE + 0x20), keep = *pg;
    unsigned char fl0 = (unsigned char)rcs[RCS_ST + DYN_FLAGS];
    *pg = want ? 2.0f : -1.0f;
    o_tycheck(p);
    *pg = keep;
    unsigned char fl1 = (unsigned char)rcs[RCS_ST + DYN_FLAGS];
    if ((fl1 & DYN_FLAG_PIT_CALL) && !(fl0 & DYN_FLAG_PIT_CALL) && !g_pitCallLog[i]) {
        g_pitCallLog[i] = 1;
        AiCar *c = &K.car[i];
        lg("tyres: car %d called in on lap %d - most worn tyre %.0f%% (gauge %.0f, its pit level %.0f), %.1f%%/lap",
           i, c->countedLaps + 1, c->wearMaxW * 100.0, ty_frac_level(&K, c->wearMaxW), c->tyThrLevel, c->tyRate * 100.0);
    }
    if (!(fl1 & DYN_FLAG_PIT_CALL)) g_pitCallLog[i] = 0;
}

/* crashes: walls and objects are no one's fault; a car-to-car crash is reported for both
 * cars one after the other, which pairs them (the stewards then judge the right car) */
static unsigned g_crashCalls, g_crashPendCall;
static int g_crashPend = -1;
static float g_crashPendLvl;
HOOK static void h_crash(void *rcs, float lvl, int kind, int arg)
{
    o_crash(rcs, lvl, kind, arg);
    unsigned call = ++g_crashCalls;
    int i = car_index((char *)rcs, NULL);
    if (i < 0) return;
    float level = *(float *)((char *)rcs + RCS_CRASHLEVEL);
    if (kind == 1) {                                   /* CRASH_KIND_CAR */
        if (g_crashPend >= 0 && g_crashPendCall == call - 1 && g_crashPend != i) {
            int a = g_crashPend; g_crashPend = -1;
            if (a == K.player) ai_impact_ex(&K, a, g_crashPendLvl, 1, i);
            else if (i == K.player) ai_impact_ex(&K, i, level, 1, a);
            return;
        }
        if (g_crashPend >= 0 && g_crashPend == K.player) ai_impact_ex(&K, g_crashPend, g_crashPendLvl, 1, -1);
        g_crashPend = i; g_crashPendCall = call; g_crashPendLvl = level;
        return;
    }
    if (g_crashPend >= 0 && g_crashPend == K.player) ai_impact_ex(&K, g_crashPend, g_crashPendLvl, 1, -1);
    g_crashPend = -1;
    ai_impact_ex(&K, i, level, kind, -1);
}

/* ---- car model names, exactly as the race HUD builds them (getName1 + " " + getName2) ---- */
#define DC_ORG        0x0004
#define ORG_ENTRIES   0x0020
#define EB_COUNT      0x0004
#define EB_CARS       0x000C
#define EC_STATE      0x0020   /* RaceEntryCar::state (RaceCarState*) */
#define EC_INFO       0x0028   /* RaceEntryCar::info (RaceEntryInformation : CarEquipments) */
typedef const char *(THISCALL *fn_name)(void *);
static fn_name f_name1, f_name2;
static char   g_names[AI_MAX_CARS][48], g_namesRaw[AI_MAX_CARS][48];
static unsigned g_namesGen[AI_MAX_CARS];
static DWORD  g_namesT[AI_MAX_CARS];

/* the PP module (ksuser.dll) puts "<name> <n>PP" at the HUD's name call (RaceDisplay::
 * virtual_2, RVA 0x1E128E): its function, else the game's own */
static fn_name pp_name2(void)
{
    unsigned char *base = (unsigned char *)GetModuleHandleA(NULL);
    unsigned char *site = base + 0x1E128E;
    if (site[0] != 0xE8) return f_name2;
    unsigned char *tgt = site + 5 + *(int *)(site + 1);
    if (tgt == base + 0xCF5E || tgt == base + 0x119160) return f_name2;   /* not patched: no PP */
    return (fn_name)tgt;
}

/* names that show PP: the PP module patches 8 name sites; two more show a car's full
 * name without it - the regulated car's full name (event entry lists) and the licence
 * test's car - so they are pointed at the same function, once */
static int g_ppExtended;
static void pp_names_extend(void)
{
    if (g_ppExtended) return;
    fn_name pp = pp_name2();
    if (pp == f_name2) return;                    /* no PP module (yet) */
    g_ppExtended = 1;
    unsigned char *base = (unsigned char *)GetModuleHandleA(NULL);
    static const unsigned rva[] = { 0x11E80A, 0x17C2A9 };
    static const char *nm[] = { "getRegulatedCarFullName", "make_license_car_name" };
    for (int k = 0; k < 2; k++) {
        unsigned char *site = base + rva[k];
        if (site[0] != 0xE8 || site + 5 + *(int *)(site + 1) != base + 0xCF5E) { lg("PP names: %s skipped (not the game's call)", nm[k]); continue; }
        DWORD old;
        if (!VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &old)) continue;
        *(int *)(site + 1) = (int)((unsigned char *)pp - (site + 5));
        VirtualProtect(site, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), site, 5);
        lg("PP names: %s now shows PP", nm[k]);
    }
}

/* raw = 0: as the HUD shows it (with PP when the PP module is in); 1: the game's own */
static const char *car_name_ex(int idx, int raw)
{
    if (idx < 0 || idx >= AI_MAX_CARS || !g_dc) return "";
    DWORD now = GetTickCount();
    if (g_namesGen[idx] != g_raceGen || now - g_namesT[idx] > 2000) { g_names[idx][0] = 0; g_namesRaw[idx][0] = 0; }
    if (g_names[idx][0]) return raw ? g_namesRaw[idx] : g_names[idx];
    g_namesGen[idx] = g_raceGen; g_namesT[idx] = now;
    char *rcs = g_dc + DC_CARS + idx * RCS_SIZE;
    char *org = *(char **)(g_dc + DC_ORG);
    char *eb = org ? *(char **)(org + ORG_ENTRIES) : NULL;
    int n = eb ? *(int *)(eb + EB_COUNT) : 0;
    char **cars = eb ? *(char ***)(eb + EB_CARS) : NULL;
    if (!cars || n <= 0 || n > 64) return "";
    for (int j = 0; j < n; j++) {
        char *e = cars[j];
        if (!e || *(char **)(e + EC_STATE) != rcs) continue;
        const char *a = f_name1(e + EC_INFO), *b = f_name2(e + EC_INFO);
        snprintf(g_namesRaw[idx], sizeof g_namesRaw[idx], "%s%s%s", a ? a : "", a && *a && b && *b ? " " : "", b ? b : "");
        fn_name pp = pp_name2();
        const char *bp = pp != f_name2 ? pp(e + EC_INFO) : b;
        snprintf(g_names[idx], sizeof g_names[idx], "%s%s%s", a ? a : "", a && *a && bp && *bp ? " " : "", bp ? bp : "");
        for (char *q = g_names[idx]; *q; q++) if (*q >= 'a' && *q <= 'z') *q -= 32;   /* HUD labels are caps */
        if (strlen(g_names[idx]) > 30) { g_names[idx][30] = 0; }
        break;
    }
    if (!g_names[idx][0]) {
        snprintf(g_names[idx], sizeof g_names[idx], "CAR %d", idx + 1);
        snprintf(g_namesRaw[idx], sizeof g_namesRaw[idx], "CAR %d", idx + 1);
        g_namesT[idx] = now - 1900;                 /* not found yet: look again soon */
    }
    return raw ? g_namesRaw[idx] : g_names[idx];
}
static const char *car_name(int idx) { return car_name_ex(idx, 0); }

__attribute__((unused)) static void fmt_gap(char *b, size_t n, double g)
{
    double a = fabs(g);
    int m = (int)(a / 60.0);
    if (m) snprintf(b, n, "%c%d'%06.3f", g < 0 ? '-' : '+', m, a - m * 60.0);
    else   snprintf(b, n, "%c%.3f", g < 0 ? '-' : '+', a);
}

static void text(float x, float y, const char *face, const char *str, unsigned color)
{
    f_select(g_font, face);
    f_setColor(g_font, color);
    f_setAlign(g_font, 0);                     /* left aligned, no measuring */
    f_setPos3(g_font, x, y, 0.0f);
    f_puts(g_font, str);
}

/* ---- visible circuit extents on the map ----
 * The map image has padding around the circuit. RaceMiniMap::drawCar projects each car's
 * world position to a dot via RaceMiniMapData::project(&dx, &dy, x, z); the dot is drawn at
 * (map x + mapW/2 + dx, map y + mapH/2 + dy) under the map's scale. Hooking those two
 * gives (car position -> dot) pairs; a least-squares affine fit of them, applied to every
 * node of the course lines, gives the drawn circuit's exact extents for any track. */
typedef void (THISCALL *fn_drawcar)(void *, void *, void *, unsigned);
typedef void (THISCALL *fn_project)(void *, float *, float *, float, float);
static fn_drawcar o_drawCar;
static fn_project o_project;
static char  *g_curEntry;             /* RaceEntryCar being drawn on the map */
static void  *g_mapData;              /* RaceMiniMapData of the current race */
static double g_mapRace = -1;
#define MAP_NS 48
static double g_ms[MAP_NS][4];       /* p0, p1, dx, dy */
static int    g_mn, g_mFitN;
static double g_fa[3], g_fb[3];       /* dx = a0*p0 + a1*p1 + a2, dy = b0*p0 + b1*p1 + b2 */
static int    g_mapValid, g_mapFailed;
static float  g_visL, g_visR, g_visT, g_visB;   /* circuit box in map-image units from centre */

static int solve3(double M[3][3], const double *v, double *x)
{
    double d = M[0][0]*(M[1][1]*M[2][2]-M[1][2]*M[2][1]) - M[0][1]*(M[1][0]*M[2][2]-M[1][2]*M[2][0])
             + M[0][2]*(M[1][0]*M[2][1]-M[1][1]*M[2][0]);
    if (fabs(d) < 1e-9) return 0;
    for (int c = 0; c < 3; c++) {
        double T[3][3]; memcpy(T, M, sizeof T);
        for (int r = 0; r < 3; r++) T[r][c] = v[r];
        x[c] = (T[0][0]*(T[1][1]*T[2][2]-T[1][2]*T[2][1]) - T[0][1]*(T[1][0]*T[2][2]-T[1][2]*T[2][0])
              + T[0][2]*(T[1][0]*T[2][1]-T[1][1]*T[2][0])) / d;
    }
    return 1;
}

static void map_fit(void)
{
    int n = g_mn;
    double m0 = 0, m1 = 0;
    for (int i = 0; i < n; i++) { m0 += g_ms[i][0]; m1 += g_ms[i][1]; }
    m0 /= n; m1 /= n;
    double sxx = 0, syy = 0, sxy = 0;
    for (int i = 0; i < n; i++) {
        double a = g_ms[i][0] - m0, b = g_ms[i][1] - m1;
        sxx += a * a; syy += b * b; sxy += a * b;
    }
    sxx /= n; syy /= n; sxy /= n;
    double tr = sxx + syy, det = sxx * syy - sxy * sxy;
    double lmin = tr / 2 - sqrt(tr * tr / 4 - det > 0 ? tr * tr / 4 - det : 0);
    if (lmin < 400.0) return;                       /* need >= 20 m spread in both directions */
    double M[3][3] = {{0}}, va[3] = {0}, vb[3] = {0};
    for (int i = 0; i < n; i++) {
        double r[3] = { g_ms[i][0] - m0, g_ms[i][1] - m1, 1.0 };
        for (int a = 0; a < 3; a++) {
            for (int b = 0; b < 3; b++) M[a][b] += r[a] * r[b];
            va[a] += r[a] * g_ms[i][2]; vb[a] += r[a] * g_ms[i][3];
        }
    }
    double fa[3], fb[3];
    if (!solve3(M, va, fa) || !solve3(M, vb, fb)) return;
    /* back to absolute coordinates */
    fa[2] -= fa[0] * m0 + fa[1] * m1; fb[2] -= fb[0] * m0 + fb[1] * m1;
    double rms = 0;
    for (int i = 0; i < n; i++) {
        double ex = fa[0] * g_ms[i][0] + fa[1] * g_ms[i][1] + fa[2] - g_ms[i][2];
        double ey = fb[0] * g_ms[i][0] + fb[1] * g_ms[i][1] + fb[2] - g_ms[i][3];
        rms += ex * ex + ey * ey;
    }
    rms = sqrt(rms / n);
    if (rms > 1.0) { if (!g_mapFailed) lg("map fit rejected: rms %.2f px from %d samples", rms, n); g_mapFailed = 1; return; }

    /* course lines from any car's AI driver (racing line and side lines) */
    char *lines = NULL;
    for (int i = 0; i < K.nCars && !lines; i++) {
        char *rcs = g_dc + DC_CARS + i * RCS_SIZE;
        char *cl = *(char **)(rcs + RCS_AI + 8);
        if (cl && *(char **)(cl + 4)) lines = *(char **)(cl + 4);
    }
    if (!lines) return;
    double l = 1e30, r = -1e30, t = 1e30, b = -1e30;
    long nodes = 0;
    for (int j = 0; j < 8; j++) {
        char *L = *(char **)(lines + 8 + j * 4);
        if (!L) continue;
        int cnt = *(int *)L;
        if (cnt <= 0 || cnt > 200000) continue;
        for (int q = 0; q < cnt; q++) {
            float *nd = (float *)(L + 4 + q * 40);
            double px = nd[1], py = nd[2];          /* LineNode x, y */
            double dx = fa[0] * px + fa[1] * py + fa[2], dy = fb[0] * px + fb[1] * py + fb[2];
            if (dx < l) l = dx; if (dx > r) r = dx; if (dy < t) t = dy; if (dy > b) b = dy;
            nodes++;
        }
    }
    if (nodes < 50) return;
    /* check: the cars must sit on the projected lines (same world space) */
    int on = 0;
    for (int i = 0; i < n; i++) {
        double cx = fa[0] * g_ms[i][0] + fa[1] * g_ms[i][1] + fa[2];
        double cy = fb[0] * g_ms[i][0] + fb[1] * g_ms[i][1] + fb[2];
        if (cx >= l - 3 && cx <= r + 3 && cy >= t - 3 && cy <= b + 3) on++;
    }
    if (on * 100 < n * 85) { if (!g_mapFailed) lg("map lines rejected: %d of %d cars inside the projected course", on, n); g_mapFailed = 1; return; }
    memcpy(g_fa, fa, sizeof fa); memcpy(g_fb, fb, sizeof fb);
    g_visL = (float)l; g_visR = (float)r; g_visT = (float)t; g_visB = (float)b;
    if (!g_mapValid) lg("map: circuit box %.1f..%.1f x %.1f..%.1f px from centre (%ld line nodes, fit rms %.2f px, %d samples)",
                        l, r, t, b, nodes, rms, n);
    g_mapValid = 1; g_mFitN = n;
}

static void map_sample(void *data, char *entry, float dx, float dy)
{
    if (g_mapRace != K.raceStartT || data != g_mapData) {
        g_mapRace = K.raceStartT; g_mapData = data;
        g_mn = g_mFitN = 0; g_mapValid = g_mapFailed = 0;
    }
    if (g_mapFailed || g_mn >= MAP_NS) return;
    char *rcs = *(char **)(entry + 0x20);            /* RaceEntryCar::state */
    if (!rcs) return;
    double p0 = *(float *)(rcs + RCS_ST), p1 = *(float *)(rcs + RCS_ST + 4);
    for (int i = 0; i < g_mn; i++) {                 /* keep well-spread samples only */
        double a = g_ms[i][0] - p0, b = g_ms[i][1] - p1;
        if (a * a + b * b < 25.0 * 25.0) return;
    }
    g_ms[g_mn][0] = p0; g_ms[g_mn][1] = p1; g_ms[g_mn][2] = dx; g_ms[g_mn][3] = dy; g_mn++;
    if (g_mn >= 6 && (!g_mapValid || g_mn == MAP_NS)) map_fit();
}

HOOKT static void h_drawCar(void *self, void *entry, void *tex, unsigned color)
{
    g_curEntry = (char *)entry;
    o_drawCar(self, entry, tex, color);
    g_curEntry = NULL;
}

HOOKT static void h_project(void *self, float *ox, float *oy, float x, float z)
{
    o_project(self, ox, oy, x, z);
    if (g_curEntry && ox && oy && g_active) map_sample(self, g_curEntry, *ox, *oy);
}

/* ---- slow scrolling for lines wider than the circuit-map column ---- */
typedef float (__cdecl *fn_strw)(void *, const char *);
typedef float (THISCALL *fn_rawx)(void *);
typedef void  (__cdecl *fn_scissor)(float, float, float, float);
static fn_strw    f_strw;      /* text_string_width(Font*, text) */
static fn_rawx    f_rawX;      /* Font::getScaleRawX */
static fn_scissor f_scissor;   /* race_menu_set_scissor(x, y, w, h), HUD coordinates */
static unsigned  *g_gsScissor; /* emulated GS scissor register (2 words) */
static unsigned  *g_gsDirty;
#define SCROLL_PAUSE 2.5       /* s showing the start of the line */
#define SCROLL_SPEED 10.0      /* HUD px per second */
#define SCROLL_GAP   30.0      /* px between the end and the repeat */
static struct { unsigned hash; DWORD t0; } g_scroll[12];

typedef unsigned char (__cdecl *fn_charh)(void *);
static fn_charh f_charH;       /* text_char_height(Font*) */
typedef void (__cdecl *fn_imgsize)(void *, int *, int *);
typedef void (THISCALL *fn_setsize)(void *, float, float);
static fn_imgsize f_imgSize;   /* pc_image_draw_size(Tex1Image*, &w, &h) */
static fn_setsize f_setSize;   /* Font::setSize: recomputes the raw scale from size*scale*style */
#define FONT_SCALE  0x3164     /* Font::scale x, y */
#define FONT_SIZE   0x3174     /* Font::size x, y */
#define RD_TIREWEAR 0xA614     /* RaceDisplay::tireWear (RaceTireWearDisplay) */
#define TW_IMAGE    0x18
#define RD_HASTIRE  0xA81A     /* RaceDisplay::hasTireWear */       /* RaceTireWearDisplay::gauge (Tex1Image*) */
static float g_fs = 1.0f;      /* overlay font scale (shrinks only if the column is too short) */
static float g_baseSX, g_baseSY;  /* the font's native scale while the overlay draws */
#define FIT_MIN 0.6f           /* a line shrinks to fit its column down to 60 %, then scrolls */
static void font_scale(float k)   /* k relative to the overlay scale g_fs */
{
    *(float *)(g_font + FONT_SCALE)     = g_baseSX * g_fs * k;
    *(float *)(g_font + FONT_SCALE + 4) = g_baseSY * g_fs * k;
}

static float char_h(const char *face)
{
    f_select(g_font, face);
    float h = (float)f_charH(g_font);
    if (h < 6.0f) h = 6.0f;
    if (h > 64.0f) h = 64.0f;
    return h * g_fs;
}

/* Font::setPos3 y is the BASELINE. Visible glyph extent relative to it, as fractions of
 * text_char_height (measured in game at 1080p: sw_12 cell 22 -> caps 10.6 above, 1.5 below;
 * sw_16 cell 27 -> 14.7 above, 1.9 below). */
static float asc_of(const char *face, float ch) { return ch * (face[3] == '6' ? 0.545f : 0.48f); }
static float desc_of(float ch) { return ch * 0.07f; }

static float text_width(const char *face, const char *str)
{
    f_select(g_font, face);
    f_setAlign(g_font, 0);
    float rx = f_rawX(g_font);
    float w = f_strw(g_font, str);
    return (rx > 1e-4f ? w / rx : w) * g_fs;
}

/* draw left-aligned at (x, y) inside a column colW wide; scroll if it doesn't fit */
__attribute__((unused)) static void text_fit(int slot, float x, float y, const char *face, const char *str, unsigned color,
                     float colW, float ch)
{
    float tw = text_width(face, str);
    if (tw <= colW || slot < 0 || slot >= 12) { text(x, y, face, str, color); return; }
    float k = colW / tw;
    f_flush(g_font);                                  /* glyphs so far keep their size */
    if (k >= FIT_MIN) {                               /* shrink this line to the column width */
        font_scale(k * 0.995f);
        text(x, y, face, str, color);
        f_flush(g_font);
        font_scale(1.0f);
        return;
    }
    font_scale(FIT_MIN);                              /* still too wide: scroll at 60 % */
    tw *= FIT_MIN; ch *= FIT_MIN;
    unsigned h = 2166136261u;
    for (const char *q = str; *q; q++) { h ^= (unsigned char)*q; h *= 16777619u; }
    DWORD now = GetTickCount();
    if (g_scroll[slot].hash != h) { g_scroll[slot].hash = h; g_scroll[slot].t0 = now; }
    double period = SCROLL_PAUSE + (tw + SCROLL_GAP) / SCROLL_SPEED;
    double t = fmod((now - g_scroll[slot].t0) / 1000.0, period);
    float off = t < SCROLL_PAUSE ? 0.0f : (float)((t - SCROLL_PAUSE) * SCROLL_SPEED);

    f_flush(g_font);                                  /* earlier text with the old clip */
    unsigned save0 = g_gsScissor[0], save1 = g_gsScissor[1];
    float a = asc_of(face, ch), d = desc_of(ch);
    f_scissor(x, y - a - 2.0f, colW, a + d + 4.0f);   /* whole glyph + margin, baseline inside */
    text(x - off, y, face, str, color);
    text(x - off + tw + (float)SCROLL_GAP, y, face, str, color);
    f_flush(g_font);
    g_gsScissor[0] = save0; g_gsScissor[1] = save1;  /* restore exactly, mark dirty like gfx_set_scissor */
    *g_gsDirty |= 0x100010u;
    font_scale(1.0f);
}

/* size factor text_fit will draw a line at (1, shrunk to the column, or the scrolling minimum) */
__attribute__((unused)) static float fit_k(const char *face, const char *str, float colW)
{
    float tw = text_width(face, str);
    if (tw <= colW) return 1.0f;
    float k = colW / tw * 0.995f;
    return k >= FIT_MIN ? k : FIT_MIN;
}

static void draw_overlay(char *disp, char *anchor)
{
    AiOverlay *o = &K.ov;
    if (!o->valid || K.player < 0) return;
    if (*(signed char *)(disp + RD_DISPLAYCAR) != K.player) return;   /* only on your car's HUD */

    /* place below the lowest enabled widget in the lap-time column */
    int ax = f_align(*(short *)(anchor + WO_X), *(short *)(anchor + WO_W), anchor[WO_ALX]);
    int ay = f_align(*(short *)(anchor + WO_Y), *(short *)(anchor + WO_H), anchor[WO_ALY]);
    int aw = *(short *)(anchor + WO_W);
    int bottom = ay + (*(short *)(anchor + WO_H) > 0 ? *(short *)(anchor + WO_H) : 18);
    static const int col[] = { 0xF4, 0x13C, 0x184, 0x1CC, 0x214, 0x68, 0x8C, 0xAC };
    for (unsigned j = 0; j < sizeof col / sizeof col[0]; j++) {
        char *w = disp + col[j];
        if (!w[WO_EN]) continue;
        int wx = f_align(*(short *)(w + WO_X), *(short *)(w + WO_W), w[WO_ALX]);
        int wy = f_align(*(short *)(w + WO_Y), *(short *)(w + WO_H), w[WO_ALY]);
        int ww = *(short *)(w + WO_W), wh = *(short *)(w + WO_H);
        if (wx < ax + (aw > 0 ? aw : g_ovW) && wx + (ww > 0 ? ww : 1) > ax && wy >= ay && wy + wh > bottom)
            bottom = wy + (wh > 0 ? wh : 18);
    }
    int x = ax + g_ovX, y = bottom + 4 + g_ovY;
    int w = g_ovW > 0 ? g_ovW : 96;

    /* preferred anchor: the column directly beneath the circuit map. The map is drawn as
     * race_draw_image_rect(x, y, mapW, mapH, align) under a (scaleX, scaleY) matrix, so its
     * box in HUD space is race_align_posf(...) * scale. Text starts exactly at its left edge. */
    char *mm = disp + RD_MINIMAP;
    short mapW = *(short *)(mm + MM_W), mapH = *(short *)(mm + MM_H);
    float sx = *(float *)(mm + MM_SX), sy = *(float *)(mm + MM_SY);
    if (mm[WO_EN] && mapW > 0 && mapH > 0 && sx > 0.05f && sx < 20.0f && sy > 0.05f && sy < 20.0f) {
        float ml = f_alignf((float)*(short *)(mm + WO_X), (float)mapW, mm[WO_ALX]) * sx;
        float mt = f_alignf((float)*(short *)(mm + WO_Y), (float)mapH, mm[WO_ALY]) * sy;
        float colL = ml, colR = ml + mapW * sx, botY = mt + mapH * sy;
        if (g_mapValid && g_mapData == *(void **)(mm + 0x24)) {
            /* the drawn circuit itself, not the padded image */
            colL = ml + (mapW * 0.5f + g_visL) * sx;
            colR = ml + (mapW * 0.5f + g_visR) * sx;
            botY = mt + (mapH * 0.5f + g_visB) * sy;
        } else if (!g_mapFailed && K.now - K.raceStartT < 20000.0) {
            return;                                /* wait (max 20 s) for the circuit fit */
        }
        x = (int)ceilf(colL) + g_ovX;              /* never left of the circuit's edge */
        y = (int)(botY + 0.5f) + g_ovY;
        if (g_ovW <= 0) w = (int)floorf(colR) - x; /* never right of it either */
    }
    if (w < 60) w = 60;

    /* the column ends just above the next native widget beneath it (tyre-wear gauge) */
    float colBot = 440.0f;
    {
        char *tw = disp + RD_TIREWEAR;
        void *img = *(void **)(tw + TW_IMAGE);
        if ((disp[RD_HASTIRE] || tw[WO_EN]) && img) {
            int iw = 0, ih = 0;
            f_imgSize(img, &iw, &ih);
            if (iw > 0 && ih > 0 && iw < 1024 && ih < 1024) {
                float gx = f_alignf((float)*(short *)(tw + WO_X), (float)iw, tw[WO_ALX]);
                float gy = f_alignf((float)*(short *)(tw + WO_Y), (float)ih, tw[WO_ALY]);
                if (gy > (float)y && gx < (float)(x + w) && gx + iw > (float)x) colBot = gy;
            }
        }
    }

    /* boost display easing (frame-rate independent, game clock) */
    int tgtCar = o->rival;                       /* the car you're chasing, or chasing you */
    double boost = ai_boost_pct(&K, tgtCar);
    double dt = (K.now - g_meterT) / 1000.0; g_meterT = K.now;
    if (dt < 0 || dt > 0.5) dt = 0.0;
    g_meterShown += (boost - g_meterShown) * (dt * 4.0 > 1.0 ? 1.0 : dt * 4.0);
    double bmax = ai_boost_max_pct(&K);
    int atMax = ai_boost_pct(&K, -1) >= bmax - 0.25 && bmax > 0.0;   /* field at full adaptive pace */

    void *saveFace = *(void **)(g_font + FONT_FACE);
    float saveScales[8];
    memcpy(saveScales, g_font + FONT_SCALES, sizeof saveScales);
    f_flush(g_font);

    /* ---- palette: one blue -> teal -> green ramp (PS2 colour 0xAABBGGRR, 0x80 = opaque) ----
     * blue = low / easing / weak, teal = neutral, green = high / attacking / strong. */
    #define PS2RGB(r, g, b) (0x80000000u | ((unsigned)(b) << 16) | ((unsigned)(g) << 8) | (unsigned)(r))
    const unsigned C_LABEL = PS2RGB(150, 205, 200);   /* pale teal: every label */
    const unsigned C_VALUE = PS2RGB(120, 235, 225);   /* bright aqua: every number */
    const unsigned C_BLUE  = PS2RGB( 80, 150, 240);   /* low end */
    const unsigned C_TEAL  = PS2RGB( 50, 205, 200);   /* middle */
    const unsigned C_GREEN = PS2RGB( 70, 225, 120);   /* high end */
    const unsigned C_DEEP  = PS2RGB( 40, 120, 255);   /* emphasis on the blue side */

    /* ---- vertical layout ----
     * Rows, top to bottom, one band each with the same gap G between all of them:
     *   A  LEAD / TO 1ST    distance  OPENING/CLOSING/HOLDING
     *   B  %SPEED AI BOOST                         +n
     *   M  meter (centre = 0, left = slower, right = faster)
     *   T  scale  -10 .. 0 .. +10   (small)
     *   I1..I5 indicators
     * Font::setPos3 y is the baseline. Text is never scrolled, shrunk or clipped: a line longer
     * than the circuit's width simply extends further right. */
    g_fs = 1.0f;
    g_baseSX = saveScales[2]; g_baseSY = saveScales[3];
    float h12 = char_h("sw_12");
    float A12 = asc_of("sw_12", h12), D12 = desc_of(h12);
    float G = A12 * 0.5f;                       /* small gap: half a capital */
    float MH = A12 * 0.6f;                      /* meter bar height */
    const float TK = 0.6f;                      /* scale-label size */
    enum { NIND = 6 };
    float row = A12 + D12;
    float need = 2 * G + row + (G + row) + (G + MH) + (G * 0.6f + row * TK) + NIND * (G + row) + 2 * G;
    float avail = colBot - (float)y;
    float fs = need > avail ? avail / need : 1.0f;
    if (fs < 0.55f) fs = 0.55f;
    if (fs < 0.999f) {
        g_fs = fs;
        font_scale(1.0f);
        h12 *= fs; A12 *= fs; D12 *= fs; G *= fs; MH *= fs; row *= fs;
    }
    float bA = (float)y + 2 * G + A12;
    float bB = bA + D12 + G + A12;
    float mTop = bB + D12 + G;
    int halo = (int)(G * 0.45f); if (halo < 1) halo = 1;
    int mx = x + halo, mw = w - 2 * halo;
    int my = (int)(mTop + 0.5f), mh = (int)(MH + 0.5f); if (mh < 4) mh = 4;
    float bT = (float)(my + mh) + G * 0.6f + A12 * TK;   /* scale labels baseline */
    float bI = bT + D12 * TK + G + A12;                   /* first indicator baseline */
    float stepI = A12 + D12 + G;

    /* ---- meter: centre-zero bar ---- */
    const double RANGE = fabs(g_meterShown) > 10.5 ? 30.0 : 10.0;   /* full bar = +-10 % (+-30 % on the hunt) */
    int gloat = K.antiGloat;
    f_gfxEnable(6);
    f_blend(0x44, 1.0f);
    if (!gloat) {
    /* glow when the AI is at its maximum adaptive speed: tyre-indicator green, breathing at
     * PushGlowHz on the game clock; stays inside the gaps around the bar */
    if (atMax) {
        double ph = 0.5 + 0.5 * sin(2.0 * 3.14159265358979 * g_glowHz * K.now / 1000.0);
        float a = (float)(0.25 + 0.75 * ph);
        int h2 = halo / 2 > 0 ? halo / 2 : 1;
        f_pglColor4f(0.0f, 252.0f / 255.0f, 0.0f, a * 0.30f);
        f_fill(mx - halo, my - halo, mw + 2 * halo, mh + 2 * halo);
        f_pglColor4f(0.0f, 252.0f / 255.0f, 0.0f, a * 0.55f);
        f_fill(mx - h2, my - h2, mw + 2 * h2, mh + 2 * h2);
    }
    int bd = mh >= 8 ? 2 : 1;
    f_pglColor(f_hudColor(0x14, 0x40000000));
    f_fill(mx, my, mw, mh);
    f_pglColor(0x80202020);
    f_fill(mx + bd, my + bd, mw - 2 * bd, mh - 2 * bd);
    double m = g_meterShown / RANGE;
    if (m > 1.0) m = 1.0; if (m < -1.0) m = -1.0;
    int inner = mw - 2 * bd, cx = mx + bd + inner / 2;
    int fw = (int)(inner * 0.5 * fabs(m) + 0.5);
    if (m >= 0) {   /* faster: teal -> forest green with size */
        f_pglColor4f((float)(0.05 + 0.08 * m), (float)(0.55 + 0.15 * m), (float)(0.50 - 0.25 * m), 1.0f);
        if (fw > 0) f_fill(cx, my + bd, fw, mh - 2 * bd);
    } else {        /* slower: teal -> deep blue with size */
        double n = -m;
        f_pglColor4f((float)(0.05 + 0.05 * n), (float)(0.55 - 0.25 * n), (float)(0.50 + 0.35 * n), 1.0f);
        if (fw > 0) f_fill(cx - fw, my + bd, fw, mh - 2 * bd);
    }
    f_pglColor(0x80808080);                     /* 0 = stock pace */
    f_fill(cx, my, 1, mh);
    }

    unsigned cl = f_hudColor(0, C_LABEL), cv = f_hudColor(0, C_VALUE);
    char buf[80];
    int leading = o->position == 1;
    float lw = text_width("sw_12", "TO 1ST"), lw2 = text_width("sw_12", "LEAD");
    float vx = (float)x + (lw > lw2 ? lw : lw2) + h12 * 0.6f;   /* value column */
    /* row A: distance to 1st (or to 2nd when leading) and its trend */
    text((float)x, bA, "sw_12", leading ? "LEAD" : "TO 1ST", cl);
    if (!leading && o->lapsDown > 0) {
        snprintf(buf, sizeof buf, "+%d LAP%s", o->lapsDown, o->lapsDown > 1 ? "S" : "");
        text(vx, bA, "sw_12", buf, cv);
    } else if (o->rival >= 0) {
        snprintf(buf, sizeof buf, "%d m  ", (int)(o->distToTarget + 0.5));
        text(vx, bA, "sw_12", buf, cv);
        float tx2 = vx + text_width("sw_12", buf);
        /* blue = gap growing, green = gap shrinking, teal = steady */
        const char *tr = o->trend > 0 ? "OPENING" : o->trend < 0 ? "CLOSING" : "HOLDING";
        unsigned tcol = o->trend > 0 ? C_BLUE : o->trend < 0 ? C_GREEN : C_TEAL;
        text(tx2, bA, "sw_12", tr, f_hudColor(0, tcol));
    }
    if (gloat) {   /* anti-gloat: the meter makes way for the notice */
        text((float)x, bB, "sw_12", "ANTI-GLOAT MODE ACTIVE", f_hudColor(0, C_GREEN));
    } else {
    /* row B: AI speed boost, whole %, signed */
    text((float)x, bB, "sw_12", "%SPEED AI BOOST", cl);
    int bi = (int)lround(g_meterShown);
    snprintf(buf, sizeof buf, bi > 0 ? "+%d" : "%d", bi);
    unsigned bc = bi > 0 ? (atMax ? C_GREEN : C_TEAL) : bi < 0 ? C_BLUE : C_VALUE;
    if (bi > 0 && !atMax && g_meterShown >= RANGE * 0.5) bc = C_GREEN;
    text((float)(x + w) - text_width("sw_12", buf), bB, "sw_12", buf, f_hudColor(0, bc));
    /* scale under the bar */
    f_flush(g_font);
    font_scale(TK);
    {
        float k = TK;
        const char *l = RANGE > 10.5 ? "-30" : "-10", *c0 = "0", *r = RANGE > 10.5 ? "+30" : "+10";
        text((float)mx, bT, "sw_12", l, f_hudColor(0, C_BLUE));
        text((float)(mx + mw / 2) - text_width("sw_12", c0) * k * 0.5f, bT, "sw_12", c0, cl);
        text((float)(mx + mw) - text_width("sw_12", r) * k, bT, "sw_12", r, f_hudColor(0, C_GREEN));
    }
    f_flush(g_font);
    font_scale(1.0f);
    }

    /* indicators: one band each, full text, static; longer lines extend to the right */
    struct { unsigned col; char s[80]; } ind[12];
    int ni = 0;
    /* highest priority first: only NIND lines fit the column */
    if (K.stewCar >= 0 && K.stewUntil > K.now) {
        if (K.stewGood) snprintf(ind[ni].s, 80, "STEWARDS: %s PENALISED", car_name(K.stewCar));
        else snprintf(ind[ni].s, 80, "STEWARDS: YOU HIT %s", car_name(K.stewCar));
        ind[ni].col = K.stewGood ? C_GREEN : C_DEEP; ni++;
    }
    if (K.phase == 1 && K.attacker >= 0) {
        int mv = K.car[K.attacker].diveMove;
        snprintf(ind[ni].s, 80, "%s %s", car_name(K.attacker),
                 mv == 1 ? "DIVES INSIDE" : mv == 2 ? "AROUND THE OUTSIDE" : mv == 3 ? "LUNGES" : "ATTACKING");
        ind[ni].col = C_GREEN; ni++;
    }
    if (o->nemesisCar >= 0) {
        if (o->nNemesis > 1) snprintf(ind[ni].s, 80, "%d NEMESES - NEAREST %s", o->nNemesis, car_name(o->nemesisCar));
        else snprintf(ind[ni].s, 80, "NEMESIS: %s", car_name(o->nemesisCar));
        ind[ni].col = C_DEEP; ni++;
    }
    if (o->nPressured > 0) {
        if (o->nPressured > 1) snprintf(ind[ni].s, 80, "MULTIPLE CARS PRESSURISED");
        else snprintf(ind[ni].s, 80, "%s UNDER PRESSURE", car_name(o->pressuredCar));
        ind[ni].col = C_TEAL; ni++;
    }
    if (o->pounceCar >= 0) {
        snprintf(ind[ni].s, 80, "%s SMELLS BLOOD", car_name(o->pounceCar));
        ind[ni].col = C_GREEN; ni++;
    }
    if (o->slipCar >= 0) {
        static const char *gn[4] = { "", "WEAK", "MEDIUM", "STRONG" };
        const unsigned gc[4] = { 0, C_BLUE, C_TEAL, C_GREEN };
        snprintf(ind[ni].s, 80, "REAR SLIPSTREAM ACTIVE: %s", gn[o->slipGrade]);
        ind[ni].col = gc[o->slipGrade]; ni++;
    }
    if (tgtCar >= 0 && K.car[tgtCar].wear > 0.005) {
        /* the meter car's tyres: green fresh -> teal -> blue worn (a worn car is beatable) */
        double tw = K.car[tgtCar].wear;
        snprintf(ind[ni].s, 80, "%s TYRES %d%% WORN", car_name(tgtCar), (int)(tw * 100.0 + 0.5));
        ind[ni].col = tw < 0.33 ? C_GREEN : tw < 0.66 ? C_TEAL : C_BLUE; ni++;
    }
    if (K.shadowCar >= 0) {
        snprintf(ind[ni].s, 80, "SHADOW: %s", car_name(K.shadowCar));
        ind[ni].col = C_TEAL; ni++;
    }
    if (o->rivalCar >= 0) {
        snprintf(ind[ni].s, 80, "RIVAL: %s (%s)", car_name(o->rivalCar), chr_archetype(&K, o->rivalCar));
        ind[ni].col = C_LABEL; ni++;
    }
    if (ni > NIND) ni = NIND;
    if (!K.cfg.hudIndicators) ni = 0;            /* HUD: distance + meter only */
    float limit = colBot - 2 * G;
    for (int i = 0; i < ni; i++) {
        float base = bI + i * stepI;
        if (base + D12 > limit) break;            /* never past the column's bottom */
        text((float)x, base, "sw_12", ind[i].s, f_hudColor(0, ind[i].col));
    }
    #undef PS2RGB
    f_flush(g_font);
    float bC = bB, bAunused = bA; (void)bAunused;

    {   /* log the geometry once per race so it can be checked against a screenshot */
        static double logged = -1;
        if (logged != K.raceStartT && (g_mapValid || g_mapFailed || K.now - K.raceStartT >= 20000.0)) {
            logged = K.raceStartT;
            lg("overlay: x %d..%d  top %d  bottom %.1f  font scale %.2f  gap %.1f  rows A %.1f B %.1f C %.1f meter %d+%d  indicators from %.1f step %.1f",
               x, x + w, y, colBot, g_fs, G, bA, bB, bC, my, mh, bI, stepI);
            char *tw = disp + RD_TIREWEAR;
            lg("tyre gauge: en %d has %d img %p pos %d,%d align %d,%d", tw[WO_EN], disp[RD_HASTIRE],
               *(void **)(tw + TW_IMAGE), *(short *)(tw + WO_X), *(short *)(tw + WO_Y), tw[WO_ALX], tw[WO_ALY]);
        }
    }

    *(void **)(g_font + FONT_FACE) = saveFace;
    memcpy(g_font + FONT_SCALES, saveScales, sizeof saveScales);
    f_setSize(g_font, saveScales[6], saveScales[7]);   /* raw scale back to the native value */
    f_setAlign(g_font, 0);
    g_fs = 1.0f;
}

#define RD_TOTALLAPS 0x84   /* RaceDisplay::lapDisplay.laps (the HUD's LAP x/N) */

HOOKT static void h_rd3(void *self, void *gs)
{
    g_drawDisplay = (char *)self;
    /* the HUD's LAP x/N is what you race to: it overrides the rules byte whenever they differ */
    if (g_active && K.nCars > 0) {
        int laps = *(int *)((char *)self + RD_TOTALLAPS);
        if (laps > 0 && laps < 1000 && laps != K.totalLaps) {
            lg("race length from HUD: %d laps (was %d)", laps, K.totalLaps);
            K.totalLaps = laps;
            for (int i = 0; i < K.nCars; i++)          /* undo finishes set from a wrong count */
                if (K.car[i].finished && K.car[i].countedLaps < laps) {
                    K.car[i].finished = 0;
                    if (i == K.player) lg("player not finished: race is %d laps", laps);
                }
        }
    }
    o_rd3(self, gs);
    g_drawDisplay = NULL;
}

HOOKT static void h_tdraw(void *self)
{
    o_tdraw(self);
    overlay_reload();
    char *d = g_drawDisplay;
    if (d && K.cfg.overlay && g_active && (char *)self == d + RD_LAPTIME && !*(int *)(d + RD_REPLAY))
    {
        double t0 = pf_now();
        draw_overlay(d, (char *)self);
        pf_add(2, pf_now() - t0);
    }
}

/* ---- config ---- */
static double ini_d(const char *path, const char *key, double def)
{
    char buf[64], d[64];
    snprintf(d, sizeof d, "%g", def);
    GetPrivateProfileStringA("AdaptiveAI", key, d, buf, sizeof buf, path);
    return atof(buf);
}

static void load_config(const char *ini)
{
    AiConfig *c = &K.cfg;
    ai_default_config(c);
    c->enabled         = (int)ini_d(ini, "Enabled", c->enabled);
    c->finishTargeting = (int)ini_d(ini, "FinishTargeting", c->finishTargeting);
    c->finishGapMax    = ini_d(ini, "FinishGapMax", c->finishGapMax);
    c->finishDeadband  = ini_d(ini, "FinishDeadband", c->finishDeadband);
    c->rampLaps        = ini_d(ini, "RampLaps", c->rampLaps);
    c->paceMax         = ini_d(ini, "PaceMax", c->paceMax);
    c->paceMin         = ini_d(ini, "PaceMin", c->paceMin);
    c->maxRatePerSec   = ini_d(ini, "MaxPaceRatePerSec", c->maxRatePerSec);
    c->cornerMax       = ini_d(ini, "CornerSpeedMax", c->cornerMax);
    c->cornerMin       = ini_d(ini, "CornerSpeedMin", c->cornerMin);
    c->throttleCutGain = ini_d(ini, "ThrottleCutGain", c->throttleCutGain);
    c->timeScaleMax    = ini_d(ini, "TimeScaleAssistMax", c->timeScaleMax);
    c->impactThreshold = ini_d(ini, "UncleanImpactLevel", c->impactThreshold);
    c->blocking        = (int)ini_d(ini, "Blocking", c->blocking);
    c->blockClosingKmh = ini_d(ini, "BlockClosingKmh", c->blockClosingKmh);
    c->blockRange      = ini_d(ini, "BlockRange", c->blockRange);
    c->carWidth        = ini_d(ini, "BlockMaxOffset", c->carWidth);
    c->carLength       = ini_d(ini, "CarLength", c->carLength);
    c->blockSlew       = ini_d(ini, "BlockLateralSpeed", c->blockSlew);
    c->blockCommit     = ini_d(ini, "BlockCommitSeconds", c->blockCommit);
    c->gripLearning    = (int)ini_d(ini, "GripLearning", c->gripLearning);
    c->pressure              = (int)ini_d(ini, "Pressure", c->pressure);
    c->pressureDist          = ini_d(ini, "PressureDistance", c->pressureDist);
    c->pressureTime          = ini_d(ini, "PressureSeconds", c->pressureTime);
    c->pressureExitDist      = ini_d(ini, "PressureReleaseDistance", c->pressureExitDist);
    c->pressureCornerOver    = ini_d(ini, "PressureCornerOverspeed", c->pressureCornerOver);
    c->pressureMistakeChance = ini_d(ini, "PressureMistakeChance", c->pressureMistakeChance);
    c->pressureWide          = ini_d(ini, "PressureRunWide", c->pressureWide);
    c->pressureBlockKmh      = ini_d(ini, "PressureBlockClosingKmh", c->pressureBlockKmh);
    c->pressureBlockCommit   = ini_d(ini, "PressureBlockCommitSeconds", c->pressureBlockCommit);
    c->slipSeconds           = ini_d(ini, "SlipstreamAttackSeconds", c->slipSeconds);
    c->slipBoost             = ini_d(ini, "SlipstreamAttackBoost", c->slipBoost);
    c->slipGradeByDepth      = (int)ini_d(ini, "SlipstreamGradeByDepth", c->slipGradeByDepth);
    c->personalities         = (int)ini_d(ini, "Personalities", c->personalities);
    c->nemesis               = (int)ini_d(ini, "Nemesis", c->nemesis);
    c->nemesisThreshold      = ini_d(ini, "NemesisThreshold", c->nemesisThreshold);
    c->nemesisBoost          = ini_d(ini, "NemesisBoost", c->nemesisBoost);
    c->opportunism           = (int)ini_d(ini, "Opportunism", c->opportunism);
    c->pounceSeconds         = ini_d(ini, "PounceSeconds", c->pounceSeconds);
    c->pounceBoost           = ini_d(ini, "PounceBoost", c->pounceBoost);
    c->pounceMaxCars         = (int)ini_d(ini, "PounceMaxCars", c->pounceMaxCars);
    c->raceMaster            = (int)ini_d(ini, "RaceMaster", c->raceMaster);
    c->raceMasterChance      = ini_d(ini, "RaceMasterChance", c->raceMasterChance);
    c->stints                = (int)ini_d(ini, "StintProfiles", c->stints);
    c->cleanRacing           = (int)ini_d(ini, "CleanRacing", c->cleanRacing);
    c->rivalOn               = (int)ini_d(ini, "Rival", c->rivalOn);
    c->climbOnly             = (int)ini_d(ini, "EngageOnlyInTop", c->climbOnly);
    c->chaseCars             = (int)ini_d(ini, "ChaseCars", c->chaseCars);
    c->chaseGain             = ini_d(ini, "ChaseGainPerSecond", c->chaseGain);
    c->chaseGap              = ini_d(ini, "ChaseFreeGap", c->chaseGap);
    c->chaseMax              = ini_d(ini, "ChaseMaxBoost", c->chaseMax);
    c->chaseRate             = ini_d(ini, "ChaseBoostRatePerSecond", c->chaseRate);
    c->chaseTimeScale        = ini_d(ini, "ChaseStraightShare", c->chaseTimeScale);
    c->leadGrace             = ini_d(ini, "LeadGraceSeconds", c->leadGrace);
    c->behindRamp            = ini_d(ini, "BehindRampPlaces", c->behindRamp);
    c->behindFadeAt          = ini_d(ini, "BehindFadeAtRaceFraction", c->behindFadeAt);
    c->calmSeconds           = ini_d(ini, "CalmSeconds", c->calmSeconds);
    c->tyreCost              = ini_d(ini, "TyreCostPerBoostPct", c->tyreCost);
    c->wearComp              = ini_d(ini, "TyreWearCompensation", c->wearComp);
    c->tyreGripExp           = ini_d(ini, "TyreGripExponent", c->tyreGripExp);
    c->buildGap              = ini_d(ini, "DirectorBuildGap", c->buildGap);
    c->relaxGap              = ini_d(ini, "DirectorRelaxGap", c->relaxGap);
    c->attackGap             = ini_d(ini, "DirectorAttackGap", c->attackGap);
    c->attackBoost           = ini_d(ini, "DirectorAttackBoost", c->attackBoost);
    c->relaxSeconds          = ini_d(ini, "DirectorRelaxSeconds", c->relaxSeconds);
    c->relaxNeg              = ini_d(ini, "DirectorRelaxDrop", c->relaxNeg);
    c->mirrorRange           = ini_d(ini, "MirrorRangeMetres", c->mirrorRange);
    c->shadowGain            = ini_d(ini, "ShadowGain", c->shadowGain);
    c->battleGap             = ini_d(ini, "BattleGap", c->battleGap);
    c->battleHold            = ini_d(ini, "BattleHoldSeconds", c->battleHold);
    c->battleBoost           = ini_d(ini, "BattleBoost", c->battleBoost);
    c->battleSeconds         = ini_d(ini, "BattleSeconds", c->battleSeconds);
    c->formAmp               = ini_d(ini, "FormWave", c->formAmp);
    c->formCarry             = ini_d(ini, "FormCarry", c->formCarry);
    c->victimBoost           = ini_d(ini, "StewardVictimBoost", c->victimBoost);
    c->victimSeconds         = ini_d(ini, "StewardVictimSeconds", c->victimSeconds);
    c->culpritPenalty        = ini_d(ini, "StewardPenalty", c->culpritPenalty);
    c->culpritSeconds        = ini_d(ini, "StewardPenaltySeconds", c->culpritSeconds);
    c->grudgeCarry           = ini_d(ini, "GrudgeCarry", c->grudgeCarry);
    c->director              = (int)ini_d(ini, "Director", c->director);
    c->shadow                = (int)ini_d(ini, "Shadow", c->shadow);
    c->battles               = (int)ini_d(ini, "AIBattles", c->battles);
    c->stewards              = (int)ini_d(ini, "Stewards", c->stewards);
    c->memory                = (int)ini_d(ini, "GridMemory", c->memory);
    c->gridFastBack          = (int)ini_d(ini, "GridFastestAtBack", c->gridFastBack);
    c->dive                  = (int)ini_d(ini, "Dive", c->dive);
    c->diveRange             = ini_d(ini, "DiveRangeMetres", c->diveRange);
    c->diveMargin            = ini_d(ini, "DiveMarginMetres", c->diveMargin);
    c->diveRiskyMin          = ini_d(ini, "DiveRiskyMinWidths", c->diveRiskyMin);
    c->diveSeconds           = ini_d(ini, "DiveSeconds", c->diveSeconds);
    c->diveExitHold          = ini_d(ini, "DiveExitHoldSeconds", c->diveExitHold);
    c->tyreStrategy          = (int)ini_d(ini, "TyreStrategy", c->tyreStrategy);
    c->wearMatch             = (int)ini_d(ini, "WearMatch", c->wearMatch);
    c->wearMatchSpread       = ini_d(ini, "WearMatchSpread", c->wearMatchSpread);
    c->pitLevelMin           = ini_d(ini, "PitLevelMin", c->pitLevelMin);
    c->pitLevelMax           = ini_d(ini, "PitLevelMax", c->pitLevelMax);
    c->stretchLevel          = ini_d(ini, "StretchLevel", c->stretchLevel);
    c->pitLoss               = ini_d(ini, "PitLossSeconds", c->pitLoss);
    c->pushPace              = ini_d(ini, "PushPacePct", c->pushPace);
    c->savePace              = ini_d(ini, "SavePacePct", c->savePace);
    c->pushWear              = ini_d(ini, "PushWear", c->pushWear);
    c->saveWear              = ini_d(ini, "SaveWear", c->saveWear);
    c->wornMistakes          = ini_d(ini, "WornMistakes", c->wornMistakes);
    c->wornPace              = ini_d(ini, "WornPace", c->wornPace);
    c->tail                  = (int)ini_d(ini, "Tail", c->tail);
    c->tailGap               = ini_d(ini, "TailGapSeconds", c->tailGap);
    c->tailGain              = ini_d(ini, "TailGainPctPerSecond", c->tailGain);
    c->tailMax               = ini_d(ini, "TailMaxPct", c->tailMax);
    c->hunt                  = (int)ini_d(ini, "Hunt", c->hunt);
    c->huntPct               = ini_d(ini, "HuntPct", c->huntPct);
    c->huntPerSecond         = ini_d(ini, "HuntPctPerSecond", c->huntPerSecond);
    c->huntFreeGap           = ini_d(ini, "HuntFreeGapSeconds", c->huntFreeGap);
    c->huntMax               = ini_d(ini, "HuntMaxPct", c->huntMax);
    c->huntFadeStart         = ini_d(ini, "HuntFadeStartMetres", c->huntFadeStart);
    c->huntFadeEnd           = ini_d(ini, "HuntFadeEndMetres", c->huntFadeEnd);
    c->huntRate              = ini_d(ini, "HuntRatePctPerSecond", c->huntRate);
    c->huntCornerShare       = ini_d(ini, "HuntCornerShare", c->huntCornerShare);
    c->huntPhysShare         = ini_d(ini, "HuntPhysicsShare", c->huntPhysShare);
    c->antiGloat             = (int)ini_d(ini, "AntiGloat", c->antiGloat);
    c->antiGloatMetres       = ini_d(ini, "AntiGloatMetres", c->antiGloatMetres);
    c->antiGloatSeconds      = ini_d(ini, "AntiGloatSeconds", c->antiGloatSeconds);
    c->antiGloatOffCars      = (int)ini_d(ini, "AntiGloatOffCars", c->antiGloatOffCars);
    c->antiGloatOffMetres    = ini_d(ini, "AntiGloatOffMetres", c->antiGloatOffMetres);
    c->mistakeScale          = ini_d(ini, "AiMistakeScale", c->mistakeScale);
    c->hudIndicators         = (int)ini_d(ini, "HudIndicators", c->hudIndicators);
    c->trendWindow           = ini_d(ini, "TrendWindowSeconds", c->trendWindow);
    c->trendDeadband         = ini_d(ini, "TrendDeadbandMps", c->trendDeadband);
    if (c->pitLevelMax < c->pitLevelMin) c->pitLevelMax = c->pitLevelMin;
    c->kerbSmooth            = (int)ini_d(ini, "KerbSmooth", c->kerbSmooth);
    c->kerbRamp              = ini_d(ini, "KerbRampMetres", c->kerbRamp);
    c->kerbProfile           = (int)ini_d(ini, "KerbProfile", c->kerbProfile);
    c->kpRamp                = ini_d(ini, "KerbProfileRampMetres", c->kpRamp);
    c->kpOuter               = ini_d(ini, "KerbProfileOuterMetres", c->kpOuter);
    c->kpTaper               = ini_d(ini, "KerbProfileTaperMetres", c->kpTaper);
    c->kpGap                 = ini_d(ini, "KerbProfileJoinGapMetres", c->kpGap);
    c->kpMaxH                = ini_d(ini, "KerbProfileMaxHeightMetres", c->kpMaxH);
    c->kpMaxW                = ini_d(ini, "KerbProfileMaxWidthMetres", c->kpMaxW);
    c->kpCell                = ini_d(ini, "KerbCheckMetres", c->kpCell);
    c->kpRow                 = ini_d(ini, "KerbProfileRowMetres", c->kpRow);
    c->kpBright              = ini_d(ini, "KerbPaintBrightness", c->kpBright);
    c->kpSat                 = ini_d(ini, "KerbPaintSaturation", c->kpSat);
    c->kpWear                = ini_d(ini, "KerbPaintWear", c->kpWear);
    c->kerbTextures          = (int)ini_d(ini, "KerbTextures", c->kerbTextures);
    c->kpAlong               = ini_d(ini, "KerbPaintLengthScale", c->kpAlong);
    c->kpJoin                = ini_d(ini, "KerbProfileJoinMetres", c->kpJoin);
    c->kpJoinSlope           = ini_d(ini, "KerbProfileMaxJoinSlope", c->kpJoinSlope);
    c->kpRise                = ini_d(ini, "KerbProfileRiseFactor", c->kpRise);
    c->kerbVisual            = (int)ini_d(ini, "KerbVisual", c->kerbVisual);
    c->kerbPaint             = (int)ini_d(ini, "KerbPaint", c->kerbPaint);
    c->kerbPaintCell         = ini_d(ini, "KerbPaintCellMetres", c->kerbPaintCell);
    c->kerbPaintStripe       = ini_d(ini, "KerbPaintStripeShare", c->kerbPaintStripe);
    c->kerbPaintDraw         = ini_d(ini, "KerbPaintDrawMetres", c->kerbPaintDraw);
    c->kerbPaintLift         = ini_d(ini, "KerbPaintLiftMetres", c->kerbPaintLift);
    c->kerbMaxSlope          = ini_d(ini, "KerbMaxSlope", c->kerbMaxSlope);
    c->kerbMaxLip            = ini_d(ini, "KerbMaxLipMetres", c->kerbMaxLip);
    c->mirrorZoom            = (int)ini_d(ini, "MirrorZoom", c->mirrorZoom);
    c->mirrorZoomIdle        = ini_d(ini, "MirrorZoomIdle", c->mirrorZoomIdle);
    c->mirrorZoomMax         = ini_d(ini, "MirrorZoomMax", c->mirrorZoomMax);
    c->mirrorZoomRange       = ini_d(ini, "MirrorZoomRangeMetres", c->mirrorZoomRange);
    c->mirrorFrame           = ini_d(ini, "MirrorFrame", c->mirrorFrame);
    c->mirrorZoomTime        = ini_d(ini, "MirrorZoomSeconds", c->mirrorZoomTime);
    c->mirrorZoomRate        = ini_d(ini, "MirrorZoomRate", c->mirrorZoomRate);
    c->mirrorFixedZoom       = ini_d(ini, "MirrorFixedZoom", c->mirrorFixedZoom);
    c->feed                  = (int)ini_d(ini, "Feed", c->feed);
    c->feedRate              = ini_d(ini, "FeedRatePerLap", c->feedRate * 100.0) / 100.0;
    c->feedAheadShare        = ini_d(ini, "FeedAheadShare", c->feedAheadShare);
    c->feedMax               = ini_d(ini, "FeedMax", c->feedMax);
    c->feedSlew              = ini_d(ini, "FeedRatePerSecond", c->feedSlew);
    c->leaderRunaway         = ini_d(ini, "LeaderRunawaySeconds", c->leaderRunaway);
    c->leaderFeedMin         = ini_d(ini, "LeaderFeedMin", c->leaderFeedMin);
    c->rhythmPaceBand        = ini_d(ini, "RhythmPaceBand", c->rhythmPaceBand);
    c->mistakeEcho           = ini_d(ini, "MistakeEcho", c->mistakeEcho);
    c->raceMasterSpacing     = (int)ini_d(ini, "RaceMasterSpacingLaps", c->raceMasterSpacing);
    c->difficulty            = ini_d(ini, "Difficulty", c->difficulty);
    c->lock                  = (int)ini_d(ini, "LapLock", c->lock);
    c->lockLaps              = (int)ini_d(ini, "LapLockLaps", c->lockLaps);
    c->lockCount             = (int)ini_d(ini, "LapLockCount", c->lockCount);
    c->lockRange             = ini_d(ini, "LapLockRangeSeconds", c->lockRange);
    c->pack                  = (int)ini_d(ini, "Pack", c->pack);
    c->packGap               = ini_d(ini, "PackGapSeconds", c->packGap);
    c->ramZone               = ini_d(ini, "NoRamZoneMetres", c->ramZone);
    c->ramClosing            = ini_d(ini, "NoRamClosingKmh", c->ramClosing);
    c->ramCut                = ini_d(ini, "NoRamLiftPct", c->ramCut);
    c->packRange             = ini_d(ini, "PackRangeSeconds", c->packRange);
    c->packNeg               = ini_d(ini, "PackMaxSlowdown", c->packNeg);
    if (c->lockLaps < 2) c->lockLaps = 2;
    if (c->lockCount < 1) c->lockCount = 1;
    if (c->lockCount > 8) c->lockCount = 8;
    if (c->feedRate < 0) c->feedRate = 0;
    if (c->feedRate > 0.5) c->feedRate = 0.5;
    if (c->feedMax > 15.0) c->feedMax = 15.0;
    if (c->feedSlew < 0.05) c->feedSlew = 0.05;
    if (c->diveRange < 2.0) c->diveRange = 2.0;
    if (c->kerbMaxLip < 0.05) c->kerbMaxLip = 0.05;
    if (c->kerbRamp < 0.1) c->kerbRamp = 0.1;
    c->engagePosition        = (int)ini_d(ini, "EngageAtPosition", c->engagePosition);
    c->behindBoost           = ini_d(ini, "BehindTopBoost", c->behindBoost);
    c->engageRamp            = ini_d(ini, "EngageRampSeconds", c->engageRamp);
    c->overlay         = (int)ini_d(ini, "Overlay", c->overlay);
    c->meterFullScale  = ini_d(ini, "MeterFullScale", c->meterFullScale);
    c->meterSmoothing  = ini_d(ini, "MeterSmoothing", c->meterSmoothing);
    c->pushThreshold   = ini_d(ini, "PushGlowThreshold", c->pushThreshold);
    c->meterFinishBaseline = (int)ini_d(ini, "MeterFinishBaseline", c->meterFinishBaseline);
    g_glowHz           = ini_d(ini, "PushGlowHz", 0.175);
    g_ovX              = (int)ini_d(ini, "OverlayOffsetX", 0);
    g_ovY              = (int)ini_d(ini, "OverlayOffsetY", 0);
    g_ovW              = (int)ini_d(ini, "OverlayWidth", 0);
    if (c->rampLaps < 0.1) c->rampLaps = 0.1;
    if (c->meterFullScale < 0.005) c->meterFullScale = 0.005;
    if (c->meterSmoothing < 0.1) c->meterSmoothing = 0.1;
}

/* ---- installation ---- */

/* ---------------- the start grid: fastest at the back ----------------
 * pc_grid_start(dc, course, order, pos, rot) places entry i (DynamicsConductor::initialize calls it
 * for i = 0..n-1) at grid place `order'. The player (car 0) keeps its place; the AI cars take the
 * other places by PP (the PP module's names, "...755PP"): the slowest at the front, the fastest at
 * the back. Ties keep the game's order. */
typedef void (*fn_grid)(void *dc, void *course, int order, float *pos, float *rot);
static fn_grid o_grid;
static void *g_gridDc; static int g_gridCall, g_gridN, g_gridMap[64];
static int name_pp(const char *s)
{
    const char *p = s ? strstr(s, "PP") : NULL, *last = NULL;
    while (p) { last = p; p = strstr(p + 2, "PP"); }
    if (!last || last == s) return -1;
    const char *d = last; while (d > s && d[-1] >= '0' && d[-1] <= '9') d--;
    return d < last ? atoi(d) : -1;
}
__attribute__((force_align_arg_pointer)) static void h_grid(void *dc, void *course, int order, float *pos, float *rot)
{
    if (!K.cfg.gridFastBack || !dc) { o_grid(dc, course, order, pos, rot); return; }
    if (dc != g_gridDc || g_gridCall >= g_gridN) { g_gridDc = dc; g_gridCall = 0; g_gridN = 0; }
    int i = g_gridCall++;
    if (i == 0) {
        g_gridN = 0;
        char *org = *(char **)((char *)dc + DC_ORG);
        char *eb = org ? *(char **)(org + ORG_ENTRIES) : NULL;
        int n = eb ? *(int *)(eb + EB_COUNT) : 0;
        char **cars = eb ? *(char ***)(eb + EB_CARS) : NULL;
        fn_name pp = pp_name2();
        if (cars && n >= 2 && n <= 64 && pp != f_name2) {
            int ppv[64], idx[64], m = 0, ok = 1;
            for (int j = 1; j < n; j++) {
                ppv[j] = cars[j] ? name_pp(pp(cars[j] + EC_INFO)) : -1;
                if (ppv[j] < 0) ok = 0;
                idx[m++] = j;
            }
            if (ok) {
                for (int a = 1; a < m; a++) { int v = idx[a], b = a - 1;      /* stable by PP, slowest first */
                    while (b >= 0 && ppv[idx[b]] > ppv[v]) { idx[b + 1] = idx[b]; b--; } idx[b + 1] = v; }
                g_gridN = n; g_gridMap[0] = order;                      /* the player keeps its place */
                int slot = 0;
                for (int a = 0; a < m; a++) { if (slot == order) slot++; g_gridMap[idx[a]] = slot++; }
                for (int a = 0; a < m; a++) {
                    const char *nm = pp(cars[idx[a]] + EC_INFO);
                    lg("grid: place %2d - %s (%d PP)", g_gridMap[idx[a]] + 1, nm ? nm : "?", ppv[idx[a]]);
                }
                lg("grid: fastest at the back - %d AI cars by PP, you keep place %d", m, order + 1);
            } else lg("grid: PP not readable for every car - the game's order kept");
        }
        if (!g_gridN) g_gridN = 64;            /* (no remap this race: count calls only) */
    }
    int o = (g_gridN != 64 && i < g_gridN) ? g_gridMap[i] : order;
    o_grid(dc, course, o, pos, rot);
}

typedef struct { const char *name; DWORD thunk, func; void *hook; void **orig; } Hook;

static int patch_thunk(char *base, Hook *h)
{
    unsigned char *t = (unsigned char *)base + h->thunk;
    if (t[0] != 0xE9) return 0;
    DWORD old;
    if (!VirtualProtect(t, 5, PAGE_EXECUTE_READWRITE, &old)) return 0;
    *(int *)(t + 1) = (int)((char *)h->hook - (char *)(t + 5));
    VirtualProtect(t, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), t, 5);
    return 1;
}

void gt3ai_install(void)
{
    char *base = (char *)GetModuleHandleA(NULL);
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS32 *nt = (IMAGE_NT_HEADERS32 *)(base + dos->e_lfanew);
    char dir[MAX_PATH], path[MAX_PATH];
    GetModuleFileNameA(NULL, dir, MAX_PATH);
    char *s = strrchr(dir, '\\'); if (s) s[1] = 0;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || nt->FileHeader.TimeDateStamp != EXE_TIMESTAMP ||
        nt->OptionalHeader.SizeOfImage != EXE_IMAGESIZE)
        return;   /* not the supported gt3pc.exe: stay a plain ksuser.dll */

    QueryPerformanceFrequency(&g_qpf);
    snprintf(path, sizeof path, "%sGT3AdaptiveAI.log", dir);
    g_log = fopen(path, "w");
    K.log = lg;
    snprintf(path, sizeof path, "%sGT3AdaptiveAI.ini", dir);
    load_config(path);
    lstrcpynA(g_iniPath, path, MAX_PATH);
    snprintf(K.memPath, sizeof K.memPath, "%sGT3AdaptiveAI_grid.txt", dir);

    Hook hooks[] = {
        { "ai_drive",            0x1AB59, 0x1C70E0, (void *)h_ai_drive,  (void **)&o_ai_drive },
        { "ai_corner_speed",     0x10B36, 0x1C5B00, (void *)h_corner,    (void **)&o_corner },
        { "ai_look_ahead",       0x04778, 0x1C8420, (void *)h_look,      (void **)&o_look },
        { "car_input_ai_apply",  0x15BEF, 0x1003C0, (void *)h_apply,     (void **)&o_apply },
        { "car_time_scale",      0x12396, 0x1EAFB0, (void *)h_timescale, (void **)&o_timescale },
        { "car_crash_sound_add", 0x1A046, 0x21AA50, (void *)h_crash,     (void **)&o_crash },
        { "car_tyre_wear",       0x17639, 0x0F5450, (void *)h_wear,      (void **)&o_wear },
        { "car_tyre_check",      0x13C05, 0x0F4B60, (void *)h_tycheck,   (void **)&o_tycheck },
        { "RaceDisplay::draw2D", 0x1444D, 0x1E14F0, (void *)h_rd3,       (void **)&o_rd3 },
        { "RaceTimeDisplay::draw", 0x147EA, 0x1E5940, (void *)h_tdraw,   (void **)&o_tdraw },
        { "RaceMiniMap::drawCar", 0x0465B, 0x1E96D0, (void *)h_drawCar,  (void **)&o_drawCar },
        { "RaceMiniMapData::project", 0x2580B, 0x1E9B20, (void *)h_project, (void **)&o_project },
        { "pc_course_scale_apply", 0x10AC8, 0x07FA20, (void *)h_scale_apply, (void **)&o_scale_apply },
        { "RacePS2Base::drawMirror", 0x1787D, 0x1D3A20, (void *)h_mirror, (void **)&o_mirror },
        { "course_draw_parts",   0x1BE0F, 0x111770, (void *)h_parts,     (void **)&o_parts },
        { "pc_course_draw_end",  0x032DD, 0x07F760, (void *)h_cdend,     (void **)&o_cdend },
        { "runway_query_contacts", 0x212BF, 0x113520, (void *)h_contacts, (void **)&o_contacts },
        { "pc_grid_start",       0x02E55, 0x0B4190, (void *)h_grid,      (void **)&o_grid },
    };
    g_font       = base + RVA_FONT;
    f_select     = (fn_font_s)(base + 0x22E8F0);
    f_puts       = (fn_font_s)(base + 0x22E8E0);
    f_setColor   = (fn_font_u)(base + 0x22E110);
    f_setAlign   = (fn_font_i)(base + 0x22E100);
    f_flush      = (fn_font_v)(base + 0x22E880);
    f_setPos3    = (fn_font_pos)(base + 0x22E240);
    f_hudColor   = (fn_hud_color)(base + 0x09B730);
    f_pglColor   = (fn_pgl_color)(base + 0x249C20);
    f_pglColor4f = (fn_pgl_color4f)(base + 0x249D80);
    f_gfxEnable  = (fn_gfx_enable)(base + 0x245A80);
    f_blend      = (fn_blend)(base + 0x245080);
    f_fill       = (fn_fill)(base + 0x1E78B0);
    f_align      = (fn_align)(base + 0x1E71B0);
    f_alignf     = (fn_alignf)(base + 0x1E7210);   /* race_align_posf */
    f_strw       = (fn_strw)(base + 0x22EA90);     /* text_string_width */
    f_charH      = (fn_charh)(base + 0x22EA00);    /* text_char_height */
    f_imgSize    = (fn_imgsize)(base + 0x0A0300);  /* pc_image_draw_size */
    f_setSize    = (fn_setsize)(base + 0x22E470);  /* Font::setSize */
    f_rawX       = (fn_rawx)(base + 0x22DB30);     /* Font::getScaleRawX */
    f_scissor    = (fn_scissor)(base + 0x1BE4A0);  /* race_menu_set_scissor */
    g_gsScissor  = (unsigned *)(base + 0x3174E00); /* GS SCISSOR (gfx_set_scissor) */
    g_gsDirty    = (unsigned *)(base + 0x3174E48);
    f_name1      = (fn_name)(base + 0x1190E0);   /* CarEquipments::getName1 */
    f_name2      = (fn_name)(base + 0x119160);   /* CarEquipments::getName2 */
    int n = sizeof hooks / sizeof hooks[0];
    for (int i = 0; i < n; i++) {     /* verify everything before touching anything */
        unsigned char *t = (unsigned char *)base + hooks[i].thunk;
        if (t[0] != 0xE9 || (DWORD)(t + 5 + *(int *)(t + 1) - (unsigned char *)base) != hooks[i].func) {
            lg("build mismatch at %s: mod disabled", hooks[i].name);
            return;
        }
        *hooks[i].orig = base + hooks[i].func;
    }
    if (!K.cfg.enabled) { lg("disabled in GT3AdaptiveAI.ini"); return; }
    for (int i = 0; i < n; i++) if (!patch_thunk(base, &hooks[i])) { lg("patch failed: %s", hooks[i].name); return; }
    g_active = 1;
    mirror_reset(&g_mz);
    lg("HUD overlay %s", K.cfg.overlay ? "on" : "off");
    lg("tyres: AI pit by its own plan %s (gauge levels %.0f..%.0f, stays out to the flag below %.0f), wear match %s "
       "(x%.2f..%.2f), push/save %+.1f%%/-%.1f%% pace, x%.2f/x%.2f wear, stop %.0f s; tail %s (> %.1f s, +%.1f%%/s, max %.0f%%)",
       K.cfg.tyreStrategy ? "on" : "off", K.cfg.pitLevelMin, K.cfg.pitLevelMax, K.cfg.stretchLevel,
       K.cfg.wearMatch ? "on" : "off", 1.0 - K.cfg.wearMatchSpread, 1.0 + K.cfg.wearMatchSpread,
       K.cfg.pushPace, K.cfg.savePace, K.cfg.pushWear, K.cfg.saveWear, K.cfg.pitLoss,
       K.cfg.tail ? "on" : "off", K.cfg.tailGap, K.cfg.tailGain, K.cfg.tailMax);
    lg("hunt: %s (+%.0f%% +%.1f%%/s beyond %.0f s, max %.0f%%, fades %.0f..%.0f m, corner %.2f / physics %.2f); "
       "anti-gloat: %s (%.0f m / %.0f s, off at %d cars within %.0f m); AI mistakes x%.2f; HUD indicators %d; trend %.0f s +-%.1f m/s",
       K.cfg.hunt ? "on" : "off", K.cfg.huntPct, K.cfg.huntPerSecond, K.cfg.huntFreeGap, K.cfg.huntMax,
       K.cfg.huntFadeStart, K.cfg.huntFadeEnd, K.cfg.huntCornerShare, K.cfg.huntPhysShare,
       K.cfg.antiGloat ? "on" : "off", K.cfg.antiGloatMetres, K.cfg.antiGloatSeconds, K.cfg.antiGloatOffCars,
       K.cfg.antiGloatOffMetres, K.cfg.mistakeScale, K.cfg.hudIndicators, K.cfg.trendWindow, K.cfg.trendDeadband);
    lg("kerbs on a height-scaled course: %s; mirror zoom: %s (idle x%.1f, up to x%.1f within %.0f m); "
       "dive: %s (within %.0f m)", K.cfg.kerbSmooth == 2 ? "smooth ramps always" : K.cfg.kerbSmooth ? "smooth ramps on scaled courses" : "as the game makes them",
       K.cfg.mirrorZoom == 2 ? "fixed" : K.cfg.mirrorZoom ? "on" : "off",
       K.cfg.mirrorZoom == 2 ? K.cfg.mirrorFixedZoom : K.cfg.mirrorZoomIdle, K.cfg.mirrorZoomMax, K.cfg.mirrorZoomRange,
       K.cfg.dive ? "on" : "off", K.cfg.diveRange);
    lg("pressure %s: < %.0f m for %.1f s", K.cfg.pressure ? "on" : "off", K.cfg.pressureDist, K.cfg.pressureTime);
    lg("reward feed %s: cars ahead give back up to %.0f%% of the gap per lap (others x%.2f, max %.1f%%), "
       "leader > %.0f s always fed at rhythm %.2f; mistake echo x%.1f, race master %.2f/lap every %d laps; difficulty %+.1f%%",
       K.cfg.feed ? "on" : "off", K.cfg.feedRate * 100.0, K.cfg.feedAheadShare, K.cfg.feedMax, K.cfg.leaderRunaway,
       K.cfg.leaderFeedMin, K.cfg.mistakeEcho, K.cfg.raceMasterChance, K.cfg.raceMasterSpacing, K.cfg.difficulty);
    lg("lap lock %s: cars ahead run the middle of your first %d clean laps within %.1f s (laps 2..%d), never faster than "
       "the fastest of them; model blends in over %d laps. Pack %s from P2: cars behind within %.0f s, %.1f s apart",
       K.cfg.lock ? "on" : "off", K.cfg.lockCount, K.cfg.lockRange, K.cfg.lockLaps, K.cfg.lockLaps,
       K.cfg.pack ? "on" : "off", K.cfg.packRange, K.cfg.packGap);
    lg("character: personalities %d nemesis %d opportunism %d race master %d stints %d clean racing %d rival %d",
       K.cfg.personalities, K.cfg.nemesis, K.cfg.opportunism, K.cfg.raceMaster, K.cfg.stints,
       K.cfg.cleanRacing, K.cfg.rivalOn);
    lg("GT3 Adaptive AI active: finish gap <= %.1f s, pace %.2f..%.2f, blocking %s (<%.0f km/h, <= %.1f m)",
       K.cfg.finishGapMax, K.cfg.paceMin, K.cfg.paceMax, K.cfg.blocking ? "on" : "off",
       K.cfg.blockClosingKmh, K.cfg.carWidth);
}
