#pragma once
#include "packed.hpp"

// Only the visual instances move. Neither the collision columns nor their
// links to the room's authored moving bodies are modified by this effect.
namespace fez::quantum {
constexpr unsigned Width=98, Height=104, Depth=101, Donors=250;
constexpr unsigned MaxCells=Depth*Height+1024, Missing=0xffff;

struct Model { uint16_t begin[5]; };
struct Face {
    int8_t a,b,c,d,z;
    uint8_t pad;
    uint16_t u0,v0,u1,v1;
};
struct Point {
    uint8_t x,y,z,q; // half-unit coordinates, plus a Y quarter turn
};
struct Original { Point at; uint16_t model,light; };
struct Color { uint8_t r,g,b,a; };
struct Lighting { Color corner[4]; };
struct Cell {
    Point at;
    uint16_t real,model,drawing;
};
static_assert(sizeof(Model)==10 && sizeof(Face)==14 && sizeof(Original)==8 && sizeof(Lighting)==16);

struct Field {
    Model models[1024];
    Face faces[40960];
    Original placed[1024];
    Lighting light[49152];
    Color sunlight[4];
    Cell cells[MaxCells];
    uint16_t row[Height+1],pool[Donors],batch[MaxCells],positions[MaxCells];
    uint16_t indices[packed::IndexPage];
    uint32_t modelCount,faceCount,originals,lighting,count,seed;
    unsigned generated,changed;
    int freeze;
    bool clipped;

    bool read(FILE* file) {
        uint32_t header[5];
        if (fread(header,sizeof(header),1,file)!=1 || memcmp(header,"FQ01",4)) return false;
        modelCount=header[1]; faceCount=header[2]; originals=header[3]; lighting=header[4];
        if (modelCount<Donors || modelCount>1024 || !faceCount || faceCount>40960 ||
            !originals || originals>1024 || !lighting || lighting>49152) return false;
        if (!packed::read(file,sunlight,sizeof(sunlight)) ||
            !packed::read(file,models,modelCount*sizeof(Model)) ||
            !packed::read(file,faces,faceCount*sizeof(Face)) ||
            !packed::read(file,placed,originals*sizeof(Original)) ||
            !packed::read(file,light,lighting*sizeof(Lighting))) return false;
        unsigned n=0;
        for (unsigned i=0;i<modelCount;++i) {
            const auto* span=models[i].begin;
            if (span[0]!=n || span[4]<=n || span[4]>faceCount) return false;
            for (unsigned k=0;k<4;++k) if (span[k]>span[k+1]) return false;
            n=span[4];
        }
        if (n!=faceCount) return false;
        for (unsigned i=0;i<faceCount;++i) {
            const auto& f=faces[i];
            if (f.a>=f.c || f.b>=f.d || f.u0>16384 || f.u1>16384 || f.v0>16384 || f.v1>16384) return false;
        }
        n=0;
        for (unsigned i=0;i<originals;++i) {
            const auto& p=placed[i];
            if (p.at.x>=2*Width || p.at.y>=2*Height || p.at.z>=2*Depth ||
                p.at.q>=4 || p.model>=modelCount || p.light!=n) return false;
            auto* span=models[p.model].begin;
            n+=span[4]-span[0];
        }
        if (n!=lighting) return false;
        for (unsigned k=0,j=0;k<packed::IndexPage;k+=6,j+=4) {
            indices[k]=indices[k+3]=j;
            indices[k+1]=j+1;
            indices[k+2]=indices[k+4]=j+2;
            indices[k+5]=j+3;
        }
        return true;
    }

    uint32_t random(unsigned n) {
        seed^=seed<<13;
        seed^=seed>>17;
        seed^=seed<<5;
        return uint32_t((uint64_t(seed)*n)>>32);
    }

    void reset(uint32_t state) {
        seed=state ? state : 1;
        freeze=0;
        generated=changed=count=0;
        clipped=false;
        for (unsigned i=0;i<modelCount;++i) batch[i]=i;
        for (unsigned i=0;i<Donors;++i) {
            unsigned k=random(modelCount-i);
            pool[i]=batch[k];
            batch[k]=batch[modelCount-i-1];
        }
        auto push=[&](Point p,unsigned real) {
            cells[count]={p,uint16_t(real),pool[random(Donors)],uint16_t(count)};
            ++count;
        };
        // One non-solid placeholder per Z on every row. Drawing X without
        // replacement until all columns are used also fills the side views.
        for (unsigned y=0;y<Height;++y) {
            row[y]=count;
            int16_t occupied[Depth];
            for (unsigned i=0;i<Depth;++i) occupied[i]=-1;
            for (unsigned i=0;i<originals;++i) {
                auto p=placed[i].at;
                if (p.y/2!=y) continue;
                if (!(p.x&1) && !(p.z&1)) occupied[p.z/2]=p.x/2;
                push(p,i);
            }
            for (unsigned x=0;x<Width;++x) batch[x]=x;
            for (unsigned z=0;z<Depth;++z) {
                unsigned k=random(z<Width ? Width-z : Width);
                unsigned x=z<Width ? batch[k] : k;
                if (z<Width) batch[k]=batch[Width-z-1];
                bool taken=false;
                if (occupied[z]>=0) {
                    for (unsigned i=row[y];i<count;++i)
                        if (cells[i].at.x==2*x && cells[i].at.z==2*z) { taken=true; break; }
                }
                if (!taken) push({uint8_t(2*x),uint8_t(2*y),uint8_t(2*z),uint8_t(random(4))},Missing);
            }
        }
        row[Height]=count;
    }

    static bool clean(Point p,Vec3 center,unsigned side,bool turning) {
        float dx=p.x*.5f-center.x,dy=p.y*.5f-center.y,dz=p.z*.5f-center.z;
        float a=side&1 ? dz : dx,b=side&1 ? dx : dz;
        return a*a+dy*dy<=30 || (turning && b*b+dy*dy<=30);
    }
    unsigned original(const Cell& c) const { return c.real==Missing ? Missing : placed[c.real].model; }

    template<class Visible>
    void update(Vec3 center,unsigned side,bool turning,unsigned lo,unsigned hi,Visible visible) {
        changed=0;
        unsigned far=0;
        for (unsigned i=lo;i<hi;++i) {
            auto& cell=cells[i];
            if (!visible(cell.at)) continue;
            if (clean(cell.at,center,side,turning)) {
                if (cell.drawing!=i || cell.model!=original(cell)) ++changed;
                cell.model=original(cell);
                cell.drawing=i;
            } else if (!turning) {
                batch[far]=positions[far]=i;
                ++far;
            }
        }
        bool quiet=freeze-->=0;
        if (!quiet && random(100)<2) freeze=int(random(15));
        if (turning || !far || random(100)>=90) return;
        // A freeze still mutates a small subset. Shuffle the donor and its
        // display position independently, without reusing either in this pass.
        unsigned steps=random(quiet ? far/50 : far)+1;
        while (steps-- && far) {
            unsigned src=random(far),dst=random(far);
            auto& cell=cells[batch[src]];
            if (cell.model==Missing || cell.model==original(cell)) cell.model=pool[random(Donors)];
            cell.drawing=positions[dst];
            --far;
            batch[src]=batch[far];
            positions[dst]=positions[far];
            ++changed;
        }
    }

    // Expand camera-facing trixel quads once into the unused part of the
    // resident mesh. Both eyes submit those same vertex pages.
    void emit(unsigned index,unsigned mask,Vertex* dest,unsigned capacity) {
        const auto& cell=cells[index];
        if (cell.model==Missing) return;
        Point p=cells[cell.drawing].at;
        auto& m=models[cell.model];
        // The original bypasses the light-map pass for QUANTUM. Keep the
        // lighting payload readable in FQ01 packs without tinting the tiles.
        for (unsigned s=0;s<4;++s) {
            unsigned face=(s+p.q)&3;
            if (!(mask&(1u<<face))) continue;
            int ax=face&1 ? 0 : face ? -4 : 4;
            int az=face&1 ? (face==1 ? -4 : 4) : 0;
            for (unsigned i=m.begin[s];i<m.begin[s+1];++i) {
                if (generated+4>capacity) { clipped=true; return; }
                const auto& f=faces[i];
                int x=(p.x+1)*32-az*f.z,z=(p.z+1)*32+ax*f.z;
                int y=(p.y+1)*32;
                auto add=[&](int a,int b,unsigned u,unsigned v) {
                    dest[generated++]={int16_t(x+ax*a),int16_t(y+4*b),int16_t(z+az*a),64,
                                       int16_t(u),int16_t(v),255,255,255,255};
                };
                add(f.a,f.b,f.u0,f.v1); add(f.c,f.b,f.u1,f.v1);
                add(f.c,f.d,f.u1,f.v0); add(f.a,f.d,f.u0,f.v0);
            }
        }
    }
};
} // namespace fez::quantum
