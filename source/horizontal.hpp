#pragma once
#include "packed.hpp"
#include <string.h>

namespace fez::horizontal {
constexpr unsigned Slots=32,MaxModels=1024,MaxPlacements=50000,MaxQuads=20699;
// Draw-only tag, never stored in the placement table. Zero still denotes
// a static placement for transforms, visibility and the retained mesh.
constexpr uint16_t Scenery=0xffff;
constexpr float SurfaceBias=1.f/1024;
struct Model {
    int16_t lo[3],hi[3];
    uint16_t start,quads,first,count;
    uint8_t copies,up;
    uint16_t visible; // Runtime count, initially zero padding in FZVIEW01.
    uint16_t staticTag() const {
        // Triles fit inside the unit cube centred on their placement.
        // Larger art can sit exactly on top of them, e.g. the village
        // summit covers nine individual tops with one 5x5 grass face.
        for (int i=0;i<3;++i)
            if (lo[i]<-32 || hi[i]>32) return Scenery;
        return Static;
    }
};
struct Placement {
    int16_t x,y,z;
    uint16_t owner;
    uint8_t color[4];
    // After palette construction byte zero indexes the original RGB.
    // Reuse two bytes for the per-model list shared by both eye draws.
    uint16_t selected() const { uint16_t k;memcpy(&k,color+2,2);return k; }
    void select(uint16_t k) { memcpy(color+2,&k,2); }
};
struct Data {
    Model models[MaxModels];
    Placement placements[MaxPlacements];
};
struct Header {
    uint32_t models,placements,quads,total;
};
struct Entry { uint32_t offset,length,checksum; };
struct Palette {
    // At most 22 distinct lighting values across all 109 outdoor sets.
    uint32_t colors[Slots]{};
    unsigned size=0;
    bool build(const Header& h,Data& data) {
        size=0;
        for (unsigned i=0;i<h.placements;++i) {
            auto& p=data.placements[i];
            uint32_t rgb=uint32_t(p.color[0])|(uint32_t(p.color[1])<<8)|(uint32_t(p.color[2])<<16);
            unsigned k=0;
            while (k<size && colors[k]!=rgb) ++k;
            if (k==size) {
                if (size==Slots) return false;
                colors[size++]=rgb;
            }
            p.color[0]=uint8_t(k);
        }
        return true;
    }
};
static_assert(sizeof(Model)==24 && sizeof(Placement)==12 && sizeof(Entry)==12,"view bundle layout");

// A room has either a full six-sided indoor mesh or a supplemental
// horizontal mesh. Every face comes from the owner's original content.
inline bool locate(FILE* f,unsigned location,Entry& entry) {
    char magic[8];
    if (location>=LocationCount || fseek(f,0,SEEK_SET)!=0 ||
        fread(magic,1,8,f)!=8 || memcmp(magic,"FZVIEW01",8)!=0 ||
        fseek(f,location*sizeof(Entry),SEEK_CUR)!=0 || fread(&entry,sizeof(entry),1,f)!=1) return false;
    if (!entry.offset) return !entry.length && !entry.checksum;
    return entry.offset>=8+LocationCount*sizeof(Entry) && entry.length>=sizeof(Header) &&
        uint64_t(entry.offset)+entry.length<=256u*1024*1024 && fseek(f,entry.offset,SEEK_SET)==0;
}

inline bool read(FILE* f,const Entry& entry,Header& h,Data& data,Vertex* vertices,void* pixels,unsigned bodies) {
    if (fread(&h,sizeof(h),1,f)!=1 || !h.models || h.models>MaxModels ||
        !h.placements || h.placements>MaxPlacements || !h.quads || h.quads>MaxQuads ||
        !packed::read(f,data.models,h.models*sizeof(Model)) ||
        !packed::read(f,data.placements,h.placements*sizeof(Placement)) ||
        !packed::read(f,vertices,h.quads*4*sizeof(Vertex)) ||
        !packed::read(f,pixels,512*512*4) || ftell(f)!=long(entry.offset+entry.length)) return false;
    unsigned previous=0,next=0,total=0;
    for (unsigned i=0;i<h.models;++i) {
        const auto& m=data.models[i];
        unsigned end=m.start+unsigned(m.quads)*m.copies;
        if (m.start<previous || !m.quads || !m.count || !m.copies || m.copies>Slots ||
            m.copies>m.count || end>h.quads || (end-1)/(PageSize/4)!=m.start/(PageSize/4) ||
            m.up>1 || m.first!=next || next+m.count>h.placements) return false;
        for (int j=0;j<3;++j) if (m.lo[j]>m.hi[j]) return false;
        // W selects an address in two arrays of 32 shader uniforms.
        for (unsigned j=0;j<m.copies;++j) {
            const auto* p=vertices+4*(m.start+j*m.quads);
            for (unsigned k=0;k<4u*m.quads;++k) if (p[k].w!=int(j)) return false;
        }
        next+=m.count;
        previous=end;
        total+=unsigned(m.count)*m.quads;
    }
    for (unsigned i=0;i<h.placements;++i) {
        auto tag=data.placements[i].owner;
        if (tag==Scenery || tag>=Dynamic+bodies) return false;
    }
    return previous==h.quads && next==h.placements && total==h.total;
}
} // namespace fez::horizontal
