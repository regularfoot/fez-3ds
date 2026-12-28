#include "world_fixture.hpp"
#include "checksum.hpp"
#include "audio.hpp"
#include <vector>
#include <set>
#include <cstring>

namespace {
using namespace fez;

void planes() {
    unsigned planes=0,repeat=0,cross=0,wet=0,giant=0,stretched=0,animated=0,faces=0,quads=0;
    for (const auto& r:g.levels) {
        unsigned count=0;
        for (unsigned j=0;j<r.info.sprites;++j) {
            const auto& s=r.sprites[j];
            if (s.type!=Decoration) continue;
            const auto& p=r.planes[s.id>>24];
            assert((s.id>>24)==count++ && s.dx>0 && s.dz>0 && s.speed>0);
            if (p.actor()==79) {
                ++giant;
                assert(s.dx==6 && s.speed==2);
                assert(s.pos.z==10 && p.rotation[1]==1 && p.rotation[3]==0);
                auto at=Cascade::streamOrigin(s.pos,{0,0,-1});
                assert(at.y==s.pos.y && at.x==s.pos.x);
                // Sweep both directions from the face to an edge-on view.
                for (int angle=-89;angle<=89;++angle) {
                    float nz=-cosf(angle*float(M_PI)/180);
                    assert((at.z-s.pos.z)*nz>0 && s.pos.z-at.z<1.f/16);
                }
            } else if (!p.neon() && !p.inscription()) {
                const auto& cel=r.frame(s.idle,0);
                assert(s.speed==cel.h/16.f);
                float scale=s.dx*16.f/cel.w;
                assert(scale==1 || scale==1.0625f);
                stretched+=scale>1;
                ++animated;
            }
            float norm=0;
            for (float a:p.rotation) norm+=a*a;
            assert(fabsf(norm-1)<.0001f);
            repeat+=p.repeat();
            cross+=p.cross();
            if (p.actor()==46 || p.actor()==47) {
                ++wet;
                assert(s.walk!=s.idle && r.length(s.walk)>0);
            }
        }
        // Reordering static faces can move a dynamic face across a vertex
        // page boundary. Count the logical face and all its quads.
        std::set<std::pair<unsigned,unsigned>> sides;
        for (unsigned i=0;i<r.info.batches;++i) {
            const auto& b=r.batches[i];
            if (b.object<Dynamic || b.start>=r.quadIndices) continue;
            unsigned mask=b.mask&15;
            assert(mask && !(mask&(mask-1)));
            faces+=sides.emplace(b.object,b.mask).second;
            assert(b.count%6==0);
            quads+=b.count/6;
        }
        assert(count==r.planeCount);
        planes+=count;
    }
    assert(planes==713 && repeat==468 && cross==111 && wet==246);
    assert(giant==2 && animated==679 && stretched==3 && faces==2540 && quads==168090);
    std::printf("OK: %u planes, %u tiled vertically, %u crossed, %u splash animations\n",
                planes,repeat,cross,wet);
}

void cloudField() {
    unsigned skies=0,groups=0,stationary=0;
    for (const auto& r:g.levels) {
        unsigned masks=0;
        for (unsigned j=0;j<r.info.sprites;++j)
            masks+=r.sprites[j].type==Cloud;
        if (!masks) continue;
        ++skies;
        begin(r.info.location);
        g.camera={r.info.width*.5f,30,r.info.depth*.5f};
        const auto& c=g.air.clouds;
        assert(c.masks==masks && c.masks<=CloudField::MaxMasks);
        const auto& s=r.sprites[c.first];
        assert(s.type==Cloud && s.dx==1 && !c.legacy);
        assert(c.parallax==s.dz && c.wind==s.speed);
        stationary+=c.wind==0;
        auto seed=g.air.seed;
        for (unsigned side=0;side<4;++side) {
            g.room().side=side;
            for (unsigned k=0;k<65;++k) g.moveSky(Tick);
            unsigned shown=0;
            for (auto& p:c.items) {
                assert(p.mask<masks && r.sprites[c.first+p.mask].type==Cloud);
                assert(p.layer<3 && p.visibility>=0 && p.visibility<=1);
                groups|=1u<<p.layer;
                if (!p.visibility) continue;
                assert(fabsf(p.y-g.camera.y)<=19.201f);
                assert(fabsf(p.x-r.info.width*.5f)<=r.info.width*.5f+12.81f);
                assert(fabsf(p.z-r.info.depth*.5f)<=r.info.depth*.5f+12.81f);
                ++shown;
            }
            assert(shown>=20 && shown<=44);
            float phi=c.bands[0].angle,y=c.bands[0].y;
            g.camera.y+=4;
            g.moveSky(Tick);
            assert(fabsf(c.bands[0].y-y-4*(1-.8f*c.parallax))<.001f);
            assert((c.bands[0].angle!=phi)==(c.wind>0));
        }
        assert(g.air.seed==seed);
    }
    assert(skies==21 && groups==7 && stationary==1);
    begin(Nature);
    assert(!g.air.clouds.masks);
    std::printf("OK: %u cloud skies, 3 depths, 4 views, centred masks and wind\n",skies);
}

void atmosphere() {
    unsigned waterfront=0,neons=0,translucent=0;
    for (const auto& r:g.levels) {
        for (unsigned j=0;j<r.info.batches;++j) {
            const auto& b=r.batches[j];
            if (!(b.mask&0x400)) continue;
            assert((b.mask&0x100) && b.object==Static && b.count%6==0);
            translucent+=b.count/6;
        }
        if (r.waterfront()) {
            assert(r.hasLayers() && r.sky.count==3);
            ++waterfront;
        }
        for (unsigned j=0;j<r.planeCount;++j) {
            const auto& p=r.planes[j];
            if (!p.neon()) continue;
            assert(p.luminous() && !p.inscription() && j<128 &&
                   (r.info.location==IndustrialCity || r.info.location==IndustrialHub));
            ++neons;
        }
    }
    assert(waterfront==13 && neons==30 && translucent==11);
    begin(Nature);
    g.atmosphereStep(Tick);
    unsigned sides=0,layers=0;
    for (const auto& f:g.air.faces) {
        assert(f.count && f.count<=15);
        for (unsigned j=0;j<f.count;++j) {
            const auto& a=f.rays[j];
            assert(a.age>=0 && a.age<=8 && a.layer<4);
            assert(a.length>=4 && a.length<=12 && a.width>=.75f && a.width<=4);
            layers|=1u<<a.layer;
        }
        ++sides;
    }
    assert(sides==4 && layers==15);
    auto seed=g.air.seed;
    g.sight.active=true;
    g.atmosphereStep(Tick);
    assert(g.air.seed==seed);
    g.sight.active=false;
    for (unsigned tick=0;tick<6000;++tick) {
        g.room().side=(tick/120)&3;
        g.atmosphereStep(Tick);
        for (const auto& f:g.air.faces) assert(f.count<=15);
    }
    begin(AreaTempleOfLove);
    g.camera.y=g.room().water;
    const auto& water=g.air.water;
    assert(!water.count && water.spacing>=10.f/16 && water.spacing<=21.f/16);
    unsigned peak=0;
    for (unsigned k=0;k<1800;++k) {
        g.atmosphereStep(Tick);
        if (water.count>peak) peak=water.count;
        assert(fabsf(water.delta)<.002f);
        for (unsigned j=0;j<water.count;++j) {
            const auto& s=water.shafts[j];
            assert(s.width>=.1f && s.width<=1.25f && s.length>=2 && s.length<=4);
            assert(s.speed>=.5f && s.speed<=1.5f && s.age>0 && s.age<=5);
        }
    }
    assert(peak>1 && peak<water.Capacity);
    float clock=water.clock;
    g.sight.active=true;
    g.atmosphereStep(Tick);
    assert(water.clock==clock);
    begin(AreaSewerHub);
    g.camera.y=g.room().water;
    for (unsigned j=0;j<480;++j) g.atmosphereStep(Tick);
    assert(water.clock!=clock && !water.count);
    begin(IndustrialCity);
    assert(!g.air.waterfront && !g.air.flash && g.air.flashIn>=2 && g.air.flashIn<=10);
    bool dark=false,bright=false;
    uint64_t blinking=0;
    for (unsigned tick=0;tick<1800;++tick) {
        g.atmosphereStep(Tick);
        bright|=g.air.flash;
        dark|=bright && !g.air.flash;
        for (unsigned i=0;i<g.room().planeCount;++i)
            if (g.room().planes[i].neon() && g.air.signs[i].off) {
                assert(i<64 && tick>110);
                blinking|=uint64_t(1)<<i;
            }
    }
    assert(dark && bright && __builtin_popcountll(blinking)==26);
    begin(IndustrialHub);
    assert(!g.air.flash);
    begin(Village);
    assert(!g.air.flash && !g.air.waterfront);
    std::puts("OK: 13 waterfront levels, four layers of rays, 30 independent neon signs and city blackout");
}

void pixels() {
    auto* a=g.levels[Waterfall].cascade.data;
    auto* b=g.levels[AreaWaterfallAlt].cascade.data;
    assert(a && b && !memcmp(a,b,sizeof(*a)));
    std::vector<uint8_t> pixels;
    uint32_t tex[128*128]{};
    for (unsigned i=0;i<Cascade::Frames;++i) {
        a->decode(tex,i);
        bool spray=i>=192;
        unsigned top=spray ? 32 : 0,w=spray ? 128 : 96,h=spray ? 24 : 32;
        for (unsigned y=top;y<top+h;++y)
            for (unsigned x=0;x<w;++x) {
                unsigned addr=y/8*1024+x/8*64;
                for (unsigned bit=0;bit<3;++bit)
                    addr|=(((x>>bit)&1)+2*((y>>bit)&1))<<(bit*2);
                for (int k=3;k>=0;--k) pixels.push_back(uint8_t(tex[addr]>>(k*8)));
            }
    }
    // CRC of the six local XNB animations in playback order, unpadded RGBA.
    assert(pixels.size()==3538944 && crc32(pixels.data(),pixels.size())==0x926bf98e);
    assert(Cascade::frame(false,0,-1)==0 && Cascade::frame(true,0,-1)==192);
    for (unsigned j=0;j<128;++j) assert(Cascade::frame(false,0,.05f*(j+.5f))==32+j);
    assert(Cascade::frame(false,0,6.4f)==160 && Cascade::frame(true,0,6.4f)==272);
    std::puts("OK: 288 original water and splash frames, lossless palette, tiling and 6.4 s transition");
}

void waterfall() {
    g.newGame();
    begin(Waterfall);
    auto& r=g.room();
    int j=r.entrance(7);
    assert(j>=0 && r.doors[j].inactive());
    g.inventory.keys=99;
    assert(!g.enabled(j) && !g.useDoor(j));
    for (unsigned k=0;k<r.info.secrets;++k) {
        const auto& code=r.secrets[k];
        if (code.source!=20) continue;
        g.player.pos=mix(code.low,code.high,.5f);
        r.side=2;
        for (unsigned t=0;t<code.length;++t) g.checkSecret(code.code[t]);
        assert(!g.puzzle.waiting && !g.enabled(j));
        r.side=0;
        for (unsigned t=0;t<code.length;++t) {
            assert(!g.enabled(j));
            g.checkSecret(code.code[t]);
        }
    }
    assert(g.waterfall<0 && !g.enabled(j));
    g.secretStep(Tick);
    assert(g.waterfall>=0 && g.waterfall<.02f && g.enabled(j) && g.open(j));
    for (int k=0;k<200;++k) g.secretStep(Tick);
    assert(g.waterfall>3 && g.waterfall<4);
    begin(Waterfall);
    assert(g.enabled(j) && g.open(j) && g.waterfall>=6.4f);
    assert(g.useDoor(j));
    g.newGame();
    begin(AreaWaterPyramid);
    j=g.room().entrance(6);
    assert(j>=0 && g.room().doors[j].lock==64 && !g.open(j));
    g.inventory.bits=32*8;
    g.inventory.anti=31;
    assert(!g.useDoor(j));
    std::puts("OK: waterfall door requires its code, restores open, 63 cubes cannot open the final door");
}

void speakerSpacing() {
    unsigned walks=0,reverse=0,noFloor=0,alreadyClear=0,walls=0;
    for (unsigned l=0;l<LocationCount;++l) {
        auto& r=g.levels[l];
        for (unsigned j=0;j<r.info.sprites;++j) {
            const auto& s=r.sprites[j];
            if (!s.patrol() || s.animal()) continue;
            unsigned group=(l==Village ? 100u : l==World ? 200u :
                            s.zu() ? 0x4000u+64*l : 300u+16*l)+s.npc();
            if (g.story.find(group)<0) continue;
            for (unsigned side=0;side<4;++side) for (int direction:{-1,1}) {
                begin(l);
                r.side=side;
                const auto& a=g.patrols[s.patrol()-1];
                auto at=a.pos;
                auto& p=g.player;
                float x=r.across(at),depth=r.depth(at);
                float y=at.y;
                p.pos=r.point(x+direction*1.25f,y,depth);
                g.approachSpeaker(group,j);
                assert(!g.pendingSpeech && g.speech() && p.left==(direction>0));
                ++alreadyClear;
                g.enter(Act::Free);
                p.pos=r.point(x+direction*.375f,y,depth);
                auto supported=[&](float u) {
                    auto* floor=r.supports().floorAt(u,y-.001f,depth,y);
                    return floor && fabsf(floor->y-y)<.04f;
                };
                g.approachSpeaker(group,j);
                float u=x+direction*1.125f;
                if (!supported(u)) u=x-direction*1.125f;
                if (!supported(u)) {
                    assert(g.speech() && !g.pendingSpeech);
                    ++noFloor;
                    continue;
                }
                reverse+=(u-x)*direction<0;
                assert(g.pendingSpeech==group && g.speaker==int(j) && !g.speech());
                assert(!g.canRotate() && fabsf(g.speakerTarget-u)<.001f);
                unsigned ticks=0;
                while (g.pendingSpeech) {
                    assert(!g.speech() && p.clip==Walk && ++ticks<100);
                    float before=r.across(p.pos);
                    g.updateNpcs(Tick);
                    assert(a.pos.x==at.x && a.pos.y==at.y && a.pos.z==at.z);
                    Input stray{};
                    stray.turn=1;
                    stray.back=stray.jump=true;
                    assert(g.storyStep(stray,Tick));
                    float step=r.across(p.pos)-before;
                    assert(fabsf(step)<.09f && step*(u-before)>=-.00001f);
                }
                assert(ticks>0 && g.speech() && g.speech()->group==group);
                assert(!p.speed && !p.vertical && p.clip==Idle);
                assert(p.left==(r.across(p.pos)>x));
                if (fabsf(r.across(p.pos)-u)>.001f) ++walls;
                ++walks;
            }
        }
    }
    assert(alreadyClear==walks+noFloor && walks && reverse && noFloor);
    std::printf("OK: %u close conversations, %u changed sides, %u stopped at walls, "
                "%u without a safe destination, %u at reading distance\n",walks,reverse,walls,noFloor,alreadyClear);
    g.enter(Act::Free);
}

void residents(const audio::Mixer& mixer) {
    using S=audio::Sound;
    unsigned rooms=0,people=0,speaking=0,pages=0,voices=0,noWalk=0,noIdle=0;
    for (unsigned l=0;l<LocationCount;++l) {
        if (!g.levels[l].profileCount()) continue;
        begin(l);
        unsigned prior=people;
        auto& r=g.room();
        for (unsigned i=0;i<r.profileCount();++i) {
            const auto& k=r.profiles[i];
            auto& a=g.patrols[i];
            const auto& s=r.sprites[a.sprite];
            if (s.animal()) continue;
            begin(l);
            ++people;
            assert(s.patrol()==i+1 && k.clip[NpcClips::Talk]==s.talk);
            assert(s.voice() || s.ghost());
            bool walks=k.clip[NpcClips::Walk]!=0,waits=k.clip[NpcClips::Idle]!=0;
            assert(a.action==(waits ? NpcClips::Idle : NpcClips::Walk));
            noWalk+=!walks;
            noIdle+=!waits;
            auto at=a.pos;
            g.camera=g.player.pos=a.pos;
            for (unsigned t=0;t<780;++t) {
                if (t%195==0) r.side=(r.side+1)%4;
                g.updateNpcs(Tick);
                assert(a.action!=NpcClips::Gone && a.action!=NpcClips::Talk);
                assert(g.pose(a.sprite).clip==k.clip[a.action]);
                if (!walks) assert(a.pos.x==at.x && a.pos.z==at.z);
                if (!waits) assert(a.action==NpcClips::Walk);
            }
            unsigned group=g.elder(s) ? unsigned(Elder) : (l==Village ? 100u : l==World ? 200u :
                           s.zu() ? 0x4000u+64*l : 300u+16*l)+s.npc();
            if (g.story.find(group)<0) continue;
            ++speaking;
            voices|=1u<<s.voice();
            g.player.pos=r.point(r.across(a.pos)+1.4f,a.pos.y,r.depth(a.pos));
            g.player.grounded=true;
            g.player.background=true;
            assert(g.interaction()==Silent);
            g.player.background=false;
            at=a.pos;
            int first=g.story.find(group);
            g.talk(group,a.sprite);
            assert(g.speech() && g.page==first && g.player.left);
            audio::Listener listener;
            Input b{};
            b.back=true;
            while (g.speech()) {
                assert(g.speaker==int(a.sprite) && g.speech()->group==group);
                assert(++pages<500);
                for (unsigned t=0;t<20;++t) {
                    g.updateNpcs(Tick);
                    assert(g.pose(a.sprite).clip==s.talk && !g.pose(a.sprite).left);
                    assert(a.pos.x==at.x && a.pos.y==at.y && a.pos.z==at.z);
                }
                unsigned id=unsigned(s.ghost() ? S::GhostTalk : S(unsigned(S::ZuMan)+s.voice()-1));
                audio::Mix active{};
                g.pageTime=0;
                listener.update(active,g,mixer,0,Tick);
                assert(active.stems[id-audio::Effects]>.8f);
                for (unsigned v=unsigned(S::ZuMan);v<=unsigned(S::GhostTalk);++v)
                    if (v!=id) assert(!active.stems[v-audio::Effects]);
                audio::Mix quiet{};
                g.pageTime=.25f+.075f*g.speech()->spokenLength();
                listener.update(quiet,g,mixer,0,Tick);
                assert(!quiet.stems[id-audio::Effects]);
                int next=g.page+1;
                assert(g.storyStep(b,Tick));
                if (unsigned(next)<g.story.count && g.story.pages[next].group==group) assert(g.page==next);
                else assert(!g.speech());
            }
            g.updateNpcs(Tick);
            assert(a.action!=NpcClips::Talk);
            g.talk(group,a.sprite);
            assert(g.page==first);
            g.enter(Act::Free);
        }
        rooms+=people!=prior;
    }
    std::printf("OK: %u NPCs in %u scenes, %u conversations, %u pages, %u stationary, %u without idle, 12 voices and ghost\n",
                people,rooms,speaking,pages,noWalk,noIdle);
    assert(people==65 && speaking==53 && voices==8191 && noWalk==3 && noIdle==8);
}

void sound(const char* root) {
    using S=audio::Sound;
    static audio::Mixer mixer;
    audio::Listener listener;
    assert(mixer.open((std::string(root)+"/audio.bin").c_str()));
    g.newGame();
    begin(Waterfall);
    audio::Mix first{};
    listener.update(first,g,mixer,0,Tick);
    g.playAt(S::BombExplode,g.player.pos);
    g.playAt(S::BombExplode,g.player.pos);
    g.playAt(S::BellHit3,g.player.pos);
    g.playAt(S::SwitchPress,g.player.pos);
    auto occurrences=[](const audio::Mix& msg,S id) {
        unsigned n=0;
        for (unsigned i=0;i<msg.count;++i) n+=msg.events[i].sound==id;
        return n;
    };
    audio::Mix msg{};
    listener.update(msg,g,mixer,0,Tick);
    assert(occurrences(msg,S::BombExplode)==1 && occurrences(msg,S::BellHit3)==1 &&
           occurrences(msg,S::SwitchPress)==1);
    audio::Mix next{};
    listener.update(next,g,mixer,0,Tick);
    assert(!occurrences(next,S::BombExplode) && !occurrences(next,S::BellHit3));
    unsigned count=0;
    for (unsigned l=0;l<LocationCount;++l) {
        const auto& room=g.levels[l];
        for (unsigned j=0;j<room.info.secrets;++j) {
            const auto& s=room.secrets[j];
            if (s.item>=room.info.items || room.items[s.item].source()!=FromFork) continue;
            g.newGame();
            begin(l);
            auto center=room.itemPos(s.item);
            g.player.pos=center;
            g.player.pos.y-=Player::Height*.5f;
            int last=-1;
            unsigned beats=0;
            for (int tick=1;tick<=680 && beats<=s.length;++tick) {
                g.secretStep(Tick);
                int signal=g.puzzle.signal;
                if (signal==last) continue;
                last=signal;
                if (signal>=2*s.length || signal&1) continue;
                unsigned index=beats++%s.length;
                assert(int(index)*2==signal);
                float start=.4f+index*.65f+(beats>s.length ? s.length*.65f+.8f : 0);
                assert(std::fabs(tick*Tick-start)<=Tick+.0001f);
                audio::Mix pulse{};
                listener.update(pulse,g,mixer,0,Tick);
                constexpr unsigned at=unsigned(S::ForkRumble)-audio::Effects;
                assert(pulse.forkPan==(s.code[index]==16 ? -1 : 1));
                assert(pulse.stems[at]>.95f && g.puzzle.music<.21f);
                // Render just the imported loop. Check the real PCM as
                // well as the pan requested by the gameplay controller.
                audio::Mix only{};
                audio::Mix pending{};
                assert(!pending.enqueue(pulse) && pending.forkPan==pulse.forkPan);
                only.forkPan=pending.forkPan;
                only.stems[at]=pulse.stems[at];
                int16_t pcm[4096]{};
                mixer.render(only,pcm,2048);
                unsigned heard[2]{};
                for (int k=0;k<4096;++k) heard[k&1]+=pcm[k]!=0;
                unsigned ear=s.code[index]==16 ? 0 : 1;
                assert(heard[ear] && !heard[1-ear]);
            }
            assert(beats==s.length+1u);
            for (unsigned i=0;i<s.length;++i) g.noteTurn(s.code[i]==16 ? -1 : 1);
            g.secretStep(Tick);
            assert(g.puzzle.volume==0 && g.puzzle.music==1 && g.puzzle.fork<0);
            ++count;
        }
    }
    assert(count==4);
    audio::Mix control{},post{};
    control.cue(S::Next);
    control.quietVoice=true;
    control.score.music=control.score.ambience=1;
    for (auto& v:control.stems) v=1;
    control.volumes(.5f,.75f);
    assert(control.events[0].level==.25f && control.score.music==.5625f && control.score.ambience==.25f);
    for (auto sound:{S::TalkGeezer,S::TalkBoy,S::ZuElder,S::GhostTalk,S::GomezPush,S::ForkRumble,S::Wind})
        assert(control.stems[unsigned(sound)-audio::Effects]==.25f);
    assert(control.stems[unsigned(S::Title)-audio::Effects]==.5625f);
    assert(!post.enqueue(control));
    control.quietVoice=false;
    for (unsigned i=0;i<11;++i) control.cue(S::ScrollOpen);
    assert(post.enqueue(control)==1 && post.count==12 && post.quietVoice && post.events[0].sound==S::Next);
    speakerSpacing();
    residents(mixer);
    mixer.close();
    std::puts("OK: four fork rhythms, silent gaps, left/right PCM and music ducking");
    std::puts("OK: event audio survives skipped frames and coalesces same-frame explosions");
}
}

int main(int argc,char** argv) {
    assert(argc==2);
    std::setbuf(stdout,nullptr);
    load(argv[1]);
    planes();
    atmosphere();
    cloudField();
    pixels();
    waterfall();
    sound(argv[1]);
}
