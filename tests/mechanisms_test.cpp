// Start on an authored mechanism, drive the same controller code as the
// application and verify that the four collision projections follow it.
#include "world_fixture.hpp"
#include "audio.hpp"
#include <vector>

namespace {
using namespace fez;

void require(bool ok,const char* why,int index=-1) {
    if (ok) return;
    std::fprintf(stderr,"%s.%u body %d: %s\n",sceneFiles[g.location],g.room().side,index,why);
    std::abort();
}
bool close(float x,float y) { return std::fabs(x-y)<.002f; }
unsigned findBody(unsigned type,int id=-1) {
    const auto& r=g.room();
    for (unsigned i=0;i<r.bodyCount;++i)
        if (r.bodies[i].actor==type && (id<0 || r.bodies[i].id==unsigned(id))) return i;
    std::abort();
}
unsigned verify(unsigned i) {
    const auto& r=g.room();
    const auto& b=r.bodies[i];
    const auto& m=g.machines.poses[i];
    unsigned count=0;
    for (unsigned s=0;s<4;++s) {
        float prev=-1e6f;
        for (const auto& p:r.supports(s)) {
            require(p.lo>=prev,"unsorted contacts",i);
            prev=p.lo;
            if (!p.shape() || r.shapes[p.shape()-1].body!=i) continue;
            const auto& shape=r.shapes[p.shape()-1];
            Vec3 original=shape.center;
            Vec3 pos=Room::unproject(s,(p.lo+p.hi)/2,p.base-p.height/32.f,p.depth);
            float angle=b.actor==Bolt ? 0 : m.angle.y;
            float x=original.x-b.pivot.x,z=original.z-b.pivot.z;
            float dx=x*std::cos(angle)+z*std::sin(angle);
            float dz=z*std::cos(angle)-x*std::sin(angle);
            require(close(pos.x,b.pivot.x+m.displacement.x+dx) &&
                    close(pos.z,b.pivot.z+m.displacement.z+dz) &&
                    close(pos.y,original.y+m.displacement.y),"collider out of alignment",i);
            ++count;
        }
    }
    return count;
}

void handles() {
    unsigned turned=0,contacts=0,book=0;
    for (unsigned l=0;l<LocationCount;++l) {
        auto& r=g.levels[l];
        for (unsigned i=0;i<r.bodyCount;++i) {
            const auto& b=r.bodies[i];
            if (b.actor!=Pivot && b.actor!=Bookcase) continue;
            g.history={};
            begin(l);
            r.side=b.actor==Bookcase ? 3 : 0;
            Vec3 center=b.pivot;
            int steps=b.actor==Bookcase ? 1 : 4;
            if (steps==1) ++book;
            for (int j=0;j<steps;++j) {
                g.player.pos=r.point(r.across(center)+1,center.y-(steps==1 ? 4 : 2),r.depth(center)+1);
                g.player.grounded=true;
                Input input{};
                input.interact=true;
                g.tick(input);
                require(g.machines.handle==int(i) && g.player.clip==PushSpinFall,"could not start pivot",i);
                for (int k=0;k<23;++k) g.tick({});
                require(close(g.machines.poses[i].angle.y,j*float(M_PI/2)),"missing initial push",i);
                for (int k=0;k<100 && g.machines.handle>=0;++k) g.tick({});
                require(g.machines.handle<0 && g.machines.poses[i].quarter==((j+1)&3),"pivot did not settle",i);
                contacts+=verify(i);
                Save save{};
                save.capture(g);
                g.history={};
                save.restore(g);
                require(g.machines.poses[i].quarter==((j+1)&3),"lost saved pivot",i);
                r.side=steps==1 ? 3 : 0;
                ++turned;
            }
        }
    }
    assert(turned==61 && contacts && book==1);
    std::printf("OK: %u pushes and restores, %u pivot contacts\n",turned,contacts);
}

void controller(unsigned i) {
    auto& r=g.room();
    const auto& b=r.bodies[i];
    Vec3 center=b.pivot;
    float x=b.actor==Valve || b.actor==Tombstone ? 0 : 1;
    g.player.pos=r.point(r.across(center)+x,center.y+g.machines.poses[i].displacement.y-1.5f,
                         r.depth(center)+1);
    g.player.grounded=true;
    Input input{};
    input.interact=true;
    input.interactHeld=true;
    g.tick(input);
    require(g.machines.handle==int(i) && g.player.clip==GrabTomb,"grab",i);
    input.interact=false;
    for (int k=0;k<42;++k) g.tick(input);
}
void wind(int sign,bool blocked=false) {
    int index=g.machines.handle;
    require(index>=0,"unexpected release");
    auto& m=g.machines.poses[index];
    unsigned oldSide=g.room().side;
    Input input{};
    input.interactHeld=true;
    input.turn=sign;
    g.tick(input);
    require((m.stage==1)!=blocked,"wrong turn limit",index);
    input.turn=0;
    for (int k=0;k<50;++k) g.tick(input);
    require(m.stage==0 && g.room().side==((oldSide+(blocked?0:sign))&3),"wrong turn",index);
}
void release() {
    for (int k=0;k<90 && g.machines.handle>=0;++k) g.tick({});
    require(g.machines.handle<0,"release");
}

void movingClimbs() {
    unsigned rooms=0,rotating=0,sliding=0,carried=0,dropped=0,late=0;
    for (unsigned l=0;l<LocationCount;++l) {
        auto& r=g.levels[l];
        if (!r.initialClimbs.data) continue;
        ++rooms;
        for (unsigned i=0;i<r.info.climbs;++i) {
            const auto& base=r.initialClimbs[i];
            if (base.body()<0 && !base.motion()) continue;
            g.newGame();
            begin(l);
            const auto& c=r.climbs[i];
            auto& p=g.player;
            r.side=p.gripSide=base.side();
            p.pos=Room::unproject(r.side,(base.lo+base.hi)*.5f,base.bottom+.25f,base.depth);
            p.grounded=false;
            p.climbing=int(i);
            p.pose(Climb);
            if (base.motion()) {
                unsigned changed=0;
                const auto& m=r.motions[base.motion()-1];
                g.triggerPath(m.group);
                for (int k=0;k<200;++k) {
                    g.moveEnvironment(Tick);
                    changed+=!close(base.bottom,c.bottom);
                    require(close(p.pos.y,c.bottom+.25f) && close(c.top-c.bottom,base.top-base.bottom),
                            "moving ladder detached",i);
                }
                require(changed,"ladder did not move",i);
                ++sliding;
                continue;
            }
            unsigned j=unsigned(base.body());
            const auto& b=r.bodies[j];
            auto& pose=g.machines.poses[j];
            require(g.standingOn()==int(j),"grip ownership",i);
            Vec3 origin=p.pos;
            for (unsigned q=1;q<=4;++q) {
                pose.quarter=q&3;
                pose.dirty=true;
                g.syncBodies();
                Vec3 end=Room::unproject(c.side(),(c.lo+c.hi)*.5f,c.bottom+.25f,c.depth);
                float a=float(q*M_PI/2);
                float x=origin.x-b.pivot.x,z=origin.z-b.pivot.z;
                require(c.side()==((q+base.side())&3) && close(end.x,b.pivot.x+x*cosf(a)+z*sinf(a)) &&
                        close(end.z,b.pivot.z+z*cosf(a)-x*sinf(a)) && close(c.top,base.top),
                        "grip out of phase",i);
            }
            ++rotating;
            if (b.actor!=RotatingGroup) continue;
            pose.spin=(b.flags&1) ? 1 : -1;
            pose.time=0;
            for (int tick=0;tick<60 && pose.spin;++tick) g.mechanismStep({},Tick);
            require(!pose.spin && g.machines.rider<0,"grip turn failed to finish",i);
            if (b.flags&8) {
                require(p.climbing<0 && !p.grounded,"FallOnRotate kept the player attached",i);
                ++dropped;
            } else {
                Vec3 end=Room::unproject(c.side(),(c.lo+c.hi)*.5f,c.bottom+.25f,c.depth);
                require(p.climbing==int(i) && r.side==c.side() && p.gripSide==c.side() &&
                        close(p.pos.x,end.x) && close(p.pos.z,end.z),"lost grip during turn",i);
                ++carried;
            }
            // Grab in the last physics step before the drum's next
            // cardinal orientation. World coordinates must stay local.
            begin(l);
            r.side=p.gripSide=base.side();
            p.pos=origin;
            p.grounded=false;
            p.climbing=int(i);
            p.pose(Climb);
            pose.spin=(b.flags&1 ? 1 : -1)*(b.flags&4 ? 2 : 1);
            pose.time=.75f*std::abs(pose.spin)-Tick*.5f;
            g.spinBody(j,Tick,int(j));
            g.syncBodies();
            require(p.climbing<0 && p.regrab>0 && close(p.pos.x,origin.x) &&
                    close(p.pos.z,origin.z),"late grip moved across the world",i);
            p.tick(r,{},Tick);
            require(p.climbing<0 && close(r.across(p.pos),r.across(origin)),
                    "released onto a different column",i);
            ++late;
        }
    }
    require(late==carried+dropped,"late grip coverage");
    require(rooms==11 && rotating && sliding && carried && dropped,"moving grip coverage");
    std::printf("OK: %u moving climb surfaces in %u locations, %u carried, %u released, %u lifts\n",
                rotating+sliding,rooms,carried,dropped,sliding);
}

void pistons() {
    unsigned tested=0;
    for (unsigned l=0;l<LocationCount;++l) {
        auto& r=g.levels[l];
        for (unsigned i=0;i<r.info.motions;++i) {
            const Motion& m=r.motions[i];
            if (!m.piston()) continue;
            begin(l);
            r.side=0;
            g.motionTime=fmaxf(0,m.offset-2*Tick);
            r.movePlatforms(g.motionTime);
            Vec3 at{};
            unsigned samples=0;
            float top=-1000;
            for (const auto& p:r.supports(0)) if (p.motion==i+1 && p.solid()) {
                at.x+=(p.lo+p.hi)*.5f;
                top=fmaxf(p.y,top);
                at.z+=p.depth;
                ++samples;
            }
            require(samples>0,"piston contacts",i);
            auto& p=g.player;
            p.pos={at.x/samples,top,at.z/samples};
            p.grounded=true;
            p.motion=i+1;
            p.pose(Idle);
            float peak=top;
            unsigned hits=0,returns=0;
            bool launched=false;
            for (unsigned frame=0;frame<190;++frame) {
                unsigned start=g.soundSequence;
                g.moveEnvironment(Tick);
                p.tick(r,{},Tick);
                for (unsigned k=start;k<g.soundSequence;++k) {
                    auto id=g.sounds[k%Game::CueCapacity].id;
                    if (id==audio::Sound::Piston) ++hits;
                    if (id==audio::Sound::PistonSetBack) ++returns;
                }
                if (!p.grounded && p.vertical>0) {
                    launched=true;
                    require(p.motion==0 && p.vertical<=.4f/Tick+.001f,"lift speed limit",i);
                }
                peak=fmaxf(peak,p.pos.y);
            }
            require(launched && peak>top+m.steps[0].lift+3,"no throw at top of stroke",i);
            require(hits && returns,"stroke cues",i);
            ++tested;
        }
    }
    require(tested==6,"piston paths");
    std::puts("OK: six pistons with contact, launch, speed cap and return cues");
}

void scriptedBolts() {
    using Cmd=ScriptAction;
    auto enter=[](unsigned level,int volume) {
        g.newGame();
        int door=g.levels[level].entrance(volume);
        require(door>=0,"missing shaft entrance");
        begin(level,door);
        g.entryActions();
    };
    for (unsigned source:{5u,6u,7u}) {
        enter(AreaPivotTwo,source);
        unsigned i=findBody(Bolt,20);
        auto& m=g.machines.poses[i];
        require(m.quarter==(source==7 ? 0 : 7) && close(m.displacement.y,float(m.quarter)),
                "wrong return height",i);
        require(verify(i)>0,"no return contacts",i);
    }
    enter(AreaIndustrialSuperspin,2);
    auto& r=g.room();
    unsigned lower=findBody(Bolt,135), upper=findBody(Bolt,136);
    auto& a=g.machines.poses[lower];
    auto& b=g.machines.poses[upper];
    require(a.quarter==14 && b.quarter==13 && r.regionCount()==3,"return from cave");
    auto call=[](unsigned i,unsigned source,int end) {
        auto& p=g.machines.poses[i];
        int start=p.quarter;
        g.dispatch(Cmd::EnterRegion,source);
        require(p.stage==3,"automatic motion not started",i);
        float time=0,duration=std::abs(start-end)*.5f;
        do {
            g.mechanismStep({},Tick);
            time+=Tick;
            float t=std::min(1.f,time/duration);
            float s=(1-std::cos(t*float(M_PI)))*.5f;
            require(close(p.displacement.y,start+s*(end-start)),"wrong sine height",i);
            require(close(p.angle.y,s*std::nearbyint((end-start)*.5f)*float(M_PI/2)),"nut angle",i);
            require(verify(i)>0,"detached collision",i);
        } while (time<duration);
        require(p.stage==0 && p.quarter==end,"nut failed to settle",i);
    };
    call(lower,18,6);
    call(lower,19,0);
    call(upper,20,0);
    bool tested=false;
    for (const auto& p:r.supports()) {
        if (!p.active() || !p.solid() || !p.shape() || r.shapes[p.shape()-1].body!=lower) continue;
        g.player.pos=r.point((p.lo+p.hi)*.5f,p.y,p.depth);
        g.player.grounded=true;
        if (g.standingOn()!=int(lower)) continue;
        g.dispatch(Cmd::EnterRegion,18);
        require(a.stage==0 && close(a.displacement.y,0),"automatic lift took rider",lower);
        tested=true;
        break;
    }
    require(tested,"missing rider fixture");
    std::puts("OK: four return doors, three automatic bolt calls, all projections and rider exclusion");
}

void waitHeld(int frames) {
    Input in{};
    in.interactHeld=true;
    for (int i=0;i<frames;++i) g.tick(in);
    require(g.machines.handle>=0,"valve released early");
}

void sharedWater() {
    g.newGame();
    begin(AreaWaterWheel);
    controller(findBody(Valve));
    for (int turn=0;turn<5;++turn) {
        wind(-1);
        waitHeld(65);
        require(close(g.room().water,12-turn),"one unit per turn");
    }
    release();
    for (int i=0;i<320;++i) g.mechanismStep({},Tick);
    require(close(g.room().water,8) && close(g.history.waterOffset(),-5),"wheel drawdown");
    Save saved{};
    saved.capture(g);
    g.newGame();
    begin(Lighthouse);
    require(close(g.room().water,18),"new game water");
    saved.restore(g);
    require(close(g.room().water,8),"restore wheel after draining");
    unsigned connected=0;
    for (unsigned j=0;j<LocationCount;++j) {
        begin(j);
        auto& r=g.room();
        if (r.info.liquid==Water) {
            require(close(r.water,r.info.water-5),"water change did not propagate");
            ++connected;
        } else if (r.info.liquid!=Dry) require(close(r.water,r.info.water),"other liquids changed");
    }
    require(connected==11,"water network");
    begin(AreaWaterWheel);
    controller(findBody(Valve));
    for (int turn=0;turn<6;++turn) {
        wind(1);
        waitHeld(65);
    }
    release();
    for (int i=0;i<400;++i) g.mechanismStep({},Tick);
    begin(Lighthouse);
    require(close(g.room().water,19),"wheel refill");
    begin(Waterfall);
    g.player.pos.y=12-Player::Height*.5f;
    g.settleWater();
    require(close(g.room().water,11),"submerged entrance");
    begin(Lighthouse);
    require(close(g.room().water,16),"entrance clearance not propagated");
    std::puts("OK: 11 connected water levels, restore, refill and entry clearance");
}

void winding() {
    g.newGame();
    begin(AreaSewerStart);
    unsigned valve=findBody(Valve);
    controller(valve);
    wind(1);
    require(g.machines.waterTarget==25,"upper water level");
    release();
    for (int k=0;k<400;++k) g.mechanismStep({},Tick);
    require(close(g.room().water,25),"flood");
    begin(AreaSewerStart);
    require(close(g.room().water,25),"restored water");
    controller(valve);
    unsigned raft=findBody(Raft);
    wind(-1);
    waitHeld(80);
    require(g.room().water<24 && g.room().water>22,"partial drain");
    require(fabsf(g.machines.poses[raft].center(g.room().bodies[raft]).y-
                  g.room().water+.3125f)<.1f,"raft lag while holding valve");
    require(verify(raft)>0,"raft contact");
    waitHeld(120);
    require(close(g.room().water,22),"three-second valve timeout");
    wind(-1);
    release();
    for (int k=0;k<400;++k) g.mechanismStep({},Tick);
    require(close(g.room().water,19),"drain");
    g.newGame();
    begin(AreaSewerStart);
    g.room().water=24.5f;
    controller(valve);
    wind(-1);
    waitHeld(200);
    release();
    begin(AreaSewerStart);
    require(close(g.room().water,21.5f),"fractional level after reload");

    begin(AreaPivotTwo);
    unsigned bolt=findBody(Bolt);
    controller(bolt);
    wind(-1,true);
    for (int i=0;i<7;++i) {
        wind(1);
        require(verify(bolt)>0,"bolt group");
    }
    wind(1,true);
    release();
    begin(AreaClock);
    unsigned lever=findBody(Timeswitch,40);
    unsigned first=findBody(RotatingGroup,13),last=findBody(RotatingGroup,16);
    controller(lever);
    wind(-1,true);
    wind(1);
    require(g.machines.poses[first].quarter==1 && !g.machines.poses[last].spin,"staggered rotation");
    wind(1);
    wind(1);
    wind(1);
    require(close(g.machines.poses[lever].amount,2),"fully wound clock");
    release();
    for (int k=0;k<760;++k) g.mechanismStep({},Tick);
    require(!g.machines.poses[lever].amount && !g.machines.poses[first].quarter &&
            !g.machines.poses[last].quarter,"clock did not rewind");
    std::puts("OK: raising and draining water, bolt stops, winding and timed reverse");
}

void codeDisplay() {
    g.newGame();
    begin(AreaCodeMachine);
    auto& r=g.room();
    auto origin=r.sprites[r.display].pos;
    constexpr uint64_t expected[]={0xfff30c000ull,0x30cfffull,0xc30f3cc30ull,0xc33cf0c3ull,
                                   0xf3c3cf000ull,0x3cff3c000ull,0xf3cf3c000ull};
    auto lit=[]() {
        uint64_t result=0;
        for (int i=0;i<36;++i) {
            float v=g.panel.lamps[i].light;
            require(v>=0 && v<=1,"panel brightness out of range");
            if (v>0) result|=1ull<<i;
        }
        return result;
    };
    for (unsigned side=0;side<4;++side) {
        r.side=side;
        for (int i=0;i<12;++i) g.codeDisplayStep(0,Tick);
        for (unsigned key=0;key<7;++key) {
            unsigned before=g.soundSequence;
            g.player.pos=r.point(r.across(origin)+8.1f,origin.y-4,r.depth(origin));
            g.codeDisplayStep(1<<key,Tick);
            require(!lit() && g.soundSequence==before,"input outside panel");
            g.player.pos=origin;
            for (int i=0;i<35;++i) {
                g.codeDisplayStep(i ? 0 : (1<<key),Tick);
                if (i==6) require(lit()!=expected[key],"missing panel delay",key);
            }
            require(lit()==expected[key] && g.soundSequence==before+1,"code symbol",key);
            for (int i=0;i<97;++i) g.codeDisplayStep(0,Tick);
            require(lit()==expected[key],"code cleared too early",key);
            for (int i=0;i<48;++i) g.codeDisplayStep(0,Tick);
            require(!lit(),"code stuck on",key);
        }
    }
    std::puts("code machine: seven symbols, four faces, rise, timeout and decay");
}
void orrery() {
    g.newGame();
    begin(AreaOrrery);
    auto& r=g.room();
    require(r.bodyCount==14,"incomplete planetarium");
    auto at=[&](unsigned id) {
        unsigned i=findBody(Orrery,id);
        return g.machines.poses[i].center(r.bodies[i]);
    };
    auto distance=[](Vec3 a,Vec3 b) {return std::hypot(a.x-b.x,a.z-b.z);};
    for (int frame=0;frame<6100;++frame) {
        g.orbitStep(Tick);
        auto sun=at(26),earth=at(30),moon=at(31),other=at(32);
        require(close(distance(sun,earth),3.75f) && close(distance(earth,moon),1.6875f) &&
                close(distance(sun,other),7.f),"orbit changed radius");
        require(close(distance(at(29),earth),std::sqrt(2.f)*1.875f) &&
                close(distance(at(27),sun),std::sqrt(2.f)*1.875f) &&
                close(distance(at(28),sun),std::sqrt(2.f)*3.875f),"detached arm");
        require(close(at(29).y,60.625f) && close(at(27).y,59.75f) && close(at(28).y,61.25f),
                "incorrect branch height");
        float t=g.machines.orbit;
        require(close(moon.x-earth.x,std::cos(t*.25f)*1.6875f) &&
                close(earth.z-sun.z,-std::sin(t*.375f)*3.75f),"wrong orbital direction");
        for (int id=33;id<=37;++id) {
            constexpr float rates[]={-1.5f,-.5f,-.25f,.25f,1.5f};
            unsigned i=findBody(Orrery,id);
            require(close(g.machines.poses[i].angle.y,t*rates[id-33]),"gear speed",id);
        }
    }
    std::puts("orrery: 14 parts, two full cycles, nested orbits and gear ratios");
}
void telescope() {
    g.newGame();
    begin(AreaTelescope);
    using Scope=Game::Telescope;
    auto& r=g.room();
    unsigned body=findBody(Pivot);
    Vec3 center=r.bodies[body].pivot;
    Input x{};
    x.interact=true;
    for (unsigned q=0;q<4;++q) {
        r.side=(q+3)&3;
        auto at=r.point(r.across(center),32.5f,r.depth(center)+3.125f);
        g.player.pos=r.point(r.across(center)+.5f,32.5f,r.depth(at));
        g.player.grounded=true;
        require(!g.telescopeStep(x,Tick),"aperture accepted outside edge");
        g.player.pos=at;
        g.player.grounded=false;
        require(!g.telescopeStep(x,Tick),"jump triggered telescope");
        g.player.grounded=true;
        r.side=(r.side+2)&3;
        require(!g.telescopeStep(x,Tick),"wrong face accepted");
        r.side=(r.side+2)&3;
        g.tick(x);
        require(g.scope.phase==Scope::Opening && g.scope.direction==r.side &&
                g.player.clip==GrabTomb && !g.canRotate(),"missing eyepiece transition");
        Input other{};
        other.jump=other.inventory=other.view=true;
        other.turn=1;
        other.move=1;
        for (int i=0;i<45;++i) g.tick(other);
        require(g.scope.phase==Scope::Viewing && !g.sight.active && g.overlay==Overlay::None &&
                g.player.grounded && r.side==((q+3)&3) && close(r.across(at),r.across(g.player.pos)),
                "controller leaked out of field of view");
        if (!q) {
            require(g.scope.index==-1,"missing leading silence");
            while (g.scope.index<0) g.tick({});
            constexpr char expected[]="RTLTLTRTRTLT";
            for (int i=0;i<96;++i) {
                unsigned bit=(expected[i/8]>>(7-i%8))&1;
                int visible=0,silent=0;
                for (int k=0;k<50 && g.scope.index==i;++k) {
                    unsigned frame=g.scope.field();
                    if (frame==2) ++silent;
                    else {
                        require(frame==bit && !silent,"incorrect binary star pattern",i);
                        ++visible;
                    }
                    g.tick({});
                }
                require(visible==(bit ? 30 : 15) && silent==15,"incorrect duty cycle",i);
            }
            for (int i=0;i<180;++i) {
                require(g.scope.field()==2,"missing inter-message gap",i);
                g.tick({});
            }
            require(g.scope.index==0 && g.scope.field()==0,"message failed to loop");
        } else require(g.scope.index==-3,"static field ran the transmitter");
        Input cancel{};
        if (!q) cancel.back=true;
        else if (q==1) cancel.map=true;
        else cancel.interact=true;
        g.tick(cancel);
        require(g.scope.phase==Scope::Closing,"cannot leave eyepiece");
        for (int i=0;i<23;++i) g.tick({});
        require(g.scope.phase==Scope::Release && g.player.clip==LetGoTomb,"missing turn back");
        for (int i=0;i<40 && g.scope.active();++i) g.tick({});
        require(!g.scope.active() && g.canRotate() && g.player.clip==Idle,"lost control on exit");
        if (q==3) break;
        r.side=0;
        g.player.pos=r.point(r.across(center)+1,center.y-2,r.depth(center)+1);
        g.tick(x);
        for (int i=0;i<150 && g.machines.handle>=0;++i) g.tick({});
        require(g.machines.poses[body].quarter==int(q)+1,"telescope failed to follow pivot");
    }
    std::puts("telescope: four fields, 96 bits, exact gaps, repeat and exit");
}
void clockTower() {
    g.replayEpoch=604800;
    g.newGame();
    g.playTime=58;
    begin(AreaClock);
    for (unsigned minute=1;minute<=2;++minute) {
        while (g.playTime<60*minute+15) {
            g.playTime+=Tick;
            g.secretStep(Tick);
        }
        require(g.clockOpen(0),"red hand missed a minute boundary");
        require(g.available(1),"red reward did not rematerialize");
    }
    g.newGame();
    begin(AreaClock);
    constexpr unsigned periods[]={60,3600,86400,604800};
    for (unsigned k=0;k<4;++k) {
        auto body=findBody(ClockHand,53+k);
        auto& m=g.machines.poses[body];
        auto& b=g.room().bodies[body];
        auto p=m.center(b);
        require(!m.hidden && close(p.x,41.5f+(k==0 ? -1.45f : k==2 ? 1.45f : 0)) &&
                close(p.z,35.5f+(k==1 ? 1.45f : k==3 ? -1.45f : 0)) &&
                close(p.y,62),"hand origin on entry",body);
    }
    auto advance=[](unsigned count) {
        for (unsigned j=0;j<count;++j) {
            g.secretStep(Tick);
            g.mechanismStep({},Tick);
        }
    };
    for (unsigned k=0;k<4;++k) {
        auto body=findBody(ClockHand,53+k);
        auto& m=g.machines.poses[body];
        g.replayEpoch=604800+periods[k]/4;
        advance(190);
        auto p=m.center(g.room().bodies[body]);
        require(g.clockOpen(k) && g.available(k+1),"incorrect quarter-period reward",body);
        require(close(p.x,41.5f) && close(p.z,35.5f) && close(p.y,63.45f),"offset axis",body);
        require(close(g.puzzle.ticking,1),"tick stopped early");
        g.collect(k+1);
        require(!g.available(k+1) && !m.hidden && m.glitch==0,"missing hand effect",body);
        g.effect=Reward::Anti;
        advance(120);
        require(!m.hidden && close(m.glitch,120*Tick),"hand effect paused or doubled",body);
        advance(32);
        require(m.hidden && m.glitch<0,"hand not removed",body);
        g.effect=Reward::None;
    }
    require(!g.puzzle.ticking && g.inventory.anti==4,"clock completion");
    g.replayEpoch+=604800;
    g.playTime=.25f;
    begin(AreaClock);
    require(!g.puzzle.ticking && close(g.clockSeconds(),151200.25f),"weekly rollover");
    for (unsigned k=0;k<4;++k)
        require(g.machines.poses[findBody(ClockHand,53+k)].hidden && !g.available(k+1),
                "collected hand reappeared on entry");
    g.replayEpoch=0;
    std::puts("OK: four clock axes, real time, weekly rollover and disappearing hands");
}

void totem() {
    g.newGame();
    begin(AreaFractal);
    auto& r=g.room();
    unsigned i=findBody(Valve);
    unsigned start=r.side;
    require(!r.rotatable() && !g.canRotate(),"FRACTAL free rotation");
    Input turn{};
    turn.turn=1;
    g.tick(turn);
    for (int tick=0;tick<35;++tick) g.tick({});
    require(r.side==start && !g.turning(),"turn without the totem");
    controller(i);
    for (int step=0;step<4;++step) {
        wind(1);
        require(r.views[r.side].count && !r.rotatable(),"empty intermediate projection");
    }
    wind(-1);
    wind(-1);
    release();
    require(r.side==((start+2)&3) && !g.canRotate(),"totem did not release");
    std::puts("OK: six totem turns in FRACTAL, no free rotation before or after");
}

void rails() {
    unsigned groups=0,solid=0,gaps=0,ends=0,contacts=0;
    for (unsigned l:{unsigned(AreaRails),unsigned(AreaWell2)}) {
        g.newGame();
        begin(l);
        auto& r=g.room();
        for (unsigned i=0;i<r.bodyCount;++i) {
            const auto& b=r.bodies[i];
            if (b.actor!=Rail) continue;
            ++groups;
            auto& m=g.machines.poses[i];
            for (unsigned k=0;k<17;++k) if (b.flags&(1u<<k)) {
                g.parkRails(k);
                auto end=r.bodies[i+b.extra].pivot;
                auto pos=m.center(b);
                require(close(end.x,pos.x) && close(end.y,pos.y) && close(end.z,pos.z) &&
                        m.spin==-1 && !m.stage,"wrong rail entrance",i);
                ++ends;
            }
            for (unsigned j=0;j<b.extra;++j) {
                const auto& edge=r.bodies[i+1+j];
                solid+=edge.flags==15;
                gaps+=edge.flags!=15;
                // Exercise each link forward and backward in every projection.
                for (int dir:{-1,1}) for (unsigned side=0;side<4;++side) {
                    r.side=side;
                    Vec3 start=dir==1 ? edge.pos : edge.pivot;
                    Vec3 finish=dir==1 ? edge.pivot : edge.pos;
                    m={};
                    m.spin=dir; m.slot=int(j);
                    m.place(b,start); m.dirty=true;
                    g.syncBodies();
                    auto& p=g.player;
                    p=Player{};
                    p.pos=start;
                    p.pos.y+=.5f;
                    require(g.standingOn()==int(i),"rail lost before departure",i);
                    g.railStep(i,true,.125f);
                    g.syncBodies();
                    auto c=m.center(b);
                    if (edge.flags==15) {
                        auto correct=mix(start,finish,.125f/edge.params[0]);
                        require(close(correct.x,c.x) && close(correct.y,c.y) && close(correct.z,c.z),
                                "wrong rail speed",i);
                    } else if (edge.flags&(1u<<side)) {
                        require(fabsf(r.across(start)-r.across(finish))<.001f &&
                                fabsf(r.depth(c)-r.depth(finish))<1,"depth connection",i);
                    } else {
                        require(fabsf(r.across(c)-r.across(start))<1 && m.spin==-dir,
                                "crossed a visible gap",i);
                    }
                    require(close(c.x,p.pos.x) && close(c.y+.5f,p.pos.y) && close(c.z,p.pos.z) &&
                            g.standingOn()==int(i),"lost rider",i);
                    contacts+=verify(i);
                }
            }
        }
    }
    require(groups==7 && solid==25 && gaps==9 && ends==8,"rail coverage");
    std::printf("OK: %u rail lifts, %u tracks, %u projection gaps, %u return spawns, %u contacts\n",
                groups,solid,gaps,ends,contacts);
}

void crystalCycle() {
    unsigned tiles=0,edges=0,warnings=0,raw[2]={},cues=0,heard=0;
    for (unsigned level:{AreaCmy,AreaCmyB}) {
        begin(World);
        begin(level);
        auto& r=g.room();
        unsigned index=level==AreaCmyB;
        // Put all sound-bearing triles within the spatial audio radius.
        if (level==AreaCmy) g.player.pos={11,62,11};
        for (unsigned s=0;s<r.shapeCount;++s) if (r.bodies[r.shapes[s].body].actor==Crystal) {
            ++tiles;
            ++raw[index];
        }
        require(g.crystalMs==0,"crystal cold start");
        for (unsigned ms=0;ms*38<960000;ms+=17) {
            unsigned phase=ms*38,part=phase/60000;
            unsigned first=g.soundSequence;
            g.crystals(ms ? 17 : 0);
            unsigned fired=0;
            for (unsigned i=0;i<r.bodyCount;++i) {
                const auto& b=r.bodies[i];
                if (b.actor!=Crystal) continue;
                auto& pose=g.machines.poses[i];
                unsigned mask=b.flags&65535;
                bool on=(mask>>part)&1;
                require(b.params[0]==38 && on!=pose.disabled,"step/collision disagreement",i);
                bool warn=on && !((mask>>((part+1)&15))&1) && phase%60000>27000;
                bool hidden=!on || (warn && int(std::round(((phase%60000)-27000)/5500.))%3==0);
                require(pose.hidden==hidden,"incorrect pre-beat flash",i);
                warnings+=on && hidden;
                if (ms && on && phase%60000<17*38 && !((mask>>((part+15)&15))&1)) {
                    ++edges;
                    if (!(b.extra&65535)) continue;
                    unsigned starts=0;
                    for (unsigned k=0;k<part;++k)
                        starts+=((mask>>k)&1) && !((mask>>((k+15)&15))&1);
                    bool alternate=starts%2 && (b.extra>>16);
                    unsigned sample=(b.extra>>(alternate ? 16 : 0))&65535;
                    auto event=g.sounds[(first+fired)%Game::CueCapacity];
                    require(unsigned(event.id)+1==sample,"crystal sample/alternate",i);
                    heard|=1u<<(unsigned(event.id)-unsigned(audio::Sound::Crystal1));
                    ++fired;
                }
            }
            cues+=fired;
            require(g.soundSequence==first+fired,"extra/missing sample at edge");
            if (phase%60000<17*38) for (unsigned side=0;side<4;++side) {
                unsigned checked=0;
                for (auto& p:r.supports(side)) if (p.shape()) {
                    auto id=r.shapes[p.shape()-1].body;
                    if (r.bodies[id].actor!=Crystal) continue;
                    require(p.active()!=g.machines.poses[id].disabled,"stale crystal surface",id);
                    ++checked;
                }
                require(checked==raw[index],"missing crystal colliders");
            }
        }
        unsigned previous=g.crystalMs;
        begin(AreaCmyFork);
        require(g.crystalMs==previous,"music restarted between rooms");
    }
    require(raw[0]==30 && raw[1]==232 && warnings>0 && edges>0 && cues>0,"crystal pattern coverage");
    std::printf("OK: %u crystals / four faces, %u rising edges, %u warning frames, %u samples (%u distinct)\n",
                tiles,edges,warnings,cues,__builtin_popcount(heard));
}

void verticalLoop() {
    g.newGame();
    begin(AreaZuCodeLoop);
    const auto& r=g.room();
    require(r.loops() && r.info.height==45,"loop height from map");
    for (unsigned i=0;i<LocationCount;++i)
        require(g.levels[i].loops()==(i==AreaZuCodeLoop),"loop flag on unrelated map",i);
    for (int direction:{-1,1}) {
        auto& p=g.player;
        p.pos={4.5f,(direction>0 ? 45.125f : -.125f)-Player::Height/2,2.5f};
        p.grounded=p.freeFall=p.ignoreFall=false;
        p.vertical=direction*8;
        p.departure=p.pos.y-direction*2;
        p.ignoreHeight=p.pos.y+.375f;
        g.camera.y=p.pos.y+2;
        g.lookOrigin.y=p.pos.y-.25f;
        g.stickyCenter.y=p.pos.y+1;
        float old=p.pos.y;
        g.wrapHeight();
        require(close(p.pos.y,old-direction*45) && close(p.pos.x,4.5f) &&
                close(p.pos.z,2.5f) && p.vertical==direction*8,"changed loop momentum");
        require(close(p.pos.y-p.departure,direction*2) && close(p.ignoreHeight,p.pos.y+.375f) &&
                close(g.camera.y,p.pos.y+2) && close(g.lookOrigin.y,p.pos.y-.25f) &&
                close(g.stickyCenter.y,p.pos.y+1),"loop seam camera drift");
        require(p.ignoreFall==(direction>0),"seam fall immunity");
        p.grounded=true;
        g.wrapHeight();
        require(!p.ignoreFall,"loop fall immunity after landing");
        p.grounded=false;
        p.pos.y=old;
        p.freeFall=true;
        g.wrapHeight();
        require(close(p.pos.y,old),"lethal fall restarted a loop");
    }
    std::puts("OK: vertical loop, camera continuity, fall thresholds and landing");
}

void rider() {
    g.newGame();
    begin(IndustrialHub);
    auto& r=g.room();
    unsigned i=findBody(SpinBlock,65);
    const auto& b=r.bodies[i];
    float high=-1000;
    for (const auto& p:r.supports()) {
        if (!p.solid() || !p.shape() || r.shapes[p.shape()-1].body!=i || p.y<=high) continue;
        high=p.y;
        g.player.pos=r.point((p.lo+p.hi)/2,p.y,p.depth);
    }
    require(g.standingOn()==int(i),"spin-block contact",i);
    Vec3 start=g.player.pos;
    unsigned side=r.side;
    unsigned rotated=0;
    for (int k=0;k<475;++k) {
        g.mechanismStep({},Tick);
        float dx=g.player.pos.x-b.pivot.x,dz=g.player.pos.z-b.pivot.z;
        require(close(hypotf(dx,dz),hypotf(start.x-b.pivot.x,start.z-b.pivot.z)),
                "orbit radius changed",i);
        if (side!=r.side) {
            ++rotated;
            side=r.side;
            require(verify(i)>0 && g.standingOn()==int(i),"rider slipped",i);
        }
    }
    require(rotated==4 && close(start.x,g.player.pos.x) && close(start.z,g.player.pos.z),
            "full orbit",i);
    std::puts("OK: four platform rotations with a rider");
}
}

int main(int argc,char** argv) {
    assert(argc==2);
    std::setbuf(stdout,nullptr);
    load(argv[1]);
    handles();
    winding();
    clockTower();
    telescope();
    codeDisplay();
    orrery();
    scriptedBolts();
    sharedWater();
    pistons();
    movingClimbs();
    rails();
    totem();
    crystalCycle();
    verticalLoop();
    rider();
}
