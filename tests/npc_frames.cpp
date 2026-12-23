// Stream the NPC animation rectangles through the same level loader and
// texture decoder as the handheld. Nothing from the original PAK is needed here.
#include "packed.hpp"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

using namespace fez;
namespace {
constexpr const char* assets[]={
#define LEVEL(id,file,asset,name) #asset,
#include "levels.inc"
#undef LEVEL
};
unsigned pixel(unsigned x,unsigned y,unsigned stride) {
    unsigned addr=(y/8*stride+x/8)*64;
    for (unsigned j=0;j<3;++j) addr+=(((x>>j)&1)+2*((y>>j)&1))<<(2*j);
    return addr;
}
void dump(const Room& room,const std::vector<uint32_t>& atlas,unsigned action,unsigned clip) {
    auto count=room.clips[clip].count;
    std::printf("C %u %u\n",action,count);
    for (unsigned i=0;i<count;++i) {
        const auto& f=room.frame(clip,i);
        std::printf("F %u %u %.9g\n",f.w,f.h,f.seconds);
        for (unsigned y=f.y;y<f.y+f.h;++y)
            for (unsigned x=f.x;x<f.x+f.w;++x) {
                unsigned addr=pixel(x,y,room.info.atlas/8);
                assert(addr<atlas.size());
                uint32_t color=atlas[addr];
                for (int shift=24;shift>=0;shift-=8) std::putchar((color>>shift)&255);
            }
    }
    std::printf("T");
    for (unsigned t=0; t*Tick<room.length(clip);++t)
        std::printf(" %u",room.atTime(clip,t*Tick));
    std::putchar('\n');
}
}

int main(int argc,char** argv) {
    if (argc!=2) return 2;
    std::string root=std::string(argv[1])+"/";
    for (unsigned l=0;l<LocationCount;++l) {
        std::string name=sceneFiles[l];
        Room room;
        auto* f=std::fopen((root+name+".bin").c_str(),"rb");
        if (!f || !room.read(f) || room.info.location!=l) return 1;
        std::fclose(f);
        std::printf("L %s\n",assets[l]);
        unsigned fly=0,land=0,takeoff=0,call=0;
        for (unsigned i=0;i<room.info.sprites;++i) {
            const auto& s=room.sprites[i];
            if (s.type!=EffectSprite) continue;
            if (s.id==17) { fly=s.idle; takeoff=s.walk; land=s.talk; }
            if (s.id==18) call=s.idle;
        }
        if (!room.profileCount() && !fly) continue;
        f=std::fopen((root+(l ? name+"-" : "")+"atlas.bin").c_str(),"rb");
        std::vector<uint32_t> atlas(room.info.atlas*room.info.atlas);
        if (!f || !packed::read(f,atlas.data(),atlas.size()*4)) return 1;
        std::fclose(f);
        for (unsigned i=0;i<room.info.sprites;++i) {
            const auto& s=room.sprites[i];
            if (s.type!=Npc) continue;
            unsigned trigger=0,effect=0;
            float dy=0;
            if (s.patrol()) {
                const auto& k=room.profiles[s.patrol()-1];
                trigger=k.soundAction;
                effect=k.sound;
                dy=k.dy;
            }
            std::printf("N %u %u %u %u %u %u %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n",
                        s.npc(),s.actor(),s.voice(),unsigned(s.animal()),trigger,effect,
                        s.speed,s.pos.x,s.pos.y,s.pos.z,s.dx,dy,s.dz);
            if (s.owl()) {
                for (unsigned clip:{fly,land,takeoff,call}) assert(clip);
                dump(room,atlas,1,s.idle);
                dump(room,atlas,2,call);
                if (s.talk!=s.idle) dump(room,atlas,6,s.talk);  // Roosting owls have no dialogue.
                dump(room,atlas,10,takeoff);
                dump(room,atlas,11,fly);
                dump(room,atlas,12,land);
            } else {
                const auto& clips=room.profiles[s.patrol()-1].clip;
                for (unsigned a=1;a<=NpcClips::Land;++a) if (clips[a]) dump(room,atlas,a,clips[a]);
            }
        }
        if (std::ferror(stdout)) return 1;
    }
}
