/* GT3 Adaptive AI - the course's road surface (track.h). */
#include "track.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>

int tr_valid(const TrRunway *r)
{
    if (!r || !r->sectors || !r->triMap) return 0;
    if (r->sectorCount == 0 || r->sectorCount > 65535) return 0;
    const TrCellMap *m = r->triMap;
    if (!m->cells || m->nx < 2 || m->nz < 2 || m->nx > 8192 || m->nz > 8192) return 0;
    return 1;
}

/* ---------------- pointer hash (vertices, triangles) ---------------- */
typedef struct { const void **key; int *val; int cap, n; } PHash;

static int ph_init(PHash *h, int want)
{
    int cap = 1024; while (cap < want * 2) cap <<= 1;
    h->key = (const void **)calloc(cap, sizeof(void *));
    h->val = (int *)malloc(cap * sizeof(int));
    h->cap = cap; h->n = 0;
    return h->key && h->val;
}
static void ph_free(PHash *h) { free(h->key); free(h->val); h->key = NULL; h->val = NULL; }
static unsigned ph_slot(const PHash *h, const void *p)
{
    uintptr_t x = (uintptr_t)p; x ^= x >> 17; x *= 0x9E3779B1u; x ^= x >> 13;
    return (unsigned)x & (unsigned)(h->cap - 1);
}
static int ph_grow(PHash *h)
{
    PHash g; if (!ph_init(&g, h->cap)) { ph_free(&g); return 0; }
    for (int i = 0; i < h->cap; i++) if (h->key[i]) {
        unsigned s = ph_slot(&g, h->key[i]);
        while (g.key[s]) s = (s + 1) & (unsigned)(g.cap - 1);
        g.key[s] = h->key[i]; g.val[s] = h->val[i]; g.n++;
    }
    ph_free(h); *h = g; return 1;
}
/* index of p; *isNew = 1 when added as `next` */
static int ph_get(PHash *h, const void *p, int next, int *isNew)
{
    if ((h->n + 1) * 2 > h->cap && !ph_grow(h)) return -1;
    unsigned s = ph_slot(h, p);
    while (h->key[s]) {
        if (h->key[s] == p) { *isNew = 0; return h->val[s]; }
        s = (s + 1) & (unsigned)(h->cap - 1);
    }
    h->key[s] = p; h->val[s] = next; h->n++; *isNew = 1;
    return next;
}

static int ph_find(const PHash *h, const void *p)
{
    if (!h->cap) return 0;
    unsigned s = ph_slot(h, p);
    while (h->key[s]) { if (h->key[s] == p) return 1; s = (s + 1) & (unsigned)(h->cap - 1); }
    return 0;
}

/* each item of the triMap: fn(sector, triangle index) */
typedef void (*ItemFn)(void *ctx, int sector, int item);
static void for_each_item(const TrCellMap *m, ItemFn fn, void *ctx)
{
    int cells = (m->nx - 1) * (m->nz - 1);
    for (int c = 0; c < cells; c++) {
        const uint16_t *p = m->cells[c];
        if (!p) continue;
        for (int guard = 0; p[0] != 0 && guard < 4096; p += p[0] + 2, guard++)
            for (int k = 0; k < p[0]; k++) fn(ctx, p[1], p[2 + k]);
    }
}

/* ---------------- kerbs ---------------- */

typedef struct {
    const TrRunway *r;
    PHash tris;                 /* unique triangles */
    const TrTri **tri; int *triSec; int nTri, capTri;
    int fail;
} Collect;

static void collect_item(void *vctx, int sector, int item)
{
    Collect *c = (Collect *)vctx;
    if (c->fail || sector < 0 || (unsigned)sector >= c->r->sectorCount) return;
    const TrSector *s = &c->r->sectors[sector];
    if (!s->tris || !s->verts) return;
    const TrTri *t = &s->tris[item];
    int isNew; int id = ph_get(&c->tris, t, c->nTri, &isNew);
    if (id < 0) { c->fail = 1; return; }
    if (!isNew) return;
    if (c->nTri == c->capTri) {
        int cap = c->capTri ? c->capTri * 2 : 4096;
        const TrTri **nt = (const TrTri **)realloc((void *)c->tri, cap * sizeof(*nt));
        int *ns = (int *)realloc(c->triSec, cap * sizeof(int));
        if (nt) c->tri = nt;
        if (ns) c->triSec = ns;
        if (!nt || !ns) { c->fail = 1; return; }
        c->capTri = cap;
    }
    c->tri[c->nTri] = t; c->triSec[c->nTri] = sector; c->nTri++;
}

/* ---- kerbs: smooth ramps from the road up to the kerb's highest part ----
 * Works on the course as it is (after the game's height scale), so it needs nothing from
 * the modifier.  Each kerb is read from its own mesh:
 *   edge vertices  - kerb vertices shared with a road triangle: where kerb meets road;
 *                    they are never moved, so road and kerb stay joined
 *   inner vertices - the rest of the kerb (its faces and top)
 * For an inner vertex v: the road edge near it is a line fitted through the edge vertices
 * within EDGE_R m (heights along it give the road surface under v, and v's distance d
 * across from it); the kerb's highest part near v is the largest height above the road
 * among inner vertices within PEAK_R m.  The kerb is then shaped as
 *     road + peak x smoothstep(d / ramp)
 * - flat where it meets the road, rising in an S-curve, full height from `ramp` metres in -
 * and v is lowered onto that curve where it stands above it (never raised, never below
 * the road).  A kerb narrower than the ramp keeps a lower top: a triangle mesh is straight
 * between its vertices, so the curve can only be as smooth as the vertices allow. */
#define EDGE_R  4.0
#define EDGE_R2 8.0
#define PEAK_R  3.0
#define GCELL   2.0

typedef struct { int *head, *next; int nb; const int *ids; int n; } Grid;   /* vertex buckets */

static unsigned gkey(int ix, int iz) { return ((unsigned)ix * 73856093u) ^ ((unsigned)iz * 19349663u); }

static int grid_build(Grid *g, TrVertex *const *vp, const int *ids, int n)
{
    g->nb = 1; while (g->nb < 2 * n) g->nb <<= 1;
    g->head = (int *)malloc(g->nb * sizeof(int));
    g->next = (int *)malloc((n ? n : 1) * sizeof(int));
    g->ids = ids; g->n = n;
    if (!g->head || !g->next) return 0;
    for (int b = 0; b < g->nb; b++) g->head[b] = -1;
    for (int k = 0; k < n; k++) {
        const TrVertex *q = vp[ids[k]];
        unsigned b = gkey((int)floor(q->x / GCELL), (int)floor(q->z / GCELL)) & (unsigned)(g->nb - 1);
        g->next[k] = g->head[b]; g->head[b] = k;
    }
    return 1;
}
static void grid_free(Grid *g) { free(g->head); free(g->next); g->head = g->next = NULL; }

/* vertex ids of g within R of (x, z) into out (cap), returns the count */
static int grid_near(const Grid *g, TrVertex *const *vp, double x, double z, double R, int *out, int cap)
{
    int n = 0, span = (int)ceil(R / GCELL);
    int cx = (int)floor(x / GCELL), cz = (int)floor(z / GCELL);
    for (int ix = cx - span; ix <= cx + span; ix++)
        for (int iz = cz - span; iz <= cz + span; iz++) {
            unsigned b = gkey(ix, iz) & (unsigned)(g->nb - 1);
            for (int k = g->head[b]; k >= 0; k = g->next[k]) {
                const TrVertex *q = vp[g->ids[k]];
                if ((int)floor(q->x / GCELL) != ix || (int)floor(q->z / GCELL) != iz) continue;
                double dx = q->x - x, dz = q->z - z;
                if (dx * dx + dz * dz > R * R) continue;
                if (n < cap) out[n++] = g->ids[k];
            }
        }
    return n;
}

/* the road edge near (x, z) from edge vertices: the road height under the point and the
 * point's distance across from the edge line (1 vertex: from that vertex) */
static int edge_at(TrVertex *const *vp, const int *ids, int n, double x, double z, double *h, double *d)
{
    if (n <= 0) return 0;
    double sw = 0, mx = 0, mz = 0, my = 0;
    for (int k = 0; k < n; k++) {
        const TrVertex *q = vp[ids[k]];
        double dx = q->x - x, dz = q->z - z, w = 1.0 / (sqrt(dx * dx + dz * dz) + 0.5);
        sw += w; mx += w * q->x; mz += w * q->z; my += w * q->y;
    }
    mx /= sw; mz /= sw; my /= sw;
    double cxx = 0, czz = 0, cxz = 0;
    for (int k = 0; k < n; k++) {
        const TrVertex *q = vp[ids[k]];
        double dx = q->x - x, dz = q->z - z, w = 1.0 / (sqrt(dx * dx + dz * dz) + 0.5);
        double ex = q->x - mx, ez = q->z - mz;
        cxx += w * ex * ex; czz += w * ez * ez; cxz += w * ex * ez;
    }
    if (n < 2 || cxx + czz < 1e-4 * sw) {           /* one point (or all at one spot) */
        const TrVertex *q = vp[ids[0]];
        double best = 1e30;
        for (int k = 0; k < n; k++) {
            const TrVertex *c = vp[ids[k]];
            double dd = (c->x - x) * (c->x - x) + (c->z - z) * (c->z - z);
            if (dd < best) { best = dd; q = c; }
        }
        *h = q->y; *d = sqrt(best);
        return 1;
    }
    double ang = 0.5 * atan2(2.0 * cxz, cxx - czz), ux = cos(ang), uz = sin(ang);
    /* heights along the line: weighted linear fit in t */
    double st = 0, stt = 0, sty = 0, sy = 0;
    for (int k = 0; k < n; k++) {
        const TrVertex *q = vp[ids[k]];
        double dx = q->x - x, dz = q->z - z, w = 1.0 / (sqrt(dx * dx + dz * dz) + 0.5);
        double t = (q->x - mx) * ux + (q->z - mz) * uz;
        st += w * t; stt += w * t * t; sty += w * t * q->y; sy += w * q->y;
    }
    double tv = (x - mx) * ux + (z - mz) * uz;        /* the point's place along the edge */
    double var = stt - st * st / sw, slope = var > 1e-9 ? (sty - st * sy / sw) / var : 0.0;
    *h = sy / sw + slope * (tv - st / sw);
    *d = fabs(-(x - mx) * uz + (z - mz) * ux);      /* across */
    return 1;
}

/* a vertex's position, quantized to 1 cm, as one key */
static uint64_t pkey(const TrVertex *v)
{
    int64_t x = (int64_t)llround(v->x * 100.0), y = (int64_t)llround(v->y * 100.0), z = (int64_t)llround(v->z * 100.0);
    uint64_t h = (uint64_t)x * 0x9E3779B97F4A7C15ull;
    h ^= (uint64_t)y * 0xC2B2AE3D27D4EB4Full + (h << 7);
    h ^= (uint64_t)z * 0x165667B19E3779F9ull + (h >> 11);
    return h;
}
typedef struct { uint64_t k; int a, b; } PEdge;
static int cmp_pe(const void *x, const void *y)
{
    uint64_t a = ((const PEdge *)x)->k, b = ((const PEdge *)y)->k;
    return a < b ? -1 : a > b;
}

static int cmp_u64(const void *x, const void *y)
{
    uint64_t a = *(const uint64_t *)x, b = *(const uint64_t *)y;
    return a < b ? -1 : a > b;
}
static int on_ground(const uint64_t *gk, int n, uint64_t k)
{
    int lo = 0, hi = n - 1;
    while (lo <= hi) { int m = (lo + hi) / 2; if (gk[m] == k) return 1; if (gk[m] < k) lo = m + 1; else hi = m - 1; }
    return 0;
}

/* the height of the ground (any triangle but a kerb) under (x, z): the level nearest yHint */
static int ground_y(const TrRunway *r, float x, float z, float yHint, float *out);
/* a kerb outline point that sits on the ground: a vertex of something else there, or the
 * ground (road, run-off, grass) under it within 3 cm - a kerb laid over the road */
static int low_point(const TrRunway *r, const uint64_t *gk, int n, const TrVertex *v)
{
    if (on_ground(gk, n, pkey(v))) return 1;
    float g = 0;
    return ground_y(r, v->x, v->z, v->y, &g) && fabsf(v->y - g) <= 0.03f;
}

static double smooth01(double t) { t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * (3.0 - 2.0 * t); }


static int cmpf(const void *a, const void *b);

int kerb_smooth(TrRunway *r, float ramp, float maxSlope, float maxLip, KerbStats *st)
{
    return kerb_smooth_ex(r, ramp, maxSlope, maxLip, st, NULL);
}

void kerb_out_free(KerbOut *o)
{
    if (!o) return;
    free(o->mv); free(o->tri);
    memset(o, 0, sizeof *o);
}

int kerb_smooth_ex(TrRunway *r, float ramp, float maxSlope, float maxLip, KerbStats *st, KerbOut *out)
{
    memset(st, 0, sizeof *st);
    if (out) memset(out, 0, sizeof *out);
    float *rampv = NULL; float *y0v = NULL; int *imap = NULL;
    if (!tr_valid(r) || ramp < 0.05f) return 0;
    Collect c; memset(&c, 0, sizeof c); c.r = r;
    if (!ph_init(&c.tris, 65536)) { ph_free(&c.tris); return 0; }
    for_each_item(r->triMap, collect_item, &c);
    ph_free(&c.tris);
    PHash vh; memset(&vh, 0, sizeof vh);
    TrVertex **vp = NULL; unsigned char *fl = NULL; int nV = 0, capV = 0;
    int *edge = NULL, *inner = NULL, nE = 0, nI = 0;
    int *tv = NULL;                                  /* each triangle's 3 vertex ids */
    int *seg = NULL, nSeg = 0, *segMid = NULL; TrVertex *mids = NULL; TrVertex **midp = NULL;
    Grid gs; memset(&gs, 0, sizeof gs);
    Grid ge, gi; memset(&ge, 0, sizeof ge); memset(&gi, 0, sizeof gi);
    int buf[512];
    float *road = NULL, *lip = NULL, *dist = NULL, *peaks = NULL, *slopeB = NULL;
    int ok = 0;
    if (c.fail || !c.nTri) goto done;
    for (int i = 0; i < c.nTri; i++) if (TR_KERB(c.tri[i]->attr)) st->nKerbTris++;
    if (!st->nKerbTris) { ok = 1; goto done; }
    if (!ph_init(&vh, c.nTri * 2)) goto done;
    tv = (int *)malloc(c.nTri * 3 * sizeof(int));
    if (!tv) goto done;
    /* every vertex: 1 = in a kerb triangle, 2 = in a road triangle, 4 = in an off-course one */
    for (int i = 0; i < c.nTri; i++) {
        const TrTri *t = c.tri[i];
        unsigned char f = TR_KERB(t->attr) ? 1 : TR_OFF(t->attr) ? 4 : 2;
        TrVertex *base = r->sectors[c.triSec[i]].verts;
        for (int q = 0; q < 3; q++) {
            TrVertex *p = &base[t->v[q]];
            int isNew, id = ph_get(&vh, p, nV, &isNew);
            if (id < 0) goto done;
            tv[i * 3 + q] = id;
            if (isNew) {
                if (nV == capV) {
                    int cap = capV ? capV * 2 : 8192;
                    TrVertex **a = (TrVertex **)realloc(vp, cap * sizeof(*a));
                    unsigned char *b = (unsigned char *)realloc(fl, cap);
                    if (a) vp = a;
                    if (b) fl = b;
                    if (!a || !b) goto done;
                    capV = cap;
                }
                vp[nV] = p; fl[nV] = 0; nV++;
            }
            fl[id] |= f;
        }
    }
    edge = (int *)malloc(nV * sizeof(int)); inner = (int *)malloc(nV * sizeof(int));
    if (!edge || !inner) goto done;
    for (int v = 0; v < nV; v++) {
        if (!(fl[v] & 1)) continue;
        if (fl[v] & 2) edge[nE++] = v; else inner[nI++] = v;
    }
    st->nKerbVerts = nE + nI; st->nShared = nE;
    if (!nI) { ok = 1; goto done; }
    if (!grid_build(&ge, vp, edge, nE) || !grid_build(&gi, vp, inner, nI)) goto done;
    /* where a kerb starts, as segments: the outline of the road (road-triangle edges no
     * other road triangle has) and the outline of the kerbs themselves (kerb-triangle edges
     * no other kerb triangle has).  Edges are matched by POSITION (1 cm), not by vertex:
     * kerbs are often separate meshes laid beside or on the road, and the road is cut into
     * sectors with their own copies of the vertices along each seam.  A kerb vertex takes
     * the nearest outline point as its start: a low edge (road level) starts a ramp, a
     * vertex on a raised outer edge is its own start and stays. */
    double maxSeg = 0;
    seg = (int *)malloc((size_t)(c.nTri ? c.nTri : 1) * 3 * 2 * sizeof(int));
    if (!seg) goto done;
    /* positions (1 cm, height too) where something other than a kerb has a vertex: a kerb
     * outline counts as a ramp start only where both its ends sit on the ground there - a
     * kerb's raised end or top edge is not where it meets the road */
    uint64_t *gk = NULL; int nGK = 0;
    {
        gk = (uint64_t *)malloc((size_t)(nV ? nV : 1) * sizeof(uint64_t));
        if (!gk) goto done;
        for (int v = 0; v < nV; v++) if (fl[v] & 6) gk[nGK++] = pkey(vp[v]);
        qsort(gk, nGK, sizeof(uint64_t), cmp_u64);
    }
    for (int group = 0; group < 2; group++) {
        int nG = 0;
        for (int i = 0; i < c.nTri; i++) {
            int a = c.tri[i]->attr;
            if (group == 0 ? (!TR_KERB(a) && !TR_OFF(a)) : TR_KERB(a)) nG++;
        }
        PEdge *pe = (PEdge *)malloc((size_t)(nG ? nG : 1) * 3 * sizeof(PEdge));
        if (!pe) goto done;
        int nPE = 0;
        for (int i = 0; i < c.nTri; i++) {
            int at = c.tri[i]->attr;
            if (!(group == 0 ? (!TR_KERB(at) && !TR_OFF(at)) : TR_KERB(at))) continue;
            for (int q = 0; q < 3; q++) {
                int a = tv[i * 3 + q], b = tv[i * 3 + (q + 1) % 3];
                uint64_t ka = pkey(vp[a]), kb = pkey(vp[b]);
                if (ka == kb) continue;                              /* degenerate */
                uint64_t lo = ka < kb ? ka : kb, hi = ka < kb ? kb : ka;
                uint64_t k = lo * 0x9E3779B97F4A7C15ull ^ (hi + 0x632BE59BD9B4E019ull + (lo << 6) + (lo >> 2));
                pe[nPE].k = k; pe[nPE].a = a; pe[nPE].b = b; nPE++;
            }
        }
        qsort(pe, nPE, sizeof(PEdge), cmp_pe);
        for (int m = 0; m < nPE; ) {
            int e = m + 1;
            while (e < nPE && pe[e].k == pe[m].k) e++;
            if (e - m == 1 && (group == 0 || (low_point(r, gk, nGK, vp[pe[m].a]) && low_point(r, gk, nGK, vp[pe[m].b])))) {
                int a = pe[m].a, b = pe[m].b;
                double dx = vp[a]->x - vp[b]->x, dz = vp[a]->z - vp[b]->z, Ls = sqrt(dx * dx + dz * dz);
                if (Ls <= 60.0) {
                    seg[nSeg * 2] = a; seg[nSeg * 2 + 1] = b; nSeg++;
                    if (Ls > maxSeg) maxSeg = Ls;
                }
            }
            m = e;
        }
        free(pe);
    }
    free(gk);
    st->nSegs = nSeg;
    if (nSeg) {
        mids = (TrVertex *)malloc(nSeg * sizeof(TrVertex)); midp = (TrVertex **)malloc(nSeg * sizeof(TrVertex *));
        segMid = (int *)malloc(nSeg * sizeof(int));
        if (!mids || !midp || !segMid) goto done;
        for (int m = 0; m < nSeg; m++) {
            const TrVertex *a = vp[seg[m * 2]], *b = vp[seg[m * 2 + 1]];
            mids[m].x = (a->x + b->x) * 0.5f; mids[m].z = (a->z + b->z) * 0.5f; mids[m].y = 0;
            midp[m] = &mids[m]; segMid[m] = m;
        }
        if (!grid_build(&gs, midp, segMid, nSeg)) goto done;
    }
    if (maxSeg > 30.0) maxSeg = 30.0;
    road = (float *)malloc(nI * sizeof(float)); lip = (float *)malloc(nI * sizeof(float));
    dist = (float *)malloc(nI * sizeof(float)); peaks = (float *)malloc(nI * sizeof(float));
    slopeB = (float *)malloc(nI * sizeof(float));
    int *slot = (int *)malloc(nV * sizeof(int));
    if (!road || !lip || !dist || !peaks || !slopeB || !slot) { free(slot); goto done; }
    for (int k = 0; k < nI; k++) slot[inner[k]] = k;
    /* 1: road under each inner vertex, its height above it, its distance in from the edge */
    for (int k = 0; k < nI; k++) {
        const TrVertex *p = vp[inner[k]];
        double h = 0, d = 1e30;
        if (nSeg) {
            /* the nearest point on the road edge, and the road's height there */
            int n = grid_near(&gs, midp, p->x, p->z, EDGE_R + maxSeg * 0.5, buf, 512);
            for (int m = 0; m < n; m++) {
                const TrVertex *a = vp[seg[buf[m] * 2]], *b = vp[seg[buf[m] * 2 + 1]];
                double ex = b->x - a->x, ez = b->z - a->z, L2 = ex * ex + ez * ez;
                double t = L2 > 1e-9 ? ((p->x - a->x) * ex + (p->z - a->z) * ez) / L2 : 0.0;
                t = t < 0 ? 0 : t > 1 ? 1 : t;
                double qx = a->x + t * ex - p->x, qz = a->z + t * ez - p->z, dd = sqrt(qx * qx + qz * qz);
                double hy = a->y + t * (b->y - a->y);
                if (fabs(p->y - hy) > 2.0) continue;                 /* another level: a bridge */
                if (dd < d) { d = dd; h = hy; }
            }
        }
        if (d > EDGE_R) {
            /* no shared edge near: fit a line through the edge vertices */
            int n = grid_near(&ge, vp, p->x, p->z, EDGE_R, buf, 512);
            if (n < 2) n = grid_near(&ge, vp, p->x, p->z, EDGE_R2, buf, 512);
            if (!edge_at(vp, buf, n, p->x, p->z, &h, &d)) { lip[k] = -1e9f; continue; }
        }
        road[k] = (float)h; lip[k] = (float)(p->y - h); dist[k] = (float)d;
    }
    /* 2: the highest part of the kerb around each inner vertex */
    for (int k = 0; k < nI; k++) {
        const TrVertex *p = vp[inner[k]];
        int n = grid_near(&gi, vp, p->x, p->z, PEAK_R, buf, 512);
        float pk = 0;
        for (int m = 0; m < n; m++) {
            float l = lip[slot[buf[m]]];
            if (l > pk && l <= maxLip) pk = l;
        }
        peaks[k] = pk;
    }
    free(slot);
    /* 3: onto the curve */
    int nS = 0;
    if (out) {
        rampv = (float *)malloc(nI * sizeof(float)); y0v = (float *)malloc(nI * sizeof(float));
        out->mv = (KerbMove *)malloc(nI * sizeof(KerbMove));
        if (!rampv || !y0v || !out->mv) goto done;
        for (int k = 0; k < nI; k++) { rampv[k] = ramp; y0v[k] = vp[inner[k]]->y; }
    }
    float before[4096], after[4096]; int nb = 0;
    for (int k = 0; k < nI; k++) {
        if (lip[k] < -1e8f) { st->nSkipped++; st->nFar++; continue; }
        if (lip[k] <= 0.005f) continue;                          /* at or below the road */
        if (lip[k] > maxLip) { st->nSkipped++; st->nTall++; continue; }   /* not a kerb lip: a wall, a bank */
        double d = dist[k] > 0.02 ? dist[k] : 0.02;
        /* the S-curve's steepest point is 1.5 x peak / ramp: a tall kerb gets a longer ramp */
        double rampEff = ramp;
        if (maxSlope > 0.01 && 1.5 * peaks[k] / maxSlope > rampEff) rampEff = 1.5 * peaks[k] / maxSlope;
        if (rampv) rampv[k] = (float)rampEff;
        double target = road[k] + peaks[k] * smooth01(d / rampEff);
        TrVertex *p = vp[inner[k]];
        if (nb < 4096) before[nb] = (float)(lip[k] / d);
        {
            int band = d < 0.1 ? 0 : d < 0.3 ? 1 : d < 0.6 ? 2 : d < 1.0 ? 3 : 4;
            st->bandLip[band] += lip[k]; st->bandN[band]++;
        }
        if (p->y > target + 0.002) {
            p->y = (float)(target > road[k] ? target : road[k]);
            nS++;
            if (out) { KerbMove *m = &out->mv[out->nMv++]; m->x = p->x; m->z = p->z; m->y0 = y0v[k]; m->y1 = p->y; }
        }
        if (nb < 4096) { after[nb] = (float)((p->y - road[k]) / d); nb++; }
        if (lip[k] > st->maxLip) st->maxLip = lip[k];
    }
    st->nAdjust = nS;
    if (nb) {
        qsort(before, nb, sizeof(float), cmpf); qsort(after, nb, sizeof(float), cmpf);
        st->slopeBefore = before[(nb * 9) / 10]; st->slopeAfter = after[(nb * 9) / 10];
    }
    for (int b = 0; b < 5; b++) if (st->bandN[b]) st->bandLip[b] /= st->bandN[b];
    if (out) {   /* the kerb triangles with a lowered corner, for the paint */
        imap = (int *)malloc(nV * sizeof(int));
        out->tri = (KerbTri *)malloc((st->nKerbTris > 0 ? st->nKerbTris : 1) * sizeof(KerbTri));
        if (!imap || !out->tri) goto done;
        for (int v = 0; v < nV; v++) imap[v] = -1;
        for (int k = 0; k < nI; k++) imap[inner[k]] = k;
        for (int i = 0; i < c.nTri; i++) {
            if (!TR_KERB(c.tri[i]->attr)) continue;
            int moved = 0; float rm = 0;
            KerbTri *t = &out->tri[out->nTri];
            for (int q = 0; q < 3; q++) {
                int id = tv[i * 3 + q], k = imap[id];
                const TrVertex *v = vp[id];
                t->p[q][0] = v->x; t->p[q][1] = v->y; t->p[q][2] = v->z;
                if (k >= 0) {
                    if (v->y < y0v[k] - 0.001f) moved = 1;
                    t->d[q] = lip[k] < -1e8f ? 0.0f : dist[k];
                    if (rampv[k] > rm) rm = rampv[k];
                } else t->d[q] = 0.0f;              /* on the road edge */
            }
            if (!moved) continue;
            t->ramp = rm > 0 ? rm : ramp;
            out->nTri++;
        }
    }
    ok = 1;
done:
    free(rampv); free(y0v); free(imap);
    if (!ok && out) kerb_out_free(out);
    free((void *)c.tri); free(c.triSec);
    ph_free(&vh); free(vp); free(fl); free(edge); free(inner);
    grid_free(&ge); grid_free(&gi);
    free(road); free(lip); free(dist); free(peaks); free(slopeB);
    free(tv); free(seg); free(segMid); free(mids); free(midp); grid_free(&gs);
    return ok;
}

static int cmpf(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}

/* ---------------- surface queries ---------------- */
static int find_interval(const float *b, int n, float v)
{
    if (!(v >= b[0]) || !(v < b[n - 1])) return -1;
    int lo = 0, hi = n - 1;                     /* b[lo] <= v < b[hi] */
    while (hi - lo > 1) { int m = (lo + hi) / 2; if (b[m] <= v) lo = m; else hi = m; }
    return lo;
}

/* height of t over (x, z) if it contains the point */
static int tri_height(const TrVertex *a, const TrVertex *b, const TrVertex *c, float x, float z, float *h)
{
    double e1x = b->x - a->x, e1z = b->z - a->z, e2x = c->x - a->x, e2z = c->z - a->z;
    double det = e1x * e2z - e2x * e1z;
    if (fabs(det) < 1e-9) return 0;
    double px = x - a->x, pz = z - a->z;
    double u = (px * e2z - e2x * pz) / det, v = (e1x * pz - px * e1z) / det;
    const double eps = 1e-5;
    if (u < -eps || v < -eps || u + v > 1.0 + eps) return 0;
    *h = (float)(a->y + u * (b->y - a->y) + v * (c->y - a->y));
    return 1;
}

static int ground_y(const TrRunway *r, float x, float z, float yHint, float *out)
{
    const TrCellMap *m = r->triMap;
    int i = find_interval(m->bounds, m->nx, x);
    int j = find_interval(m->bounds + m->nx, m->nz, z);
    if (i < 0 || j < 0) return 0;
    const uint16_t *p = m->cells[j * (m->nx - 1) + i];
    if (!p) return 0;
    float bestD = 1e30f; int found = 0;
    for (int guard = 0; p[0] != 0 && guard < 4096; p += p[0] + 2, guard++) {
        int sector = p[1];
        if ((unsigned)sector >= r->sectorCount) continue;
        const TrSector *s = &r->sectors[sector];
        if (!s->tris || !s->verts) continue;
        for (int k = 0; k < p[0]; k++) {
            const TrTri *t = &s->tris[p[2 + k]];
            if (TR_KERB(t->attr)) continue;
            float h;
            if (!tri_height(&s->verts[t->v[0]], &s->verts[t->v[1]], &s->verts[t->v[2]], x, z, &h)) continue;
            float d = fabsf(h - yHint);
            if (d < bestD) { bestD = d; *out = h; found = 1; }
        }
    }
    return found;
}

int tr_surface_at(const TrRunway *r, float x, float z, float yHint)
{
    if (!tr_valid(r)) return -1;
    const TrCellMap *m = r->triMap;
    int i = find_interval(m->bounds, m->nx, x);
    int j = find_interval(m->bounds + m->nx, m->nz, z);
    if (i < 0 || j < 0) return -1;
    const uint16_t *p = m->cells[j * (m->nx - 1) + i];
    if (!p) return -1;
    int best = -1; float bestD = 1e30f;
    for (int guard = 0; p[0] != 0 && guard < 4096; p += p[0] + 2, guard++) {
        int sector = p[1];
        if ((unsigned)sector >= r->sectorCount) continue;
        const TrSector *s = &r->sectors[sector];
        if (!s->tris || !s->verts) continue;
        for (int k = 0; k < p[0]; k++) {
            const TrTri *t = &s->tris[p[2 + k]];
            float h;
            if (!tri_height(&s->verts[t->v[0]], &s->verts[t->v[1]], &s->verts[t->v[2]], x, z, &h)) continue;
            float d = fabsf(h - yHint);
            if (d < bestD) { bestD = d; best = t->attr; }
        }
    }
    return best;
}

float tr_room(const TrRunway *r, float x, float z, float dx, float dz, float yHint,
              float maxD, float step)
{
    if (step < 0.05f) step = 0.05f;
    for (float d = step; d <= maxD + 1e-3f; d += step) {
        int a = tr_surface_at(r, x + dx * d, z + dz * d, yHint);
        if (a < 0 || TR_OFF(a)) { float f = d - step * 0.5f; return f > 0 ? f : 0; }
    }
    return maxD;
}

/* ======================================================================== */
/* the drawn course: kerb heights and the paint                             */
/* ======================================================================== */

/* a position hash for the lowered vertices: 2 mm cells, as drawn (height / sy) */
typedef struct { long long *key; int *idx; int cap; } MvHash;
static long long mv_key(long long x, long long y, long long z) { return (x * 73856093LL) ^ (y * 19349663LL) ^ (z * 83492791LL); }
static long long q2mm(float v) { return (long long)floorf(v * 500.0f + 0.5f); }

int kerb_visual(void *modelSet, long delta, const KerbOut *o, float sy, int *nPk, int *nMiss)
{
    if (nPk) *nPk = 0;
    if (nMiss) *nMiss = 0;
    if (!modelSet || !o || !o->nMv || sy <= 0.0f) return 0;
    char *m = (char *)modelSet;
    if (memcmp(m, "GTM1", 4) != 0) return 0;
    unsigned nPackets = *(unsigned short *)(m + 0x12);
    unsigned pkw = *(unsigned *)(m + 0x24);
    if (!pkw || !nPackets) return 0;
    unsigned *pk = (unsigned *)(uintptr_t)(pkw + delta);
    /* lowered vertices as drawn, hashed (several may share a position: separate meshes) */
    int cap = 1; while (cap < o->nMv * 4) cap <<= 1;
    MvHash h; h.cap = cap;
    h.key = (long long *)malloc(cap * sizeof(long long)); h.idx = (int *)malloc(cap * sizeof(int));
    unsigned char *hit = (unsigned char *)calloc(o->nMv, 1);
    if (!h.key || !h.idx || !hit) { free(h.key); free(h.idx); free(hit); return 0; }
    for (int i = 0; i < cap; i++) h.idx[i] = -1;
    for (int i = 0; i < o->nMv; i++) {
        long long k = mv_key(q2mm(o->mv[i].x), q2mm(o->mv[i].y0 / sy), q2mm(o->mv[i].z));
        unsigned s = (unsigned)((unsigned long long)k * 0x9E3779B97F4A7C15ULL >> 40) & (cap - 1);
        while (h.idx[s] >= 0) s = (s + 1) & (cap - 1);
        h.key[s] = k; h.idx[s] = i;
    }
    int moved = 0;
    for (unsigned i = 0; i < nPackets; i++) {
        if (!pk[i]) continue;
        char *vm = (char *)(uintptr_t)(pk[i] + delta);
        long vd = (long)((intptr_t)vm - (intptr_t)*(unsigned *)vm);   /* data word -> address */
        unsigned np = *(unsigned short *)(vm + 0xA);
        if (np > 4096) continue;
        int touched = 0;
        for (unsigned p = 0; p < np; p++) {
            unsigned dw = *(unsigned *)(vm + 0x10 + p * 8);
            unsigned qwc = *(unsigned short *)(vm + 0x14 + p * 8);
            if (!dw || !qwc) continue;
            char *data = (char *)(intptr_t)((long)dw + vd);
            for (unsigned off = 0; off + 12 <= qwc * 16u; off += 4) {
                float f[3]; memcpy(f, data + off, 12);
                if (!(fabsf(f[0]) < 1e5f && fabsf(f[1]) < 1e5f && fabsf(f[2]) < 1e5f)) continue;
                long long X = q2mm(f[0]), Y = q2mm(f[1]), Z = q2mm(f[2]);
                int best = -1;
                for (int dx = -1; dx <= 1 && best < 0; dx++)
                    for (int dy = -1; dy <= 1 && best < 0; dy++)
                        for (int dz = -1; dz <= 1 && best < 0; dz++) {
                            long long k = mv_key(X + dx, Y + dy, Z + dz);
                            unsigned s = (unsigned)((unsigned long long)k * 0x9E3779B97F4A7C15ULL >> 40) & (cap - 1);
                            for (; h.idx[s] >= 0; s = (s + 1) & (cap - 1)) {
                                if (h.key[s] != k) continue;
                                const KerbMove *mv = &o->mv[h.idx[s]];
                                if (fabsf(mv->x - f[0]) <= 0.002f && fabsf(mv->y0 / sy - f[1]) <= 0.002f &&
                                    fabsf(mv->z - f[2]) <= 0.002f) { best = h.idx[s]; break; }
                            }
                        }
                if (best < 0) continue;
                /* every vertex at this position was lowered alike: mark them all found */
                float y1 = o->mv[best].y1 / sy;
                memcpy(data + off + 4, &y1, 4);
                hit[best] = 1; moved++; touched = 1;
                off += 8;                                   /* past this triple */
            }
        }
        if (touched && nPk) (*nPk)++;
    }
    if (nMiss) {
        /* a vertex sharing its position with one that was found counts as found */
        for (int i = 0; i < o->nMv; i++) if (!hit[i]) {
            int found = 0;
            for (int j = 0; j < o->nMv && !found; j++)
                if (hit[j] && fabsf(o->mv[j].x - o->mv[i].x) <= 0.002f && fabsf(o->mv[j].z - o->mv[i].z) <= 0.002f &&
                    fabsf(o->mv[j].y0 - o->mv[i].y0) <= 0.004f) found = 1;
            if (!found) (*nMiss)++;
        }
    }
    free(h.key); free(h.idx); free(hit);
    return moved;
}

/* ---- the paint ---- */
typedef struct { float p[3]; float d; } PV;            /* polygon vertex: position + distance in */

/* the part of polygon a (n corners) where s(v) = v.p[0] * ax + v.p[2] * az + v.d * ad >= c */
static int clip_poly(const PV *a, int n, float ax, float az, float ad, float c, PV *out)
{
    int m = 0;
    for (int i = 0; i < n; i++) {
        const PV *u = &a[i], *v = &a[(i + 1) % n];
        float su = u->p[0] * ax + u->p[2] * az + u->d * ad - c;
        float sv = v->p[0] * ax + v->p[2] * az + v->d * ad - c;
        if (su >= 0) out[m++] = *u;
        if ((su >= 0) != (sv >= 0)) {
            float t = su / (su - sv);
            PV w;
            for (int q = 0; q < 3; q++) w.p[q] = u->p[q] + t * (v->p[q] - u->p[q]);
            w.d = u->d + t * (v->d - u->d);
            out[m++] = w;
        }
        if (m >= 14) break;
    }
    return m;
}

static int mesh_grow(KerbMesh *m, int addV)
{
    if (m->nV + addV > m->capV) {
        int cap = m->capV ? m->capV : 65536;
        while (cap < m->nV + addV) cap *= 2;
        float *x = (float *)realloc(m->xyz, cap * 3 * sizeof(float));
        if (x) m->xyz = x;
        unsigned *c = (unsigned *)realloc(m->rgba, cap * sizeof(unsigned));
        if (c) m->rgba = c;
        if (!x || !c) return 0;
        m->capV = cap;
    }
    if (m->nCh + 1 > m->capCh) {
        int cap = m->capCh ? m->capCh * 2 : 4096;
        KerbChunk *c = (KerbChunk *)realloc(m->ch, cap * sizeof(KerbChunk));
        if (!c) return 0;
        m->ch = c; m->capCh = cap;
    }
    return 1;
}

static void mesh_put(KerbMesh *m, const PV *v, unsigned col, float sy, float lift)
{
    float *x = &m->xyz[m->nV * 3];
    x[0] = v->p[0]; x[1] = (v->p[1] + lift) / sy; x[2] = v->p[2];
    m->rgba[m->nV++] = col;
}

static void chunk_close(KerbMesh *m)
{
    KerbChunk *c = &m->ch[m->nCh];
    if (c->n <= 0) return;
    float lo[2] = { 1e30f, 1e30f }, hi[2] = { -1e30f, -1e30f };
    for (int i = c->first; i < c->first + c->n; i++) {
        float x = m->xyz[i * 3], z = m->xyz[i * 3 + 2];
        if (x < lo[0]) lo[0] = x;
        if (x > hi[0]) hi[0] = x;
        if (z < lo[1]) lo[1] = z;
        if (z > hi[1]) hi[1] = z;
    }
    c->cx = (lo[0] + hi[0]) * 0.5f; c->cz = (lo[1] + hi[1]) * 0.5f;
    c->r = 0.5f * sqrtf((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]));
    m->nCh++;
}

/* a convex polygon (counter-clockwise from above) into the open chunk as a strip run:
 * v0 v1 v(n-1) v2 v(n-2) ...; joined to what is there by repeated vertices (degenerate
 * triangles), starting on an even vertex so every triangle faces the same way */
static int mesh_poly(KerbMesh *m, PV *v, int n, unsigned col, float sy, float lift)
{
    if (n < 3) return 1;
    /* counter-clockwise seen from above (+y): signed area in x, z */
    double ar = 0;
    for (int i = 0; i < n; i++) { const PV *a = &v[i], *b = &v[(i + 1) % n]; ar += (double)a->p[0] * b->p[2] - (double)b->p[0] * a->p[2]; }
    if (fabs(ar) < 1e-6) return 1;
    if (ar > 0) for (int i = 0, j = n - 1; i < j; i++, j--) { PV t = v[i]; v[i] = v[j]; v[j] = t; }
    int ord[16], k = 0, lo = 1, hi = n - 1;
    ord[k++] = 0;
    while (lo <= hi) { ord[k++] = lo++; if (lo <= hi) ord[k++] = hi--; }
    if (!mesh_grow(m, n + 4)) return 0;
    KerbChunk *c = &m->ch[m->nCh];
    int join = c->n > 0 ? 2 + (c->n & 1) : 0;
    if (c->n + join + n > 64) { chunk_close(m); if (!mesh_grow(m, n + 4)) return 0; c = &m->ch[m->nCh]; c->first = m->nV; c->n = 0; join = 0; }
    if (join) {
        float *last = &m->xyz[(m->nV - 1) * 3];
        unsigned lc = m->rgba[m->nV - 1];
        for (int j = 0; j < join - 1; j++) {   /* the last vertex again (once more for an odd count) */
            float *x = &m->xyz[m->nV * 3]; x[0] = last[0]; x[1] = last[1]; x[2] = last[2];
            m->rgba[m->nV++] = lc; last = &m->xyz[(m->nV - 1) * 3];
        }
        mesh_put(m, &v[ord[0]], col, sy, lift);   /* the new run's first vertex, once extra */
        c->n += join;
    }
    for (int i = 0; i < n; i++) mesh_put(m, &v[ord[i]], col, sy, lift);
    c->n += n;
    m->nPoly++;
    return 1;
}

void kerb_mesh_free(KerbMesh *m)
{
    if (!m) return;
    free(m->xyz); free(m->rgba); free(m->uv); free(m->ch);
    memset(m, 0, sizeof *m);
}

#define KP_RGBA(r, g, b) (0x80000000u | ((unsigned)(b) << 16) | ((unsigned)(g) << 8) | (unsigned)(r))

int kerb_paint_build(const KerbOut *o, float sy, float cell, float stripeShare, float lift, KerbMesh *m)
{
    memset(m, 0, sizeof *m);
    if (!o || !o->nTri || cell < 0.05f || sy <= 0.0f) return 1;
    static const unsigned stripe[3] = { KP_RGBA(215, 25, 25), KP_RGBA(25, 60, 215), KP_RGBA(235, 235, 235) };
    static const unsigned check[2] = { KP_RGBA(235, 235, 235), KP_RGBA(20, 20, 20) };
    if (!mesh_grow(m, 64)) return 0;
    m->ch[0].first = 0; m->ch[0].n = 0;
    for (int t = 0; t < o->nTri; t++) {
        const KerbTri *kt = &o->tri[t];
        PV tri[3];
        for (int q = 0; q < 3; q++) { tri[q].p[0] = kt->p[q][0]; tri[q].p[1] = kt->p[q][1]; tri[q].p[2] = kt->p[q][2]; tri[q].d = kt->d[q]; }
        float z0 = kt->ramp * stripeShare;               /* stripes up to here, checks beyond */
        float dmin = tri[0].d, dmax = tri[0].d;
        for (int q = 1; q < 3; q++) { if (tri[q].d < dmin) dmin = tri[q].d; if (tri[q].d > dmax) dmax = tri[q].d; }
        PV a[16], b[16], c2[16], e[16];
        /* stripes: bands of d */
        int k0 = (int)floorf(dmin / cell), k1 = (int)floorf((dmax < z0 ? dmax : z0) / cell);
        for (int k = k0 < 0 ? 0 : k0; k <= k1; k++) {
            float lo = k * cell, hi = (k + 1) * cell; if (hi > z0) hi = z0;
            if (hi <= lo) continue;
            int n = clip_poly(tri, 3, 0, 0, 1.0f, lo, a);
            n = clip_poly(a, n, 0, 0, -1.0f, -hi, b);
            if (n >= 3 && !mesh_poly(m, b, n, stripe[k % 3], sy, lift)) return 0;
        }
        /* checks: the rest, on a world grid */
        if (dmax <= z0) continue;
        int n0 = clip_poly(tri, 3, 0, 0, 1.0f, z0, a);
        if (n0 < 3) continue;
        float lx = 1e30f, hx = -1e30f, lz = 1e30f, hz = -1e30f;
        for (int i = 0; i < n0; i++) {
            if (a[i].p[0] < lx) lx = a[i].p[0];
            if (a[i].p[0] > hx) hx = a[i].p[0];
            if (a[i].p[2] < lz) lz = a[i].p[2];
            if (a[i].p[2] > hz) hz = a[i].p[2];
        }
        int ix0 = (int)floorf(lx / cell), ix1 = (int)floorf(hx / cell);
        int iz0 = (int)floorf(lz / cell), iz1 = (int)floorf(hz / cell);
        if ((ix1 - ix0 + 1) * (iz1 - iz0 + 1) > 4000) continue;   /* not a kerb: a huge triangle */
        for (int ix = ix0; ix <= ix1; ix++) {
            int n1 = clip_poly(a, n0, 1.0f, 0, 0, ix * cell, b);
            n1 = clip_poly(b, n1, -1.0f, 0, 0, -(ix + 1) * cell, c2);
            if (n1 < 3) continue;
            for (int iz = iz0; iz <= iz1; iz++) {
                int n2 = clip_poly(c2, n1, 0, 1.0f, 0, iz * cell, b);
                n2 = clip_poly(b, n2, 0, -1.0f, 0, -(iz + 1) * cell, e);
                if (n2 >= 3 && !mesh_poly(m, e, n2, check[(ix + iz) & 1], sy, lift)) return 0;
            }
        }
    }
    chunk_close(m);
    return 1;
}

/* ======================================================================== */
/* the F1 kerb profile                                                       */
/* ======================================================================== */

static float smoother01(float t) { t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); }

typedef struct { float ax, az, ay, bx, bz, by; int next, prev, used; uint64_t ka, kb; } KpSeg;
static uint64_t xzkey(float x, float z)
{
    int64_t a = (int64_t)llround(x * 100.0), b = (int64_t)llround(z * 100.0);
    return (uint64_t)a * 0x9E3779B97F4A7C15ull ^ ((uint64_t)b * 0xC2B2AE3D27D4EB4Full + 0x632BE59BD9B4E019ull);
}
typedef struct { uint64_t k; int i; } KeyIdx;
static int cmp_ki(const void *x, const void *y)
{
    uint64_t a = ((const KeyIdx *)x)->k, b = ((const KeyIdx *)y)->k;
    return a < b ? -1 : a > b;
}
static int ki_find(const KeyIdx *a, int n, uint64_t k)
{
    int lo = 0, hi = n - 1;
    while (lo <= hi) { int m = (lo + hi) / 2; if (a[m].k < k) lo = m + 1; else if (a[m].k > k) hi = m - 1; else { while (m > 0 && a[m - 1].k == k) m--; return m; } }
    return -1;
}


/* Seattle (and its reverse - the same ground): the railway crossing and the raised pit divider
 * next to it are not kerbs - left exactly as the game made them (x0, x1, z0, z1) */
static const float kp_seattle_keep[][4] = { { -489.0f, -451.0f, 120.0f, 136.0f }, { -459.0f, -438.0f, 108.0f, 124.0f } };
static int kp_kept(const KerbProfile *kp, float x, float z)
{
    if (!(kp->flags & KP_SEATTLE)) return 0;
    for (size_t i = 0; i < sizeof kp_seattle_keep / sizeof kp_seattle_keep[0]; i++)
        if (x >= kp_seattle_keep[i][0] && x <= kp_seattle_keep[i][1] && z >= kp_seattle_keep[i][2] && z <= kp_seattle_keep[i][3]) return 1;
    return 0;
}

void kp_free(KerbProfile *kp)
{
    if (!kp) return;
    free(kp->st); free(kp->ch); free(kp->gHead); free(kp->gNext); free(kp->gSeg); free(kp->xs);
    memset(kp, 0, sizeof *kp);
}

/* the road (not kerb, not off-course) height under (x, z) nearest yHint */
static int road_y(const TrRunway *r, float x, float z, float yHint, float *out)
{
    const TrCellMap *m = r->triMap;
    int i = find_interval(m->bounds, m->nx, x);
    int j = find_interval(m->bounds + m->nx, m->nz, z);
    if (i < 0 || j < 0) return 0;
    const uint16_t *p = m->cells[j * (m->nx - 1) + i];
    if (!p) return 0;
    float bestD = 1e30f; int found = 0;
    for (int guard = 0; p[0] != 0 && guard < 4096; p += p[0] + 2, guard++) {
        int sector = p[1];
        if ((unsigned)sector >= r->sectorCount) continue;
        const TrSector *s = &r->sectors[sector];
        if (!s->tris || !s->verts) continue;
        for (int k = 0; k < p[0]; k++) {
            const TrTri *t = &s->tris[p[2 + k]];
            if (TR_KERB(t->attr)) continue;
            float h;
            if (!tri_height(&s->verts[t->v[0]], &s->verts[t->v[1]], &s->verts[t->v[2]], x, z, &h)) continue;
            float d = fabsf(h - yHint);
            if (d < bestD) { bestD = d; *out = h; found = 1; }
        }
    }
    return found;
}

/* the kerb's own surface under (x, z) nearest yHint */
__attribute__((unused)) static int kerb_y(const TrRunway *r, float x, float z, float yHint, float *out)
{
    const TrCellMap *m = r->triMap;
    int i = find_interval(m->bounds, m->nx, x);
    int j = find_interval(m->bounds + m->nx, m->nz, z);
    if (i < 0 || j < 0) return 0;
    const uint16_t *p = m->cells[j * (m->nx - 1) + i];
    if (!p) return 0;
    float bestD = 1e30f; int found = 0;
    for (int guard = 0; p[0] != 0 && guard < 4096; p += p[0] + 2, guard++) {
        int sector = p[1];
        if ((unsigned)sector >= r->sectorCount) continue;
        const TrSector *s = &r->sectors[sector];
        if (!s->tris || !s->verts) continue;
        for (int k = 0; k < p[0]; k++) {
            const TrTri *t = &s->tris[p[2 + k]];
            if (!TR_KERB(t->attr)) continue;
            float h;
            if (!tri_height(&s->verts[t->v[0]], &s->verts[t->v[1]], &s->verts[t->v[2]], x, z, &h)) continue;
            float d = fabsf(h - yHint);
            if (d < bestD) { bestD = d; *out = h; found = 1; }
        }
    }
    return found;
}

static void kp_grid_add(KerbProfile *kp, int cell, int seg)
{
    kp->gSeg[kp->nG] = seg; kp->gNext[kp->nG] = kp->gHead[cell]; kp->gHead[cell] = kp->nG; kp->nG++;
}

int kp_build(const TrRunway *r, const KpCfg *cfg, KerbProfile *kp)
{
    memset(kp, 0, sizeof *kp);
    kp->W = cfg->W; kp->Wo = cfg->outer; kp->rise = cfg->rise > 1.0f ? cfg->rise : 7.5f; kp->flags = cfg->flags;
    if (cfg->flags & KP_SEATTLE) kp->rw = r;          /* the ground round a wheel (the limiter) */
    if (!tr_valid(r)) return 0;
    Collect c; memset(&c, 0, sizeof c); c.r = r;
    if (!ph_init(&c.tris, 65536)) { ph_free(&c.tris); return 0; }
    for_each_item(r->triMap, collect_item, &c);
    ph_free(&c.tris);
    int ok = 0;
    PEdge *pe = NULL; KpSeg *sg = NULL; KeyIdx *ka = NULL; int nSg = 0;
    float *kv = NULL; int nKV = 0;          /* kerb vertices: x, y, z */
    if (c.fail) goto done;
    /* 1: outline edges of the kerb triangles and of the road triangles (by position) */
    int nPE = 0;
    pe = (PEdge *)malloc((size_t)(c.nTri ? c.nTri : 1) * 3 * sizeof(PEdge));
    kv = (float *)malloc((size_t)(c.nTri ? c.nTri : 1) * 9 * sizeof(float));
    if (!pe || !kv) goto done;
    for (int group = 0; group < 2; group++) {
        nPE = 0;
        for (int i = 0; i < c.nTri; i++) {
            int at = c.tri[i]->attr;
            if (!(group == 0 ? TR_KERB(at) : (!TR_KERB(at) && !TR_OFF(at)))) continue;
            const TrVertex *base = r->sectors[c.triSec[i]].verts;
            for (int q = 0; q < 3; q++) {
                const TrVertex *a = &base[c.tri[i]->v[q]], *b = &base[c.tri[i]->v[(q + 1) % 3]];
                if (group == 0) { kv[nKV * 3] = a->x; kv[nKV * 3 + 1] = a->y; kv[nKV * 3 + 2] = a->z; nKV++; }
                uint64_t k1 = pkey(a), k2 = pkey(b);
                if (k1 == k2) continue;
                uint64_t lo = k1 < k2 ? k1 : k2, hi = k1 < k2 ? k2 : k1;
                pe[nPE].k = lo * 0x9E3779B97F4A7C15ull ^ (hi + 0x632BE59BD9B4E019ull + (lo << 6) + (lo >> 2));
                pe[nPE].a = i; pe[nPE].b = q; nPE++;
            }
        }
        qsort(pe, nPE, sizeof(PEdge), cmp_pe);
        KpSeg *ns = (KpSeg *)realloc(sg, (size_t)(nSg + nPE + 1) * sizeof(KpSeg));
        if (!ns) goto done;
        sg = ns;
        for (int m = 0; m < nPE; ) {
            int e = m + 1;
            while (e < nPE && pe[e].k == pe[m].k) e++;
            if (e - m == 1) {
                int i = pe[m].a, q = pe[m].b;
                const TrVertex *base = r->sectors[c.triSec[i]].verts;
                const TrVertex *a = &base[c.tri[i]->v[q]], *b = &base[c.tri[i]->v[(q + 1) % 3]];
                float dx = b->x - a->x, dz = b->z - a->z, L = sqrtf(dx * dx + dz * dz);
                if (L > 0.02f && L < 60.0f) {
                    /* which side is the road, which the kerb: look 0.25 m either way */
                    float mx = (a->x + b->x) * 0.5f, mz = (a->z + b->z) * 0.5f, my = (a->y + b->y) * 0.5f;
                    float px = -dz / L, pz = dx / L;   /* left of a->b */
                    int sl = -1, sr = -1;
                    for (int tries = 0; tries < 2 && (sl < 0 || sr < 0); tries++) {
                        float o = tries ? 0.10f : 0.25f;
                        if (sl < 0) sl = tr_surface_at(r, mx + px * o, mz + pz * o, my + 0.05f);
                        if (sr < 0) sr = tr_surface_at(r, mx - px * o, mz - pz * o, my + 0.05f);
                    }
                    int lKerb = sl >= 0 && TR_KERB(sl), rKerb = sr >= 0 && TR_KERB(sr);
                    int lRoad = sl >= 0 && !TR_KERB(sl) && !TR_OFF(sl), rRoad = sr >= 0 && !TR_KERB(sr) && !TR_OFF(sr);
                    kp->nSegs++;
                    if ((lRoad && rKerb) || (rRoad && lKerb)) {
                        /* the road edge: the kerb rises away from it. Where it falls away, this
                         * is its top edge against a platform (same surface code as the road) */
                        float kx = lKerb ? px : -px, kz = lKerb ? pz : -pz, hk;
                        if (tr_any_height(r, mx + kx * 0.3f, mz + kz * 0.3f, my, &hk) && hk < my - 0.02f) { kp->nTopEdge++; m = e; continue; }
                        KpSeg *s = &sg[nSg++];
                        memset(s, 0, sizeof *s);
                        /* oriented with the road on the left */
                        const TrVertex *p0 = lRoad ? a : b, *p1 = lRoad ? b : a;
                        s->ax = p0->x; s->az = p0->z; s->ay = p0->y; s->bx = p1->x; s->bz = p1->z; s->by = p1->y;
                        s->next = s->prev = -1;
                        kp->nSides++;
                    }
                }
            }
            m = e;
        }
    }
    free(pe); pe = NULL;
    kp->nKerbV = nKV;
    if (!nSg) { ok = 1; goto done; }
    /* 2: one copy of each segment (the road and the kerb outline can both have it) */
    {
        KeyIdx *dk = (KeyIdx *)malloc(nSg * sizeof(KeyIdx));
        if (!dk) goto done;
        for (int i = 0; i < nSg; i++) {
            uint64_t k1 = xzkey(sg[i].ax, sg[i].az), k2 = xzkey(sg[i].bx, sg[i].bz);
            dk[i].k = k1 * 31 + k2; dk[i].i = i;
        }
        qsort(dk, nSg, sizeof(KeyIdx), cmp_ki);
        int w = 0;
        KpSeg *keep = (KpSeg *)malloc((size_t)(nSg > 0 ? nSg : 1) * sizeof(KpSeg));
        if (!keep) { free(dk); goto done; }
        for (int i = 0; i < nSg; i++) if (i == 0 || dk[i].k != dk[i - 1].k) keep[w++] = sg[dk[i].i];
        free(dk); free(sg); sg = keep; nSg = w;
    }
    /* 3: chains - the end of one segment is the start of the next (road on the left) */
    ka = (KeyIdx *)malloc(nSg * sizeof(KeyIdx));
    if (!ka) goto done;
    for (int i = 0; i < nSg; i++) { sg[i].ka = xzkey(sg[i].ax, sg[i].az); sg[i].kb = xzkey(sg[i].bx, sg[i].bz); ka[i].k = sg[i].ka; ka[i].i = i; }
    qsort(ka, nSg, sizeof(KeyIdx), cmp_ki);
    for (int i = 0; i < nSg; i++) {
        int m = ki_find(ka, nSg, sg[i].kb);
        int pick = -1, cnt = 0;
        for (; m >= 0 && m < nSg && ka[m].k == sg[i].kb; m++) {
            int j = ka[m].i;
            if (j == i || fabsf(sg[j].ay - sg[i].by) > 0.5f) continue;
            cnt++; if (pick < 0 || sg[pick].prev >= 0) pick = j;
        }
        if (pick >= 0 && sg[pick].prev < 0) { sg[i].next = pick; sg[pick].prev = i; }
    }
    /* 4: walk the chains into stations every step m */
    {
        int capS = 4096, capC = 256;
        kp->st = (KpStation *)malloc(capS * sizeof(KpStation)); kp->ch = (KpChain *)malloc(capC * sizeof(KpChain));
        if (!kp->st || !kp->ch) goto done;
        float step = cfg->step > 0.05f ? cfg->step : 0.4f;
        /* starts: segments with no previous; then the loops left over */
        for (int pass = 0; pass < 2; pass++)
        for (int s0 = 0; s0 < nSg; s0++) {
            if (sg[s0].used || (pass == 0 && sg[s0].prev >= 0)) continue;
            if (kp->nCh == capC) {
                capC *= 2; KpChain *n = (KpChain *)realloc(kp->ch, capC * sizeof(KpChain));
                if (!n) goto done;
                kp->ch = n;
            }
            KpChain *ch = &kp->ch[kp->nCh];
            ch->first = kp->nSt; ch->n = 0; ch->H = 0; ch->joins = 0;
            float u = 0, carry = 0;     /* carry: m since the last station */
            int first = 1;
            for (int s = s0; s >= 0 && !sg[s].used; s = sg[s].next) {
                sg[s].used = 1;
                float dx = sg[s].bx - sg[s].ax, dz = sg[s].bz - sg[s].az, L = sqrtf(dx * dx + dz * dz);
                if (L < 1e-4f) continue;
                float tx = dx / L, tz = dz / L;
                float t = first ? 0.0f : step - carry;
                first = 0;
                for (; t <= L + 1e-4f; t += step) {
                    if (kp->nSt == capS) {
                        capS *= 2; KpStation *n = (KpStation *)realloc(kp->st, capS * sizeof(KpStation));
                        if (!n) goto done;
                        kp->st = n;
                    }
                    float tt = t > L ? L : t;
                    KpStation *p = &kp->st[kp->nSt++];
                    p->x = sg[s].ax + tx * tt; p->z = sg[s].az + tz * tt; p->y = sg[s].ay + (sg[s].by - sg[s].ay) * (tt / L);
                    p->nx = -tz; p->nz = tx; p->u = u + tt; p->w = 0; p->f = 1; p->H = 0; p->dp = 0; p->rd = 0; p->nV = 0; p->ch = kp->nCh;
                    ch->n++;
                    carry = L - tt;
                }
                if (t > L + 1e-4f) carry = L - (t - step);
                u += L;
            }
            if (ch->n >= 2) kp->nCh++;
            else kp->nSt = ch->first;           /* too short to be a kerb */
        }
    }
    /* station normals: averaged with neighbours (smooth across segment corners) */
    for (int ci = 0; ci < kp->nCh; ci++) {
        KpChain *ch = &kp->ch[ci];
        float *nn = (float *)malloc(ch->n * 2 * sizeof(float));
        if (!nn) goto done;
        for (int i = 0; i < ch->n; i++) {
            float sx = 0, sz = 0;
            for (int j = i - 2; j <= i + 2; j++) if (j >= 0 && j < ch->n) { sx += kp->st[ch->first + j].nx; sz += kp->st[ch->first + j].nz; }
            float l = sqrtf(sx * sx + sz * sz);
            nn[i * 2] = l > 1e-6f ? sx / l : kp->st[ch->first + i].nx; nn[i * 2 + 1] = l > 1e-6f ? sz / l : kp->st[ch->first + i].nz;
        }
        for (int i = 0; i < ch->n; i++) { kp->st[ch->first + i].nx = nn[i * 2]; kp->st[ch->first + i].nz = nn[i * 2 + 1]; }
        free(nn);
    }
    /* 5a: which side is the road: a kerb's top edge against a platform (same code as the road) is
     * not a road edge (see the walk across below) */
        {
            signed char *vote = (signed char *)calloc(kp->nSt ? kp->nSt : 1, 1);
            float *kOut = (float *)malloc((kp->nSt ? kp->nSt : 1) * 2 * sizeof(float));
            if (!vote || !kOut) { free(vote); free(kOut); goto done; }
            float *farY = kOut + kp->nSt;
            for (int i = 0; i < kp->nSt; i++) { kOut[i] = -1; kp->st[i].drop = kp_kept(kp, kp->st[i].x, kp->st[i].z) ? 2 : 0; }
            for (int i = 0; i < kp->nSt; i++) {
                const KpStation *p = &kp->st[i];
                if (p->drop == 2) continue;
                float ha, he, hint = p->y + 0.6f;                      /* the top layer */
                if (!tr_any_height(r, p->x + p->nx * 0.3f, p->z + p->nz * 0.3f, hint, &ha)) continue;
                if (!tr_any_height(r, p->x - p->nx * 0.1f, p->z - p->nz * 0.1f, hint, &he)) continue;
                static int dbgOn = -1; static float dbx, dbz; if (dbgOn < 0) { const char *e = getenv("KPDBG"); dbgOn = e != NULL; if (e) sscanf(e, "%f,%f", &dbx, &dbz); }
                int dbg = dbgOn && fabsf(p->x - dbx) < 4 && fabsf(p->z - dbz) < 4;
                if (dbg) fprintf(stderr, "dbg st %d (%.1f %.1f %.2f) n %.2f %.2f ha %+.2f he %+.2f", i, p->x, p->z, p->y, p->nx, p->nz, ha - p->y, he - p->y);
                if (ha > he + 0.08f) { vote[i] = -1; if (dbg) fprintf(stderr, " RIM\n"); continue; }       /* the 'road' is a rim above the kerb */
                /* across the kerb to its far side: lower, and a wide road there -> this is the
                 * kerb's top edge (a platform), the road edge is the far one */
                float prev = he, k = 0.1f; int gotOut = 0, seen = 0;
                for (; k < 4.0f; k += 0.1f) {
                    float x = p->x - p->nx * k, z = p->z - p->nz * k, g;
                    int a = tr_surface_at(r, x, z, prev + 0.3f);
                    if (a < 0 || !tr_any_height(r, x, z, prev + 0.3f, &g)) break;
                    prev = g;
                    if (TR_KERB(a)) seen = 1;
                    else if (seen || k > 0.45f) { gotOut = !TR_OFF(a); break; }
                }
                if (dbg) fprintf(stderr, " out %d k %.1f far %+.2f", gotOut, k, prev - p->y);
                if (!gotOut) { vote[i] = 1; if (dbg) fprintf(stderr, "\n"); continue; }
                if ((cfg->flags & KP_SEATTLE) && seen && k < 2.5f && fabsf(prev - ha) < 0.05f) {
                    /* road at the same height both sides of a narrow kerb: a crossing (rails) or a
                     * ridge - not a kerb to rebuild; kept as the game made it */
                    kp->st[i].drop = 2; vote[i] = 0;
                    if (kp->nXs == kp->capXs) {
                        int cap = kp->capXs ? kp->capXs * 2 : 256;
                        float *nx = (float *)realloc(kp->xs, cap * 2 * sizeof(float));
                        if (!nx) { free(vote); free(kOut); goto done; }
                        kp->xs = nx; kp->capXs = cap;
                    }
                    kp->xs[kp->nXs * 2] = p->x - p->nx * k * 0.5f; kp->xs[kp->nXs * 2 + 1] = p->z - p->nz * k * 0.5f; kp->nXs++;
                    if (dbg) fprintf(stderr, " crossing\n");
                    continue;
                }
                if (prev > he - 0.05f) { vote[i] = 1; if (dbg) fprintf(stderr, " notlower\n"); continue; }        /* not lower: a road edge */
                float k0 = k, prev0 = prev; int wide = 1;
                for (k = k0 + 0.25f; k < k0 + 5.0f; k += 0.25f) {
                    float x = p->x - p->nx * k, z = p->z - p->nz * k, g;
                    int a = tr_surface_at(r, x, z, prev + 0.2f);
                    if (a < 0 || TR_OFF(a) || !tr_any_height(r, x, z, prev + 0.2f, &g) || fabsf(g - prev) > 0.1f) { wide = 0; break; }
                    prev = g;
                }
                vote[i] = wide ? -1 : 1;
                if (wide) { kOut[i] = k0; farY[i] = prev0; }
                if (dbg) fprintf(stderr, " wide %d -> %d\n", wide, vote[i]);
            }
            for (int ci = 0; ci < kp->nCh; ci++) {          /* by majority over +-2 m of the same chain */
                const KpChain *ch = &kp->ch[ci];
                for (int i = 0; i < ch->n; i++) {
                    int sum = 0;
                    for (int j = i - 4; j <= i + 4; j++) if (j >= 0 && j < ch->n) sum += vote[ch->first + j];
                    if (kp->st[ch->first + i].drop == 2) { kp->nFlat++; continue; }
                    if (sum < 0) { kp->st[ch->first + i].drop = 1; kp->nTopEdge++; }
                }
            }
            /* Seattle: each run of top-edge stations becomes a kerb of its own at the foot (where the
             * walk across left the kerb), facing the other way - reversed, so the road is on its left */
            if (cfg->flags & KP_SEATTLE) {
                int nCh0 = kp->nCh;
                for (int ci = 0; ci < nCh0; ci++) {
                    int f0 = kp->ch[ci].first, n0 = kp->ch[ci].n;
                    for (int i = 0; i < n0; ) {
                        if (!kp->st[f0 + i].drop || kOut[f0 + i] < 0) { i++; continue; }
                        int j = i;
                        while (j < n0 && kp->st[f0 + j].drop && kOut[f0 + j] >= 0) j++;
                        int n = j - i;
                        if (n >= 4) {
                            KpStation *ns = (KpStation *)realloc(kp->st, (kp->nSt + n) * sizeof(KpStation));
                            KpChain *nc = (KpChain *)realloc(kp->ch, (kp->nCh + 1) * sizeof(KpChain));
                            if (ns) kp->st = ns;
                            if (nc) kp->ch = nc;
                            if (!ns || !nc) { free(vote); free(kOut); goto done; }
                            signed char *nv = (signed char *)realloc(vote, kp->nSt + n);
                            float *nk = (float *)realloc(kOut, (kp->nSt + n) * 2 * sizeof(float));
                            if (!nv || !nk) { free(nv ? nv : vote); free(nk ? nk : kOut); goto done; }
                            vote = nv;
                            /* (farY lives after kOut: rebuild the layout) */
                            memmove(nk + kp->nSt + n, nk + kp->nSt, kp->nSt * sizeof(float));
                            kOut = nk; farY = nk + kp->nSt + n;
                            KpChain *ch = &kp->ch[kp->nCh];
                            ch->first = kp->nSt; ch->n = n; ch->H = 0; ch->joins = 0;
                            for (int q = 0; q < n; q++) {
                                int src = f0 + j - 1 - q;
                                KpStation *p = &kp->st[kp->nSt + q], *o = &kp->st[src];
                                *p = *o;
                                p->x = o->x - o->nx * kOut[src]; p->z = o->z - o->nz * kOut[src]; p->y = farY[src];
                                p->nx = -o->nx; p->nz = -o->nz; p->ch = kp->nCh; p->drop = 0;
                                p->u = q * (cfg->step > 0.05f ? cfg->step : 0.5f);
                                kOut[kp->nSt + q] = -1; farY[kp->nSt + q] = 0; vote[kp->nSt + q] = 0;
                            }
                            kp->nSt += n; kp->nCh++; kp->nMoved += n;
                        }
                        i = j;
                    }
                }
            }
            free(vote); free(kOut);
        }
    /* 5: join chains whose end meets another's start within gapMax (same direction, level) */
    if (kp->flags & KP_SEATTLE) {
        /* first trim the ends that wrap round the end of an old kerb block (the outline turns
         * > 40 deg within the last 2 m): then the next block's kerb joins on */
        for (int c = 0; c < kp->nCh; c++) {
            KpChain *C = &kp->ch[c];
            while (C->n > 6) {
                const KpStation *e = &kp->st[C->first + C->n - 1], *r0 = &kp->st[C->first + C->n - 5];
                if (e->nx * r0->nx + e->nz * r0->nz > 0.766f) break;
                C->n--; kp->nTrim++;
            }
            while (C->n > 6) {
                const KpStation *e = &kp->st[C->first], *r0 = &kp->st[C->first + 4];
                if (e->nx * r0->nx + e->nz * r0->nz > 0.766f) break;
                C->first++; C->n--; kp->nTrim++;
            }
        }
    }
    {
        int changed = 1;
        while (changed) {
            changed = 0;
            for (int a = 0; a < kp->nCh && !changed; a++) {
                KpChain *A = &kp->ch[a];
                if (A->n < 2) continue;
                KpStation *e = &kp->st[A->first + A->n - 1], *e0 = &kp->st[A->first + A->n - 2];
                float ex = e->x - e0->x, ez = e->z - e0->z, el = sqrtf(ex * ex + ez * ez);
                if (el < 1e-6f) continue;
                ex /= el; ez /= el;
                int best = -1; float bestD = cfg->gapMax;
                for (int b = 0; b < kp->nCh; b++) {
                    if (b == a || kp->ch[b].n < 2) continue;
                    KpStation *s = &kp->st[kp->ch[b].first], *s1 = &kp->st[kp->ch[b].first + 1];
                    float dx = s->x - e->x, dz = s->z - e->z, d = sqrtf(dx * dx + dz * dz);
                    if (d > bestD || fabsf(s->y - e->y) > 0.5f) continue;
                    float sx = s1->x - s->x, sz = s1->z - s->z, sl = sqrtf(sx * sx + sz * sz);
                    if (sl < 1e-6f || (ex * sx + ez * sz) / sl < 0.82f) continue;      /* within 35 deg */
                    if (d > 0.05f && (ex * dx + ez * dz) / d < 0.5f) continue;          /* ahead, not beside */
                    best = b; bestD = d;
                }
                if (best < 0) continue;
                /* B's stations go after A's (rebuilt in a fresh array: stations stay per chain) */
                KpChain *B = &kp->ch[best];
                float stp = cfg->step > 0.05f ? cfg->step : 0.4f;
                int nGap = (int)(bestD / stp);                       /* stations across the gap */
                if (bestD - nGap * stp < stp * 0.3f && nGap > 0) nGap--;
                int n = A->n + nGap + B->n;
                KpStation *tmp = (KpStation *)malloc(n * sizeof(KpStation));
                if (!tmp) goto done;
                memcpy(tmp, &kp->st[A->first], A->n * sizeof(KpStation));
                const KpStation *ea = &kp->st[A->first + A->n - 1], *sb = &kp->st[B->first];
                for (int g = 1; g <= nGap; g++) {
                    float t = (float)g / (nGap + 1);
                    KpStation *q = &tmp[A->n + g - 1];
                    *q = *ea;
                    q->x = ea->x + (sb->x - ea->x) * t; q->z = ea->z + (sb->z - ea->z) * t; q->y = ea->y + (sb->y - ea->y) * t;
                    q->nx = ea->nx + (sb->nx - ea->nx) * t; q->nz = ea->nz + (sb->nz - ea->nz) * t;
                    float l = sqrtf(q->nx * q->nx + q->nz * q->nz); if (l > 1e-6f) { q->nx /= l; q->nz /= l; }
                    q->u = ea->u + bestD * t;
                }
                float du = ea->u + bestD - sb->u;
                for (int i = 0; i < B->n; i++) { tmp[A->n + nGap + i] = kp->st[B->first + i]; tmp[A->n + nGap + i].u += du; }
                /* append at the end of the array, retire both */
                KpStation *ns = (KpStation *)realloc(kp->st, (kp->nSt + n) * sizeof(KpStation));
                if (!ns) { free(tmp); goto done; }
                kp->st = ns; A = &kp->ch[a]; B = &kp->ch[best];
                memcpy(&kp->st[kp->nSt], tmp, n * sizeof(KpStation));
                free(tmp);
                A->first = kp->nSt; A->n = n; A->joins += B->joins + 1;
                kp->nSt += n;
                B->n = 0;
                kp->nJoins++;
                changed = 1;
            }
        }
        /* compact: live chains only, stations in chain order */
        int nLive = 0, nS = 0;
        for (int i = 0; i < kp->nCh; i++) if (kp->ch[i].n >= 2) { nLive++; nS += kp->ch[i].n; }
        KpStation *ns = (KpStation *)malloc((nS ? nS : 1) * sizeof(KpStation));
        KpChain *nc = (KpChain *)malloc((nLive ? nLive : 1) * sizeof(KpChain));
        if (!ns || !nc) { free(ns); free(nc); goto done; }
        int w = 0, q = 0;
        for (int i = 0; i < kp->nCh; i++) {
            if (kp->ch[i].n < 2) continue;
            nc[q] = kp->ch[i];
            memcpy(&ns[w], &kp->st[kp->ch[i].first], kp->ch[i].n * sizeof(KpStation));
            nc[q].first = w;
            for (int j = 0; j < nc[q].n; j++) ns[w + j].ch = q;
            w += nc[q].n; q++;
        }
        free(kp->st); free(kp->ch); kp->st = ns; kp->ch = nc; kp->nSt = w; kp->nCh = q;
    }
    /* 5b: one kerb, one chain - a kerb laid as its own mesh over the road has its edge in
     * the road's outline and in its own, a few cm apart: the longest chains are kept, and
     * stations of the others within 0.6 m of a kept one facing the same way are dropped
     * (a chain splits there; pieces under 1.2 m go) */
    {
        int *order = (int *)malloc((kp->nCh ? kp->nCh : 1) * sizeof(int));
        if (!order) goto done;
        for (int i = 0; i < kp->nCh; i++) order[i] = i;
        for (int i = 1; i < kp->nCh; i++) {           /* longest first (insertion sort) */
            int v = order[i], j = i - 1;
            while (j >= 0 && kp->ch[order[j]].n < kp->ch[v].n) { order[j + 1] = order[j]; j--; }
            order[j + 1] = v;
        }
        float lx = 1e30f, lz = 1e30f, hx = -1e30f, hz = -1e30f;
        for (int i = 0; i < kp->nSt; i++) {
            if (kp->st[i].x < lx) lx = kp->st[i].x;
            if (kp->st[i].x > hx) hx = kp->st[i].x;
            if (kp->st[i].z < lz) lz = kp->st[i].z;
            if (kp->st[i].z > hz) hz = kp->st[i].z;
        }
        float cs = 2.0f; int gnx = (int)((hx - lx) / cs) + 3, gnz = (int)((hz - lz) / cs) + 3;
        int *head = (int *)malloc((size_t)gnx * gnz * sizeof(int)), *nxt = (int *)malloc((kp->nSt ? kp->nSt : 1) * sizeof(int));
        unsigned char *dup = (unsigned char *)calloc(kp->nSt ? kp->nSt : 1, 1);
        if (!head || !nxt || !dup) { free(order); free(head); free(nxt); free(dup); goto done; }
        for (int i = 0; i < gnx * gnz; i++) head[i] = -1;
        /* a kerb's top edge against a platform (Seattle's raised rims share the road's code):
         * the kerb falls away from it - the whole chain goes (the road edge makes the kerb) */
        for (int i = 0; i < kp->nSt; i++) if (kp->st[i].drop) dup[i] = 1;
        int nDup = 0;
        for (int oi = 0; oi < kp->nCh; oi++) {
            const KpChain *ch = &kp->ch[order[oi]];
            for (int i = ch->first; i < ch->first + ch->n; i++) {
                const KpStation *p = &kp->st[i];
                int cx = (int)((p->x - lx) / cs) + 1, cz = (int)((p->z - lz) / cs) + 1;
                for (int dz = -1; dz <= 1 && !dup[i]; dz++) for (int dx = -1; dx <= 1 && !dup[i]; dx++)
                    for (int j = head[(cz + dz) * gnx + cx + dx]; j >= 0; j = nxt[j]) {
                        const KpStation *q = &kp->st[j];
                        float ex = q->x - p->x, ez = q->z - p->z;
                        if (ex * ex + ez * ez < 1.44f && p->nx * q->nx + p->nz * q->nz > 0.7f && fabsf(p->y - q->y) < 0.5f) { dup[i] = 1; nDup++; break; }
                    }
            }
            for (int i = ch->first; i < ch->first + ch->n; i++) if (!dup[i]) {
                const KpStation *p = &kp->st[i];
                int cx = (int)((p->x - lx) / cs) + 1, cz = (int)((p->z - lz) / cs) + 1, cell = cz * gnx + cx;
                nxt[i] = head[cell]; head[cell] = i;
            }
        }
        free(order); free(head); free(nxt);
        /* the runs left, as chains */
        KpChain *nc = (KpChain *)malloc((size_t)(kp->nSt + 1) * sizeof(KpChain));
        if (!nc) { free(dup); goto done; }
        int q = 0;
        for (int ci = 0; ci < kp->nCh; ci++) {
            const KpChain *ch = &kp->ch[ci];
            int i = ch->first, e = ch->first + ch->n;
            while (i < e) {
                while (i < e && dup[i]) i++;
                int j = i;
                while (j < e && !dup[j]) j++;
                if (j - i >= 4) { nc[q] = *ch; nc[q].first = i; nc[q].n = j - i; q++; }
                i = j;
            }
        }
        free(dup);
        for (int i = 0; i < kp->nSt; i++) kp->st[i].ch = -1;       /* dropped: no chain */
        for (int c2 = 0; c2 < q; c2++) for (int i = nc[c2].first; i < nc[c2].first + nc[c2].n; i++) kp->st[i].ch = c2;
        free(kp->ch); kp->ch = nc; kp->nCh = q;
        kp->nDup = nDup;
    }
    /* 5c: the edge as a smooth line: the road outline is cut from triangles and often
     * serrated - each station's position is the mean over +-1.5 m (height over +-1 m), the
     * normals and the distance along come from the smoothed line */
    for (int ci = 0; ci < kp->nCh; ci++) {
        const KpChain *ch = &kp->ch[ci];
        float stp = cfg->step > 0.05f ? cfg->step : 0.5f;
        int hw = (int)(1.5f / stp + 0.5f), hy = (int)(1.0f / stp + 0.5f);
        float *q = (float *)malloc(ch->n * 3 * sizeof(float));
        if (!q) goto done;
        for (int i = 0; i < ch->n; i++) {
            float sx = 0, sz = 0, sy = 0; int n = 0, ny = 0;
            for (int j = i - hw; j <= i + hw; j++) if (j >= 0 && j < ch->n) {
                sx += kp->st[ch->first + j].x; sz += kp->st[ch->first + j].z; n++;
                if (j >= i - hy && j <= i + hy) { sy += kp->st[ch->first + j].y; ny++; }
            }
            /* near the ends: the window is cut on one side; keep the end points where they are */
            int d = i < ch->n - 1 - i ? i : ch->n - 1 - i;
            float wgt = d >= hw ? 1.0f : (float)d / hw;
            q[i * 3] = kp->st[ch->first + i].x + (sx / n - kp->st[ch->first + i].x) * wgt;
            q[i * 3 + 1] = sy / ny;
            q[i * 3 + 2] = kp->st[ch->first + i].z + (sz / n - kp->st[ch->first + i].z) * wgt;
        }
        float u = kp->st[ch->first].u;
        for (int i = 0; i < ch->n; i++) {
            KpStation *p = &kp->st[ch->first + i];
            if (i > 0) { float dx = q[i * 3] - q[(i - 1) * 3], dz = q[i * 3 + 2] - q[(i - 1) * 3 + 2]; u += sqrtf(dx * dx + dz * dz); }
            p->x = q[i * 3]; p->y = q[i * 3 + 1]; p->z = q[i * 3 + 2]; p->u = u;
            int a = i > 0 ? i - 1 : i, b = i < ch->n - 1 ? i + 1 : i;
            float tx = q[b * 3] - q[a * 3], tz = q[b * 3 + 2] - q[a * 3 + 2], tl = sqrtf(tx * tx + tz * tz);
            if (tl > 1e-6f) { p->nx = -tz / tl; p->nz = tx / tl; }
        }
        free(q);
    }
    /* the road's own height just off the edge, relative to it (crown, gutter) */
    for (int i = 0; i < kp->nSt; i++) {
        KpStation *p = &kp->st[i]; float g;
        p->rd = road_y(r, p->x + p->nx * 0.1f, p->z + p->nz * 0.1f, p->y, &g) && fabsf(g - p->y) < 0.1f ? g - p->y : 0.0f;
    }
    /* 6: the grid of station segments (cell 4 m) */
    {
        float lx = 1e30f, hx = -1e30f, lz = 1e30f, hz = -1e30f;
        for (int i = 0; i < kp->nSt; i++) {
            if (kp->st[i].x < lx) lx = kp->st[i].x;
            if (kp->st[i].x > hx) hx = kp->st[i].x;
            if (kp->st[i].z < lz) lz = kp->st[i].z;
            if (kp->st[i].z > hz) hz = kp->st[i].z;
        }
        if (kp->nSt == 0) { ok = 1; goto done; }
        float pad = 8.0f;
        kp->gcs = 4.0f; kp->gx0 = lx - pad; kp->gz0 = lz - pad;
        kp->gnx = (int)((hx - lx + 2 * pad) / kp->gcs) + 1; kp->gnz = (int)((hz - lz + 2 * pad) / kp->gcs) + 1;
        kp->gHead = (int *)malloc((size_t)kp->gnx * kp->gnz * sizeof(int));
        int cap = kp->nSt * 48 + 64;
        kp->gNext = (int *)malloc(cap * sizeof(int)); kp->gSeg = (int *)malloc(cap * sizeof(int));
        if (!kp->gHead || !kp->gNext || !kp->gSeg) goto done;
        for (int i = 0; i < kp->gnx * kp->gnz; i++) kp->gHead[i] = -1;
    }
    /* 7: each kerb vertex to its nearest station segment (kerb side, within 4 m, same level):
     * the chain's height and the station widths */
    {
        /* a temporary grid by station (cell 4 m) */
        int nc = kp->gnx * kp->gnz;
        int *h2 = (int *)malloc(nc * sizeof(int)), *n2 = (int *)malloc(kp->nSt * sizeof(int));
        if (!h2 || !n2) { free(h2); free(n2); goto done; }
        for (int i = 0; i < nc; i++) h2[i] = -1;
        for (int i = 0; i < kp->nSt; i++) {
            if (kp->st[i].ch < 0) continue;
            int cx = (int)((kp->st[i].x - kp->gx0) / kp->gcs), cz = (int)((kp->st[i].z - kp->gz0) / kp->gcs);
            int cell = cz * kp->gnx + cx; n2[i] = h2[cell]; h2[cell] = i;
        }
        double lipSum = 0; int lipN = 0;
        float *chMax = (float *)calloc(kp->nCh, sizeof(float));
        if (!chMax) { free(h2); free(n2); goto done; }
        for (int v = 0; v < nKV; v++) {
            float x = kv[v * 3], y = kv[v * 3 + 1], z = kv[v * 3 + 2];
            int cx = (int)((x - kp->gx0) / kp->gcs), cz = (int)((z - kp->gz0) / kp->gcs);
            int best = -1; float bestD = 4.0f, bestS = 0;
            for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {
                int gx = cx + dx, gz = cz + dz;
                if (gx < 0 || gz < 0 || gx >= kp->gnx || gz >= kp->gnz) continue;
                for (int i = h2[gz * kp->gnx + gx]; i >= 0; i = n2[i]) {
                    const KpStation *p = &kp->st[i];
                    float ox = x - p->x, oz = z - p->z;
                    float s = ox * p->nx + oz * p->nz;          /* + = road side */
                    float a = ox * p->nz - oz * p->nx;           /* along */
                    if (s > 0.05f || fabsf(a) > 0.6f) continue;
                    if (fabsf(y - p->y) > 2.0f) continue;
                    float d = sqrtf(ox * ox + oz * oz);
                    if (d < bestD) { bestD = d; best = i; bestS = -s; }
                }
            }
            if (best < 0) continue;
            KpStation *p = &kp->st[best];
            float lip = y - p->y;
            if (lip > cfg->maxLip) { kp->nTall++; continue; }
            if (bestS > 2.5f) continue;                       /* far in: a kerb-coded pavement, not the kerb */
            if (lip > 0.005f) { lipSum += lip; lipN++; }
            if (lip > chMax[p->ch]) chMax[p->ch] = lip;
            if (lip > p->H || p->nV == 0) { p->H = lip > 0 ? lip : 0; p->dp = bestS; }   /* the top, and where it is */
            p->nV++;
            if (bestS > p->w) p->w = bestS;
        }
        /* the circuit's kerbs on the unmodified track: their mean height (above the road
         * edge) / the height scale - no kerb is made higher than that */
        kp->Havg = lipN ? (float)(lipSum / lipN) : 0.0f;
        kp->Hcap = cfg->scale > 0.01f ? kp->Havg / cfg->scale : kp->Havg;
        if (cfg->maxH > 0 && kp->Hcap > cfg->maxH) kp->Hcap = cfg->maxH;
        for (int ci = 0; ci < kp->nCh; ci++) {
            KpChain *ch = &kp->ch[ci];
            /* its height: the 90th percentile of its own stations' tops, at most the circuit's
             * cap; one height for the whole kerb */
            {
                float *a = (float *)malloc((ch->n ? ch->n : 1) * sizeof(float));
                if (!a) { free(chMax); free(h2); free(n2); goto done; }
                int n = 0;
                for (int i = 0; i < ch->n; i++) if (kp->st[ch->first + i].nV && kp->st[ch->first + i].H > 0.002f) a[n++] = kp->st[ch->first + i].H;
                for (int i2 = 1; i2 < n; i2++) { float v = a[i2]; int j = i2 - 1; while (j >= 0 && a[j] > v) { a[j + 1] = a[j]; j--; } a[j + 1] = v; }
                ch->H = n ? a[(n - 1) / 2] : 0.0f;                  /* (its median: the taper, the log) */
                if (cfg->maxH > 0 && ch->H > cfg->maxH) ch->H = cfg->maxH;
                /* each station: the old kerb's own height there (Kav 00:23) - the median of the
                 * tops of the stations with kerb vertices within +-3 m, at most maxH */
                {
                    float stp = cfg->step > 0.05f ? cfg->step : 0.5f;
                    int hw = (int)(3.0f / stp + 0.5f);
                    float *hs = (float *)malloc((size_t)(ch->n ? ch->n : 1) * (2 * hw + 2) * sizeof(float));
                    if (!hs) { free(a); free(chMax); free(h2); free(n2); goto done; }
                    float *res = hs + (size_t)(2 * hw + 1) * 1;
                    (void)res;
                    float *out = (float *)malloc((ch->n ? ch->n : 1) * sizeof(float));
                    if (!out) { free(hs); free(a); free(chMax); free(h2); free(n2); goto done; }
                    for (int i = 0; i < ch->n; i++) {
                        int m = 0;
                        for (int j = i - hw; j <= i + hw; j++) if (j >= 0 && j < ch->n) {
                            const KpStation *q = &kp->st[ch->first + j];
                            if (q->nV && q->H > 0.002f) hs[m++] = q->H;
                        }
                        for (int i2 = 1; i2 < m; i2++) { float v = hs[i2]; int j = i2 - 1; while (j >= 0 && hs[j] > v) { hs[j + 1] = hs[j]; j--; } hs[j + 1] = v; }
                        out[i] = m ? hs[(m - 1) / 2] : ch->H;
                        if (cfg->maxH > 0 && out[i] > cfg->maxH) out[i] = cfg->maxH;
                    }
                    for (int i = 0; i < ch->n; i++) kp->st[ch->first + i].H = out[i];
                    free(out); free(hs);
                }
                free(a);
            }
            /* widths: filled in between the stations with kerb vertices, then a running mean
             * over +-4 m - the kerb's outer side follows the track edge, no lumps */
            {
                float stp = cfg->step > 0.05f ? cfg->step : 0.5f;
                int hw = (int)(4.0f / stp + 0.5f);
                float *w = (float *)malloc(ch->n * 2 * sizeof(float));
                if (!w) { free(chMax); free(h2); free(n2); goto done; }
                float *w2 = w + ch->n;
                int prev = -1;
                for (int i = 0; i < ch->n; i++) {
                    const KpStation *p = &kp->st[ch->first + i];
                    if (!p->nV) continue;
                    w[i] = p->w;
                    if (prev < 0) for (int j = 0; j < i; j++) w[j] = p->w;
                    else for (int j = prev + 1; j < i; j++) w[j] = w[prev] + (w[i] - w[prev]) * (float)(j - prev) / (i - prev);
                    prev = i;
                }
                if (prev < 0) for (int j = 0; j < ch->n; j++) w[j] = cfg->minW;
                else for (int j = prev + 1; j < ch->n; j++) w[j] = w[prev];
                if (cfg->flags & KP_SEATTLE) {
                    /* Seattle: the envelope - the widest over +-1 m, then a mean over +-2 m - so the
                     * new kerb covers the whole old one (no strip of it left in the fall behind) */
                    int h1 = (int)(1.0f / stp + 0.5f), h2w = (int)(2.0f / stp + 0.5f);
                    for (int i = 0; i < ch->n; i++) {
                        float mx = 0;
                        for (int j = i - h1; j <= i + h1; j++) if (j >= 0 && j < ch->n && w[j] > mx) mx = w[j];
                        w2[i] = mx;
                    }
                    for (int i = 0; i < ch->n; i++) w[i] = w2[i];
                    hw = h2w;
                }
                for (int i = 0; i < ch->n; i++) {
                    float sum = 0; int n = 0;
                    for (int j = i - hw; j <= i + hw; j++) if (j >= 0 && j < ch->n) { sum += w[j]; n++; }
                    w2[i] = sum / n;
                    if (w2[i] < cfg->minW) w2[i] = cfg->minW;
                }
                for (int i = 0; i < ch->n; i++) {
                    kp->st[ch->first + i].w = w2[i];
                    if (w2[i] > kp->maxW) kp->maxW = w2[i];
                }
                free(w);
            }
            for (int i = 0; i < ch->n; i++) if (cfg->maxW > 0 && kp->st[ch->first + i].w > cfg->maxW) kp->st[ch->first + i].w = cfg->maxW;
            /* the taper at the ends */
            float L = kp->st[ch->first + ch->n - 1].u - kp->st[ch->first].u;
            kp->lenSum += L;
            for (int i = 0; i < ch->n; i++) {
                KpStation *p = &kp->st[ch->first + i];
                float a = p->u - kp->st[ch->first].u, b = kp->st[ch->first + ch->n - 1].u - p->u;
                float e = a < b ? a : b;
                float tl = cfg->taper > kp->rise * ch->H ? cfg->taper : kp->rise * ch->H;   /* along: no steeper than across */
                p->f = tl > 0.01f ? smoother01(e / tl) : 1.0f;
            }
        }
        free(chMax); free(h2); free(n2);
    }
    /* 7b: a kerb with road on both sides (two chains facing each other across it): each
     * gets half the kerb; then the widest */
    {
        float cs = kp->gcs;
        int nc = kp->gnx * kp->gnz;
        int *head = (int *)malloc(nc * sizeof(int)), *nxt = (int *)malloc(kp->nSt * sizeof(int));
        if (!head || !nxt) { free(head); free(nxt); goto done; }
        for (int i = 0; i < nc; i++) head[i] = -1;
        for (int i = 0; i < kp->nSt; i++) {
            if (kp->st[i].ch < 0) continue;
            int cell = (int)((kp->st[i].z - kp->gz0) / cs) * kp->gnx + (int)((kp->st[i].x - kp->gx0) / cs);
            nxt[i] = head[cell]; head[cell] = i;
        }
        float *nw = (float *)malloc(kp->nSt * sizeof(float));
        if (!nw) { free(head); free(nxt); goto done; }
        for (int i = 0; i < kp->nSt; i++) {
            const KpStation *p = &kp->st[i];
            float w = p->w;
            if (p->ch < 0) { nw[i] = w; continue; }
            int cx = (int)((p->x - kp->gx0) / cs), cz = (int)((p->z - kp->gz0) / cs);
            for (int dz = -1; dz <= 1; dz++) for (int dx = -1; dx <= 1; dx++) {
                int gx = cx + dx, gz = cz + dz;
                if (gx < 0 || gz < 0 || gx >= kp->gnx || gz >= kp->gnz) continue;
                for (int j = head[gz * kp->gnx + gx]; j >= 0; j = nxt[j]) {
                    const KpStation *q = &kp->st[j];
                    if (q->ch == p->ch || p->nx * q->nx + p->nz * q->nz > -0.5f || fabsf(p->y - q->y) > 0.5f) continue;
                    float ox = q->x - p->x, oz = q->z - p->z;
                    float across = -(ox * p->nx + oz * p->nz), along = ox * p->nz - oz * p->nx;
                    if (across <= 0.05f || fabsf(along) > 0.6f) continue;
                    if (across * 0.5f < w) { w = across * 0.5f; }
                }
            }
            nw[i] = w;
        }
        kp->maxW = 0;
        for (int i = 0; i < kp->nSt; i++) {
            if (nw[i] < kp->st[i].w - 0.01f) kp->nFacing++;
            kp->st[i].w = nw[i];
            if (nw[i] > kp->maxW) kp->maxW = nw[i];
        }
        free(nw); free(head); free(nxt);
    }
    /* 7d: the ground just behind each kerb, relative to its edge: the kerb's base runs from
     * the road edge to it, so a kerb on a bank or a slope keeps its height above both */
    for (int i = 0; i < kp->nSt; i++) {
        KpStation *p = &kp->st[i];
        if (p->ch < 0) continue;
        float k = p->w + 0.15f, g;
        float x = p->x - p->nx * k, z = p->z - p->nz * k;
        p->yo = road_y(r, x, z, p->y, &g) && fabsf(g - p->y) < 0.6f ? g - p->y : p->rd;
    }
    for (int ci = 0; ci < kp->nCh; ci++) {          /* smoothed along +-2 m */
        const KpChain *ch = &kp->ch[ci];
        float stp = cfg->step > 0.05f ? cfg->step : 0.5f;
        int hw = (int)(2.0f / stp + 0.5f);
        float *a = (float *)malloc((ch->n ? ch->n : 1) * sizeof(float));
        if (!a) goto done;
        for (int i = 0; i < ch->n; i++) {
            float sum = 0; int n = 0;
            for (int j = i - hw; j <= i + hw; j++) if (j >= 0 && j < ch->n) { sum += kp->st[ch->first + j].yo; n++; }
            a[i] = sum / n;
        }
        for (int i = 0; i < ch->n; i++) kp->st[ch->first + i].yo = a[i];
        free(a);
    }
    /* 7e: behind each kerb - a platform (flat ground at about the kerb's top, the same code
     * as the road: Seattle's concrete rims) is met at its own height and the new kerb runs on
     * over it to the barrier (where the surface ends or steps), at most 3 m; else the fall */
    for (int ci = 0; ci < kp->nCh; ci++) {
        KpChain *ch = &kp->ch[ci];
        for (int i = 0; i < ch->n; i++) {
            KpStation *p = &kp->st[ch->first + i];
            float top = p->rd + ch->H;
            p->plat = 0;
            p->ext = kp->rise * ch->H > kp->Wo ? kp->rise * ch->H : kp->Wo;
            if (kp->flags & KP_SEATTLE) {
                /* a platform behind a gutter: the first ground at about the kerb's top within 1.5 m
                 * behind it - the kerb's width runs to it (the curve meets the platform's edge) */
                float tp0 = p->y + p->rd + p->H;
                int dip = 0;
                for (float k = p->w + 0.05f; k <= p->w + 1.5f; k += 0.1f) {
                    float x = p->x - p->nx * k, z = p->z - p->nz * k, g;
                    if (!tr_any_height(r, x, z, tp0 + 0.1f, &g)) break;
                    if (g < tp0 - 0.1f) dip = 1;                      /* down into a gutter */
                    else if (g > tp0 + 0.2f) break;                   /* a wall */
                    else if ((dip && g >= tp0 - 0.06f) || g >= tp0 + 0.05f) {   /* the platform (its raised edge) */
                        p->w = k; kp->nGutter++;
                        p->yo = g - p->y;
                        break;
                    }
                }
            }
            if (ch->H > 0.03f && p->yo > top - 0.06f && p->yo < top + 0.15f) {
                float prev = p->y + p->yo, k = p->w + 0.15f;
                for (; k < p->w + 3.0f; k += 0.1f) {
                    float x = p->x - p->nx * k, z = p->z - p->nz * k, g;
                    if (!tr_any_height(r, x, z, prev, &g) || fabsf(g - prev) > 0.08f) break;
                    prev = g;
                }
                p->plat = 1; p->ext = k - p->w - 0.1f;
                if (p->ext < 0.2f) p->ext = 0.2f;
                if (p->yo - p->rd > p->H) p->H = p->yo - p->rd;     /* met at the platform's height */
                if (cfg->maxH > 0 && p->H > cfg->maxH) p->H = cfg->maxH;
            }
        }
        /* along: the reach behind by the least over +-1 m, then smoothed; the height smoothed +-2 m */
        float stp = cfg->step > 0.05f ? cfg->step : 0.5f;
        int h1 = (int)(1.0f / stp + 0.5f), h2 = (int)(2.0f / stp + 0.5f);
        float *a = (float *)malloc((ch->n ? ch->n : 1) * 5 * sizeof(float));
        if (!a) goto done;
        float *b = a + ch->n, *c3 = b + ch->n, *wm = c3 + ch->n, *wv = wm + ch->n;
        if (kp->flags & KP_SEATTLE) {
            /* the widths again after the gutters: the widest over +-1 m, a mean over +-2 m - no bulges */
            for (int i = 0; i < ch->n; i++) { float mx = 0;
                for (int j = i - h1; j <= i + h1; j++) if (j >= 0 && j < ch->n && kp->st[ch->first + j].w > mx) mx = kp->st[ch->first + j].w;
                wm[i] = mx; }
            for (int i = 0; i < ch->n; i++) { float sm = 0; int nn = 0;
                for (int j = i - h2; j <= i + h2; j++) if (j >= 0 && j < ch->n) { sm += wm[j]; nn++; }
                wv[i] = sm / nn; }
            for (int i = 0; i < ch->n; i++) kp->st[ch->first + i].w = wv[i];
        }
        for (int i = 0; i < ch->n; i++) {
            float mn = 1e9f, hs = 0; int nh = 0, np = 0;
            for (int j = i - h1; j <= i + h1; j++) if (j >= 0 && j < ch->n && kp->st[ch->first + j].ext < mn) mn = kp->st[ch->first + j].ext;
            for (int j = i - h2; j <= i + h2; j++) if (j >= 0 && j < ch->n) { hs += kp->st[ch->first + j].H; nh++; np += kp->st[ch->first + j].plat; }
            a[i] = mn; b[i] = hs / nh; c3[i] = (float)np / nh;
        }
        for (int i = 0; i < ch->n; i++) {
            float sum = 0; int n = 0;
            for (int j = i - h1; j <= i + h1; j++) if (j >= 0 && j < ch->n) { sum += a[j]; n++; }
            KpStation *p = &kp->st[ch->first + i];
            p->ext = sum / n; p->H = b[i]; p->plat = c3[i] > 0.5f;
            if ((kp->flags & KP_SEATTLE) && c3[i] > 0.0f) p->f = 1.0f;    /* against a platform: no taper (the old wedge would show) */
            if (p->plat) kp->nPlat++;
            if (p->H > kp->Hmax) kp->Hmax = p->H;
        }
        free(a);
    }
    /* 8: the segment grid: each station segment into the cells it may matter in */
    for (int ci = 0; ci < kp->nCh; ci++) {
        const KpChain *ch = &kp->ch[ci];
        for (int i = ch->first; i < ch->first + ch->n - 1; i++) {
            const KpStation *a = &kp->st[i], *b = &kp->st[i + 1];
            float L = kp->rise * a->H > kp->W ? kp->rise * a->H : kp->W, ks = a->w - L < -kp->W ? a->w - L : -kp->W;
            float reach = (-ks > a->w + a->ext ? -ks : a->w + a->ext) + 0.5f;
            float lx = (a->x < b->x ? a->x : b->x) - reach, hx = (a->x > b->x ? a->x : b->x) + reach;
            float lz = (a->z < b->z ? a->z : b->z) - reach, hz = (a->z > b->z ? a->z : b->z) + reach;
            int x0 = (int)((lx - kp->gx0) / kp->gcs), x1 = (int)((hx - kp->gx0) / kp->gcs);
            int z0 = (int)((lz - kp->gz0) / kp->gcs), z1 = (int)((hz - kp->gz0) / kp->gcs);
            for (int gz = z0; gz <= z1; gz++) for (int gx = x0; gx <= x1; gx++) {
                if (gx < 0 || gz < 0 || gx >= kp->gnx || gz >= kp->gnz) continue;
                if (kp->nG >= kp->nSt * 48 + 64) break;
                kp_grid_add(kp, gz * kp->gnx + gx, i);
            }
        }
    }
    ok = 1;
done:
    free(pe); free(sg); free(ka); free(kv);
    free((void *)c.tri); free(c.triSec);
    if (!ok) kp_free(kp);
    return ok;
}

/* the nearest station segment to (x, z) at about level y: its index, the fraction along it,
 * the signed distance across (+ road side) */
static int kp_nearest(const KerbProfile *kp, float x, float z, float y, float *t, float *s)
{
    if (!kp->gHead || !kp->nSt) return -1;
    int gx = (int)((x - kp->gx0) / kp->gcs), gz = (int)((z - kp->gz0) / kp->gcs);
    if (gx < 0 || gz < 0 || gx >= kp->gnx || gz >= kp->gnz) return -1;
    int best = -1; float bestD = 1e30f;
    for (int g = kp->gHead[gz * kp->gnx + gx]; g >= 0; g = kp->gNext[g]) {
        int i = kp->gSeg[g];
        const KpStation *a = &kp->st[i], *b = &kp->st[i + 1];
        if (fabsf(y - a->y) > 2.0f) continue;
        float ex = b->x - a->x, ez = b->z - a->z, L2 = ex * ex + ez * ez;
        float tt = L2 > 1e-9f ? ((x - a->x) * ex + (z - a->z) * ez) / L2 : 0.0f;
        float tc = tt < 0 ? 0 : tt > 1 ? 1 : tt;
        float qx = a->x + ex * tc - x, qz = a->z + ez * tc - z, d = qx * qx + qz * qz;
        /* ends of a chain: only inside the segment's span (no caps round the ends) */
        int firstSeg = i == kp->ch[a->ch].first, lastSeg = i + 1 == kp->ch[a->ch].first + kp->ch[a->ch].n - 1;
        if ((firstSeg && tt < -0.001f) || (lastSeg && tt > 1.001f)) continue;
        if (d < bestD) {
            bestD = d; best = i; *t = tc;
            float nx = a->nx + (b->nx - a->nx) * tc, nz = a->nz + (b->nz - a->nz) * tc;
            *s = (x - (a->x + ex * tc)) * nx + (z - (a->z + ez * tc)) * nz;
        }
    }
    return best;
}

/* the kerb across, k m in from the road edge (- out on the road), all of it made new:
 *   from W out on the road, flat to it, a smootherstep rise of length L = max(W, rise x H)
 *     up to the kerb's height H (its steepest is 1.875 H / L: 5 cm in 20 cm at most);
 *   flat at H to the kerb's width w;
 *   a smootherstep fall of the same kind behind it, down to the ground. */
static float kp_rise_len(const KerbProfile *kp, float H)
{
    float L = kp->rise * H;
    return L > kp->W ? L : kp->W;
}
static int kp_eval_seg(const KerbProfile *kp, int i, float t, float ss, float x, float z, float h0, int onKerb, float *h, float *u, float *s)
{
    const KpStation *a = &kp->st[i], *b = &kp->st[i + 1];
    float f = a->f + (b->f - a->f) * t, w = a->w + (b->w - a->w) * t, by = a->y + (b->y - a->y) * t;
    float rd = a->rd + (b->rd - a->rd) * t, H0 = a->H + (b->H - a->H) * t;
    if (u) *u = a->u + (b->u - a->u) * t;
    if (s) *s = ss;
    float k = -ss;
    if (onKerb && ss > 0.3f) return 0;                 /* another kerb, across the road */
    if ((kp->flags & KP_SEATTLE) && H0 < 0.02f) return 0;    /* a flat kerb (a crossing): left as it is */
    if (kp_kept(kp, x, z)) return 0;
    /* the rise: L long, ending at the old kerb's outer edge at the latest (starting further
     * out on the road than W for a tall kerb); flat at the top to the width; behind it the
     * fall over ext, or nothing over a platform (the platform is the surface there) */
    if (kp->flags & KP_SEATTLE) {                       /* the wheels: always a ramp down at a chain's ends */
        const KpChain *c = &kp->ch[a->ch];
        float uu = a->u + (b->u - a->u) * t;
        float e0 = uu - kp->st[c->first].u, e1 = kp->st[c->first + c->n - 1].u - uu, e = e0 < e1 ? e0 : e1;
        float tl = kp_rise_len(kp, H0) * 1.5f, fe = smoother01(e / tl);
        if (fe < f) f = fe;
    }
    float L = kp_rise_len(kp, H0), ext = a->ext + (b->ext - a->ext) * t;
    float ks = w - L < -kp->W ? w - L : -kp->W, k1 = ks + L;
    if (k < ks || k > w + ext) return 0;
    float top = by + rd + H0 * f;
    if (k <= k1) {
        float base = (ss >= 0 && !onKerb) ? h0 : by + rd;
        *h = base + (top - base) * smoother01((k - ks) / L);
        if ((kp->flags & KP_SEATTLE) && !onKerb && *h < h0) return 0;   /* never into the road / a platform */
        return 1;
    }
    if (k <= w) { *h = top; if ((kp->flags & KP_SEATTLE) && !onKerb && top < h0) return 0; return 1; }
    if (top <= h0 + 0.005f) return 0;                  /* behind it, the ground (a platform) is the surface */
    *h = h0 + (top - h0) * smoother01(1.0f - (k - w) / (ext > 0.05f ? ext : 0.05f));
    return 1;
}


/* Seattle: every kerb near the point (the nearest segment of each chain in its cell), the highest
 * surface of them - two kerbs face to face meet without a cliff where the nearest one changes */
static int kp_eval(const KerbProfile *kp, float x, float z, float h0, int onKerb, float *h, float *u, float *s)
{
    float t = 0, ss = 0;
    if (!(kp->flags & KP_SEATTLE)) {
        int i = kp_nearest(kp, x, z, h0, &t, &ss);
        if (i < 0) return 0;
        return kp_eval_seg(kp, i, t, ss, x, z, h0, onKerb, h, u, s);
    }
    if (!kp->gHead || !kp->nSt) return 0;
    int gx = (int)((x - kp->gx0) / kp->gcs), gz = (int)((z - kp->gz0) / kp->gcs);
    if (gx < 0 || gz < 0 || gx >= kp->gnx || gz >= kp->gnz) return 0;
    int chs[16], segs[16]; float ts[16], sss[16], ds[16]; int n = 0;
    for (int g = kp->gHead[gz * kp->gnx + gx]; g >= 0; g = kp->gNext[g]) {
        int i = kp->gSeg[g];
        const KpStation *a = &kp->st[i], *b = &kp->st[i + 1];
        if (fabsf(h0 - a->y) > 2.0f) continue;
        float ex = b->x - a->x, ez = b->z - a->z, L2 = ex * ex + ez * ez;
        float tt = L2 > 1e-9f ? ((x - a->x) * ex + (z - a->z) * ez) / L2 : 0.0f;
        float tc = tt < 0 ? 0 : tt > 1 ? 1 : tt;
        float qx = a->x + ex * tc - x, qz = a->z + ez * tc - z, d = qx * qx + qz * qz;
        int firstSeg = i == kp->ch[a->ch].first, lastSeg = i + 1 == kp->ch[a->ch].first + kp->ch[a->ch].n - 1;
        if ((firstSeg && tt < -0.001f) || (lastSeg && tt > 1.001f)) continue;
        int c; for (c = 0; c < n; c++) if (chs[c] == a->ch) break;
        if (c == n) { if (n == 16) continue; n++; chs[c] = a->ch; ds[c] = 1e30f; }
        if (d < ds[c]) {
            ds[c] = d; segs[c] = i; ts[c] = tc;
            float nx = a->nx + (b->nx - a->nx) * tc, nz = a->nz + (b->nz - a->nz) * tc;
            sss[c] = (x - (a->x + ex * tc)) * nx + (z - (a->z + ez * tc)) * nz;
        }
    }
    /* the nearest kerb decides; another kerb only raises it where the point is on that kerb's own
     * rise or top (not its fall behind) and that kerb sits at this ground's level */
    int c0 = -1;
    for (int c = 0; c < n; c++) if (c0 < 0 || ds[c] < ds[c0]) c0 = c;
    int got = 0;
    if (c0 >= 0) got = kp_eval_seg(kp, segs[c0], ts[c0], sss[c0], x, z, h0, onKerb, h, u, s);
    for (int c = 0; c < n; c++) {
        if (c == c0) continue;
        const KpStation *a = &kp->st[segs[c]], *b = &kp->st[segs[c] + 1];
        float t = ts[c], w = a->w + (b->w - a->w) * t, H0 = a->H + (b->H - a->H) * t;
        float base = a->y + (b->y - a->y) * t + a->rd + (b->rd - a->rd) * t;
        float L = kp_rise_len(kp, H0), ks = w - L < -kp->W ? w - L : -kp->W;
        if (fabsf(base - h0) > 0.25f) continue;
        if (!onKerb && -sss[c] > w) continue;          /* off the kerbs: its rise and top, not its fall */ (void)ks;
        float hh, uu, s2;
        if (!kp_eval_seg(kp, segs[c], ts[c], sss[c], x, z, h0, onKerb, &hh, &uu, &s2)) continue;
        if (hh > h0 + H0 + 0.05f) continue;
        if (!got || hh > *h) { *h = hh; if (u) *u = uu; if (s) *s = s2; }
        got = 1;
    }
    return got;
}

/* Seattle: the surface may climb no faster than 0.6 per metre from any kerb surface around it
 * (8 ways, out to 0.6 m) - where two kerbs meet, or one ends, a step becomes a short ramp, not a
 * wall that throws a car; never below the ground under it */
#define KP_LIM_SLOPE 0.6f
static int kp_eval_lim(const KerbProfile *kp, float x, float z, float h0, int onKerb, float *h, float *u, float *s)
{
    if (!kp_eval(kp, x, z, h0, onKerb, h, u, s)) return 0;
    if (!(kp->flags & KP_SEATTLE)) return 1;
    static const float dx[8] = { 1, 0.7071f, 0, -0.7071f, -1, -0.7071f, 0, 0.7071f };
    static const float dz[8] = { 0, 0.7071f, 1, 0.7071f, 0, -0.7071f, -1, -0.7071f };
    float hm = *h;
    if (hm < h0 + 0.03f) return 1;                      /* at the ground: nothing to lower */
    static const float rads[3] = { 0.1f, 0.25f, 0.5f };
    for (int r = 0; r < 3; r++) {
        float rr = rads[r], cap = KP_LIM_SLOPE * rr;
        for (int d = 0; d < 8; d++) {
            float qx = x + dx[d] * rr, qz = z + dz[d] * rr, hq, gq = h0;
            int qk = onKerb;
            if (kp->rw) {                                   /* the real ground there, and what it is */
                if (!tr_any_height(kp->rw, qx, qz, h0 + 0.6f, &gq)) continue;
                int a = tr_surface_at(kp->rw, qx, qz, h0 + 0.6f);
                qk = a >= 0 && TR_KERB(a);
            }
            if (!kp_eval(kp, qx, qz, gq, qk, &hq, NULL, NULL)) hq = gq;
            if (hq + cap < hm) hm = hq + cap;
        }
    }
    if (hm > h0 + 0.42f) hm = h0 + 0.42f;                /* no shelf high over the ground */
    if (hm < h0 - 0.005f) return 0;
    *h = hm;
    return 1;
}

int kp_height(const KerbProfile *kp, float x, float z, float h0, float g0x, float g0z, int onKerb,
              float *h, float *gx, float *gz, float *u, float *s)
{
    float hr;
    if (!kp_eval(kp, x, z, h0, onKerb, &hr, u, s)) return 0;
    *h = hr;
    int lim = 0;
    if (kp->flags & KP_SEATTLE) {
        if (!kp_eval_lim(kp, x, z, h0, onKerb, h, NULL, NULL)) return 0;
        lim = *h < hr - 0.001f;                         /* the limiter holds it down here */
    }
    const float e = 0.05f;
    float hx1, hx0, hz1, hz0;
    /* the slope: the profile a step either way, the surface under it along its own plane */
#define KP_EV(X, Z, H0, OUT) (lim ? kp_eval_lim(kp, X, Z, H0, onKerb, OUT, NULL, NULL) : kp_eval(kp, X, Z, H0, onKerb, OUT, NULL, NULL))
    if (!KP_EV(x + e, z, h0 + g0x * e, &hx1)) hx1 = h0 + g0x * e;
    if (!KP_EV(x - e, z, h0 - g0x * e, &hx0)) hx0 = h0 - g0x * e;
    if (!KP_EV(x, z + e, h0 + g0z * e, &hz1)) hz1 = h0 + g0z * e;
    if (!KP_EV(x, z - e, h0 - g0z * e, &hz0)) hz0 = h0 - g0z * e;
#undef KP_EV
    *gx = (hx1 - hx0) / (2 * e); *gz = (hz1 - hz0) / (2 * e);
    if (kp->flags & KP_SEATTLE) {                       /* the contact plane never steeper than the limit */
        float m = sqrtf(*gx * *gx + *gz * *gz), mx = 0.7f;
        if (m > mx) { *gx *= mx / m; *gz *= mx / m; }
    }
    return 1;
}

/* ---- the paint ---- */
static int kp_strip_begin(KerbMesh *m, int tex)
{
    if (m->nCh + 1 > m->capCh) {
        int cap = m->capCh ? m->capCh * 2 : 4096;
        KerbChunk *c = (KerbChunk *)realloc(m->ch, cap * sizeof(KerbChunk));
        if (!c) return 0;
        m->ch = c; m->capCh = cap;
    }
    m->ch[m->nCh].first = m->nV; m->ch[m->nCh].n = 0; m->ch[m->nCh].tex = tex;
    return 1;
}
static int kp_vert(KerbMesh *m, float x, float y, float z, unsigned col, const float *st)
{
    if (m->nV + 1 > m->capV) {
        int cap = m->capV ? m->capV * 2 : 65536;
        float *a = (float *)realloc(m->xyz, cap * 3 * sizeof(float));
        if (a) m->xyz = a;
        unsigned *b = (unsigned *)realloc(m->rgba, cap * sizeof(unsigned));
        if (b) m->rgba = b;
        float *c = st ? (float *)realloc(m->uv, cap * 2 * sizeof(float)) : m->uv;
        if (c) m->uv = c;
        if (!a || !b || (st && !c)) return 0;
        m->capV = cap;
    }
    if (st) { m->uv[m->nV * 2] = st[0]; m->uv[m->nV * 2 + 1] = st[1]; }
    m->xyz[m->nV * 3] = x; m->xyz[m->nV * 3 + 1] = y; m->xyz[m->nV * 3 + 2] = z;
    m->rgba[m->nV++] = col;
    m->ch[m->nCh].n++;
    return 1;
}

/* race wear: value noise, the tyre rubber laid in streaks along the kerb near its road edge,
 * dirt in patches; base colour -> worn colour at (x, z), u m along, s m across (+ road) */
static float kp_hash(int x, int y)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xFFFF) / 65535.0f;
}
static float kp_noise(float x, float y)
{
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float fx = x - ix, fy = y - iy;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = kp_hash(ix, iy), b = kp_hash(ix + 1, iy), c = kp_hash(ix, iy + 1), d = kp_hash(ix + 1, iy + 1);
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy;
}
static float kp_clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static unsigned kp_worn(unsigned col, float x, float z, float u, float s, float wear)
{
    if (wear <= 0) return col;
    float r = (float)(col & 255), g = (float)((col >> 8) & 255), b = (float)((col >> 16) & 255);
    /* rubber: dark streaks along the line the tyres take, strongest just onto the kerb */
    float streak = 0.6f * kp_noise(u * 0.35f, s * 5.0f) + 0.4f * kp_noise(u * 1.3f + 17.0f, s * 9.0f);
    float band = expf(-((s + 0.25f) * (s + 0.25f)) / 0.30f);
    float rub = kp_clamp01((streak - 0.42f) * 2.4f) * band * 0.55f * wear;
    /* dirt: brown patches anywhere, a little grime everywhere */
    float pn = 0.65f * kp_noise(x * 0.45f + 3.1f, z * 0.45f - 7.3f) + 0.35f * kp_noise(x * 2.1f, z * 2.1f);
    float dirt = kp_clamp01((pn - 0.52f) * 2.2f) * 0.38f * wear;
    float grime = 1.0f - 0.10f * wear * kp_noise(x * 3.7f - 11.0f, z * 3.7f + 5.0f);
    if (rub > 0.9f) rub = 0.9f;
    if (dirt > 0.9f) dirt = 0.9f;
    if (grime < 0.6f) grime = 0.6f;
    r = (r + (95.0f - r) * dirt) * grime; g = (g + (82.0f - g) * dirt) * grime; b = (b + (66.0f - b) * dirt) * grime;
    r += (34.0f - r) * rub; g += (32.0f - g) * rub; b += (30.0f - b) * rub;
    return (col & 0xFF000000u) | ((unsigned)(b + 0.5f) << 16) | ((unsigned)(g + 0.5f) << 8) | (unsigned)(r + 0.5f);
}

static unsigned kp_hash3(unsigned a, unsigned b, unsigned c)
{
    unsigned h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 0x165667B1u) * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}
void kp_tex_plan(KpTexPlan *tp, unsigned seed)
{
    static const float blocks[4] = { 1.0f, 1.5f, 2.0f, 3.0f };
    int n = tp->nTex < 1 ? 1 : tp->nTex > 8 ? 8 : tp->nTex;
    tp->seed = seed;
    tp->style = (int)(kp_hash3(seed, 1, 0) % 2u);
    tp->block = blocks[kp_hash3(seed, 2, 0) % 4u];
    for (int i = 0; i < 8; i++) tp->order[i] = i < n ? i : 0;
    for (int i = n - 1; i > 0; i--) {                        /* Fisher-Yates */
        int j = (int)(kp_hash3(seed, 3, (unsigned)i) % (unsigned)(i + 1)), t = tp->order[i];
        tp->order[i] = tp->order[j]; tp->order[j] = t;
    }
    tp->flipA = (int)(kp_hash3(seed, 4, 0) & 1u);
    tp->flipC = (int)(kp_hash3(seed, 5, 0) & 1u);
}
/* the worn grey a texture is multiplied by (GS units: 0x80 = as it is) */
static unsigned kp_tex_col(float x, float z, float u, float s, float wear)
{
    unsigned c = kp_worn(0x80CDCDCDu, x, z, u, s, wear);
    unsigned r = (c & 255) * 128 / 205, g = ((c >> 8) & 255) * 128 / 205, b = ((c >> 16) & 255) * 128 / 205;
    return 0x80000000u | (b << 16) | (g << 8) | r;
}
static int kp_paint_any(const KerbProfile *kp, const TrRunway *r, float sy, float cell, float rampRow,
                        float lift, const unsigned rgba[3], float wear, const KpTexPlan *tp, KerbMesh *m);
int kp_paint_build(const KerbProfile *kp, const TrRunway *r, float sy, float cell, float rampRow,
                   float lift, const unsigned rgba[3], float wear, KerbMesh *m)
{
    return kp_paint_any(kp, r, sy, cell, rampRow, lift, rgba, wear, NULL, m);
}
int kp_paint_build_tex(const KerbProfile *kp, const TrRunway *r, float sy, float rampRow, float lift,
                       float wear, const KpTexPlan *tp, KerbMesh *m)
{
    static const unsigned grey[3] = { 0x80808080u, 0x80808080u, 0x80808080u };
    if (!tp || tp->nTex < 1) return 0;
    return kp_paint_any(kp, r, sy, tp->block, rampRow, lift, grey, wear, tp, m);
}
static int kp_paint_any(const KerbProfile *kp, const TrRunway *r, float sy, float cell, float rampRow,
                        float lift, const unsigned rgba[3], float wear, const KpTexPlan *tp, KerbMesh *m)
{
    memset(m, 0, sizeof *m);
    if (!kp || !kp->nSt || sy <= 0) return 1;
    if (rampRow < 0.02f) rampRow = 0.1f;
    if (cell < 0.1f) cell = 1.0f;
    float *ry = NULL, *rs = NULL;
    for (int ci = 0; ci < kp->nCh; ci++) {
        const KpChain *ch = &kp->ch[ci];
        /* row lines across, k m in from the edge, per station: the rise (rampRow apart) from
         * ks (W out on the road, further for a tall kerb) to k1, the top (0.25 m at most) to
         * the width, then behind it over ext (rampRow apart): the fall, or a platform's top */
        float mxL = 0, mxC = 0, mxE = 0;
        for (int i = 0; i < ch->n; i++) {
            const KpStation *p = &kp->st[ch->first + i];
            float L = kp_rise_len(kp, p->H), ks = p->w - L < -kp->W ? p->w - L : -kp->W;
            if (L > mxL) mxL = L;
            if (p->w - (ks + L) > mxC) mxC = p->w - (ks + L);
            float pe = p->plat ? (p->ext < 0.25f ? p->ext : 0.25f) : p->ext;   /* a platform: paint just onto it */
            if (pe > mxE) mxE = pe;
        }
        int nA = (int)ceilf(mxL / rampRow - 0.001f), nC = (int)ceilf(mxC / 0.25f), nD = (int)ceilf(mxE / rampRow - 0.001f);
        if (nA < 1) nA = 1;
        if (nC < 1) nC = 1;
        if (nD < 1) nD = 1;
        if (nD > 40) nD = 40;
        int nRows = nA + nC + nD + 1;
        free(ry); free(rs);
        ry = (float *)malloc((size_t)ch->n * nRows * 3 * sizeof(float));
        rs = (float *)malloc((size_t)ch->n * nRows * sizeof(float));     /* k of each point */
        if (!ry || !rs) { free(ry); free(rs); return 0; }
        for (int i = 0; i < ch->n; i++) {
            const KpStation *p = &kp->st[ch->first + i];
            float L = kp_rise_len(kp, p->H), ks = p->w - L < -kp->W ? p->w - L : -kp->W, k1 = ks + L;
            float w = p->w > k1 ? p->w : k1, ext = p->plat ? (p->ext < 0.25f ? p->ext : 0.25f) : p->ext;
            if (ext < 0.05f) ext = 0.05f;
            float top = p->y + p->rd + p->H * p->f;
            for (int row = 0; row < nRows; row++) {
                float k;
                if (row <= nA) k = ks + L * row / nA;
                else if (row <= nA + nC) k = k1 + (w - k1) * (row - nA) / nC;
                else k = w + ext * (row - nA - nC) / nD;
                float x = p->x - p->nx * k, z = p->z - p->nz * k, y;
                if (row <= nA) {
                    float base = p->y + p->rd;
                    if (k < 0) { float g; if (road_y(r, x, z, p->y, &g)) base = g; }
                    y = base + (top - base) * smoother01((k - ks) / L);
                } else if (row <= nA + nC) y = top;
                else {
                    float g = top;
                    if (!tr_any_height(r, x, z, top, &g)) g = top;
                    if (kp->flags & KP_SEATTLE) {
                        /* the band back to the row before: a platform's lip inside it would poke
                         * through the straight strip - the highest ground in it counts */
                        float kb = k - ext / nD;
                        for (int q = 1; q <= 3; q++) {
                            float kq = k + (kb - k) * q / 4.0f, gq;
                            if (tr_any_height(r, p->x - p->nx * kq, p->z - p->nz * kq, top, &gq) && gq > g && gq < top + 0.3f) g = gq;
                        }
                    }
                    y = top > g ? g + (top - g) * smoother01(1.0f - (k - w) / ext) : g;
                }
                if ((kp->flags & KP_SEATTLE) && row > nA && row > 0) {
                    /* the top and behind: no ground (a platform's rim) higher than the paint
                     * anywhere in the band back to the row before - it would show through */
                    float kb = row - 1 <= nA ? ks + L * (row - 1) / nA : row - 1 <= nA + nC ? k1 + (w - k1) * (row - 1 - nA) / nC : w + ext * (row - 1 - nA - nC) / nD;
                    for (int q = 0; q <= 4; q++) {
                        float kq = k + (kb - k) * q / 4.0f, gq;
                        if (tr_any_height(r, p->x - p->nx * kq, p->z - p->nz * kq, top + 0.2f, &gq) && gq > y && gq < top + 0.2f) y = gq;
                    }
                }
                float *o = &ry[((size_t)i * nRows + row) * 3];
                o[0] = x; o[1] = (y + lift) / sy; o[2] = z;
                rs[(size_t)i * nRows + row] = k;
            }
        }
        /* along each band between row lines: one strip; where the check changes along or
         * across, the vertices are doubled so no colour bleeds; the wear is per vertex */
        for (int row = 0; row + 1 < nRows; row++) {
            if (!kp_strip_begin(m, -1)) return 0;
            /* this kerb's one look (the same for the whole strip): a two-tone texture run on
             * (mode 0) or as halves (1), or a light / dark pair (2); blocks or checks */
            int lMode = 0, lTex = 0, lDark = 0, lStyle = 0, lFlipA = 0, lFlipC = 0; float lB = 1.0f, lBa = 1.0f, sOff = 0, tOff = 0;
            float aS = tp && tp->along > 0.1f ? tp->along : 1.0f;   /* each colour this many times longer along the kerb */
            if (tp) {
                static const float blocks[4] = { 1.0f, 1.5f, 2.0f, 3.0f };
                unsigned h = kp_hash3(tp->seed, 6, (unsigned)ci);
                int two[8], lt[8], dk[8], n2 = 0, nl = 0, nd = 0;
                for (int q = 0; q < tp->nTex; q++) {
                    if (tp->tex[q].cls == 2) two[n2++] = q; else if (tp->tex[q].cls == 1) lt[nl++] = q; else dk[nd++] = q;
                }
                int nOpt = n2 * 2 + nl * nd;
                if (nOpt == 0) { lMode = 0; lTex = 0; }
                else {
                    int o = (int)(kp_hash3(tp->seed, 9, (unsigned)ci) % (unsigned)nOpt);
                    if (o < n2 * 2) { lMode = o & 1; lTex = two[o >> 1]; }
                    else { o -= n2 * 2; lMode = 2; lTex = lt[o % nl]; lDark = dk[o / nl]; }
                }
                lStyle = (int)(h & 1u); lB = blocks[(h >> 1) % 4u]; lBa = lB * aS;
                lFlipA = (int)((h >> 4) & 1u); lFlipC = (int)((h >> 5) & 1u);
                sOff = (float)((h >> 8) % 1000u) / 1000.0f;
                tOff = (float)(kp_hash3(tp->seed, 7, (unsigned)ci) % 1000u) / 1000.0f;
            }
            for (int i = 0; i + 1 < ch->n; i++) {
                const KpStation *p = &kp->st[ch->first + i], *pn = p + 1;
                float kA = rs[(size_t)i * nRows + row], kB = rs[(size_t)i * nRows + row + 1];
                if (kB - kA < 0.002f && rs[(size_t)(i + 1) * nRows + row + 1] - rs[(size_t)(i + 1) * nRows + row] < 0.002f) continue;
                if ((kp->flags & KP_SEATTLE) && p->H < 0.02f && pn->H < 0.02f) continue;   /* flat: no new kerb */
                int along = (int)floorf((p->u + pn->u) * 0.5f / cell);
                /* across from the start of the lead-in, in whole cells */
                int bRow = (int)floorf(((kA + kB) * 0.5f + kp->W) / cell);
                unsigned col;
                if (((along + bRow) & 1) == 0) col = rgba[1];
                else { int q = along - bRow - 1; col = rgba[((q >> 1) & 1) ? 2 : 0]; }
                int slot = -1, half = 0; float bBase = 0;
                if (tp) {
                    /* the block along (and the row across, for checks) - a fixed pattern */
                    float umid = (p->u + pn->u) * 0.5f;
                    int blk = (int)floorf(umid / lBa);
                    int idx = blk + (lStyle == 1 ? (int)floorf(((kA + kB) * 0.5f + kp->W) / lB) : 0);
                    half = idx & 1;
                    slot = lMode == 2 ? (half ? lDark : lTex) : lTex;
                    bBase = lMode == 0 ? 0.0f : blk * lBa;
                    if (m->ch[m->nCh].n > 0 && m->ch[m->nCh].tex != slot) { m->nCh++; if (!kp_strip_begin(m, slot)) return 0; }
                    if (m->ch[m->nCh].n == 0) m->ch[m->nCh].tex = slot;
                }
                if (m->ch[m->nCh].n + 4 > 64) { m->nCh++; if (!kp_strip_begin(m, slot)) return 0; }
                const float *a0 = &ry[((size_t)i * nRows + row) * 3], *b0 = &ry[((size_t)i * nRows + row + 1) * 3];
                const float *a1 = &ry[((size_t)(i + 1) * nRows + row) * 3], *b1 = &ry[((size_t)(i + 1) * nRows + row + 1) * 3];
                /* the wear across: from the start of the dish (the tyres run there) */
                float d0 = -kp->W, d1 = -kp->W;
                float sa0 = d0 - rs[(size_t)i * nRows + row], sb0 = d0 - rs[(size_t)i * nRows + row + 1];
                float sa1 = d1 - rs[(size_t)(i + 1) * nRows + row], sb1 = d1 - rs[(size_t)(i + 1) * nRows + row + 1];
                if (m->ch[m->nCh].n > 0) {                /* a skipped quad before: restart the run */
                    const float *l = &m->xyz[(m->nV - 1) * 3];
                    if (l[0] != b0[0] || l[2] != b0[2]) { m->nCh++; if (!kp_strip_begin(m, slot)) return 0; }
                }
                if (tp) {
                    const KpTex *T = &tp->tex[slot];
                    float st[4][2], uu[4] = { p->u, p->u, pn->u, pn->u };
                    float kk[4] = { rs[(size_t)i * nRows + row], rs[(size_t)i * nRows + row + 1],
                                    rs[(size_t)(i + 1) * nRows + row], rs[(size_t)(i + 1) * nRows + row + 1] };
                    float span = lBa * T->al / aS;
                    for (int q = 0; q < 4; q++) {
                        float la = uu[q] - bBase, sv, tv;
                        /* (the texture stretched along by aS: its stripes / halves that much longer) */
                        if (lMode == 1) sv = (span <= 0.5f ? (half ? 0.75f : 0.25f) - span * 0.5f : half * 0.5f) + la * T->al / aS;
                        else sv = sOff + la * T->al / aS;
                        tv = tOff + (kk[q] + kp->W) * T->ac;
                        if (lFlipA) sv = -sv;
                        if (lFlipC) tv = -tv;
                        st[q][0] = T->axis ? tv : sv; st[q][1] = T->axis ? sv : tv;
                    }
                    float w2 = wear * 0.6f;
                    if (!kp_vert(m, a0[0], a0[1], a0[2], kp_tex_col(a0[0], a0[2], p->u, sa0, w2), st[0]) ||
                        !kp_vert(m, b0[0], b0[1], b0[2], kp_tex_col(b0[0], b0[2], p->u, sb0, w2), st[1]) ||
                        !kp_vert(m, a1[0], a1[1], a1[2], kp_tex_col(a1[0], a1[2], pn->u, sa1, w2), st[2]) ||
                        !kp_vert(m, b1[0], b1[1], b1[2], kp_tex_col(b1[0], b1[2], pn->u, sb1, w2), st[3])) return 0;
                } else
                if (!kp_vert(m, a0[0], a0[1], a0[2], kp_worn(col, a0[0], a0[2], p->u, sa0, wear), NULL) ||
                    !kp_vert(m, b0[0], b0[1], b0[2], kp_worn(col, b0[0], b0[2], p->u, sb0, wear), NULL) ||
                    !kp_vert(m, a1[0], a1[1], a1[2], kp_worn(col, a1[0], a1[2], pn->u, sa1, wear), NULL) ||
                    !kp_vert(m, b1[0], b1[1], b1[2], kp_worn(col, b1[0], b1[2], pn->u, sb1, wear), NULL)) return 0;
                m->nPoly++;
            }
            m->nCh++;
        }
    }
    free(rs);
    free(ry);
    /* chunk centres and radii */
    for (int i = 0; i < m->nCh; i++) {
        KerbChunk *c = &m->ch[i];
        float lo[2] = { 1e30f, 1e30f }, hi[2] = { -1e30f, -1e30f };
        for (int v = c->first; v < c->first + c->n; v++) {
            float x = m->xyz[v * 3], z = m->xyz[v * 3 + 2];
            if (x < lo[0]) lo[0] = x;
            if (x > hi[0]) hi[0] = x;
            if (z < lo[1]) lo[1] = z;
            if (z > hi[1]) hi[1] = z;
        }
        c->cx = (lo[0] + hi[0]) * 0.5f; c->cz = (lo[1] + hi[1]) * 0.5f;
        c->r = 0.5f * sqrtf((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]));
    }
    return 1;
}

int tr_road_height(const TrRunway *r, float x, float z, float yHint, float *out) { return tr_valid(r) && road_y(r, x, z, yHint, out); }
int tr_any_height(const TrRunway *r, float x, float z, float yHint, float *out)
{
    if (!tr_valid(r)) return 0;
    const TrCellMap *m = r->triMap;
    int i = find_interval(m->bounds, m->nx, x), j = find_interval(m->bounds + m->nx, m->nz, z);
    if (i < 0 || j < 0) return 0;
    const uint16_t *p = m->cells[j * (m->nx - 1) + i];
    if (!p) return 0;
    float bestD = 1e30f; int found = 0;
    for (int guard = 0; p[0] != 0 && guard < 4096; p += p[0] + 2, guard++) {
        int sector = p[1];
        if ((unsigned)sector >= r->sectorCount) continue;
        const TrSector *s = &r->sectors[sector];
        if (!s->tris || !s->verts) continue;
        for (int k = 0; k < p[0]; k++) {
            const TrTri *t = &s->tris[p[2 + k]]; float h;
            if (!tri_height(&s->verts[t->v[0]], &s->verts[t->v[1]], &s->verts[t->v[2]], x, z, &h)) continue;
            if (fabsf(h - yHint) < bestD) { bestD = fabsf(h - yHint); *out = h; found = 1; }
        }
    }
    return found;
}

int kp_clamp(const KerbProfile *kp, TrRunway *r, KerbOut *out)
{
    memset(out, 0, sizeof *out);
    if (!kp || !kp->nSt || !tr_valid(r)) return 0;
    Collect c; memset(&c, 0, sizeof c); c.r = r;
    if (!ph_init(&c.tris, 65536)) { ph_free(&c.tris); return 0; }
    for_each_item(r->triMap, collect_item, &c);
    ph_free(&c.tris);
    PHash vh; memset(&vh, 0, sizeof vh);
    int n = 0, cap = 0;
    PHash other; memset(&other, 0, sizeof other);
    if (c.fail || !ph_init(&vh, c.nTri * 2 + 16) || !ph_init(&other, c.nTri * 2 + 16)) { ph_free(&other); goto done; }
    /* vertices of anything else (road, grass, run-off) stay where they are */
    {
        int no = 0;
        for (int i = 0; i < c.nTri; i++) {
            if (TR_KERB(c.tri[i]->attr)) continue;
            TrVertex *base = r->sectors[c.triSec[i]].verts;
            for (int q = 0; q < 3; q++) { int isNew; if (ph_get(&other, &base[c.tri[i]->v[q]], no + 1, &isNew) < 0) { ph_free(&other); goto done; } if (isNew) no++; }
        }
    }
    /* the foot of each old kerb: per kerb vertex the lowest point of its kerb triangles,
     * spread twice (a ridge's top comes down to its feet) - where no new kerb covers an old
     * one, it is flattened to that */
    PHash fh; memset(&fh, 0, sizeof fh);
    float *foot = (float *)malloc((size_t)(c.nTri * 3 + 1) * sizeof(float));
    int nf = 0;
    if (!foot || !ph_init(&fh, c.nTri * 2 + 16)) { free(foot); ph_free(&fh); ph_free(&other); goto done; }
    for (int pass = 0; pass < 3; pass++)
        for (int i = 0; i < c.nTri; i++) {
            if (!TR_KERB(c.tri[i]->attr)) continue;
            TrVertex *base = r->sectors[c.triSec[i]].verts;
            int id[3]; float mn = 1e30f;
            for (int q = 0; q < 3; q++) {
                TrVertex *v = &base[c.tri[i]->v[q]]; int isNew;
                id[q] = ph_get(&fh, v, nf, &isNew);
                if (id[q] < 0) { free(foot); ph_free(&fh); ph_free(&other); goto done; }
                if (isNew) foot[nf++] = ((kp->flags & KP_SEATTLE) && !ph_find(&other, v)) ? 1e30f : v->y;
                float y = pass ? foot[id[q]] : ((kp->flags & KP_SEATTLE) && !ph_find(&other, v) ? 1e30f : v->y);
                if (y < mn) mn = y;
            }
            for (int q = 0; q < 3; q++) if (mn < foot[id[q]]) foot[id[q]] = mn;
        }
    for (int i = 0; i < c.nTri; i++) {
        if (!TR_KERB(c.tri[i]->attr)) continue;
        TrVertex *base = r->sectors[c.triSec[i]].verts;
        for (int q = 0; q < 3; q++) {
            TrVertex *v = &base[c.tri[i]->v[q]];
            int isNew; if (ph_get(&vh, v, n + 1, &isNew) < 0) { free(foot); ph_free(&fh); ph_free(&other); goto done; }
            if (!isNew) continue;
            float h, u, ss, gx, gz;
            if (kp_kept(kp, v->x, v->z)) continue;
            if (!kp_height(kp, v->x, v->z, v->y, 0, 0, 1, &h, &gx, &gz, &u, &ss)) {
                /* no new kerb here: an old one only (not the road's or a platform's edge) comes
                 * down flat to its foot */
                {   int nearX = 0;
                    for (int q = 0; q < kp->nXs && !nearX; q++) { float dx = v->x - kp->xs[q * 2], dz = v->z - kp->xs[q * 2 + 1]; nearX = dx * dx + dz * dz < 9.0f; }
                    if (nearX) continue; }
                int isN2, fi = ph_get(&fh, v, -1, &isN2);
                if (isN2 || fi < 0 || ph_find(&other, v)) continue;
                if (foot[fi] > 1e29f || v->y <= foot[fi] + 0.01f) continue;
                h = foot[fi] + 0.005f;
                if (out->nMv == cap) {
                    cap = cap ? cap * 2 : 1024;
                    KerbMove *m2 = (KerbMove *)realloc(out->mv, cap * sizeof(KerbMove));
                    if (!m2) { free(foot); ph_free(&fh); goto done; }
                    out->mv = m2;
                }
                KerbMove *m2 = &out->mv[out->nMv++];
                m2->x = v->x; m2->z = v->z; m2->y0 = v->y; m2->y1 = h;
                v->y = h; n++;
                continue;
            }
            if (ph_find(&other, v)) {
                /* shared with the road or a platform: only ever down, just under the new kerb
                 * (the old kerb's top edge no longer pokes through) */
                if (v->y <= h - 0.03f) continue;
                h -= 0.02f;
            } else
            /* the kerb as drawn goes under the road: the profile and its paint are the kerb
             * now (a dish is hollow - the old kerb's flat faces would show through it) */
            {
                float t0 = 0, s0 = 0;
                int si = kp_nearest(kp, v->x, v->z, v->y, &t0, &s0);
                if (si < 0) continue;
                float by = kp->st[si].y + (kp->st[si + 1].y - kp->st[si].y) * t0;
                (void)t0;
                if (v->y <= by + 0.005f) continue;    /* at road level already (the edge, the ground) */
                h = by - 0.01f;                        /* the old kerb goes under the road: the new one is drawn */
            }
            if (out->nMv == cap) {
                cap = cap ? cap * 2 : 1024;
                KerbMove *m = (KerbMove *)realloc(out->mv, cap * sizeof(KerbMove));
                if (!m) goto done;
                out->mv = m;
            }
            KerbMove *m = &out->mv[out->nMv++];
            m->x = v->x; m->z = v->z; m->y0 = v->y; m->y1 = h - 0.01f;
            v->y = h - 0.01f;
            n++;
        }
    }
    ph_free(&other);
    free(foot); ph_free(&fh);
done:
    ph_free(&vh);
    free((void *)c.tri); free(c.triSec);
    return out->nMv;
}

int tr_each_tri(const TrRunway *r, void (*fn)(void *, const TrTri *, const TrVertex *), void *ctx)
{
    if (!tr_valid(r)) return 0;
    Collect c; memset(&c, 0, sizeof c); c.r = r;
    if (!ph_init(&c.tris, 65536)) { ph_free(&c.tris); return 0; }
    for_each_item(r->triMap, collect_item, &c);
    ph_free(&c.tris);
    for (int i = 0; i < c.nTri && !c.fail; i++) fn(ctx, c.tri[i], r->sectors[c.triSec[i]].verts);
    int n = c.nTri;
    free((void *)c.tri); free(c.triSec);
    return n;
}
int kp_eval_dbg(const KerbProfile *kp, float x, float z, float h0, int onKerb, float *h) { return kp_eval(kp, x, z, h0, onKerb, h, NULL, NULL); }
