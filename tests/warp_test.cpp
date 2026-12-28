#include "world_fixture.hpp"
#include "portals.hpp"
#include "checksum.hpp"
#include "audio.hpp"
#include <vector>
#include <set>

namespace {
using W=LesserWarp;
constexpr unsigned hubs[]={Nature,AreaGraveyardGate,AreaSewerHub,IndustrialHub,AreaZuCityRuins};
void atlas(const char* root) {
    auto* f=std::fopen((std::string(root)+"/portals.bin").c_str(),"rb");
    GateAtlas bank{};
    std::vector<uint8_t> pixels(512*512*4);
    assert(f && bank.read(f,pixels.data()));
    std::fclose(f);
    unsigned samples=0,skipped=0;
    for (unsigned l=0;l<GateImageCount;++l) {
        const auto& layer=bank.layers[l];
        std::vector<uint8_t> original(4*layer.w*layer.h);
        unsigned visited=0;
        bank.draw(l,-1,-1,layer.w+3,layer.h+8,false,
                  [&](int x,int y,int right,int bottom,int u,int v) {
            for (int j=y;j<bottom;++j) for (int i=x;i<right;++i) {
                unsigned a=i-x+u,b=j-y+v;
                assert(a<512 && b<512);
                unsigned offset=(b/8*64+a/8)*64+(a&1)+2*(b&1)+2*(a&2)+4*(b&2)+4*(a&4)+8*(b&4);
                for (int c=0;c<4;++c)
                    original[4*(j*layer.w+i)+c]=pixels[4*offset+3-c];
                ++visited;
            }
        });
        assert(visited==layer.w*layer.h && crc32(original.data(),original.size())==layer.checksum);
        samples+=visited;
        // The render path may omit only entirely transparent tiles. Check
        // alpha in the independently decoded image, including narrow skies.
        std::vector<uint8_t> drawn(layer.w*layer.h);
        bank.draw(l,0,0,layer.w,layer.h,false,
                  [&](int x,int y,int right,int bottom,int,int) {
            bool visible=false;
            for (int j=y;j<bottom;++j) for (int i=x;i<right;++i) {
                unsigned index=j*layer.w+i;
                assert(!drawn[index]);
                drawn[index]=1;
                visible|=original[index*4+3]!=0;
            }
            assert(visible);
        },true);
        for (unsigned i=0;i<drawn.size();++i) if (!drawn[i]) {
            assert(original[i*4+3]==0);
            ++skipped;
        }
        float area=0;
        bank.draw(l,-37.5f,-28.25f,22.5f,30.5f,true,
                  [&](float x,float y,float right,float bottom,float u,float v) {
            assert(u>=0 && u+right-x<=512 && v>=0 && v+bottom-y<=512);
            int ix=(int(floorf(x))%layer.w+layer.w)%layer.w;
            int iy=(int(floorf(y))%layer.h+layer.h)%layer.h;
            unsigned tile=bank.lookup(layer,ix,iy);
            assert(u==16*(tile%32)+ix%16+(x-floorf(x)));
            assert(v==16*(tile/32)+iy%16+(y-floorf(y)));
            area+=(right-x)*(bottom-y);
        });
        assert(area==60*58.75f);
    }
    assert(skipped && skipped<samples);
    std::printf("OK: %u gate textures, %u original texels, %u transparent texels culled and wrapped edges\n",
                GateImageCount,samples,skipped);
}

void settle(unsigned dest,unsigned view,bool major) {
    bool hidden=false,white=false,dark=false,arrival=false;
    unsigned tick=0;
    for (;tick<1000 && g.warp.travelling;++tick) {
        assert(!g.canRotate());
        hidden|=g.warp.hidden();
        white|=g.warp.white>.9f;
        dark|=g.warp.black>.98f;
        arrival|=g.warp.phase==W::Arriving;
        Input input{};input.turn=1;input.jump=true;
        g.tick(input);
    }
    if (g.location!=dest || g.room().side!=view || !hidden || !white || !dark || !arrival ||
        tick>=999 || g.falls || !g.known(dest)) {
        std::fprintf(stderr,"warp %s to %s on side %u/%u t%u hidden%d white%d dark%d arrival%d\n",
            sceneFiles[g.location],sceneFiles[dest],g.room().side,view,tick,hidden,white,dark,arrival);
        std::abort();
    }
    assert(g.transitions==1 && g.warp.phase==W::Down && !g.warp.white && !g.warp.black);
    if (major) assert(tick>=588 && tick<=593);
    for (int n=0;n<45;++n) g.tick({});
    if (!g.player.grounded || g.falls || g.player.sinking || g.player.background) {
        std::fprintf(stderr,"unsafe arrival in %s side %u, %.2f %.2f %.2f g%d falls%u rear%d\n",
            sceneFiles[g.location],view,g.player.pos.x,g.player.pos.y,g.player.pos.z,
            g.player.grounded,g.falls,g.player.background);
        std::abort();
    }
    Save save{};
    save.capture(g);
    save.restore(g);
    assert(g.location==dest && g.room().side==view && g.known(dest) && !g.warp.travelling);
}
void place(unsigned l,unsigned side) {
    g.newGame();
    begin(l);
    g.progress.visit(l);
    auto& r=g.room();
    r.side=side;
    auto c=r.gatePanel();
    g.player.pos=r.point(r.across(c),c.y-(r.hubGate()?2:0),r.depth(c)+2);
    g.player.grounded=true;
    g.markGround();
}
void hubsTest() {
    unsigned cases=0;
    for (unsigned src=0;src<5;++src) {
        std::set<unsigned> targets;
        for (unsigned side=0;side<4;++side) {
            place(hubs[src],side);
            unsigned dest=hubs[src==side ? 4 : side];
            assert(g.room().hubGate() && dest!=g.location);
            Input enter{};
            enter.climb=1;
            if (dest!=Nature) {
                assert(g.warpDestination(side)==LocationCount);
                assert(!g.warpStep(enter,Tick) && !g.warp.travelling);
            }
            for (auto h:hubs) g.progress.visit(h);
            assert(g.warpDestination(side)==dest);
            assert(!g.warpStep({},Tick));
            g.player.grounded=false;
            assert(!g.warpStep(enter,Tick));
            g.player.grounded=true;
            assert(!g.warpStep(enter,Tick)); // Up must be pressed again
            assert(!g.warpStep({},Tick));
            g.tick(enter);
            assert(g.warp.travelling && g.warp.major && g.player.clip==WarpPose);
            targets.insert(g.warp.destination);
            settle(dest,src<4 ? src : 0,true);
            for (auto h:hubs) assert(g.known(h));
            ++cases;
        }
        assert(targets.size()==4);
    }
    std::printf("OK: five gates, %u directed journeys, discovery, fades, landing, save and reload\n",cases);
}
void pipesTest() {
    using P=PipeRide;
    unsigned volumes=0;
    for (auto& level:g.levels)
        for (unsigned j=0;j<level.info.tunnels;++j) volumes+=level.tunnels[j].pipe();
    assert(volumes==2);
    for (unsigned side=0;side<4;++side) {
        g.newGame();
        begin(AreaWell2);
        g.room().side=side;
        auto& p=g.player;
        p.pos={14.5f,41.5f,15.4375f};
        p.grounded=true;
        g.markGround();
        for (unsigned leg=0;leg<2;++leg) {
            unsigned start=g.soundSequence;
            unsigned dest=leg ? AreaWell2 : AreaSewerStart;
            Input in{};
            in.climb=leg ? 1 : -1;
            if (leg) {
                for (int n=0;n<10;++n) g.tick(in);
                assert(g.pipe.phase==P::Off);
                in.jump=true;
                in.jumpHeld=true;
            }
            for (int n=0;n<100 && g.pipe.phase==P::Off;++n) {
                g.tick(in);
                in.jump=false;
            }
            if (g.pipe.phase!=P::Intake) {
                std::fprintf(stderr,"No pipe side%u leg%u pos %.3f,%.3f,%.3f on%d ceil%d clip%d\n",
                    side,leg,p.pos.x,p.pos.y,p.pos.z,p.grounded,p.ceiling,p.clip);
                std::abort();
            }
            unsigned ticks=1;
            bool fading=false,black=false,exit=false;
            bool clipped[2]{},hidden=false;
            while (g.pipe.phase!=P::Off && ticks<260) {
                assert(g.cinematic() && !g.canRotate());
                const bool floor=g.location==AreaWell2;
                assert(g.pipe.above()==floor);
                // World-space edges of WELLAO and SEWER_OUTAO, independent of
                // the invisible blocks which start the ride.
                const float rim=floor ? 41.5f : 28.5f;
                float top=0,bottom=1;
                const float h=g.room().frame(p.clip,p.frameIndex).h/16.f;
                const float low=floor ? fmaxf(p.pos.y,rim) : p.pos.y;
                const float high=floor ? p.pos.y+h : fminf(p.pos.y+h,rim);
                bool visible=g.pipe.crop(p.pos.y,h,top,bottom);
                assert(visible==(low<high));
                if (visible) {
                    assert(fabsf(p.pos.y+(1-bottom)*h-low)<.0001f);
                    assert(fabsf(p.pos.y+(1-top)*h-high)<.0001f);
                    if (bottom-top<1) clipped[floor]=true;
                } else hidden=true;
                if (g.pipe.phase==P::FadeOut) fading|=g.pipe.black>0 && g.pipe.black<1;
                if (g.pipe.phase==P::FadeIn) black|=g.pipe.black==1 && g.location==dest;
                exit|=g.pipe.phase==P::Exit;
                g.tick({});
                ++ticks;
            }
            assert(fading && black && exit && ticks>=196 && ticks<=245 && !g.pipe.black);
            assert(clipped[0] && clipped[1] && hidden);
            bool enter=false,out=false;
            for (unsigned k=start;k<g.soundSequence;++k) {
                auto id=g.sounds[k%Game::CueCapacity].id;
                enter|=id==audio::Sound::PipeDown;
                out|=id==audio::Sound::PipeUp;
            }
            assert(enter && out && g.pipe.landing);
            for (int n=0;n<60;++n) g.tick({});
            if (g.location!=dest || g.room().side!=side || g.pipe.landing || !p.grounded ||
                g.falls || p.sinking || p.background || !g.known(dest)) {
                std::fprintf(stderr,"Unsafe pipe side%u leg%u at %s.%u %.2f,%.2f,%.2f g%d landing%d rear%d falls%u\n",
                    side,leg,sceneFiles[g.location],g.room().side,p.pos.x,p.pos.y,p.pos.z,
                    p.grounded,g.pipe.landing,p.background,g.falls);
                std::abort();
            }
            Save s{};
            s.capture(g);
            s.restore(g);
            assert(g.location==dest && g.room().side==side && g.pipe.phase==P::Off);
        }
    }
    std::puts("OK: 8 pipe rides, ceiling jump, both pipe rims, fades, both sounds, landing and restore");
}
void lesserTest() {
    unsigned cases=0,locked=0;
    for (unsigned l=0;l<LocationCount;++l) {
        auto& r=g.levels[l];
        if (!r.lesserGate()) continue;
        for (unsigned side=0;side<4;++side) {
            place(l,side);
            Input enter{};enter.climb=1;
            if (!g.warpStep(enter,Tick)) ++locked;
            place(l,side);
            g.progress.collected[l]=(1u<<r.info.items)-1;
            g.recount();
            g.tick(enter);
            assert(g.warp.travelling && !g.warp.major);
            settle(r.warpTarget,side,false);
            ++cases;
        }
    }
    assert(cases==72 && locked>0);
    std::printf("OK: %u lesser gates on all four sides, %u guarded approaches\n",cases/4,locked);
}
}
int main(int argc,char** argv) {
    assert(argc==2);
    atlas(argv[1]);
    load(argv[1]);
    hubsTest();
    lesserTest();
    pipesTest();
}
