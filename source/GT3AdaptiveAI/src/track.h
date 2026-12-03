/* GT3 Adaptive AI - the course's road surface (the game's Runway, T457), read-only walks
 * plus one load-time fix: kerbs keep their original height profile on a course whose
 * height has been scaled (gt3pc.ini CourseScaleY).  No Windows / game-call dependencies:
 * the structures are the game's own data, laid out as in the 32-bit game. */
#ifndef GT3AI_TRACK_H
#define GT3AI_TRACK_H

#include <stdint.h>

typedef struct {                        /* RunwayVertex, 0x10 */
    float x, y, z;                      /* y up */
    uint16_t u, v;
} TrVertex;

typedef struct {                        /* RunwayTri, 0x10 */
    uint16_t v[3];
    uint16_t unk_06;
    uint16_t attr;                      /* surface code: 1 kerb, 2/3/4/6 off the course */
    uint16_t unk_0A;
    uint16_t attr2;
    uint16_t unk_0E;
} TrTri;

typedef struct {                        /* RunwaySector, 0x40 */
    uint8_t   unk_00[4];
    TrVertex *verts;                    /* 0x04 */
    TrTri    *tris;                     /* 0x08 */
    uint8_t   unk_0C[4];
    uint16_t *lines;                    /* 0x10 */
    uint16_t  lineCount;                /* 0x14 */
    uint16_t  neighbourCount;           /* 0x16 */
    uint16_t  neighbours[20];           /* 0x18 */
} TrSector;

typedef struct {                        /* RunwayCellMap */
    uint16_t **cells;                   /* (nx-1)*(nz-1), row j = z interval */
    int16_t    nx, nz;
    float      bounds[1];               /* nx x bounds, then nz z bounds */
} TrCellMap;

typedef struct {                        /* Runway (the fields used) */
    uint8_t    unk_00[0x18];
    float      lapLength;               /* 0x18 */
    uint8_t    unk_1C[0x14];
    uint32_t   sectorCount;             /* 0x30 */
    TrSector  *sectors;                 /* 0x34 */
    uint8_t    unk_38[0x10];
    TrCellMap *triMap;                  /* 0x48 */
    TrCellMap *pointMap;                /* 0x4C */
} TrRunway;

#ifdef _WIN32
_Static_assert(sizeof(TrVertex) == 0x10, "TrVertex");
_Static_assert(sizeof(TrTri) == 0x10, "TrTri");
_Static_assert(sizeof(TrSector) == 0x40, "TrSector");
_Static_assert(__builtin_offsetof(TrRunway, sectorCount) == 0x30, "Runway.sectorCount");
_Static_assert(__builtin_offsetof(TrRunway, triMap) == 0x48, "Runway.triMap");
_Static_assert(__builtin_offsetof(TrCellMap, bounds) == 0x08, "CellMap.bounds");
#endif

#define TR_KERB(a)     ((a) == 1 || (a) == 13)
#define TR_OFF(a)      ((a) == 2 || (a) == 3 || (a) == 4 || (a) == 6)

int tr_valid(const TrRunway *r);

/* ---- kerbs: smooth ramps from the road up to the kerb's highest part (track.c) ----
 * on the course as loaded (after the game's height scale): every kerb vertex above the
 * curve  road + peak x smoothstep(distance in from the road edge / ramp)  is lowered onto
 * it; vertices where kerb meets road never move. */
typedef struct {
    int   nKerbTris, nKerbVerts, nShared; /* kerb triangles; kerb vertices, of them on the road edge */
    int   nAdjust, nSkipped;            /* lowered onto the curve; not readable as a kerb */
    int   nSegs;                        /* road-edge segments */
    int   nFar, nTall;                  /* skipped: no road edge within 8 m; higher than KerbMaxLip */
    float maxLip;                       /* m: the highest kerb part found */
    float slopeBefore, slopeAfter;      /* 90th percentile of rise / distance from the road edge */
    int   bandN[5]; float bandLip[5];   /* inner vertices by distance from the road edge:
                                           <0.1, 0.1-0.3, 0.3-0.6, 0.6-1, >1 m; their mean height */
} KerbStats;

int kerb_smooth(TrRunway *r, float ramp, float maxSlope, float maxLip, KerbStats *st);   /* 0: data not readable */

/* what kerb_smooth did, for the drawn course: every lowered vertex (x, z, height before /
 * after, scaled course units) and every kerb triangle with a lowered corner (corners as
 * x, y, z after, plus d = distance in from the road edge and the ramp length there) */
typedef struct { float x, z, y0, y1; } KerbMove;
typedef struct { float p[3][3]; float d[3]; float ramp; } KerbTri;
typedef struct {
    KerbMove *mv; int nMv;
    KerbTri  *tri; int nTri;
} KerbOut;
int  kerb_smooth_ex(TrRunway *r, float ramp, float maxSlope, float maxLip, KerbStats *st, KerbOut *out);
void kerb_out_free(KerbOut *o);

/* the drawn course (a ModelSet in memory; delta: added to its stored addresses, 0 in the
 * game): every position equal (2 mm) to a lowered vertex, height / sy, gets its new height.
 * Returns the positions moved; *nPk: packets touched, *nMiss: lowered vertices not found. */
int  kerb_visual(void *modelSet, long delta, const KerbOut *o, float sy, int *nPk, int *nMiss);

/* the paint over the reshaped kerbs: 20 cm checks on the top, red / blue / white 20 cm
 * stripes up the ramp (stripeShare of it), raised lift m; in the drawn course's units
 * (height / sy).  Chunks of <= 64 strip vertices, each with its centre and radius. */
typedef struct { float cx, cz, r; int first, n, tex; } KerbChunk;   /* tex: the texture slot (-1: flat colour) */
typedef struct {
    float *xyz; unsigned *rgba; float *uv; int nV, capV;          /* uv: 2 per vertex (textured), else NULL */
    KerbChunk *ch; int nCh, capCh;
    int nPoly;
} KerbMesh;
int  kerb_paint_build(const KerbOut *o, float sy, float cell, float stripeShare, float lift, KerbMesh *m);
void kerb_mesh_free(KerbMesh *m);

/* ---- surface queries (x, z: world; yHint: the car's height, picks the level) ----
 * the surface code under (x, z), -1 when there is no road triangle there */
int   tr_surface_at(const TrRunway *r, float x, float z, float yHint);
/* free room from (x, z) along the unit direction (dx, dz): the distance to the first
 * point that is off the course or has no road (kerbs count as track), up to maxD */
float tr_room(const TrRunway *r, float x, float z, float dx, float dz, float yHint,
              float maxD, float step);

#endif

/* ---- the F1 kerb profile (replaces the ramps above when on) ----
 * Every kerb is found as chains along its road edge.  Each chain gets one height - the
 * highest part of that kerb above the road (H) - and becomes:
 *   on the road:  an S curve (smootherstep) from the road W m out up to H at the edge
 *   on the kerb:  flat at H all the way across (its width from its own vertices)
 *   past it:      an S curve back down to the ground over outer m
 *   at its ends:  H tapers to nothing over taper m; chains with gaps up to gapMax m are
 *                 joined into one kerb.
 * Physics follows it through the wheel contacts (kp_contact); the paint draws it. */
typedef struct {
    float x, z, y;              /* the road edge (scaled course units) */
    float nx, nz;               /* unit, across into the road */
    float u;                    /* m along the chain */
    float w;                    /* kerb width m in from the edge */
    float f;                    /* taper 0..1 */
    float H;                    /* the kerb's height here (m above the edge) */
    float dp;                   /* m in from the edge to its highest part (the dish ends there) */
    int   nV;                   /* kerb vertices found for it */
    float rd;                   /* the road just off the edge, relative to the edge (m) */
    float yj, sj;               /* (unused) */
    float yo;                   /* the ground just behind the kerb, relative to its edge */
    float ext;                  /* m behind the width the new kerb reaches: the fall, or over a
                                   platform up to its barrier */
    int   plat;                 /* 1: a platform (flat ground at the kerb's top) behind it */
    int   steep;                /* 1: a step / unreadable - S curve to the top instead */
    int   ch;                   /* its chain */
    int   drop;                 /* seen from its top edge: not a road edge (5a) */
} KpStation;
typedef struct { int first, n; float H; int joins; } KpChain;
typedef struct {
    KpStation *st; int nSt;
    KpChain *ch; int nCh;
    float W, maxW, Wo;          /* the road ramp, the widest kerb, the fall on the far side */
    float *xs; int nXs, capXs;  /* Seattle: crossings / ridges with road both sides (x, z): left as they are */
    /* the station segments by cell */
    float gx0, gz0, gcs; int gnx, gnz; int *gHead, *gNext, *gSeg; int nG;
    /* the build, for the log */
    int nSegs, nSides, nJoins, nKerbV, nTall, nDup, nFacing, nSteepSt, nTopEdge, nPlat, nMoved, nFlat, nGutter, nTrim; int flags; const TrRunway *rw; float Hmax, lenSum, kj, Havg, Hcap, rise;
} KerbProfile;
typedef struct { float W, step, taper, gapMax, maxLip, minW, maxH, outer, maxW, join, maxSlope, scale, rise; int flags; } KpCfg;
/* KpCfg.flags: KP_SEATTLE - the Seattle fixes (2026-12-03 00:55): a kerb seen from its top (platform)
 * edge is moved to its foot and turned to face the road there; old kerbs are only flattened to the
 * height of their own road / platform edges; flat kerbs (crossings) are left alone */
#define KP_SEATTLE 1
int  kp_build(const TrRunway *r, const KpCfg *cfg, KerbProfile *kp);
void kp_free(KerbProfile *kp);
/* the profile's height at (x, z): the road (or kerb) there is h0 with slope (g0x, g0z);
 * 1: covered - *h and its slope (*gx, *gz), and where on the kerb (*u along, *s across:
 * + into the road) */
int  kp_height(const KerbProfile *kp, float x, float z, float h0, float g0x, float g0z, int onKerb,
               float *h, float *gx, float *gz, float *u, float *s);
/* the paint: 3-colour checks of about cell m locked to the stations (along) and the
 * profile's rows (across), raised lift; the S curve in rows of rampRow m.
 * Colours: rgba[3] (red, white, blue). Heights through ground() for the road. */
int  kp_paint_build(const KerbProfile *kp, const TrRunway *r, float sy, float cell, float rampRow,
                    float lift, const unsigned rgba[3], float wear, KerbMesh *m);
/* the kerbs in the course's own kerb textures, mixed in a way the course does not: each kerb
 * (one whole strip, corner to corner) gets one look from the race's seed - a two-tone texture
 * run on as the course maps it, or its two halves as blocks / checks, or a light and a dark
 * texture alternating in blocks / checks - with its own block length, mirroring and offsets.
 * Nothing changes at random within a kerb.  Per texture: axis 0 = its s runs along the kerb (1: t), and the course's
 * own density along / across (repeats per metre). */
typedef struct { int axis; float al, ac; int cls; } KpTex;   /* cls 0 dark, 1 light, 2 two-tone */
typedef struct {
    int nTex; KpTex tex[8];
    unsigned seed;
    int style;          /* 0 blocks across the whole width, 1 checks (rows across) */
    float block;        /* m along (and across for checks) */
    int order[8];       /* the shuffled cycle of the slots */
    int flipA, flipC;   /* mirror along / across */
    float along;        /* each colour this many times longer along the kerb (KerbPaintLengthScale, 2) */
} KpTexPlan;
void kp_tex_plan(KpTexPlan *tp, unsigned seed);   /* fills seed, style, block, order, flips (nTex, tex set) */
int  kp_paint_build_tex(const KerbProfile *kp, const TrRunway *r, float sy, float rampRow, float lift,
                        float wear, const KpTexPlan *tp, KerbMesh *m);
int  tr_road_height(const TrRunway *r, float x, float z, float yHint, float *out);   /* road, not kerb */
int  tr_any_height(const TrRunway *r, float x, float z, float yHint, float *out);    /* any surface */
/* the drawn and the driven kerb under the profile: every kerb vertex higher than the
 * profile less 1 cm comes down to it (no old kerb pokes through the paint); the moves
 * (scaled units) for kerb_visual.  Returns the vertices moved. */
int  kp_clamp(const KerbProfile *kp, TrRunway *r, KerbOut *out);
int  tr_each_tri(const TrRunway *r, void (*fn)(void *, const TrTri *, const TrVertex *), void *ctx);
