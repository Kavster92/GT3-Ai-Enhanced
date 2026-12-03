/* Offline: every course file's road data through the kerb ramps, as the game loads it
 * (relocated, heights scaled), with the stats the in-game log prints.  Build 32-bit:
 *   gcc -m32 -std=gnu99 -O2 test/courses_check.c src/track.c -lm -o cc && ./cc 1.85 1.2 0.2 <files> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "../src/track.h"
#include "kerbtex_table.h"

static void rel(void *pp, intptr_t d) { void **p = (void **)pp; if (*p) *p = (char *)*p + d; }

static TrRunway *load(const char *path, char **bufOut)
{
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc(n + 64); if (!b) { fclose(f); return NULL; }
    if (fread(b, 1, n, f) != (size_t)n) { fclose(f); free(b); return NULL; }
    fclose(f);
    uint32_t off = *(uint32_t *)(b + 0x70);
    if (!off || off >= (uint32_t)n) { free(b); return NULL; }
    char *r = b + off;
    uint32_t self = *(uint32_t *)(r + 4);
    intptr_t d = (intptr_t)r - (intptr_t)self;
    *(uint32_t *)(r + 4) = (uint32_t)(uintptr_t)r;
    TrRunway *R = (TrRunway *)r;
    rel(&R->sectors, d); rel(&R->triMap, d); rel(&R->pointMap, d);
    TrCellMap *maps[2] = { R->triMap, R->pointMap };
    for (int m = 0; m < 2; m++) {
        TrCellMap *cm = maps[m]; if (!cm) continue;
        rel(&cm->cells, d);
        int cells = (cm->nx - 1) * (cm->nz - 1);
        for (int c = 0; c < cells; c++) rel(&cm->cells[c], d);
    }
    for (uint32_t i = 0; i < R->sectorCount; i++) {
        rel(&R->sectors[i].verts, d); rel(&R->sectors[i].tris, d); rel(&R->sectors[i].lines, d);
    }
    *bufOut = b;
    return R;
}

/* the game's scale: every vertex the triMap reaches, once */
static void scale_y(TrRunway *r, float s)
{
    size_t cap = 1 << 20; uintptr_t *seen = calloc(cap, sizeof *seen);
    TrCellMap *m = r->triMap;
    int cells = (m->nx - 1) * (m->nz - 1);
    for (int c = 0; c < cells; c++) {
        const uint16_t *p = m->cells[c]; if (!p) continue;
        for (; p[0]; p += p[0] + 2)
            for (int k = 0; k < p[0]; k++) {
                TrTri *t = &r->sectors[p[1]].tris[p[2 + k]];
                for (int q = 0; q < 3; q++) {
                    TrVertex *v = &r->sectors[p[1]].verts[t->v[q]];
                    uintptr_t key = (uintptr_t)v; size_t h = (key * 2654435761u) & (cap - 1);
                    while (seen[h] && seen[h] != key) h = (h + 1) & (cap - 1);
                    if (!seen[h]) { seen[h] = key; v->y *= s; }
                }
            }
    }
    free(seen);
}

static void dump_tri(void *ctx, const TrTri *T, const TrVertex *V)
{
    FILE *g = (FILE *)ctx;
    fprintf(g, "%d", T->attr);
    for (int q = 0; q < 3; q++) { const TrVertex *v = &V[T->v[q]]; fprintf(g, " %f %f %f", v->x, v->y, v->z); }
    fprintf(g, "\n");
}


/* the finished surface: the new kerb where there is one, else the (modified) course - top layer near hint */
static int fin_h(const KerbProfile *kp, const TrRunway *r, float x, float z, float hint, float *h, int *in)
{
    float g;
    if (!tr_any_height(r, x, z, hint, &g)) return 0;
    int a = tr_surface_at(r, x, z, hint);
    float hn, gx, gz, uu, ss;
    if (kp_height(kp, x, z, g, 0, 0, a >= 0 && TR_KERB(a), &hn, &gx, &gz, &uu, &ss)) { *h = hn; *in = 1; }
    else { *h = g; *in = 0; }
    return 1;
}
typedef struct { float x, z, d; int kind, st; } Bump;
static int bump_cmp(const void *a, const void *b) { float d = ((const Bump *)b)->d - ((const Bump *)a)->d; return d > 0 ? 1 : d < 0 ? -1 : 0; }
static void smooth_scan(const KerbProfile *kp, const TrRunway *r, const char *nm)
{
    int cap = 4096, n = 0; Bump *bp = (Bump *)malloc(cap * sizeof(Bump));
    for (int ci = 0; ci < kp->nCh; ci++) {
        const KpChain *ch = &kp->ch[ci];
        for (int i = 0; i + 1 < ch->n; i++) {
            const KpStation *p = &kp->st[ch->first + i], *q = &kp->st[ch->first + i + 1];
            float L = 7.5f * p->H > kp->W ? 7.5f * p->H : kp->W, ks = p->w - L < -kp->W ? p->w - L : -kp->W;
            float k0 = ks - 0.6f, k1 = p->w + p->ext + 0.6f;
            float prevA = 0, hintA = p->y; int haveA = 0, inA = 0;
            for (float k = k0; k <= k1; k += 0.1f) {
                float x = p->x - p->nx * k, z = p->z - p->nz * k, h; int in;
                if (!fin_h(kp, r, x, z, p->y + 0.7f, &h, &in)) { haveA = 0; continue; }
                if (getenv("BDBG") && ch->first + i == atoi(getenv("BDBG")))
                    fprintf(stderr, "bdbg st %d k %+.1f in %d h %.3f prev %.3f (inA %d) y0 %.2f H %.2f w %.2f ext %.2f plat %d\n", ch->first + i, k, in, h, prevA, inA, p->y, p->H, p->w, p->ext, p->plat);
                if (haveA && (in || inA) && fabsf(h - prevA) > 0.035f) {
                    if (n == cap) { cap *= 2; bp = (Bump *)realloc(bp, cap * sizeof(Bump)); }
                    bp[n++] = (Bump){ x, z, fabsf(h - prevA), 0, ch->first + i };
                }
                /* along: to the next station, same k */
                float x2 = q->x - q->nx * k, z2 = q->z - q->nz * k, h2; int in2;
                if (fin_h(kp, r, x2, z2, q->y + 0.7f, &h2, &in2) && (in || in2)) {
                    float dl = hypotf(x2 - x, z2 - z);
                    if (dl > 0.05f && dl < 1.5f && fabsf(h2 - h) > 0.03f + 0.25f * dl) {
                        if (n == cap) { cap *= 2; bp = (Bump *)realloc(bp, cap * sizeof(Bump)); }
                        bp[n++] = (Bump){ x, z, fabsf(h2 - h) - 0.25f * dl, 1, ch->first + i };
                    }
                }
                prevA = h; inA = in; haveA = 1; hintA = h;
            }
        }
    }
    qsort(bp, n, sizeof(Bump), bump_cmp);
    /* clusters of 4 m */
    int nc = 0; Bump cl[64]; int cn[64];
    for (int i = 0; i < n; i++) {
        int j; for (j = 0; j < nc; j++) if (hypotf(bp[i].x - cl[j].x, bp[i].z - cl[j].z) < 4.0f) break;
        if (j < nc) { cn[j]++; continue; }
        if (nc < 64) { cl[nc] = bp[i]; cn[nc] = 1; nc++; }
    }
    printf("  %-10s smoothness: %d steps over the limit in %d+ spots\n", nm, n, nc);
    FILE *f = fopen("/tmp/bumps.txt", "w");
    for (int j = 0; j < nc; j++) { if (j < 25) printf("    %s step %.3f m at (%.1f %.1f) x%d\n", cl[j].kind ? "along " : "across", cl[j].d, cl[j].x, cl[j].z, cn[j]);
        if (j < 12 && getenv("CUTS")) {
            const KpStation *p = &kp->st[cl[j].st];
            printf("      st %d y %.2f w %.2f H %.2f ext %.2f plat %d rd %.2f yo %.2f |", cl[j].st, p->y, p->w, p->H, p->ext, p->plat, p->rd, p->yo);
            for (float k = -1.6f; k <= p->w + p->ext + 1.0f; k += 0.2f) { float h; int in;
                if (fin_h(kp, r, p->x - p->nx * k, p->z - p->nz * k, p->y + 0.7f, &h, &in)) printf(" %+.1f%s%+.2f", k, in ? "*" : ":", h - p->y); else printf(" %+.1f ----", k); }
            printf("\n"); }
        fprintf(f, "%f %f %f %d %d\n", cl[j].x, cl[j].z, cl[j].d, cl[j].kind, cn[j]); }
    fclose(f); free(bp);
}


/* the physics the wheels get: kp_height over the course (after the clamp) - lift above the ground
 * the wheel stands on, and the slope of the contact plane */
typedef struct { float x, z, lift, slope; int st; } PSpot;
static int ps_cmp(const void *a, const void *b) { const PSpot *p = a, *q = b; float d = (q->lift + q->slope * 0.2f) - (p->lift + p->slope * 0.2f); return d > 0 ? 1 : d < 0 ? -1 : 0; }
static void phys_scan(const KerbProfile *kp, const TrRunway *r, const char *nm)
{
    int cap = 4096, n = 0; PSpot *ps = (PSpot *)malloc(cap * sizeof(PSpot));
    double maxLift = 0, maxSlope = 0; long samples = 0; int nStep = 0; float maxStep = 0, msx = 0, msz = 0;
    for (int ci = 0; ci < kp->nCh; ci++) {
        const KpChain *ch = &kp->ch[ci];
        for (int i = 0; i + 1 < ch->n; i++) {
            const KpStation *p = &kp->st[ch->first + i], *q = &kp->st[ch->first + i + 1];
            float L = 7.5f * p->H > kp->W ? 7.5f * p->H : kp->W, ks = p->w - L < -kp->W ? p->w - L : -kp->W;
            for (float t = 0; t < 1.0f; t += 0.34f) { float prevH = -1e9f;
            for (float k = ks - 0.3f; k <= p->w + p->ext + 0.5f; k += 0.1f) {
                float bx = p->x + (q->x - p->x) * t, bz = p->z + (q->z - p->z) * t;
                float x = bx - p->nx * k, z = bz - p->nz * k, g, h, gx, gz, uu, ss;
                if (!tr_any_height(r, x, z, p->y + 0.5f, &g)) continue;
                int a = tr_surface_at(r, x, z, p->y + 0.5f);
                samples++;
                int ov = kp_height(kp, x, z, g, 0, 0, a >= 0 && TR_KERB(a), &h, &gx, &gz, &uu, &ss);
                if (!ov) h = g;
                { float st = prevH > -1e8f ? h - prevH : 0; prevH = h;
                  if (getenv("SDBG") && st > 0.06f && ov) fprintf(stderr, "sdbg %.1f %.1f st %.3f stn %d k %.1f t %.2f\n", x, z, st, ch->first + i, k, t);
                  if (st > 0.06f && ov) { nStep++; if (st > maxStep) { maxStep = st; msx = x; msz = z; } } }
                if (h == g) continue;
                float lift = h - g, slope = hypotf(gx, gz);
                if (getenv("PDBG") && ch->first + i == atoi(getenv("PDBG"))) fprintf(stderr, "pdbg t %.2f k %+.1f g %.3f h %.3f slope %.2f kerb %d ss %.2f\n", t, k, g - p->y, h - p->y, slope, a >= 0 && TR_KERB(a), ss);
                if (getenv("LDBG") && lift > 0.9f) { float h2,u2,s2; extern int kp_eval_dbg(const KerbProfile*,float,float,float,int,float*); int ok=kp_eval_dbg(kp,x,z,g,a >= 0 && TR_KERB(a),&h2); fprintf(stderr,"ldbg %.2f %.2f g %.3f h %.3f raw %d %.3f st %d k %.1f\n",x,z,g,h,ok,h2,ch->first+i,k); (void)u2;(void)s2; }
                if (lift > maxLift) maxLift = lift;
                if (slope > maxSlope) maxSlope = slope;
                if (lift > 0.45f || slope > 0.7f) {
                    if (n == cap) { cap *= 2; ps = (PSpot *)realloc(ps, cap * sizeof(PSpot)); }
                    ps[n++] = (PSpot){ x, z, lift, slope, ch->first + i };
                }
            } }
        }
    }
    qsort(ps, n, sizeof(PSpot), ps_cmp);
    int nc = 0; PSpot cl[80]; int cn[80];
    for (int i = 0; i < n; i++) { int j; for (j = 0; j < nc; j++) if (hypotf(ps[i].x - cl[j].x, ps[i].z - cl[j].z) < 4.0f) break;
        if (j < nc) { cn[j]++; continue; } if (nc < 80) { cl[nc] = ps[i]; cn[nc] = 1; nc++; } }
    printf("  %-10s physics: %ld samples, max lift %.2f m, max slope %.2f; %d samples over (lift > 0.45 m or slope > 0.7) in %d spots\n", nm, samples, maxLift, maxSlope, n, nc);
    printf("  %-10s physics: %d up-steps over 6 cm in 10 cm, highest %.3f m at (%.1f %.1f)\n", nm, nStep, maxStep, msx, msz);
    FILE *f = fopen("/tmp/pspots.txt", "w");
    for (int j = 0; j < nc; j++) { if (j < 20) { const KpStation *p = &kp->st[cl[j].st];
        printf("    lift %.2f slope %.2f at (%.1f %.1f) x%d  st %d y %.2f H %.2f w %.2f ext %.2f plat %d\n", cl[j].lift, cl[j].slope, cl[j].x, cl[j].z, cn[j], cl[j].st, p->y, p->H, p->w, p->ext, p->plat); }
        fprintf(f, "%f %f %f %f %d\n", cl[j].x, cl[j].z, cl[j].lift, cl[j].slope, cn[j]); }
    fclose(f); free(ps);
}

typedef struct { const KerbProfile *kp; const TrRunway *r; double area, areaAll; int n; FILE *f; } UC;
static void uc_fn(void *ctx, const TrTri *T, const TrVertex *V) {
    UC *u = (UC *)ctx; if (!TR_KERB(T->attr)) return;
    const TrVertex *a = &V[T->v[0]], *b = &V[T->v[1]], *c = &V[T->v[2]];
    float cx = (a->x + b->x + c->x) / 3, cz = (a->z + b->z + c->z) / 3, cy = (a->y + b->y + c->y) / 3;
    double ar = 0.5 * fabs((b->x - a->x) * (c->z - a->z) - (c->x - a->x) * (b->z - a->z));
    u->areaAll += ar;
    float h, gx, gz, uu, ss;
    if (kp_height(u->kp, cx, cz, cy, 0, 0, 1, &h, &gx, &gz, &uu, &ss) && h >= cy - 0.01f) return;
    float rdh; if (tr_road_height(u->r, cx, cz, cy, &rdh) && cy < rdh + 0.03f) return;
    u->area += ar; u->n++;
    if (u->f) fprintf(u->f, "%.1f %.1f %.2f %.2f\n", cx, cz, cy, ar);
}

int main(int argc, char **argv)
{
    if (argc < 5) { fprintf(stderr, "usage: cc scale ramp maxslope files...\n"); return 2; }
    float s = atof(argv[1]), ramp = atof(argv[2]), slope = atof(argv[3]);
    int bad = 0;
    printf("%-12s %6s %6s %5s %6s %5s %5s %6s %8s %s\n", "course", "tris", "verts", "edge", "segs", "lower", "skip", "top m", "steep", "profile (raised pts by distance from road edge)");
    for (int a = 4; a < argc; a++) {
        char *buf = NULL;
        TrRunway *r = load(argv[a], &buf);
        const char *nm = strrchr(argv[a], '/'); nm = nm ? nm + 1 : argv[a];
        if (!r || !tr_valid(r)) { printf("%-12s not readable\n", nm); bad++; free(buf); continue; }
        if (s != 1.0f) scale_y(r, s);
        {   /* the F1 profile, on the course as the game scales it (before any ramps: reload) */
            KpCfg kc = { 1.0f, 0.5f, 1.0f, 2.5f, 1.0f, 0.5f, 0.5f, 0.1f, 2.0f, 0.3f, 0.6f, s, 7.5f, strstr(nm, "seattle") ? KP_SEATTLE : 0 };
            KerbProfile kp;
            if (!kp_build(r, &kc, &kp)) { printf("  %-10s profile FAILED\n", nm); bad++; }
            else {
                static const unsigned pal[3] = { 0x80383A99u, 0x80BCBCBCu, 0x80C86A2Bu };
                KerbMesh km; int okm;
                const KerbTexCourse *kt = NULL;
                for (size_t q = 0; q < sizeof g_kerbTex / sizeof g_kerbTex[0]; q++) if (!strcmp(g_kerbTex[q].name, nm)) kt = &g_kerbTex[q];
                if (kt && getenv("SEED")) {
                    KpTexPlan tp; memset(&tp, 0, sizeof tp); tp.nTex = kt->n;
                    for (int q = 0; q < kt->n; q++) { tp.tex[q].axis = kt->t[q].axis; tp.tex[q].al = kt->t[q].al; tp.tex[q].ac = kt->t[q].ac; tp.tex[q].cls = kt->t[q].cls; }
                    kp_tex_plan(&tp, (unsigned)atoi(getenv("SEED")));
                    okm = kp_paint_build_tex(&kp, r, s, 0.1f, 0.02f, 1.0f, &tp, &km);
                    
                    if (getenv("KP") && strstr(nm, getenv("KP"))) { FILE *tf = fopen("/tmp/kp_tex.txt", "w");
                        for (int q = 0; q < kt->n; q++) fprintf(tf, "%d %d\n", kt->t[q].img, kt->t[q].id); fclose(tf); }
                } else okm = kp_paint_build(&kp, r, s, 1.0f, 0.1f, 0.02f, pal, 1.0f, &km);
                if (getenv("PROBE") && strstr(nm, getenv("PROBE"))) {
                    int every = kp.nSt / 14 + 1;
                    for (int i = 0; i < kp.nSt; i += every) { const KpStation *p = &kp.st[i]; if (p->ch < 0) continue;
                        printf("st %d (%.1f %.1f %.2f n %.2f %.2f) ch %d w %.2f H %.3f yo %.3f ext %.2f plat %d |", i, p->x, p->z, p->y, p->nx, p->nz, p->ch, p->w, p->H, p->yo, p->ext, p->plat);
                        for (float k = -2.0f; k <= 3.51f; k += 0.05f) {
                            float x = p->x - p->nx * k, z = p->z - p->nz * k, h;
                            int a = tr_surface_at(r, x, z, p->y + 1.0f);
                            if (a < 0 || !tr_any_height(r, x, z, p->y + 1.0f, &h)) printf(" ----");
                            else { float hn, gx, gz, uu, s2; int cv = kp_height(&kp, x, z, h, 0, 0, TR_KERB(a), &hn, &gx, &gz, &uu, &s2);
                                printf(" %c%+.2f%s", TR_KERB(a) ? 'K' : (a == 0 ? 'r' : 'a' + (a % 20)), h - p->y, "");
                                if (cv) printf("/%+.2f", hn - p->y); }
                        }
                        printf("\n");
                    }
                }
                int joins = 0; for (int i = 0; i < kp.nCh; i++) joins += kp.ch[i].joins;
                printf("  %-10s top edges %d (moved to the foot %d), crossing/ridge stations %d (%d spots), platform stations %d\n", nm, kp.nTopEdge, kp.nMoved, kp.nFlat, kp.nXs, kp.nPlat); printf("  %-10s profile: %d kerbs (%d joins), %.0f m, mean %.3f -> cap %.3f, H max %.3f, width max %.2f | paint %s %d cells %d verts %d strips\n",
                       nm, kp.nCh, kp.nJoins, kp.lenSum, kp.Havg, kp.Hcap, kp.Hmax, kp.maxW, okm ? "ok" : "FAILED", km.nPoly, km.nV, km.nCh);
                if (getenv("KP") && strstr(nm, getenv("KP"))) {
                    FILE *f = fopen("/tmp/kp.obj", "w");
                    for (int i = 0; i < km.nV; i++) { unsigned c = km.rgba[i];
                        fprintf(f, "v %f %f %f %.3f %.3f %.3f %f %f\n", km.xyz[i*3], km.xyz[i*3+1] * s, km.xyz[i*3+2], (c & 255) / 255.0, ((c >> 8) & 255) / 255.0, ((c >> 16) & 255) / 255.0,
                                km.uv ? km.uv[i*2] : 0.0f, km.uv ? km.uv[i*2+1] : 0.0f); }
                    for (int c = 0; c < km.nCh; c++) for (int i = km.ch[c].first; i + 2 < km.ch[c].first + km.ch[c].n; i++)
                        fprintf(f, "f %d %d %d %d\n", i + 1, i + 2, i + 3, km.uv ? km.ch[c].tex : -1);
                    fclose(f);
                    {   /* the course around it (after the clamp: run below), stations for cameras */
                        FILE *st = fopen("/tmp/kp_st.txt", "w");
                        for (int i = 0; i < kp.nSt; i++) if (kp.st[i].ch >= 0)
                            fprintf(st, "%f %f %f %f %f %d %d\n", kp.st[i].x, kp.st[i].y, kp.st[i].z, kp.st[i].nx, kp.st[i].nz, kp.st[i].ch, kp.st[i].plat);
                        fclose(st);
                    }
                    /* a profile cut across the first long kerb, every 5 cm */
                    FILE *g = fopen("/tmp/kp_cut.txt", "w");
                    for (int ci = 0; ci < kp.nCh; ci++) if (kp.ch[ci].n > 40 && kp.ch[ci].H > 0.05f) {
                        const KpStation *st = &kp.st[kp.ch[ci].first + kp.ch[ci].n / 2];
                        for (float sx = 1.6f; sx >= -st->w - 0.4f; sx -= 0.05f) {
                            float x = st->x + st->nx * sx, z = st->z + st->nz * sx, h0, h, gx, gz, u, ss;
                            int at = tr_surface_at(r, x, z, st->y + 0.05f);
                            if (!tr_road_height(r, x, z, st->y, &h0)) h0 = st->y;
                            int on = at >= 0 && TR_KERB(at);
                            { float hk; int at2 = tr_surface_at(r, x, z, st->y + kp.ch[ci].H + 0.2f);
                              if (at2 >= 0 && TR_KERB(at2) && tr_any_height(r, x, z, st->y + kp.ch[ci].H + 0.2f, &hk)) { on = 1; h0 = hk; } }
                            if (on) { float hk; if (tr_any_height(r, x, z, st->y + kp.ch[ci].H, &hk)) h0 = hk; }
                            int cov = kp_height(&kp, x, z, h0, 0, 0, on, &h, &gx, &gz, &u, &ss);
                            fprintf(g, "%.2f %.3f %.3f %d\n", sx, h0 - st->y, cov ? h - st->y : h0 - st->y, on);
                        }
                        fprintf(g, "# chain %d H %.3f w %.2f local H %.3f f %.2f n %d\n", ci, kp.ch[ci].H, st->w, st->H, st->f, kp.ch[ci].n); for (int q = 0; q < kp.ch[ci].n; q += 10) fprintf(g, "#  st %d u %.1f H %.3f w %.2f\n", q, kp.st[kp.ch[ci].first+q].u, kp.st[kp.ch[ci].first+q].H, kp.st[kp.ch[ci].first+q].w);
                        break;
                    }
                    fclose(g);
                }
                {   /* the drawn kerb under it */
                    if (getenv("PRE")) { UC u0 = { &kp, r, 0, 0, 0, fopen("/tmp/uncovered_pre.txt", "w") }; tr_each_tri(r, uc_fn, &u0); fclose(u0.f);
                        printf("  %-10s BEFORE removal: old kerb not under a new kerb: %d triangles, %.0f of %.0f m2\n", nm, u0.n, u0.area, u0.areaAll); }
                    KerbOut kc2; int nc = kp_clamp(&kp, r, &kc2);
                    unsigned moff; memcpy(&moff, buf + 4, 4);
                    char *mm = buf + moff; unsigned base; memcpy(&base, mm + 4, 4);
                    int nPk = 0, nMiss = 0;
                    int mv = kerb_visual(mm, (long)((intptr_t)mm - (intptr_t)base), &kc2, s, &nPk, &nMiss);
                    if (getenv("KP") && strstr(nm, getenv("KP"))) {
                        FILE *g = fopen("/tmp/road.txt", "w");
                        tr_each_tri(r, dump_tri, g);
                        fclose(g);
                    }
                    {   /* old kerb left standing: kerb triangles above the road by > 3 cm with no new kerb over them */
                                                UC uc = { &kp, r, 0, 0, 0, getenv("KP") && strstr(nm, getenv("KP")) ? fopen("/tmp/uncovered.txt", "w") : NULL };
                        tr_each_tri(r, uc_fn, &uc);
                        if (uc.f) fclose(uc.f);
                        printf("  %-10s old kerb still standing: %d triangles, %.0f of %.0f m2\n", nm, uc.n, uc.area, uc.areaAll);
                    }
                    if (getenv("SMOOTH") && strstr(nm, getenv("SMOOTH"))) smooth_scan(&kp, r, nm);
                    if (getenv("PHYS") && strstr(nm, getenv("PHYS"))) phys_scan(&kp, r, nm);
                    printf("  %-10s clamp: %d kerb vertices lowered, drawn %d positions in %d packets, %d not found\n", nm, nc, mv, nPk, nMiss);
                    kerb_out_free(&kc2);
                }
                kerb_mesh_free(&km);
                kp_free(&kp);
            }
        }
        KerbStats st; KerbOut ko;
        if (!kerb_smooth_ex(r, ramp, slope, 1.0f, &st, &ko)) { printf("%-12s kerb pass failed\n", nm); bad++; free(buf); continue; }
        {   /* the drawn course (model04 at file+0x04): reshape and paint */
            unsigned moff; memcpy(&moff, buf + 4, 4);
            char *m = buf + moff; unsigned base; memcpy(&base, m + 4, 4);
            int nPk = 0, nMiss = 0;
            int mv = kerb_visual(m, (long)((intptr_t)m - (intptr_t)base), &ko, s, &nPk, &nMiss);
            KerbMesh km;
            int okm = kerb_paint_build(&ko, s, 0.2f, 0.6f, 0.015f, &km);
            int maxn = 0; for (int c = 0; c < km.nCh; c++) if (km.ch[c].n > maxn) maxn = km.ch[c].n;
            printf("  %-10s drawn: %d lowered, %d positions moved in %d packets, %d not found | paint %s: %d tris -> %d polys, %d verts, %d chunks (max %d)\n",
                   nm, ko.nMv, mv, nPk, nMiss, okm ? "ok" : "FAILED", ko.nTri, km.nPoly, km.nV, km.nCh, maxn);
            if (getenv("OBJ") && strstr(nm, getenv("OBJ"))) {   /* the paint as an .obj for a look */
                FILE *f = fopen("/tmp/paint.obj", "w");
                for (int i = 0; i < km.nV; i++) { unsigned c = km.rgba[i];
                    fprintf(f, "v %f %f %f %.3f %.3f %.3f\n", km.xyz[i*3], km.xyz[i*3+1], km.xyz[i*3+2], (c & 255) / 255.0, ((c >> 8) & 255) / 255.0, ((c >> 16) & 255) / 255.0); }
                for (int c = 0; c < km.nCh; c++) for (int i = km.ch[c].first; i + 2 < km.ch[c].first + km.ch[c].n; i++)
                    fprintf(f, "f %d %d %d\n", i + 1, i + 2, i + 3);
                fclose(f);
            }
            kerb_mesh_free(&km);
        }
        kerb_out_free(&ko);
        printf("%-12s %6d %6d %5d %6d %5d %2d/%-3d %6.2f %3.0f->%2.0f%% %d/%d/%d/%d/%d\n", nm, st.nKerbTris, st.nKerbVerts, st.nShared, st.nSegs,
               st.nAdjust, st.nFar, st.nTall, st.maxLip, st.slopeBefore * 100, st.slopeAfter * 100,
               st.bandN[0], st.bandN[1], st.bandN[2], st.bandN[3], st.bandN[4]);
        free(buf);
    }
    return bad != 0;
}
