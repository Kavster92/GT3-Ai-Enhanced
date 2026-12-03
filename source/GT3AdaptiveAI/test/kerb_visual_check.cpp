// Offline: course visual model (CourseData+0x04 model04) vs runway kerbs.
#define _Static_assert static_assert
#include "engine/pgl/native/vif_model.h"
extern "C" {
#include "track.h"
}
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <vector>
#include <unordered_map>
#include <map>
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
struct Ctx{ intptr_t d; };
static const void *resolve(uint32_t w, void *u){ Ctx*c=(Ctx*)u; return (const void*)((intptr_t)w + c->d); }
int main(int argc,char**argv){
    FILE*f=fopen(argv[1],"rb"); fseek(f,0,2); N=ftell(f); fseek(f,0,0); B=(char*)malloc(N+64); fread(B,1,N,f); fclose(f);
    int which = argc>2? strtol(argv[2],0,16):4;
    uint32_t moff=rd(which);
    printf("cd base %08x model off %x n %lx\n", rd(0), moff, N);
    char *m=B+moff; uint32_t magic=*(uint32_t*)m, base=*(uint32_t*)(m+4);
    intptr_t d=(intptr_t)m-(intptr_t)base;
    uint16_t nParts=*(uint16_t*)(m+0x10), nPackets=*(uint16_t*)(m+0x12);
    printf("magic %.4s base %08x parts %u packets %u\n",(char*)&magic,base,nParts,nPackets);
    uint32_t *pk=(uint32_t*)((intptr_t)*(uint32_t*)(m+0x24)+d);
    // the course's runway, unscaled
    TrRunway *R=load_runway();
    std::vector<TrVertex> kv;
    for(uint32_t s=0;s<R->sectorCount;s++){TrSector*S=&R->sectors[s]; if(!S->tris)continue;}
    // kerb verts via triMap
    {TrCellMap*cm=R->triMap; int cells=(cm->nx-1)*(cm->nz-1); std::map<uintptr_t,int> seen;
     for(int c=0;c<cells;c++){const uint16_t*p=cm->cells[c]; if(!p)continue;
       for(;p[0];p+=p[0]+2) for(int k=0;k<p[0];k++){TrTri*t=&R->sectors[p[1]].tris[p[2+k]]; if(!TR_KERB(t->attr))continue;
         for(int q=0;q<3;q++){TrVertex*v=&R->sectors[p[1]].verts[t->v[q]]; if(seen.emplace((uintptr_t)v,1).second) kv.push_back(*v);}}}}
    printf("runway kerb verts %zu\n",kv.size());
    // decode packets
    struct VV{float p[3]; int pk; uint8_t mode;};
    std::vector<VV> vv; int fmtc[8]={0}, lmc[8]={0}; size_t tot=0;
    for(int i=0;i<nPackets;i++){ if(!pk[i])continue; char*vm=(char*)((intptr_t)pk[i]+d);
        uint32_t vself=*(uint32_t*)vm; Ctx c{(intptr_t)vm-(intptr_t)vself};
        gt3vif::Mesh mesh; gt3vif::DecodeOptions o;
        if(!gt3vif::decodeModel(vm,resolve,&c,o,mesh)) continue;
        fmtc[mesh.mode>>5]++; lmc[mesh.mode&7]++;
        for(auto&v:mesh.vertices){ vv.push_back({{v.pos[0],v.pos[1],v.pos[2]},i,mesh.mode}); } tot+=mesh.vertices.size(); }
    printf("visual verts %zu  fmt float/m1/m2/fixed %d %d %d %d  light %d %d %d %d %d %d\n",tot,fmtc[0],fmtc[1],fmtc[2],fmtc[3],lmc[0],lmc[1],lmc[2],lmc[3],lmc[4],lmc[5]);
    float lo[3]={1e30f,1e30f,1e30f},hi[3]={-1e30f,-1e30f,-1e30f};
    for(auto&v:vv)for(int a=0;a<3;a++){lo[a]=fminf(lo[a],v.p[a]);hi[a]=fmaxf(hi[a],v.p[a]);}
    printf("visual box %.1f %.1f %.1f .. %.1f %.1f %.1f\n",lo[0],lo[1],lo[2],hi[0],hi[1],hi[2]);
    float rl[3]={1e30f,1e30f,1e30f},rh[3]={-1e30f,-1e30f,-1e30f};
    for(auto&v:kv){float p[3]={v.x,v.y,v.z};for(int a=0;a<3;a++){rl[a]=fminf(rl[a],p[a]);rh[a]=fmaxf(rh[a],p[a]);}}
    printf("kerb box   %.1f %.1f %.1f .. %.1f %.1f %.1f\n",rl[0],rl[1],rl[2],rh[0],rh[1],rh[2]);
    // raw: every float triple in the packets' data within 2 mm of a kerb vertex (1 mm grid)
    {
        auto q=[](float v){return (long long)llroundf(v*500.0f);};
        auto key=[&](long long x,long long y,long long z){return (x*73856093LL)^(y*19349663LL)^(z*83492791LL);};
        std::unordered_multimap<long long,int> kset;
        for(size_t i=0;i<kv.size();i++) kset.emplace(key(q(kv[i].x),q(kv[i].y),q(kv[i].z)),i);
        std::vector<int> per(kv.size(),0); int raw=0; std::map<int,int> pkHit; double maxe=0;
        for(int i=0;i<nPackets;i++){ if(!pk[i])continue; char*vm=(char*)((intptr_t)pk[i]+d);
            uint32_t vself=*(uint32_t*)vm; intptr_t vd=(intptr_t)vm-(intptr_t)vself; uint16_t np=*(uint16_t*)(vm+0xA);
            for(int p=0;p<np;p++){ uint32_t dw=*(uint32_t*)(vm+0x10+p*8); uint16_t qwc=*(uint16_t*)(vm+0x14+p*8);
                const char*data=(const char*)((intptr_t)dw+vd);
                for(long o=0;o+12<=qwc*16;o+=4){ float f[3]; memcpy(f,data+o,12);
                    if(!(fabsf(f[0])<1e5f&&fabsf(f[1])<1e5f&&fabsf(f[2])<1e5f))continue;
                    long long X=q(f[0]),Y=q(f[1]),Z=q(f[2]); bool got=false;
                    for(int dx=-1;dx<=1;dx++)for(int dy=-1;dy<=1;dy++)for(int dz=-1;dz<=1;dz++){
                        auto r=kset.equal_range(key(X+dx,Y+dy,Z+dz));
                        for(auto it=r.first;it!=r.second;++it){const TrVertex&k=kv[it->second];
                            float e=fmaxf(fabsf(k.x-f[0]),fmaxf(fabsf(k.y-f[1]),fabsf(k.z-f[2]))); if(e>0.002f)continue;
                            per[it->second]++; if(!got){raw++; pkHit[i]++;} if(e>maxe)maxe=e; got=true;}}
                }}}
        { std::map<int,int> modes, texs; for(auto&kv2:pkHit){ char*vm=(char*)((intptr_t)pk[kv2.first]+d); modes[(uint8_t)vm[8]]++;
            uint16_t np=*(uint16_t*)(vm+0xA); for(int p=0;p<np;p++) texs[*(uint16_t*)(vm+0x16+p*8)]++; }
          printf("kerb packets by mode:"); for(auto&x:modes)printf(" %02x:%d",x.first,x.second); printf("\nkerb parts by tex id:"); for(auto&x:texs)printf(" %d:%d",x.first,x.second); printf("\n"); }
        int none=0,mx=0; for(int c:per){ if(!c)none++; if(c>mx)mx=c; }
        if(getenv("MISS")){ int shown=0; for(size_t i=0;i<kv.size()&&shown<3;i++) if(!per[i]){
            for(auto&v:vv) if(fabsf(v.p[0]-kv[i].x)<0.002f&&fabsf(v.p[1]-kv[i].y)<0.002f&&fabsf(v.p[2]-kv[i].z)<0.002f){
                printf("miss %.4f %.4f %.4f in packet %d mode %02x\n",kv[i].x,kv[i].y,kv[i].z,v.pk,v.mode); shown++; break;} } }
        printf("raw xyz triples within 2 mm of a kerb vertex: %d in %zu packets (max err %.4f); kerb verts with none %d, most copies %d\n",raw,pkHit.size(),maxe,none,mx);
    }
    // match: try sign maps on y and z
    for(int sy=-1;sy<=1;sy+=2) for(int sz=-1;sz<=1;sz+=2){
        std::unordered_map<long long,std::vector<int>> g; const float cell=0.05f;
        auto key=[&](float x,float z){long long a=(long long)floorf(x/cell),b=(long long)floorf(z/cell);return a*1000003LL+b;};
        for(size_t i=0;i<vv.size();i++) g[key(vv[i].p[0],sz*vv[i].p[2])].push_back(i);
        int hit=0,yhit=0; double dy=0;
        for(auto&k:kv){ float best=1e9; int bi=-1;
            for(int a=-1;a<=1;a++)for(int b=-1;b<=1;b++){auto it=g.find(key(k.x+a*cell,k.z+b*cell)); if(it==g.end())continue;
                for(int i:it->second){float dx=vv[i].p[0]-k.x,dz=sz*vv[i].p[2]-k.z; float dd=dx*dx+dz*dz; if(dd>0.0025f)continue;
                    float e=fabsf(sy*vv[i].p[1]-k.y); if(e<best){best=e;bi=i;}}}
            if(bi>=0){hit++; if(best<0.02f)yhit++; dy+=best; if(sy>0&&sz>0&&hit<6) printf("  kerb %.5f %.5f %.5f  vis %.5f %.5f %.5f\n",k.x,k.y,k.z,vv[bi].p[0],vv[bi].p[1],vv[bi].p[2]);} }
        printf("map y%+d z%+d: kerb verts with a visual vertex within 5 cm xz: %d, also y within 2 cm: %d\n",sy,sz,hit,yhit);
    }
}
