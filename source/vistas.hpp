#pragma once
#include "packed.hpp"

namespace fez::distant {
// The authored position is relative to the source volume and the return
// volume. Only the half-speed camera motion and world water level vary.
struct Face {
    uint32_t side,flags,end;
    float along,height,water,halfWidth,halfHeight;
    bool waterLocked() const { return flags&1; }
    bool ocean() const { return flags&4; }
    Vec3 center(Vec3 camera,float zoom,float tide,float distance) const {
        auto n=Room::unproject(side,0,0,1);
        float x=along+.5f*(camera.x*n.z-camera.z*n.x);
        float y=height+(waterLocked() ? .75f*tide :
                        .5f*camera.y+(1/zoom-.5f)*(flags&2 ? -1 : 1));
        return Room::unproject(side,x,y,camera.x*n.x+camera.z*n.z-distance);
    }
    // Match the projected return door, not the centre of the thumbnail.
    // The two doors can face different compass directions. Solve for the
    // source camera using the same half-speed parallax as center(). Water
    // locked planes instead stay at a fixed height as the camera moves.
    Vec3 focus(const Game& g) const {
        const auto& door=g.room().doors[g.portal];
        const auto& dest=g.levels[door.target];
        const auto& h=dest.info;
        const auto& exit=dest.doors[dest.entrance(door.targetDoor)];
        float x=Room::across(exit.side,{h.width*.5f,0,h.depth*.5f});
        float dx=(x-exit.center())*.25f;
        float dy=(h.height*.5f-exit.bottom-.5f-4/g.faraway.end)*.25f;
        auto p=center(g.camera,float(g.room().zoom()),g.history.waterOffset(),0);
        float u=Room::across(side,g.camera);
        auto goal=Room::unproject(side,2*(Room::across(side,p)-dx)-u,
            g.camera.y+(waterLocked() ? 1 : 2)*(p.y-g.camera.y-dy),Room::depth(side,g.camera));
        return mix(g.camera,goal,g.faraway.pan());
    }
};
static_assert(sizeof(Face)==32,"FV01 face");

struct Page {
    static constexpr unsigned Capacity=4608,Bytes=512*512*2;
    uint32_t count=0,vertices=0,bytes=0,alpha=0;
    Face faces[4]{};
    const Face* forSide(unsigned side) const {
        for (unsigned i=0;i<count;++i) if (faces[i].side==side) return faces+i;
        return nullptr;
    }
    bool read(FILE* file,Vertex* data,void* pixels) {
        uint32_t head[4]{};
        if (fread(head,sizeof(head),1,file)!=1) return false;
        count=head[0]; vertices=head[1]; bytes=head[2]; alpha=head[3];
        if (!count || count>4 || !vertices || vertices>Capacity || !bytes ||
            bytes>Bytes || bytes%128 || alpha>1 ||
            fread(faces,sizeof(Face),count,file)!=count) return false;
        unsigned prev=0;
        for (unsigned i=0;i<count;++i) {
            const auto& f=faces[i];
            if (f.side>3 || f.flags>7 || f.end<=prev || f.end%6 || f.end>vertices ||
                !isfinite(f.along+f.height+f.water+f.halfWidth+f.halfHeight) ||
                f.halfWidth<=0 || f.halfWidth>32 || f.halfHeight<=0 || f.halfHeight>32) return false;
            prev=f.end;
        }
        return prev==vertices && packed::read(file,data,vertices*sizeof(Vertex)) &&
               packed::read(file,pixels,bytes);
    }
};

struct Index {
    uint32_t offset[LocationCount+1]{};
    bool has(unsigned i) const {
        return i<LocationCount && offset[i]!=offset[i+1];
    }
    bool read(FILE* file) {
        uint32_t h[2]{};
        if (!file || fread(h,sizeof(h),1,file)!=1 || h[0]!=0x31305646 || h[1]!=LocationCount ||
            fread(offset,sizeof(offset),1,file)!=1 || offset[0]!=sizeof(h)+sizeof(offset) ||
            fseek(file,0,SEEK_END) || ftell(file)!=long(offset[LocationCount])) return false;
        for (unsigned i=0;i<LocationCount;++i)
            if (offset[i]>offset[i+1]) return false;
        return true;
    }
    bool load(FILE* file,unsigned i,Page& page,Vertex* vertices,void* pixels) const {
        return file && has(i) && !fseek(file,offset[i],SEEK_SET) &&
               page.read(file,vertices,pixels) && ftell(file)==long(offset[i+1]);
    }
};
} // namespace fez::distant
