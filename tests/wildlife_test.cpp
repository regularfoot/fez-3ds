#include "world_fixture.hpp"
#include "audio.hpp"

namespace {
using namespace fez;
using W=NpcClips;
using Fx=audio::Sound;
unsigned birds,burrows,shells,turned,sounds,walked,alternates,clips;
bool calls[audio::Effects]{};

bool close(float a,float b) { return std::fabs(a-b)<.0001f; }
void cue(unsigned before,Fx expected) {
    assert(g.soundSequence==before+1);
    auto& s=g.sounds[before%g.CueCapacity];
    assert(s.id==expected && close(s.gain,1) && std::fabs(s.pan)<.2f);
}

void examine(unsigned index,unsigned side) {
    auto& r=g.room();
    auto& a=g.patrols[index];
    auto& k=r.profiles[index];
    r.side=side;
    auto restart=[&] {
        g.resetNpcs();
        for (unsigned j=0;j<r.profileCount();++j)
            if (j!=index) g.patrols[j].action=W::Gone;
        g.camera=g.player.pos=a.pos;
        g.player.clip=Idle;
    };
    restart();
    const auto& s=r.sprites[a.sprite];
    assert(s.patrol()==index+1 && s.type==Npc && s.idle==k.clip[W::Idle]);
    assert(a.action==W::Idle && a.progress>=0 && a.progress<=1 && a.timer>=2 && a.timer<=4);
    for (unsigned j=1;j<=W::Land;++j) if (k.clip[j]) {
        assert(r.length(k.clip[j])>0);
        ++clips;
    }
    unsigned before=g.soundSequence;
    g.player.clip=IdleSleep;
    g.updateNpcs(Tick);
    assert(a.action==W::Idle && g.soundSequence==before);
    g.player.clip=Idle;
    g.camera.y+=100;
    g.updateNpcs(Tick);
    assert(a.action==W::Idle && g.soundSequence==before);
    g.camera=g.player.pos;
    g.updateNpcs(Tick);
    assert(close(a.speed,2));
    assert(g.pose(a.sprite).clip==k.clip[a.action]);
    assert(g.npcOpacity(a.sprite)==1);
    auto step=[&](unsigned steps) { while (steps--) g.updateNpcs(Tick); };
    if (k.clip[W::TakeOff]) {
        ++birds;
        assert(a.action==W::TakeOff && a.flight==0);
        cue(before,Fx::BirdTakeOff);
        float y=a.pos.y;
        for (unsigned t=0;t<120 && a.action==W::TakeOff;++t) {
            g.updateNpcs(Tick);
            assert(a.pos.y>y);
            y=a.pos.y;
        }
        assert(a.action==W::Fly);
        auto h=a.heading;
        assert(close(r.across(h),1));
        g.camera=a.pos;
        r.side=(side+1)%4;
        g.updateNpcs(Tick);
        assert(close(std::fabs(a.heading.x),1) && close(std::fabs(a.heading.z),1));
        assert(a.heading.x*h.x+a.heading.z*h.z==1);
        g.camera=g.player.pos=a.pos;
        auto initial=g.soundSequence;
        for (unsigned t=0;t<90 && g.soundSequence==initial;++t) g.updateNpcs(Tick);
        assert(g.soundSequence>initial && g.sounds[initial%g.CueCapacity].id==Fx::BirdFly);
        for (unsigned t=0;t<1800 && a.action!=W::Gone;++t) g.updateNpcs(Tick);
        assert(a.action==W::Gone && !g.npcOpacity(a.sprite));
    } else if (k.clip[W::Burrow]) {
        ++burrows;
        assert(a.action==W::Burrow);
        cue(before,Fx::Burrow);
        step(1+unsigned(std::ceil(r.length(k.clip[W::Burrow])/Tick)));
        assert(a.action==W::Gone && !g.npcOpacity(a.sprite));
    } else if (k.clip[W::Hide]) {
        ++shells;
        assert(a.action==W::Hide);
        cue(before,Fx::CritterHide);
        step(120);
        assert(a.action==W::Hide && a.phase==r.length(k.clip[W::Hide]));
        assert(a.cel(r,k.clip[W::Hide])+1==r.clips[k.clip[W::Hide]].count);
        assert(g.soundSequence==before+1);
        g.player.pos=r.point(r.across(a.pos)+1.5f,a.pos.y,r.depth(a.pos));
        g.updateNpcs(Tick);
        assert(a.action==W::ComeOut && close(a.phase,Tick));
        cue(before+1,Fx::CritterComeOut);
        restart();
        g.updateNpcs(Tick);
        g.player.pos.y+=1.125f;
        before=g.soundSequence;
        g.updateNpcs(Tick);
        assert(a.action==W::ComeOut && g.soundSequence==before);
    } else {
        assert(a.action==W::Idle && g.soundSequence==before);
    }
    if (a.action==W::Gone) {
        g.reset(true);
        assert(a.action==W::Gone && !g.npcOpacity(a.sprite));
        r.side=side;
    }
    // Rotate across the path and back during a patrol. Progress belongs
    // to the full 3D segment even when it projects to a single pixel.
    restart();
    a.progress=.5f;
    a.action=W::Walk;
    g.player.clip=IdleSleep;
    auto offset=r.across({s.dx,0,s.dz});
    g.updateNpcs(Tick);
    assert((a.progress>.5f)==(offset>0) && (a.progress<.5f)==(offset<0));
    assert(close(a.pos.x,s.pos.x+s.dx*a.progress));
    assert(close(a.pos.z,s.pos.z+s.dz*a.progress));
    assert(close(a.pos.y,s.pos.y+k.dy*a.progress));
    if (offset) {
        ++walked;
        g.player.clip=Idle;
        g.camera=a.pos;
        g.player.pos=r.point(r.across(a.pos)+(offset<0 ? -1.5f : 1.5f),a.pos.y,r.depth(a.pos));
        g.updateNpcs(Tick);
        if (k.clip[W::Turn]) {
            assert(a.action==W::Turn);
            ++turned;
        }
        g.player.clip=IdleSleep;
        for (unsigned i=0;i<120 && a.action==W::Turn;++i) g.updateNpcs(Tick);
        assert(a.action==W::Walk && a.left);
    }
    if (k.clip[W::Idle2] || k.clip[W::Idle3]) {
        restart();
        g.player.clip=IdleSleep;
        unsigned reached=0;
        for (unsigned t=0;t<20000;++t) {
            auto was=a.action;
            auto events=g.soundSequence;
            g.updateNpcs(Tick);
            if (was!=a.action && (a.action==W::Idle2 || a.action==W::Idle3)) {
                if (a.action==k.soundAction) {
                    assert(g.soundSequence==events+1 && g.sounds[events%g.CueCapacity].id==Fx(k.sound));
                    calls[k.sound]=true;
                    ++sounds;
                } else assert(g.soundSequence==events);
                reached|=1u<<a.action;
            }
            if ((!k.clip[W::Idle2] || (reached&4)) && (!k.clip[W::Idle3] || (reached&8))) break;
        }
        assert(!k.clip[W::Idle2] || (reached&4));
        assert(!k.clip[W::Idle3] || (reached&8));
        ++alternates;
    }
}
}

int main(int argc,char** argv) {
    assert(argc==2);
    load(argv[1]);
    unsigned count=0,rooms=0;
    for (unsigned l=0;l<LocationCount;++l) {
        if (!g.levels[l].profileCount()) continue;
        begin(l);
        unsigned prior=count;
        for (unsigned i=0;i<g.room().profileCount();++i) {
            if (!g.room().sprites[g.patrols[i].sprite].animal()) continue;
            ++count;
            for (unsigned side=0;side<4;++side) examine(i,side);
        }
        rooms+=count!=prior;
    }
    assert(count==304 && rooms==62);
    assert(birds==4*102 && burrows==4*10 && shells==4*18);
    assert(calls[unsigned(Fx::Bird)] && calls[unsigned(Fx::Tit)] && calls[unsigned(Fx::Crow)]);
    assert(calls[unsigned(Fx::Gull)] && calls[unsigned(Fx::Toad)] && calls[unsigned(Fx::Caterpillar)]);
    std::printf("OK: %u animals in %u rooms, 4 views, %u clip checks, %u patrols, %u turns, "
                "%u alternate idles, %u calls, %u flights, %u burrows, %u shells\n",
                count,rooms,clips,walked,turned,alternates,sounds,birds,burrows,shells);
}
