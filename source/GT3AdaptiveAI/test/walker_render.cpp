// The walker preview: the course model (CourseData+0x04, walked part by part as the game draws it,
// textures by the 0x2B/0x2C opcodes and each VIF part's texture id), the kerbs as the mod leaves them
// (kp_clamp -> kerb_visual on the model) and the new kerb surface (kp_paint_build_tex), rendered in
// software from views along the kerbs. RAW=1: the course as shipped (no kerb changes).
//   walker_render <course file> <scaleY> <seed> <out prefix> [nViews]
#define _Static_assert static_assert
#include "engine/pgl/native/vif_model.h"
#include "engine/pgl/native/gs_tex1.h"
extern "C" {
#include "track.h"
#include "kerbtex_table.h"
}
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <vector>
#include <map>
#include <string>
#include <algorithm>

static char *B; static long N;
static uint32_t rd32(long o) { uint32_t v; memcpy(&v, B + o, 4); return v; }
static void rel(void *pp, intptr_t d) { void **p = (void **)pp; if (*p) *p = (char *)*p + d; }
static TrRunway *load_runway()
{
    uint32_t off = rd32(0x70); char *r = B + off; uint32_t self = *(uint32_t *)(r + 4);
    intptr_t d = (intptr_t)r - (intptr_t)self; *(uint32_t *)(r + 4) = (uint32_t)(uintptr_t)r;
    TrRunway *R = (TrRunway *)r; rel(&R->sectors, d); rel(&R->triMap, d); rel(&R->pointMap, d);
    TrCellMap *maps[2] = { R->triMap, R->pointMap };
    for (int m = 0; m < 2; m++) { TrCellMap *cm = maps[m]; if (!cm) continue; rel(&cm->cells, d);
        int cells = (cm->nx - 1) * (cm->nz - 1); for (int c = 0; c < cells; c++) rel(&cm->cells[c], d); }
    for (uint32_t i = 0; i < R->sectorCount; i++) { rel(&R->sectors[i].verts, d); rel(&R->sectors[i].tris, d); rel(&R->sectors[i].lines, d); }
    return R;
}
static void scale_y(TrRunway *r, float s)
{
    std::map<uintptr_t, int> seen;
    TrCellMap *m = r->triMap; int cells = (m->nx - 1) * (m->nz - 1);
    for (int c = 0; c < cells; c++) { const uint16_t *p = m->cells[c]; if (!p) continue;
        for (; p[0]; p += p[0] + 2) for (int k = 0; k < p[0]; k++) { TrTri *t = &r->sectors[p[1]].tris[p[2 + k]];
            for (int q = 0; q < 3; q++) { TrVertex *v = &r->sectors[p[1]].verts[t->v[q]]; if (seen.emplace((uintptr_t)v, 1).second) v->y *= s; } } }
}

/* ---- textures ---- */
struct Tex { int w = 0, h = 0; int tcc = 1, tfx = 0; std::vector<uint32_t> px; };
static std::vector<char> ORIG;                 /* the file as loaded (texture data, unrelocated) */
static intptr_t MD; static char *M;
static std::map<std::pair<int, int>, Tex> texCache;
static const Tex *get_tex(int img, int id)
{
    auto key = std::make_pair(img, id);
    auto it = texCache.find(key);
    if (it != texCache.end()) return it->second.w ? &it->second : nullptr;
    Tex &t = texCache[key];
    uint16_t nImg = *(uint16_t *)(M + 0x16);
    if (img < 0 || img >= nImg || id < 1) return nullptr;
    uint32_t *tx = (uint32_t *)((intptr_t)*(uint32_t *)(M + 0x2C) + MD);
    if (!tx[img]) return nullptr;
    size_t off = (size_t)((intptr_t)tx[img] + MD - (intptr_t)B);
    gstex::Tex1Set set; std::string err;
    if (!gstex::tex1_parse((const uint8_t *)ORIG.data(), ORIG.size(), off, set, &err)) return nullptr;
    if ((size_t)id > set.tex.size()) return nullptr;
    gstex::TexSpace sp; gstex::tex1_layout(set, sp);
    gstex::DecodedTexture dt; gstex::Texa ta;
    if (!gstex::tex1_decode(set, sp, id - 1, 0, ta, dt, true)) return nullptr;
    t.w = dt.rect.w; t.h = dt.rect.h; t.px = dt.rgba;
    {   /* TEX0 of the register block: TCC (bit 34) - the texture's alpha used; TFX (35-36) */
        char *im = (char *)((intptr_t)tx[img] + MD);
        char *regs = (char *)((intptr_t)*(uint32_t *)(im + 0x18) + ((intptr_t)im - (intptr_t)*(uint32_t *)(im + 4)));
        uint64_t tex0; memcpy(&tex0, regs + (id - 1) * 0x28, 8);
        t.tcc = (int)((tex0 >> 34) & 1); t.tfx = (int)((tex0 >> 35) & 3);
    }
    return t.w ? &t : nullptr;
}

/* ---- geometry ---- */
struct V { float x, y, z, s, t; float r, g, b, a; };
struct Tri { V v[3]; const Tex *tex; int overlay; uint8_t abcd, fix, zwrite, atest; };
static std::vector<Tri> tris;
static int curImg = -1, curTexImg = -1, curTid = 0; static float SY = 1.0f;
static uint8_t gABCD = 0x44, gFix = 0x80, gZW = 1, gAT = 1;
static uint16_t nParts, nPk; static uint32_t *parts, *pk;
static int rdu16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static int rds16(const uint8_t *p) { return (int16_t)(p[0] | (p[1] << 8)); }
static std::vector<char> pkDone;
static void packet(int n)
{
    if (n < 0 || n >= nPk || !pk[n]) return;
    char *vm = (char *)((intptr_t)pk[n] + MD); uint32_t vself = *(uint32_t *)vm;
    struct C { intptr_t d; } c{ (intptr_t)vm - (intptr_t)vself };
    gt3vif::Mesh mesh; gt3vif::DecodeOptions o;
    if (!gt3vif::decodeModel(vm, [](uint32_t w, void *u) -> const void * { return (const void *)((intptr_t)w + ((C *)u)->d); }, &c, o, mesh)) return;
    unsigned char sf = (unsigned char)vm[9];          /* VifModel.scaleFlags: colour / alpha scale 255 (else 128) */
    float cS = (sf & 1) ? 255.0f : 128.0f, aS = (sf & 2) ? 255.0f : 128.0f;
    for (auto &b : mesh.batches) {
        int tid = b.tex & 0x1FF;
        if (tid) { curTid = tid; curTexImg = curImg; }               /* 0: the texture stays (texmat_select) */
        const Tex *tx = curTid ? get_tex(curTexImg, curTid) : nullptr;
        if (getenv("TEXDBG") && !tx) { static std::map<std::pair<int,int>,int> miss; if (miss[{curTexImg, curTid}]++ == 0) fprintf(stderr, "no texture: img %d id %d (packet %d mode %02x)\n", curTexImg, curTid, n, mesh.mode); }
        for (uint32_t t = 0; t + 2 < b.indexCount; t += 3) {
            Tri T; T.tex = tx; T.overlay = 0; T.abcd = gABCD; T.fix = gFix; T.zwrite = gZW; T.atest = gAT; bool ok = true;
            for (int q = 0; q < 3; q++) {
                uint32_t i = mesh.indices[b.firstIndex + t + q]; if (i >= mesh.vertices.size()) { ok = false; break; }
                const gt3vif::Vertex &v = mesh.vertices[i];
                bool lit = !(mesh.attribs & gt3vif::ATTR_COLOR);
                if (lit) {          /* lit by the game (normals): a plain sun from above */
                    float sh = 0.55f + 0.45f * fmaxf(0.0f, v.nrm[1] * 0.8f + 0.3f);
                    T.v[q] = { v.pos[0], v.pos[1] * SY, v.pos[2], v.st[0], v.st[1], sh, sh, sh, 1.0f };
                } else
                T.v[q] = { v.pos[0], v.pos[1] * SY, v.pos[2], v.st[0], v.st[1], v.rgba[0] / cS, v.rgba[1] / cS, v.rgba[2] / cS, v.rgba[3] / aS };
            }
            if (ok) tris.push_back(T);
        }
    }
}
static int oplen(uint8_t op) { switch (op) { case 0x0E: case 0x19: case 0x1F: case 0x29: case 0x2A: case 0x2F: return 1;
    case 0x1C: case 0x20: return 2; case 0x21: case 0x24: case 0x27: case 0x32: case 0x34: case 0x36: case 0x14: case 0x15: case 0x16: return 4;
    case 0x31: case 0x11: case 0x12: return 12; case 0x28: case 0x33: case 0x37: case 0x13: return 16; case 0x0F: case 0x10: return 64; default: return 0; } }
static void run(int part, int depth)
{
    if (depth > 8 || part < 0 || part >= nParts || !parts[part]) return;
    const uint8_t *p = (const uint8_t *)((intptr_t)parts[part] + MD);
    for (int s = 0; s < 20000; s++) { uint8_t op = *p++; if (!op) return;
        switch (op) {
        case 0x02: run(p[0], depth + 1); p += 1; break; case 0x03: run(rdu16(p), depth + 1); p += 2; break;
        case 0x04: packet(p[0]); p += 1; break; case 0x05: packet(rdu16(p)); p += 2; break;
        case 0x35: packet(rdu16(p)); p += 4; break;
        case 0x2B: curImg = p[0]; curTid = 0; p += 1; break; case 0x2C: curImg = rdu16(p); curTid = 0; p += 2; break;
        case 0x06: { p += 2; int n = p[0]; p += 1; if (n) p += rds16(p); break; }
        case 0x07: { p += 0x10; int n = p[0]; p += 1; if (n) p += rds16(p); break; }   /* LOD: the first (nearest) */
        case 0x08: p += (int8_t)p[0]; break; case 0x09: p += rds16(p); break;
        case 0x0A: p += 1 + p[0] * 12 + 2; break;
        case 0x20: gABCD = p[0]; gFix = p[1]; p += 2; break;
        case 0x25: gZW = 0; break; case 0x26: gZW = 1; break;
        case 0x1A: gAT = 1; break; case 0x1B: gAT = 0; break;
        default: p += oplen(op); }
    }
}

/* ---- software rasterizer ---- */
static const int W = 960, H = 540;
static std::vector<float> zb, ab; static std::vector<uint8_t> img, fight, own; static bool gGame = false;
/* the game's depth: D3D-style z in [0,1] with near 0.1, far 750, 24 bits; ties go to the later draw */
static inline float gdepth(float z) { const float n = 0.1f, f = 750.0f; float d = (f / (f - n)) * (1.0f - n / z); return floorf(d * 16777215.0f); }
struct Cam { float e[3], f[3], r[3], u[3], foc; };
struct CV { float x, y, z, s, t, r, g, b, a; };   /* camera space */
static void raster(const Cam &cm, const CV *pv, int n, const Tri &T, float bias)
{
    for (int k = 1; k + 1 < n; k++) {
        const CV *a = &pv[0], *b = &pv[k], *c = &pv[k + 1];
        float sx[3], sy[3], iz[3]; const CV *vv[3] = { a, b, c };
        for (int q = 0; q < 3; q++) { iz[q] = 1.0f / vv[q]->z; sx[q] = W * 0.5f + cm.foc * vv[q]->x * iz[q]; sy[q] = H * 0.5f - cm.foc * vv[q]->y * iz[q]; }
        float d0 = (sy[1] - sy[2]) * (sx[0] - sx[2]) + (sx[2] - sx[1]) * (sy[0] - sy[2]);
        if (fabsf(d0) < 1e-6f) continue;
        int x0 = std::max(0, (int)floorf(std::min({ sx[0], sx[1], sx[2] }))), x1 = std::min(W - 1, (int)ceilf(std::max({ sx[0], sx[1], sx[2] })));
        int y0 = std::max(0, (int)floorf(std::min({ sy[0], sy[1], sy[2] }))), y1 = std::min(H - 1, (int)ceilf(std::max({ sy[0], sy[1], sy[2] })));
        if (x0 > x1 || y0 > y1) continue;
        for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            float w0 = ((sy[1] - sy[2]) * (px - sx[2]) + (sx[2] - sx[1]) * (py - sy[2])) / d0;
            float w1 = ((sy[2] - sy[0]) * (px - sx[2]) + (sx[0] - sx[2]) * (py - sy[2])) / d0;
            float w2 = 1 - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            float izp = w0 * iz[0] + w1 * iz[1] + w2 * iz[2], z = 1.0f / izp - bias;
            float &zz = zb[y * W + x];
            float zt = gGame ? gdepth(1.0f / izp) : z;
            if (gGame ? !(zt <= zz) : !(z <= zz + 1e-4f * z)) {
                /* the new kerb hidden by something less than 0.3 m in front of it: the old surface
                 * poking through (or flickering with it in the game) */
                if (T.overlay && !fight.empty() && !own[y * W + x]) { float zo = gGame ? zz : zz; (void)zo;
                    float dz = gGame ? 0 : z - zz; if (gGame) { float zf = 1.0f / izp; float d = (zz / 16777215.0f); float n = 0.1f, f = 750.0f; float zv = n / (1.0f - d * (f - n) / f); dz = zf - zv; }
                    if (dz < 0.3f) fight[y * W + x] = 1; }
                continue;
            }
            float k0 = w0 * iz[0] / izp, k1 = w1 * iz[1] / izp, k2 = w2 * iz[2] / izp;
            float cr = k0 * a->r + k1 * b->r + k2 * c->r, cg = k0 * a->g + k1 * b->g + k2 * c->g, cb = k0 * a->b + k1 * b->b + k2 * c->b;
            const Tex *tx = T.tex;
            float R = 200, G = 200, Bc = 200, At = 1.0f;
            float ca = k0 * a->a + k1 * b->a + k2 * c->a;
            if (tx) {
                float s = k0 * a->s + k1 * b->s + k2 * c->s, t = k0 * a->t + k1 * b->t + k2 * c->t;
                int ix = (int)floorf(s * tx->w), iy = (int)floorf(t * tx->h);
                ix %= tx->w; if (ix < 0) ix += tx->w; iy %= tx->h; if (iy < 0) iy += tx->h;
                uint32_t p = tx->px[iy * tx->w + ix];
                At = ((p >> 24) & 255) / 128.0f;
                if (T.atest && At < 0.25f) continue;              /* alpha test (fences, leaves) */
                R = p & 255; G = (p >> 8) & 255; Bc = (p >> 16) & 255;
            }
            float As = (tx && tx->tcc) ? At * ca : ca;
            if (tx && tx->tfx == 1) { cr = cg = cb = 1.0f; }         /* decal */
            if (!fight.empty() && T.zwrite) { if (T.overlay) fight[y * W + x] = 0; own[y * W + x] = T.overlay; }
            if (T.zwrite) zz = gGame ? zt : z;
            uint8_t *o = &img[(y * W + x) * 3];
            float cs[3] = { R * cr, G * cg, Bc * cb };
            /* GS blend: (A - B) * C + D; A, B, D: 0 Cs, 1 Cd, 2 0; C: 0 As, 1 Ad (1), 2 FIX */
            int A = T.abcd & 3, Bs = (T.abcd >> 2) & 3, Cc = (T.abcd >> 4) & 3, D = (T.abcd >> 6) & 3;
            float Cf = Cc == 0 ? As : Cc == 1 ? ab[y * W + x] : T.fix / 128.0f;
            ab[y * W + x] = As;
            for (int ch = 0; ch < 3; ch++) {
                float cd = o[ch], va = A == 0 ? cs[ch] : A == 1 ? cd : 0, vb = Bs == 0 ? cs[ch] : Bs == 1 ? cd : 0, vd = D == 0 ? cs[ch] : D == 1 ? cd : 0;
                float v = (va - vb) * Cf + vd;
                o[ch] = (uint8_t)std::max(0.0f, std::min(255.0f, v));
            }
        }
    }
}
static void draw(const Cam &cm, const Tri &T, float bias)
{
    CV cv[3]; int behind = 0;
    for (int q = 0; q < 3; q++) {
        float d[3] = { T.v[q].x - cm.e[0], T.v[q].y - cm.e[1], T.v[q].z - cm.e[2] };
        cv[q].x = d[0] * cm.r[0] + d[1] * cm.r[1] + d[2] * cm.r[2];
        cv[q].y = d[0] * cm.u[0] + d[1] * cm.u[1] + d[2] * cm.u[2];
        cv[q].z = d[0] * cm.f[0] + d[1] * cm.f[1] + d[2] * cm.f[2];
        cv[q].s = T.v[q].s; cv[q].t = T.v[q].t; cv[q].r = T.v[q].r; cv[q].g = T.v[q].g; cv[q].b = T.v[q].b; cv[q].a = T.v[q].a;
        if (cv[q].z < 0.15f) behind++;
    }
    if (behind == 3) return;
    for (int q = 0; q < 3; q++) if (cv[q].z > 400) return;
    /* clip against the near plane */
    CV out[4]; int n = 0; const float nz = 0.15f;
    for (int q = 0; q < 3; q++) {
        const CV &A = cv[q], &Bv = cv[(q + 1) % 3];
        bool ia = A.z >= nz, ib = Bv.z >= nz;
        if (ia) out[n++] = A;
        if (ia != ib) { float t = (nz - A.z) / (Bv.z - A.z); CV m;
            m.x = A.x + (Bv.x - A.x) * t; m.y = A.y + (Bv.y - A.y) * t; m.z = nz; m.s = A.s + (Bv.s - A.s) * t; m.t = A.t + (Bv.t - A.t) * t;
            m.r = A.r + (Bv.r - A.r) * t; m.g = A.g + (Bv.g - A.g) * t; m.b = A.b + (Bv.b - A.b) * t; m.a = A.a + (Bv.a - A.a) * t; out[n++] = m; }
    }
    if (n >= 3) raster(cm, out, n, T, bias);
}
static Cam look(const float e[3], const float tg[3], float fovDeg)
{
    Cam c; memcpy(c.e, e, sizeof c.e);
    float f[3] = { tg[0] - e[0], tg[1] - e[1], tg[2] - e[2] }, l = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    for (int i = 0; i < 3; i++) c.f[i] = f[i] / l;
    float up[3] = { 0, 1, 0 };
    /* right = f x up; the course's x / z handedness: checked by the first render (flip if mirrored) */
    c.r[0] = c.f[1] * up[2] - c.f[2] * up[1]; c.r[1] = c.f[2] * up[0] - c.f[0] * up[2]; c.r[2] = c.f[0] * up[1] - c.f[1] * up[0];
    l = sqrtf(c.r[0] * c.r[0] + c.r[1] * c.r[1] + c.r[2] * c.r[2]); for (int i = 0; i < 3; i++) c.r[i] /= l;
    if (getenv("FLIPX")) for (int i = 0; i < 3; i++) c.r[i] = -c.r[i];
    c.u[0] = c.r[1] * c.f[2] - c.r[2] * c.f[1]; c.u[1] = c.r[2] * c.f[0] - c.r[0] * c.f[2]; c.u[2] = c.r[0] * c.f[1] - c.r[1] * c.f[0];
    if (c.u[1] < 0) for (int i = 0; i < 3; i++) c.u[i] = -c.u[i];
    c.foc = (W * 0.5f) / tanf(fovDeg * 0.5f * 3.14159265f / 180.0f);
    return c;
}

int main(int argc, char **argv)
{
    if (argc < 5) { fprintf(stderr, "usage: walker_render course scaleY seed outprefix [views]\n"); return 2; }
    FILE *f = fopen(argv[1], "rb"); fseek(f, 0, 2); N = ftell(f); fseek(f, 0, 0);
    B = (char *)malloc(N + 64); if (fread(B, 1, N, f) != (size_t)N) return 1; fclose(f);
    ORIG.assign(B, B + N);
    SY = (float)atof(argv[2]); unsigned seed = (unsigned)atoi(argv[3]); int nViews = argc > 5 ? atoi(argv[5]) : 8;
    const char *nm = strrchr(argv[1], '/'); nm = nm ? nm + 1 : argv[1];
    bool raw = getenv("RAW") != nullptr;
    M = B + rd32(4); MD = (intptr_t)M - (intptr_t)*(uint32_t *)(M + 4);
    nParts = *(uint16_t *)(M + 0x10); nPk = *(uint16_t *)(M + 0x12);
    parts = (uint32_t *)((intptr_t)*(uint32_t *)(M + 0x20) + MD); pk = (uint32_t *)((intptr_t)*(uint32_t *)(M + 0x24) + MD);
    TrRunway *R = load_runway(); scale_y(R, SY);
    KpCfg kc = { 1.0f, 0.5f, 1.0f, 2.5f, 1.0f, 0.5f, 0.5f, 0.1f, 2.0f, 0.3f, 0.6f, SY, 7.5f, strstr(nm, "seattle") ? KP_SEATTLE : 0 };
    KerbProfile kp; if (!kp_build(R, &kc, &kp)) { fprintf(stderr, "profile failed\n"); return 1; }
    KerbMesh km; memset(&km, 0, sizeof km);
    if (!raw) {
        KerbOut ko; kp_clamp(&kp, R, &ko);
        int nPkt = 0, nMiss = 0;
        int mv = kerb_visual(M, (long)MD, &ko, SY, &nPkt, &nMiss);
        fprintf(stderr, "kerb_visual: %d positions in %d packets, %d not found\n", mv, nPkt, nMiss);
        const KerbTexCourse *kt = NULL;
        for (size_t q = 0; q < sizeof g_kerbTex / sizeof g_kerbTex[0]; q++) if (!strcmp(g_kerbTex[q].name, nm)) kt = &g_kerbTex[q];
        if (kt) {
            KpTexPlan tp; memset(&tp, 0, sizeof tp); tp.nTex = kt->n;
            for (int q = 0; q < kt->n; q++) { tp.tex[q].axis = kt->t[q].axis; tp.tex[q].al = kt->t[q].al; tp.tex[q].ac = kt->t[q].ac; tp.tex[q].cls = kt->t[q].cls; }
            kp_tex_plan(&tp, seed); tp.along = getenv("ALONG") ? (float)atof(getenv("ALONG")) : 2.0f;
            kp_paint_build_tex(&kp, R, SY, 0.1f, getenv("LIFT") ? (float)atof(getenv("LIFT")) : 0.04f, 1.0f, &tp, &km);
            for (int c = 0; c < km.nCh; c++) {
                const Tex *tx = get_tex(kt->t[km.ch[c].tex].img, kt->t[km.ch[c].tex].id);
                for (int i = km.ch[c].first; i + 2 < km.ch[c].first + km.ch[c].n; i++) {
                    Tri T; T.tex = tx; T.overlay = 1;
                    for (int q = 0; q < 3; q++) { int v = i + q; unsigned col = km.rgba[v];
                        T.v[q] = { km.xyz[v * 3], km.xyz[v * 3 + 1] * SY, km.xyz[v * 3 + 2], km.uv[v * 2], km.uv[v * 2 + 1],
                                   (col & 255) / 128.0f, ((col >> 8) & 255) / 128.0f, ((col >> 16) & 255) / 128.0f, 1.0f }; }
                    T.abcd = 0x44; T.fix = 0x80; T.zwrite = 1; T.atest = 1;
                    tris.push_back(T);
                }
            }
        }
    }
    size_t nOv = tris.size();
    for (int i = 0; i < nParts; i++) { curImg = -1; gABCD = 0x44; gFix = 0x80; gZW = 1; gAT = 1; run(i, 0); }
    fprintf(stderr, "%zu overlay triangles, %zu course triangles\n", nOv, tris.size() - nOv);
    if (getenv("BLDBG")) { std::map<std::string,int> h; for (size_t i = nOv; i < tris.size(); i++) { char k[96]; const Tri &T = tris[i];
        snprintf(k, sizeof k, "abcd %02x fix %02x zw %d tcc %d tfx %d va %.2f vr %.2f", T.abcd, T.fix, T.zwrite, T.tex ? T.tex->tcc : -1, T.tex ? T.tex->tfx : -1, T.v[0].a, T.v[0].r); h[k]++; }
        std::vector<std::pair<int,std::string>> v; for (auto &e : h) v.push_back({ e.second, e.first }); std::sort(v.rbegin(), v.rend());
        for (size_t i = 0; i < v.size() && i < 25; i++) fprintf(stderr, "%7d %s\n", v[i].first, v[i].second.c_str()); }
    /* views: stations spread over the kerbs; the camera on the road, behind and inside, looking along */
    std::vector<int> picks;
    const char *at = getenv("AT");                      /* AT=x,z;x,z... explicit spots */
    std::vector<std::pair<float, float>> spots;
    if (at) { const char *p = at; while (*p) { float x, z; if (sscanf(p, "%f,%f", &x, &z) == 2) spots.push_back({ x, z }); p = strchr(p, ';'); if (!p) break; p++; } }
    for (auto &sp : spots) { int best = -1; float bd = 1e30f;
        for (int i = 0; i < kp.nSt; i++) { if (kp.st[i].ch < 0) continue; float dx = kp.st[i].x - sp.first, dz = kp.st[i].z - sp.second, d = dx * dx + dz * dz; if (d < bd) { bd = d; best = i; } }
        if (best >= 0) picks.push_back(best); }
    if (picks.empty()) {
        std::vector<int> chs; for (int c = 0; c < kp.nCh; c++) if (kp.ch[c].n > 30) chs.push_back(c);
        srand(seed);
        for (int k = 0; k < nViews && !chs.empty(); k++) { int c = chs[(k * 7919 + rand()) % chs.size()]; picks.push_back(kp.ch[c].first + kp.ch[c].n / 2); }
    }
    zb.resize(W * H); ab.resize(W * H); img.resize(W * H * 3);
    gGame = getenv("GAMEZ") != nullptr; if (getenv("FIGHT")) { fight.assign(W * H, 0); own.assign(W * H, 0); }
    float pbias = gGame ? 0.0f : 0.01f;
    std::vector<Cam> cams;
    if (const char *cs = getenv("CAM")) {          /* CAM="ex,ey,ez,tx,ty,tz;..." explicit cameras */
        const char *p = cs;
        while (*p) { float e[3], g[3]; if (sscanf(p, "%f,%f,%f,%f,%f,%f", &e[0], &e[1], &e[2], &g[0], &g[1], &g[2]) == 6) cams.push_back(look(e, g, 70.0f));
            p = strchr(p, ';'); if (!p) break; p++; }
        picks.clear();
    }
    int vi = 0;
    for (size_t ci = 0; ci < cams.size(); ci++) {
        const Cam &cm = cams[ci];
        std::fill(zb.begin(), zb.end(), 1e30f); std::fill(ab.begin(), ab.end(), 0.0f); if (!fight.empty()) { std::fill(fight.begin(), fight.end(), 0); std::fill(own.begin(), own.end(), 0); }
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { uint8_t *o = &img[(y * W + x) * 3]; o[0] = 150 + y * 60 / H; o[1] = 175 + y * 40 / H; o[2] = 205; }
        for (size_t i = nOv; i < tris.size(); i++) if (tris[i].abcd != 0x58) draw(cm, tris[i], 0.0f);
        for (size_t i = 0; i < nOv; i++) draw(cm, tris[i], pbias);
        int nF = 0; if (!fight.empty()) for (int q = 0; q < W * H; q++) if (fight[q]) { nF++; uint8_t *o = &img[q * 3]; o[0] = 255; o[1] = 0; o[2] = 255; }
        if (!fight.empty()) fprintf(stderr, "fight pixels: %d\n", nF);
        char fn[512]; snprintf(fn, sizeof fn, "%s_%02d.ppm", argv[4], vi++);
        FILE *o = fopen(fn, "wb"); fprintf(o, "P6\n%d %d\n255\n", W, H); fwrite(img.data(), 1, img.size(), o); fclose(o);
        fprintf(stderr, "view %d: camera -> %s\n", vi - 1, fn);
    }
    for (int si : picks) {
        const KpStation *p = &kp.st[si];
        int j = si + 3 < kp.ch[p->ch].first + kp.ch[p->ch].n ? si + 3 : si - 3;
        float tx = kp.st[j].x - p->x, tz = kp.st[j].z - p->z, tl = sqrtf(tx * tx + tz * tz); tx /= tl; tz /= tl;
        if (j < si) { tx = -tx; tz = -tz; }
        float back = getenv("BACK") ? (float)atof(getenv("BACK")) : 9.0f;
        float e[3] = { p->x - tx * back + p->nx * 3.5f, p->y + 1.2f, p->z - tz * back + p->nz * 3.5f };
        if (back > 15) {                      /* back along the kerb itself (the road bends) */
            const KpChain *c = &kp.ch[p->ch]; int jj = si;
            while (jj > c->first && p->u - kp.st[jj].u < back) jj--;
            const KpStation *b = &kp.st[jj];
            e[0] = b->x + b->nx * 4.0f; e[1] = b->y + 1.2f; e[2] = b->z + b->nz * 4.0f;
        }
        float g[3] = { p->x + tx * 10 - p->nx * 0.3f, p->y + 0.2f, p->z + tz * 10 - p->nz * 0.3f };
        Cam cm = look(e, g, getenv("FOV") ? (float)atof(getenv("FOV")) : 70.0f);
        std::fill(zb.begin(), zb.end(), 1e30f); std::fill(ab.begin(), ab.end(), 0.0f); if (!fight.empty()) { std::fill(fight.begin(), fight.end(), 0); std::fill(own.begin(), own.end(), 0); }
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { uint8_t *o = &img[(y * W + x) * 3]; o[0] = 150 + y * 60 / H; o[1] = 175 + y * 40 / H; o[2] = 205; }
        for (size_t i = nOv; i < tris.size(); i++) if (tris[i].abcd != 0x58) draw(cm, tris[i], 0.0f);   /* (the additive light pass: not like the game here) */
        for (size_t i = 0; i < nOv; i++) draw(cm, tris[i], pbias);
        int nF = 0; if (!fight.empty()) for (int q = 0; q < W * H; q++) if (fight[q]) { nF++; uint8_t *o = &img[q * 3]; o[0] = 255; o[1] = 0; o[2] = 255; }
        if (!fight.empty()) fprintf(stderr, "fight pixels: %d\n", nF);
    (void)0;
        char fn[512]; snprintf(fn, sizeof fn, "%s_%02d.ppm", argv[4], vi++);
        FILE *o = fopen(fn, "wb"); fprintf(o, "P6\n%d %d\n255\n", W, H); fwrite(img.data(), 1, img.size(), o); fclose(o);
        fprintf(stderr, "view %d: station %d (%.1f %.1f) H %.2f plat %d -> %s\n", vi - 1, si, p->x, p->z, p->H, p->plat, fn);
    }
    return 0;
}
