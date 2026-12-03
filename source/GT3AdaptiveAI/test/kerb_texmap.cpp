// course model04: which textures (Tex1Image idx of the 0x2B/0x2C opcodes, texture id within it)
// the parts with kerb vertices use
#define _Static_assert static_assert

extern "C" {
#include "track.h"
}
#include "engine/pgl/native/vif_model.h"
#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <vector>
#include <map>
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
static intptr_t D; static char *M; static uint16_t nParts,nPackets; static uint32_t *pk,*parts;
static std::unordered_set<long long> ks;
static long long key(float x,float y,float z){ return ((long long)llroundf(x*500)*73856093LL)^((long long)llroundf(y*500)*19349663LL)^((long long)llroundf(z*500)*83492791LL); }
static std::map<std::pair<int,int>,int> hits, all;   // (img idx, tex id) -> kerb verts / parts
static int curImg=-1;
static int rdu16(const uint8_t*p){return p[0]|(p[1]<<8);} static int rds16(const uint8_t*p){return (int16_t)(p[0]|(p[1]<<8));}
static std::map<std::pair<int,int>,std::vector<float>> gs, gt, al, sa,sc,ta,tc; static KerbProfile KP;
static int nearest(float x,float z){int bi=-1;float bd=9.0f;for(int i=0;i<KP.nSt;i++){if(KP.st[i].ch<0)continue;float dx=KP.st[i].x-x,dz=KP.st[i].z-z,d=dx*dx+dz*dz;if(d<bd){bd=d;bi=i;}}return bi;} // repeats per metre for s,t; |cos| of grad s with the long edge
static void uvs(int n){
    char*vm=(char*)((intptr_t)pk[n]+D); uint32_t vself=*(uint32_t*)vm; intptr_t vd=(intptr_t)vm-(intptr_t)vself;
    struct C{intptr_t d;} c{vd};
    gt3vif::Mesh mesh; gt3vif::DecodeOptions o;
    if(!gt3vif::decodeModel(vm,[](uint32_t w,void*u)->const void*{return (const void*)((intptr_t)w+((C*)u)->d);},&c,o,mesh)) return;
    for(auto&b:mesh.batches){ auto k=std::make_pair(curImg,(int)(b.tex&0x1FF));
        for(uint32_t t=0;t+2<b.indexCount;t+=3){ const gt3vif::Vertex*v[3]; bool ok=true;
            for(int q=0;q<3;q++){ uint32_t i=mesh.indices[b.firstIndex+t+q]; if(i>=mesh.vertices.size()){ok=false;break;} v[q]=&mesh.vertices[i];
                if(!ks.count(key(v[q]->pos[0],v[q]->pos[1],v[q]->pos[2]))) ok=false; }
            if(!ok) continue;
            float e1x=v[1]->pos[0]-v[0]->pos[0], e1z=v[1]->pos[2]-v[0]->pos[2], e2x=v[2]->pos[0]-v[0]->pos[0], e2z=v[2]->pos[2]-v[0]->pos[2];
            float det=e1x*e2z-e2x*e1z; if(fabsf(det)<1e-4f) continue;
            float ds1=v[1]->st[0]-v[0]->st[0], ds2=v[2]->st[0]-v[0]->st[0], dt1=v[1]->st[1]-v[0]->st[1], dt2=v[2]->st[1]-v[0]->st[1];
            float gsx=(ds1*e2z-ds2*e1z)/det, gsz=(e1x*ds2-e2x*ds1)/det, gtx=(dt1*e2z-dt2*e1z)/det, gtz=(e1x*dt2-e2x*dt1)/det;
            // long edge
            float L[3][2]={{e1x,e1z},{e2x,e2z},{e2x-e1x,e2z-e1z}}; int li=0; float lm=0;
            for(int q=0;q<3;q++){float m=L[q][0]*L[q][0]+L[q][1]*L[q][1]; if(m>lm){lm=m;li=q;}}
            float lx=L[li][0]/sqrtf(lm), lz=L[li][1]/sqrtf(lm);
            float ns=hypotf(gsx,gsz), nt=hypotf(gtx,gtz);
            { float cx=(v[0]->pos[0]+v[1]->pos[0]+v[2]->pos[0])/3, cz=(v[0]->pos[2]+v[1]->pos[2]+v[2]->pos[2])/3; int si=nearest(cx,cz);
              if(si>=0){ float nx=KP.st[si].nx,nz=KP.st[si].nz, ax=-nz,az=nx;
                sa[k].push_back(fabsf(gsx*ax+gsz*az)); sc[k].push_back(fabsf(gsx*nx+gsz*nz)); ta[k].push_back(fabsf(gtx*ax+gtz*az)); tc[k].push_back(fabsf(gtx*nx+gtz*nz)); } }
            gs[k].push_back(ns); gt[k].push_back(nt); if(ns>1e-6f) al[k].push_back(fabsf(gsx*lx+gsz*lz)/ns);
        } }
}
static void packet(int n){ if(getenv("UV")&&n>=0&&n<nPackets&&pk[n]) uvs(n);
    if(n<0||n>=nPackets||!pk[n])return; char*vm=(char*)((intptr_t)pk[n]+D);
    uint32_t vself=*(uint32_t*)vm; intptr_t vd=(intptr_t)vm-(intptr_t)vself; uint16_t np=*(uint16_t*)(vm+0xA);
    for(int p=0;p<np;p++){ uint32_t dw=*(uint32_t*)(vm+0x10+p*8); uint16_t qwc=*(uint16_t*)(vm+0x14+p*8), tex=*(uint16_t*)(vm+0x16+p*8);
        const char*data=(const char*)((intptr_t)dw+vd); int h=0;
        for(long o=0;o+12<=qwc*16;o+=4){ float f[3]; memcpy(f,data+o,12);
            if(!(fabsf(f[0])<1e5f&&fabsf(f[1])<1e5f&&fabsf(f[2])<1e5f))continue;
            if(ks.count(key(f[0],f[1],f[2])))h++; }
        auto k=std::make_pair(curImg,(int)(tex&0x1FF)); all[k]+=qwc; if(h)hits[k]+=h; }
}
static int oplen(uint8_t op){ switch(op){case 0x0E:case 0x19:case 0x1F:case 0x29:case 0x2A:case 0x2F:return 1;
 case 0x1C:case 0x20:return 2; case 0x21:case 0x24:case 0x27:case 0x32:case 0x34:case 0x36:case 0x14:case 0x15:case 0x16:return 4;
 case 0x31:case 0x11:case 0x12:return 12; case 0x28:case 0x33:case 0x37:case 0x13:return 16; case 0x0F:case 0x10:return 64; default:return 0;}}
static void run(int part,int depth){
    if(depth>8||part<0||part>=nParts||!parts[part])return; const uint8_t*p=(const uint8_t*)((intptr_t)parts[part]+D);
    for(int s=0;s<20000;s++){ uint8_t op=*p++; if(!op)return;
        switch(op){
        case 0x02: run(p[0],depth+1); p+=1; break; case 0x03: run(rdu16(p),depth+1); p+=2; break;
        case 0x04: packet(p[0]); p+=1; break; case 0x05: packet(rdu16(p)); p+=2; break;
        case 0x35: packet(rdu16(p)); p+=4; break;
        case 0x2B: curImg=p[0]; p+=1; break; case 0x2C: curImg=rdu16(p); p+=2; break;
        case 0x06:{ p+=2; int n=p[0]; p+=1; if(n) p+=rds16(p); break; }
        case 0x07:{ p+=0x10; int n=p[0]; p+=1; if(n) p+=rds16(p); break; }
        case 0x08: p+=(int8_t)p[0]; break; case 0x09: p+=rds16(p); break;
        case 0x0A: p+=1+p[0]*12+2; break;
        default: p+=oplen(op); }
    }
}
int main(int argc,char**argv){
    FILE*f=fopen(argv[1],"rb"); fseek(f,0,2); N=ftell(f); fseek(f,0,0); B=(char*)malloc(N+64); fread(B,1,N,f); fclose(f);
    M=B+rd(4); D=(intptr_t)M-(intptr_t)*(uint32_t*)(M+4);
    nParts=*(uint16_t*)(M+0x10); nPackets=*(uint16_t*)(M+0x12);
    parts=(uint32_t*)((intptr_t)*(uint32_t*)(M+0x20)+D); pk=(uint32_t*)((intptr_t)*(uint32_t*)(M+0x24)+D);
    TrRunway *R=load_runway();
    TrCellMap*cm=R->triMap; int cells=(cm->nx-1)*(cm->nz-1);
    if(getenv("UV")){ KpCfg kc = { 1.0f, 0.5f, 1.0f, 2.5f, 1.0f, 0.5f, 0.5f, 0.1f, 2.0f, 0.3f, 0.6f, 1.0f, 7.5f }; kp_build(R,&kc,&KP); }
    for(int c=0;c<cells;c++){const uint16_t*p=cm->cells[c]; if(!p)continue;
       for(;p[0];p+=p[0]+2) for(int k=0;k<p[0];k++){TrTri*t=&R->sectors[p[1]].tris[p[2+k]]; if(!TR_KERB(t->attr))continue;
         for(int q=0;q<3;q++){TrVertex*v=&R->sectors[p[1]].verts[t->v[q]]; ks.insert(key(v->x,v->y,v->z));}}}
    if(getenv("ONLY")){ std::unordered_set<long long> other;
    for(int c=0;c<cells;c++){const uint16_t*p=cm->cells[c]; if(!p)continue;
       for(;p[0];p+=p[0]+2) for(int k=0;k<p[0];k++){TrTri*t=&R->sectors[p[1]].tris[p[2+k]]; if(TR_KERB(t->attr))continue;
         for(int q=0;q<3;q++){TrVertex*v=&R->sectors[p[1]].verts[t->v[q]]; other.insert(key(v->x,v->y,v->z));}}}
    for(auto k:other) ks.erase(k); }
    for(int i=0;i<nParts;i++){curImg=-1; run(i,0);}
    printf("%s parts %d packets %d kerbverts %zu:", argv[2], nParts, nPackets, ks.size());
    for(auto&h:hits) printf(" %d/%d:%d(%d)", h.first.first, h.first.second, h.second, all[h.first]);
    printf("\n");
    if(getenv("UV")) for(auto&g:gs){ if(g.second.size()<10)continue; auto med=[](std::vector<float>v){std::sort(v.begin(),v.end());return v.empty()?0.f:v[v.size()/2];};
        printf("  uv %d/%d tris %zu  s along %.3f across %.3f  t along %.3f across %.3f\n",g.first.first,g.first.second,g.second.size(),med(sa[g.first]),med(sc[g.first]),med(ta[g.first]),med(tc[g.first])); }
}
