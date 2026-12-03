// course model04: which textures the kerb parts use; dump them as raw RGBA
#define _Static_assert static_assert
#include "engine/pgl/native/gs_tex1.h"
extern "C" {
#include "track.h"
}
#include <cstdio>
#include <cstring>
#include <cmath>
#include <map>
#include <algorithm>
#include <vector>
#include <unordered_set>
static char *B; static long N;
static uint32_t rd(long o){ uint32_t v; memcpy(&v,B+o,4); return v; }
static void rel(void *pp, intptr_t d){ void **p=(void**)pp; if(*p) *p=(char*)*p+d; }
static TrRunway *load_runway(){
    uint32_t off=rd(0x70); char *r=B+off; uint32_t self=*(uint32_t*)(r+4);
    intptr_t d=(intptr_t)r-(intptr_t)self; *(uint32_t*)(r+4)=(uint32_t)(uintptr_t)r;
    TrRunway *R=(TrRunway*)r; rel(&R->sectors,d); rel(&R->triMap,d); rel(&R->pointMap,d);
    TrCellMap *maps[2]={R->triMap,R->pointMap};
    for(int m=0;m<2;m++){TrCellMap*cm=maps[m]; if(!cm)continue; rel(&cm->cells,d);
        int cells=(cm->nx-1)*(cm->nz-1); for(int c=0;c<cells;c++) rel(&cm->cells[c],d);}
    for(uint32_t i=0;i<R->sectorCount;i++){rel(&R->sectors[i].verts,d);rel(&R->sectors[i].tris,d);rel(&R->sectors[i].lines,d);}
    return R;
}
int main(int argc,char**argv){
    FILE*f=fopen(argv[1],"rb"); fseek(f,0,2); N=ftell(f); fseek(f,0,0); B=(char*)malloc(N+64); fread(B,1,N,f); fclose(f);
    std::vector<char> orig(B,B+N);
    uint32_t moff=rd(4); char *m=B+moff; uint32_t base=*(uint32_t*)(m+4); intptr_t d=(intptr_t)m-(intptr_t)base;
    uint16_t nPackets=*(uint16_t*)(m+0x12), nTex=*(uint16_t*)(m+0x16);
    uint32_t *pk=(uint32_t*)((intptr_t)*(uint32_t*)(m+0x24)+d);
    uint32_t *tx=(uint32_t*)((intptr_t)*(uint32_t*)(m+0x2C)+d);
    TrRunway *R=load_runway();
    // kerb top vertices (x,y,z quantized 1 mm)
    std::unordered_set<long long> ks;
    auto key=[](float x,float y,float z){ return ((long long)llroundf(x*1000)*73856093LL)^((long long)llroundf(y*1000)*19349663LL)^((long long)llroundf(z*1000)*83492791LL); };
    TrCellMap*cm=R->triMap; int cells=(cm->nx-1)*(cm->nz-1);
    for(int c=0;c<cells;c++){const uint16_t*p=cm->cells[c]; if(!p)continue;
       for(;p[0];p+=p[0]+2) for(int k=0;k<p[0];k++){TrTri*t=&R->sectors[p[1]].tris[p[2+k]]; if(!TR_KERB(t->attr))continue;
         for(int q=0;q<3;q++){TrVertex*v=&R->sectors[p[1]].verts[t->v[q]]; ks.insert(key(v->x,v->y,v->z));}}}
    const char *tag = argc > 2 ? argv[2] : "c";
    for (int t = 0; t < nTex; t++) {
        if (!tx[t]) continue;
        size_t off = (size_t)((intptr_t)tx[t] + d - (intptr_t)B);
        gstex::Tex1Set set; std::string err;
        if (!gstex::tex1_parse((const uint8_t*)orig.data(), N, off, set, &err)) continue;
        gstex::TexSpace sp; gstex::tex1_layout(set, sp);
        for (size_t k = 0; k < set.tex.size(); k++) {
            gstex::DecodedTexture dt; gstex::Texa ta;
            if (!gstex::tex1_decode(set, sp, k, 0, ta, dt, true)) continue;
            char fn[128]; snprintf(fn, 128, "all/%s_%03d_%03zu_%ux%u.rgba", tag, t, k, dt.rect.w, dt.rect.h);
            FILE *o = fopen(fn, "wb"); fwrite(dt.rgba.data(), 4, dt.rgba.size(), o); fclose(o);
        }
    }
    (void)ks;
}
