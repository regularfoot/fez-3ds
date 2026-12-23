#pragma once
#include "horizontal.hpp"

namespace fez::horizontal {
// Unused tail of the exterior vertex buffer while looking around. Keep
// the game's submission order (including coplanar details), but let many
// differently lit models share one draw. Larger rooms and moving viewpoints
// can always use the compact instanced mesh instead.
struct LookMesh {
    static constexpr unsigned Page=PageSize/4;
    struct Span { uint16_t owner,page; uint32_t first,count; };
    static constexpr unsigned MaxSpans=1024;
    Span* spans=nullptr;
    unsigned* locations=nullptr;
    uint16_t* indices=nullptr;
    unsigned model=0,item=0,end=0,limit=0,moving=0;
    unsigned groups=0,used=0;
    float height=0;
    bool complete=false;

    void plan(const Header& h,const Data& data,Vertex* pool,unsigned occupied,
              unsigned capacity,float head) {
        *this={};
        if (occupied>capacity || capacity>Page*PageCount*4u) return;
        // Slots are in absolute quad units, but each index is page-local.
        // Leave the active VBO and its last ARM cache line untouched.
        unsigned first=((occupied+3u)&~3u)/4u;
        uint64_t tail=uint64_t(capacity)*sizeof(Vertex);
        uint64_t meta=h.placements*sizeof(unsigned)+MaxSpans*sizeof(Span);
        meta=(meta+63u)&~uint64_t(63);
        if (64ull*first+meta>=tail) return;
        height=head;
        auto* base=reinterpret_cast<unsigned char*>(pool)+first*64u;
        locations=reinterpret_cast<unsigned*>(base);
        spans=reinterpret_cast<Span*>(locations+h.placements);
        end=first+unsigned(meta/64);
        unsigned cursor=end;
        for (unsigned i=0;i<h.models;++i) {
            const auto& m=data.models[i];
            float plane=head*64+(m.up ? 17-m.lo[1] : -17-m.hi[1]);
            for (unsigned k=m.first;k<m.first+m.count;++k) {
                const auto& q=data.placements[k];
                if (!q.owner && (m.up ? q.y>plane : q.y<plane)) {
                    locations[k]=~0u;
                    continue;
                }
                if ((cursor%Page)+m.quads>Page) cursor+=(Page-cursor%Page);
                if (q.owner) moving+=m.quads;
                locations[k]=cursor;
                cursor+=m.quads;
                limit+=m.quads;
                if (64ull*cursor+12ull*limit>tail) return;
            }
        }
        if (limit) indices=reinterpret_cast<uint16_t*>(pool+cursor*4);
    }

    // Fill a bounded slice per frame during the dolly. Rebuild positions
    // on the same 1/64 grid as the regular mesh. Normals and UVs are baked.
    void advance(const Header& h,const Data& data,const Palette& palette,
                 const Vertex* source,Vertex* dest,unsigned budget) {
        if (!indices || complete) return;
        while (model<h.models) {
            const auto& m=data.models[model];
            while (item<m.first+m.count) {
                unsigned start=locations[item];
                if (start==~0u) { ++item; continue; }
                if (!budget) return;
                budget=m.quads<budget ? budget-m.quads : 0;
                const auto& q=data.placements[item++];
                const auto* src=source+4*m.start;
                auto* out=dest+4*start;
                unsigned color=palette.colors[q.color[0]];
                for (unsigned i=0;i<m.quads*4u;++i) {
                    int x=src[i].x+q.x,y=src[i].y+q.y,z=src[i].z+q.z;
                    if (x<-32768 || x>32767 || y<-32768 || y>32767 || z<-32768 || z>32767) {
                        indices=nullptr;
                        return;
                    }
                    out[i]={int16_t(x),int16_t(y),int16_t(z),64,src[i].u,src[i].v,
                            uint8_t(color),uint8_t(color>>8),uint8_t(color>>16),255};
                }
                end=start+m.quads;
            }
            ++model;
        }
        complete=true;
    }
    bool begin(float eye) {
        groups=used=0;
        return complete && fabsf(eye-height)<=.25f;
    }
    bool append(unsigned k,unsigned owner,unsigned n,const uint16_t* pageIndices) {
        unsigned start=locations[k];
        if (start==~0u || n>limit-used) return false;
        unsigned page=start/Page;
        if (!groups || spans[groups-1].owner!=owner || spans[groups-1].page!=page) {
            if (groups==MaxSpans) return false;
            spans[groups++]={uint16_t(owner),uint16_t(page),used,0};
        }
        spans[groups-1].count+=n;
        // Inline the frequent single-quad copy on ARM11.
        auto* dst=indices+used*6;
        const auto* src=pageIndices+(start%Page)*6;
        if (n==1) memcpy(dst,src,6*sizeof(uint16_t));
        else memcpy(dst,src,n*6*sizeof(uint16_t));
        used+=n;
        return true;
    }
};
} // namespace fez::horizontal

