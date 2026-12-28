#pragma once
#include "packed.hpp"

// Only the visual instances move. Neither the collision columns nor their
// links to the room's authored moving bodies are modified by this effect.
namespace fez::quantum {
constexpr unsigned Width=98, Height=104, Depth=101, Donors=250;
constexpr unsigned MaxCells=Depth*Height+1024, Missing=0xffff;

// QUANTUM has no baked lighting. Supply opaque white once per draw.
struct alignas(4) StreamVertex { int16_t x,y,z,w,u,v; };
static_assert(sizeof(StreamVertex)==12);
struct Model { uint16_t begin[5]; };
struct Horizontal { uint16_t begin[3]; };
struct Face {
    int8_t a,b,c,d,z;
    uint8_t pad;
    uint16_t u0,v0,u1,v1;

    bool valid() const {
        return a<c && b<d && u0<=16384 && u1<=16384 && v0<=16384 && v1<=16384;
    }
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
static_assert(sizeof(Model)==10 && sizeof(Horizontal)==6 && sizeof(Face)==14 && sizeof(Original)==8 && sizeof(Lighting)==16);

// The resident vertex pages belong to this field until the room is unloaded.
// Only these view inputs affect cell selection or the emitted face set.
struct ViewKey {
    unsigned begin,end,mask;
    float x,y,z,nx,nz,reach;
    float matrix[16];
};
static_assert(sizeof(ViewKey)==25*4);

struct Field {
    Model models[1024];
    Face faces[40960];
    Original placed[1024];
    struct Entry {
        float height;
        uint16_t start,count;
        uint8_t page,mask;
        uint16_t epoch;
    };
    struct Page {
        unsigned used,first,drawn; // end of storage, first write this frame, drawn vertices
        uint16_t epoch;
    };
    // Cache the three independent contributions of each axis. They are
    // laid out by half-cell to test adjacent planes on the same cache line.
    struct Clip {
        float x[Width*2][6],y[Height*2][6],z[Depth*2][6];
        void plane(unsigned k,float a,float b,float c,float d) {
            for (unsigned i=0;i<Width*2;++i) x[i][k]=d+a*((i+1)*.5f+(a>0 ? .72f : -.72f));
            for (unsigned i=0;i<Height*2;++i) y[i][k]=b*((i+1)*.5f+(b>0 ? .72f : -.72f));
            for (unsigned i=0;i<Depth*2;++i) z[i][k]=c*((i+1)*.5f+(c>0 ? .72f : -.72f));
        }
        // A 16-unit grid bounds the half-cell coordinates. Test the
        // endpoints of the same monotone sums used by the exact test.
        // Bit 6 rejects a bin; the other bits mark straddling planes.
        static constexpr unsigned Bins=7, Outside=64;
        static_assert((Width+15)/16==Bins && (Height+15)/16==Bins && (Depth+15)/16==Bins);
        uint8_t bins[Bins][Bins][Bins];
        static unsigned last(unsigned bin,unsigned extent) {
            unsigned end=(bin+1)*32;
            return (end>extent ? extent : end)-1;
        }
        void prepare() {
            for (unsigned i=0;i<Bins;++i) for (unsigned j=0;j<Bins;++j) for (unsigned l=0;l<Bins;++l) {
                unsigned i1=last(i,2*Width),j1=last(j,2*Height),l1=last(l,2*Depth);
                unsigned flags=0;
                for (unsigned k=0;k<6;++k) {
                    float a=x[i*32][k],b=y[j*32][k],c=z[l*32][k];
                    float d=x[i1][k],e=y[j1][k],f=z[l1][k];
                    if ((a>d ? a:d)+(b>e ? b:e)+(c>f ? c:f)<-.01f) {
                        flags=Outside;
                        break;
                    }
                    if ((a<d ? a:d)+(b<e ? b:e)+(c<f ? c:f)<-.01f) flags|=1u<<k;
                }
                bins[i][j][l]=flags;
            }
        }
        bool visible(Point p) const {
            unsigned mask=bins[p.x>>5][p.y>>5][p.z>>5];
            if (mask==Outside) return false;
            while (mask) {
                unsigned k=__builtin_ctz(mask);
                if (x[p.x][k]+y[p.y][k]+z[p.z][k]<-.01f) return false;
                mask&=mask-1;
            }
            return true;
        }
    };
    // FQ02 replaces the unused baked lighting with top and bottom faces.
    // On FQ01 loads, reuse that scratch space once the last block is read.
    struct Surfaces {
        Clip clip;
        Horizontal spans[1024];
        Face faces[32768];
        uint16_t visible[MaxCells];
        Entry entries[MaxCells];
        Page pages[PageCount];
        unsigned draws;
    };
    static_assert(sizeof(Surfaces)<=49152*sizeof(Lighting));
    union {
        Lighting light[49152];
        Surfaces surfaces;
    };
    ViewKey projection;
    unsigned visibleCount;
    bool selected,streamValid,perspectiveView;
    unsigned radius16,vertical16;
    int depthSlice;
    static constexpr int AllDepths=__INT_MAX__;
    // reset() appends all authored cells in addition to the random grid.
    static_assert(MaxCells>=Depth*Height+sizeof(placed)/sizeof(*placed));
    Cell cells[MaxCells];
    uint16_t row[Height+1],pool[Donors],batch[MaxCells],positions[MaxCells];
    uint16_t indices[packed::IndexPage];
    uint32_t modelCount,faceCount,originals,capCount,count,seed;
    unsigned generated,changed;
    int freeze;
    bool clipped;

    bool read(FILE* file) {
        uint32_t header[5];
        if (fread(header,sizeof(header),1,file)!=1) return false;
        bool legacy=!memcmp(header,"FQ01",4);
        if (!legacy && memcmp(header,"FQ02",4)) return false;
        modelCount=header[1]; faceCount=header[2]; originals=header[3];
        capCount=legacy ? 0 : header[4];
        if (modelCount<Donors || modelCount>1024 || !faceCount || faceCount>40960 ||
            !originals || originals>1024 || !header[4] || header[4]>(legacy ? 49152u : 32768u)) return false;
        Color sunlight[4];
        if ((legacy && !packed::read(file,sunlight,sizeof(sunlight))) ||
            !packed::read(file,models,modelCount*sizeof(Model)) ||
            !packed::read(file,faces,faceCount*sizeof(Face)) ||
            !packed::read(file,placed,originals*sizeof(Original))) return false;
        if (legacy) {
            if (!packed::read(file,light,header[4]*sizeof(Lighting))) return false;
        } else if (!packed::read(file,surfaces.spans,modelCount*sizeof(Horizontal)) ||
                   !packed::read(file,surfaces.faces,capCount*sizeof(Face))) return false;
        unsigned n=0;
        for (unsigned i=0;i<modelCount;++i) {
            const auto* span=models[i].begin;
            if (span[0]!=n || span[4]<=n || span[4]>faceCount) return false;
            for (unsigned k=0;k<4;++k) if (span[k]>span[k+1]) return false;
            n=span[4];
        }
        if (n!=faceCount) return false;
        radius16=0;
        for (unsigned i=0;i<faceCount;++i) {
            const auto& f=faces[i];
            const int extents[]={f.a,f.c,f.z};
            for (int x : extents) {
                unsigned size=x<0 ? -x : x;
                if (radius16<size) radius16=size;
            }
            if (!f.valid()) return false;
        }
        n=0;
        for (unsigned i=0;i<originals;++i) {
            const auto& p=placed[i];
            if (p.at.x>=2*Width || p.at.y>=2*Height || p.at.z>=2*Depth ||
                p.at.q>=4 || p.model>=modelCount || p.light!=(legacy ? n : 0)) return false;
            auto* span=models[p.model].begin;
            n+=span[4]-span[0];
        }
        if (legacy && (n!=header[4] || !recoverSurfaces())) return false;
        n=0;
        for (unsigned i=0;i<modelCount;++i) {
            const auto* span=surfaces.spans[i].begin;
            if (span[0]!=n || span[1]<n || span[2]<span[1] || span[2]>capCount) return false;
            n=span[2];
        }
        if (n!=capCount) return false;
        vertical16=0;
        for (unsigned i=0;i<capCount;++i) {
            const auto& f=surfaces.faces[i];
            if (!f.valid()) return false;
            unsigned h=unsigned(abs(f.z));
            if (vertical16<h) vertical16=h;
        }
        for (unsigned k=0,j=0;k<packed::IndexPage;k+=6,j+=4) {
            indices[k]=indices[k+3]=j;
            indices[k+1]=j+1;
            indices[k+2]=indices[k+4]=j+2;
            indices[k+5]=j+3;
        }
        return true;
    }

    // Older SD imports have no horizontal UV islands. Sweep the front
    // and back walls on the trixel grid. This approximates open meshes
    // and samples a rim colour until the user imports the original faces.
    bool recoverSurfaces() {
        for (unsigned m=0;m<modelCount;++m) {
            const auto* span=models[m].begin;
            // Each bit is a Z sample. A few tiles rise one trixel above
            // the usual 16. Include one empty slice below and above.
            uint16_t solid[19][16]={};
            const Face* rim[2]={faces+span[0],faces+span[0]};
            for (unsigned side=0;side<4;++side) {
                for (unsigned j=span[side];j<span[side+1];++j) {
                    const auto& f=faces[j];
                    if (f.d>rim[0]->d) rim[0]=&f;
                    if (f.b<rim[1]->b) rim[1]=&f;
                    if (side&1) continue;
                    int x0=8+(side ? -f.c : f.a), x1=8+(side ? -f.a : f.c);
                    int z=8+(side ? -f.z : f.z);
                    if (x0<0 || x1>16 || z<0 || z>16 || f.b< -8 || f.d>9) return false;
                    for (int y=f.b;y<f.d;++y) for (int x=x0;x<x1;++x)
                        solid[y+9][x]^=uint16_t(0xffffu<<z);
                }
            }
            auto* offsets=surfaces.spans[m].begin;
            for (int side=0;side<2;++side) {
                offsets[side]=capCount;
                const auto& edge=*rim[side];
                uint16_t u=(edge.u0+edge.u1)/2;
                uint16_t v=side ? (31*edge.v1+edge.v0)/32 : (31*edge.v0+edge.v1)/32;
                for (int y=0;y<18;++y) {
                    uint16_t row[16];
                    for (int x=0;x<16;++x) row[x]=solid[y+side][x]&~solid[y+1-side][x];
                    for (int x=0;x<16;++x) while (row[x]) {
                        // Merge each contiguous Z run into adjacent X columns.
                        int z=__builtin_ctz(row[x]);
                        int end=z+__builtin_ctz(~(unsigned(row[x])>>z));
                        unsigned bits=(1u<<end)-(1u<<z);
                        int stop=x;
                        while (stop<16 && (row[stop]&bits)==bits) row[stop++]^=bits;
                        if (capCount==32768) return false;
                        surfaces.faces[capCount++]={int8_t(x-8),int8_t(side ? z-8 : 8-end),
                            int8_t(stop-8),int8_t(side ? end-8 : 8-z),int8_t(side ? 8-y : y-8),0,u,v,u,v};
                    }
                }
            }
            offsets[2]=capCount;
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
        selected=streamValid=false;
        surfaces.draws=0;
        depthSlice=AllDepths;
        visibleCount=0;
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

    bool sameView(const ViewKey& view,bool perspective) const {
        return selected && perspective==perspectiveView && !memcmp(&projection,&view,sizeof(view));
    }

    template<class Visible>
    void select(const ViewKey& view,Visible visible,bool perspective=false) {
        if (sameView(view,perspective)) return;
        projection=view;
        perspectiveView=perspective;
        selected=true;
        streamValid=false;
        visibleCount=0;
        // Orthographic updates need the immutable sources in RNG order.
        // Through the glasses the permutation is frozen, so cull at the
        // destination. A donor can be far outside the camera frustum.
        for (unsigned i=view.begin;i<view.end;++i) {
            const auto& p=cells[perspective ? cells[i].drawing : i].at;
            if (visible(p)) surfaces.visible[visibleCount++]=i;
        }
    }

    void update(Vec3 center,unsigned side,bool turning) {
        surfaces.draws=0;
        changed=0;
        unsigned far=0;
        for (unsigned j=0;j<visibleCount;++j) {
            unsigned i=surfaces.visible[j];
            auto& cell=cells[i];
            if (clean(cell.at,center,side,turning)) {
                if (cell.drawing!=i || cell.model!=original(cell)) ++changed;
                cell.model=original(cell);
                cell.drawing=i;
            } else if (!turning) {
                batch[far]=positions[far]=i;
                ++far;
            }
        }
        if (changed) streamValid=false;
        bool quiet=freeze-->=0;
        if (!quiet && random(100)<2) freeze=int(random(15));
        if (turning || !far || random(100)>=90) return;
        // A freeze still mutates a small subset. Shuffle the donor and its
        // display position independently, without reusing either in this pass.
        streamValid=false;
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

    static unsigned facing(Point p,Vec3 eye) {
        float dx=eye.x-(p.x+1)*.5f,dz=eye.z-(p.z+1)*.5f;
        return (dz>-.68f ? 1 : 0)|(dx>-.68f ? 2 : 0)|
               (dz<.68f ? 4 : 0)|(dx<.68f ? 8 : 0);
    }

    // The permutation stays frozen in first person. Keep already expanded
    // cells in GPU pages and stream only the indices in original cell order.
    // Place the page-local index lists after the vertex pages inside
    // the same room allocation. A contiguous stream can use all of it.
    static unsigned pageCount(unsigned capacity) {
        return capacity*sizeof(StreamVertex)/(PageSize*sizeof(StreamVertex)+packed::IndexPage*sizeof(uint16_t));
    }
    bool buildView(StreamVertex* dest,unsigned capacity,Vec3 eye) {
        unsigned limit=pageCount(capacity);
        if (!limit || limit>PageCount) return false;
        auto& s=surfaces;
        if (!s.draws) {
            memset(s.entries,0,count*sizeof(Entry));
            memset(s.pages,0,limit*sizeof(Page));
        }
        for (unsigned k=0;k<limit;++k) {
            s.pages[k].first=s.pages[k].used;
            s.pages[k].drawn=0;
        }
        unsigned page=0,total=0,begin=0;
        const float hmax=vertical16*(1.f/16);
        // Leave about one third of each page for newly visible faces.
        constexpr unsigned target=44000;
        // Keep donor ranges ordered. Reclaim stale slots inside the
        // current page without evicting later pages as the frustum grows.
        for (unsigned j=0;j<visibleCount;) {
            unsigned i=s.visible[j];
            const auto& cell=cells[i];
            if (cell.model==Missing) { ++j; continue; }
            auto& e=s.entries[i];
            if (e.page>page || s.pages[page].drawn>=target) {
                page=e.page>page ? e.page : page+1;
                if (page>=limit) return false;
                begin=j;
            }
            auto& block=s.pages[page];
            Point p=cells[cell.drawing].at;
            unsigned mask=facing(p,eye);
            float h=eye.y-(p.y+1)*.5f;
            // Beyond both extremes, moving the eye cannot change the cap set.
            float key=h>hmax ? hmax+1 : h< -hmax ? -hmax-1 : h;
            if (e.page!=page || e.mask!=mask || e.height!=key || e.epoch!=block.epoch) {
                auto* base=dest+page*PageSize;
                generated=block.used;
                clipped=false;
                emit(i,mask,base,PageSize);
                if (!clipped) emitHorizontal(i,eye.y,base,PageSize);
                if (clipped) {
                    if (!block.first || ++block.epoch==0) return false;
                    total-=block.drawn;
                    block.used=block.first=block.drawn=0;
                    j=begin;
                    continue;
                }
                e={key,uint16_t(block.used),uint16_t(generated-block.used),uint8_t(page),uint8_t(mask),block.epoch};
                block.used=generated;
            }
            block.drawn+=e.count;
            total+=e.count;
            ++j;
        }
        s.draws=page+1;
        generated=total;
        clipped=false;
        return true;
    }

    void writePage(unsigned page,uint16_t* list,unsigned& cursor) const {
        auto* out=reinterpret_cast<unsigned char*>(list);
        const auto& s=surfaces;
        while (cursor<visibleCount) {
            unsigned i=s.visible[cursor];
            if (cells[i].model==Missing) { ++cursor; continue; }
            const auto& e=s.entries[i];
            if (e.page>page) break;
            ++cursor;
            // Two little-endian indices per word, same winding as indices[].
            uint32_t base=e.start*0x10001u;
            for (unsigned k=0;k<e.count;k+=4,base+=0x40004u,out+=12) {
                uint32_t quad[]={base+0x10000u,base+2u,base+0x30002u};
                memcpy(__builtin_assume_aligned(out,4),quad,sizeof(quad));
            }
        }
    }

    bool cacheView(StreamVertex* dest,unsigned capacity,Vec3 eye) {
        if (buildView(dest,capacity,eye)) return true;
        // Large camera changes can strand space in early pages. Retry
        // contiguously before falling back to the full streaming buffer.
        if (!surfaces.draws) return false;
        surfaces.draws=0;
        return buildView(dest,capacity,eye);
    }

    // Stream aligned words instead of separate halfword stores on ARM11.
    static uint32_t pair(uint16_t lo,uint16_t hi) {
        return uint32_t(lo)|(uint32_t(hi)<<16);
    }
    static void put(StreamVertex* out,uint32_t xy,uint32_t zw,uint32_t uv) {
        const uint32_t words[]={xy,zw,uv};
        static_assert(sizeof(words)==sizeof(StreamVertex));
        memcpy(__builtin_assume_aligned(out,4),words,sizeof(words));
    }

    // Each wall varies on one horizontal axis only. Specialise the
    // loop per direction to avoid multiplications by zero on ARM11.
    template<unsigned face>
    static void wall(Point p,const Face* in,unsigned count,StreamVertex* out) {
        constexpr int ax=face&1 ? 0 : face ? -4 : 4;
        constexpr int az=face&1 ? (face==1 ? -4 : 4) : 0;
        const int cx=(p.x+1)*32,cy=(p.y+1)*32,cz=(p.z+1)*32;
        for (unsigned i=0;i<count;++i,out+=4) {
            const auto& f=in[i];
            int x=cx-az*f.z,z=cz+ax*f.z;
            int16_t xa=x+ax*f.a,xc=x+ax*f.c,za=z+az*f.a,zc=z+az*f.c;
            int16_t yb=cy+4*f.b,yd=cy+4*f.d;
            const auto left=pair(za,64),right=pair(zc,64);
            put(out,pair(xa,yb),left,pair(f.u0,f.v1));
            put(out+1,pair(xc,yb),right,pair(f.u1,f.v1));
            put(out+2,pair(xc,yd),right,pair(f.u1,f.v0));
            put(out+3,pair(xa,yd),left,pair(f.u0,f.v0));
        }
    }

    // Expand camera-facing trixel quads once into the unused part of the
    // resident mesh. Both eyes submit those same vertex pages.
    void emit(unsigned index,unsigned mask,StreamVertex* dest,unsigned capacity) {
        const auto& cell=cells[index];
        if (cell.model==Missing) return;
        Point p=cells[cell.drawing].at;
        auto& m=models[cell.model];
        // The original bypasses the light-map pass for QUANTUM.
        for (unsigned s=0;s<4;++s) {
            unsigned face=(s+p.q)&3;
            if (!(mask&(1u<<face))) continue;
            unsigned first=m.begin[s],count=m.begin[s+1]-first;
            unsigned room=(capacity-generated)/4;
            if (count>room) { clipped=true; count=room; }
            switch (face) {
                case 0: wall<0>(p,faces+first,count,dest+generated); break;
                case 1: wall<1>(p,faces+first,count,dest+generated); break;
                case 2: wall<2>(p,faces+first,count,dest+generated); break;
                case 3: wall<3>(p,faces+first,count,dest+generated); break;
            }
            generated+=count*4;
            if (clipped) return;
        }
    }

    void emitHorizontal(unsigned index,float eyeY,StreamVertex* dest,unsigned capacity) {
        const auto& cell=cells[index];
        if (cell.model==Missing) return;
        const auto p=cells[cell.drawing].at;
        const auto* span=surfaces.spans[cell.model].begin;
        const int cx=(p.x+1)*32,cy=(p.y+1)*32,cz=(p.z+1)*32;
        // The top face has local Z=-b and the bottom Z=b. A quarter
        // turn exchanges the world axes, retaining the original winding.
        bool odd=p.q&1;
        int ax=p.q<2 ? 4 : -4;
        float height=eyeY*64-cy;
        const unsigned room=(capacity-generated)/4;
        StreamVertex* out=dest+generated;
        unsigned n=0;
        for (int side=0;side<2;++side) {
            int sign=side ? -1 : 1;
            float facing=sign*height;
            int bx=-sign*ax;
            for (unsigned j=span[side];j<span[side+1];++j) {
                const auto& f=surfaces.faces[j];
                if (facing<4*f.z) continue;
                if (n==room) { clipped=true; break; }
                int16_t y=cy+4*sign*f.z;
                int a=ax*f.a,c=ax*f.c,b=bx*f.b,d=bx*f.d;
                int x0=odd ? cx+b : cx+a,x1=odd ? cx+d : cx+c;
                int z0=odd ? cz-a : cz+b,z1=odd ? cz-c : cz+d;
                auto left=pair(x0,y),right=pair(x1,y),near=pair(z0,64),far=pair(z1,64);
                put(out,left,near,pair(f.u0,f.v1));
                put(out+1,odd ? left : right,odd ? far : near,pair(f.u1,f.v1));
                put(out+2,right,far,pair(f.u1,f.v0));
                put(out+3,odd ? right : left,odd ? near : far,pair(f.u0,f.v0));
                out+=4;
                ++n;
            }
        }
        generated+=n*4;
    }
};
} // namespace fez::quantum
