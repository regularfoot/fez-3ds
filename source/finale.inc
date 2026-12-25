// The gate sequence runs alongside the player. Only the pull at the top
// of the pyramid and the reconstruction take over the camera and input.
namespace {
float endInSine(float u) { return 1-cosf(QuarterTurn*bounded(u)); }
float endQuad(float u) { u=bounded(u); return u<.5f ? 2*u*u : 1-2*(1-u)*(1-u); }
float endCube(float u) { return u*u*u; }
float endFifth(float u) { return u*u*u*u*u; }
}

void Game::resetFinale() {
    ending=Finale{};
    auto& e=ending;
    if (location==AreaOctoheahedron) {
        e.stage=Finale::Exhibit;
    } else if (location==AreaStargate) {
        bool open=history.flags[location]&Finale::GateFlag;
        e.stage=open ? Finale::Portal : Finale::Rings;
        e.time=open ? 6 : 0;
        for (unsigned i=0;i<room().bodyCount;++i) {
            const auto& b=room().bodies[i];
            if (b.actor==StargateRing) {
                machines.poses[i].hidden=open;
                e.origin=b.pos;
            }
        }
    } else if (location==AreaPyramid) {
        for (unsigned i=0;i<room().bodyCount;++i)
            if (room().bodies[i].actor==MotherCube) {
                e.body=int(i);
                e.origin=room().bodies[i].pos;
                e.stage=Finale::Summit;
            }
    } else if (location==AreaHexRebuild) {
        e.stage=Finale::Zoom;
        e.origin={0,6,0};
        e.count=doorCubes()>64 ? 64 : doorCubes();
    } else if (endingVillage()) {
        e.stage=Finale::LastVillage;
        e.full=location==AreaVillageville3DEnd64;
        // Pixelizer sets its 2x lens before the door fade clears.
        e.zoom=e.full ? float(room().zoom()) : 2.f;
    }
}

void Game::finalRays(float t,float dt) {
    auto& e=ending;
    bool last=e.stage==Finale::Shine || location==AreaTempleOfLove;
    float chance=last ? .1f+.9f*endInSine(t/1.75f) : e.stage==Finale::Rings ? .2f : .25f;
    unsigned copies=last && t>1.5f ? 2 : 1;
    while (copies-- && e.rays<(last ? 150u : 50u)) {
        if (machines.chance()>=chance) continue;
        auto& ray=e.beam[e.rays++];
        ray.age=0;
        ray.angle=machines.chance()*4*QuarterTurn;
        ray.yaw=last ? -machines.chance()*2*QuarterTurn : 0;
        ray.speed=.1f+1.4f*machines.chance();
        ray.length=last ? 1 : 2+machines.chance()*8;
        ray.width=last ? (machines.chance()<.75f ? .1f : .4f) :
                         .5f+(ray.length/2.5f-.5f)*machines.chance();
    }
    for (unsigned i=e.rays;i--;) {
        auto& ray=e.beam[i];
        ray.age+=dt*.15f;
        if (ray.age>1) { ray=e.beam[--e.rays]; continue; }
        if (last) {
            ray.light=bounded(8*ray.age);
            // Once it reaches the edge, a longer ray has identical coverage.
            ray.length=fminf(128,ray.length*1.5f);
        } else {
            float u=.5f+.5f*cosf(ray.age*4*QuarterTurn);
            ray.light=1-endFifth(endFifth(u));
            ray.angle+=dt*ray.speed*(.1f+.2f*t*t/9);
        }
    }
    if (last) {
        float u=endFifth((t-.25f)/1.75f);
        e.scale=1;
        e.glow=endCube(bounded(t/2.5f));
        e.glare=1+4*u*u;
    } else {
        e.scale=1+t*t*.25f;
        e.glow=.125f+.875f*endCube(bounded((t-2)/3));
        e.glare=1+4*e.scale*endCube(fmaxf(t-2.5f,0)/1.5f);
    }
}

bool Game::finaleStep(float dt) {
    using F=Finale;
    auto& e=ending;
    auto& r=room();
    if (e.stage==F::Exhibit) return true;
    if (e.stage==F::LastVillage) {
        if (phase!=Playing) return false;
        finalVillage(dt);
        return true;
    }
    if (e.rebuild()) {
        if (act==Act::Restart) return false;
        rebuildStep(dt);
        return true;
    }
    if (e.stage==F::Portal) {
        e.time=fminf(6,e.time+dt);
        e.white=endInSine(1-e.time/6);
        return false;
    }
    if (e.stage==F::Rings) {
        float t=e.time+=dt;
        float u=bounded((t-19)/20);
        e.angle+=t<19 ? .005f*endInSine((t-8)/5) : .005f+.5f*u*u;
        e.wash=endCube(bounded((t-19)/18));
        for (unsigned i=0;i<r.bodyCount;++i) {
            const auto& b=r.bodies[i];
            if (b.actor!=StargateRing) continue;
            auto& m=machines.poses[i];
            float angle=(b.flags&2) ? -e.angle : e.angle;
            if (b.flags&1) m.angle.y=angle;
            else m.angle.x=angle;
            m.hidden=t>36.75f;
        }
        if (t>36.75f) {
            history.flags[location]|=F::GateFlag;
            e.start(F::Portal);
            e.rays=0;
            e.glare=e.wash=e.glow=0;
            e.white=1;
            change();
        } else if (t>33) {
            finalRays(t-33,dt);
            e.white=endFifth(bounded((t-36)/.75f));
        }
        return false;
    }
    if (e.body<0 || turning() || phase!=Playing) return false;
    auto& m=machines.poses[e.body];
    float target=r.side*QuarterTurn;
    float& x=(r.side&1) ? player.pos.z : player.pos.x;
    float height=Player::Height*.5f;
    // If the pull overlaps the entrance spiral, Dot still supplies
    // direction while the pyramid owns the center. A normal ascent
    // finishes the spiral long before reaching the summit.
    auto spiralPull=[&]() {
        float gap=tour.from.y-player.pos.y-height;
        float duration=fmaxf(.5f,.45f*gap);
        e.stepTime=bounded(e.stepTime+dt/duration);
        float u=sinf(QuarterTurn*e.stepTime);
        tour.angle=r.side+4*roundf(duration*.1f)*endInSine(u);
        return u;
    };
    if (e.stage==F::Summit) {
        e.time=remainderf(e.time+dt*.5f,4*QuarterTurn);
        m.angle.y=remainderf(m.angle.y-dt*.375f,4*QuarterTurn);
        m.displacement.y=.5f*sinf(e.time);
        if (fabsf(x-25)>=1 || fabsf(player.pos.y+height-168-m.displacement.y)>=1 ||
            fabsf(remainderf(m.angle.y-target,4*QuarterTurn))>=.25f) return false;
        e.start(F::Capture);
        if (act==Act::DotSpiral && r.hiddenDot()) {
            e.stepTime=bounded(actTime/tour.duration);
            float u=spiralPull();
            camera=tour.from;
            // The spiral volume retains its lower edge from level entry.
            camera.y-=(tour.duration/.45f-4.f/r.zoom())*u;
        }
        e.camera=camera;
        player.pose(AirPanic);
        player.vertical=player.speed=0;
        player.grounded=false;
        playAt(Fx::PyramidWhite,player.pos);
        return true;
    }
    e.time+=dt;
    if (act==Act::DotSpiral && r.hiddenDot()) spiralPull();
    m.displacement.y*=.975f;
    m.angle.y+=.025f*remainderf(target-m.angle.y,4*QuarterTurn);
    x+=.025f*(25-x);
    player.pos.y+=.025f*(167.875f-height-player.pos.y);
    player.frameIndex=r.atTime(AirPanic,e.time);
    Vec3 center=player.pos;
    center.y+=height;
    camera=mix(e.camera,center,.025f);
    if (act==Act::DotSpiral && r.hiddenDot() && e.stepTime>=1) {
        // Once Dot releases the view, follow the player vertically
        // and in depth. Keep the pyramid's horizontal framing.
        camera.y=center.y+4.f/r.zoom();
        if (r.side&1) camera.x=center.x;
        else camera.z=center.z;
    }
    e.origin=center;
    finalRays(e.time,dt);
    if (e.time>6) {
        entry=0;
        location=AreaHexRebuild;
        reset();
        ++transitions;
    }
    return true;
}

void Game::rebuildStep(float dt) {
    auto& e=ending;
    using F=Finale;
    bool full=e.count==64;
    float t=e.time+=dt;
    constexpr float tau=4*QuarterTurn;
    auto light=[this](float intensity) -> uint32_t {
        return 0xff000000u|(machines.chance()<intensity ? 255u : 0)|
               (machines.chance()<intensity ? 0xff00u : 0)|
               (machines.chance()<intensity ? 0xff0000u : 0);
    };
    player.pose(e.stage==F::Zoom && t>7 ? WithFez : Idle);
    player.frameIndex=room().atTime(player.clip,t);
    camera={0,4.5f,0};
    e.frozen=false;
    switch (e.stage) {
        case F::Zoom:
            if (t<=dt) playAt(Fx::RebuildZoom,player.pos);
            if (t>.25f) e.zoom/=.99f+.01f*endInSine(t/10);
            camera.y=.125f+.25f*sinf(t)*(1-endInSine(t/11));
            if (t>11) {
                e.start(F::Flicker);
                e.time=-1;
                e.zoom=3;
                e.light=0xff000000;
                camera.y=4.5f;
            }
            break;
        case F::Flicker: {
            if (t>=-.25f && t-dt<-.25f) playAt(Fx::RebuildAppear,player.pos);
            float u=bounded(t/1.25f);
            if (machines.chance()<.5f) e.light=light(u*u);
            if (t>2.25f) { e.start(F::Fill); e.light=0xffffffffu; }
            break;
        }
        case F::Fill: {
            e.angle=tau*3*sineEase(t/11);
            float filled=endQuad(t/10)*e.count;
            for (unsigned i=0;i<e.count;++i) {
                float u=endInSine(filled-i);
                if (u>.125f && e.lit<=i) {
                    e.lit=i+1;
                    playAt(Fx::RebuildCell,player.pos);
                }
                if (filled>=i+1) e.colors[i]=0xffffffffu;
                else e.colors[i]=u>0 && machines.chance()<u ? light(u) : 0;
            }
            if (t>12) {
                e.start(F::First);
                playAt(Fx::MotorOne,player.pos);
            }
            break;
        }
        case F::First: case F::Second: case F::Failure: {
            bool first=e.stage==F::First, last=e.stage==F::Failure;
            float v=last ? t/6 : sinf(QuarterTurn*bounded(t/(first ? 5 : 4)));
            float u=endCube(v);
            u*=u;
            float delta=fminf(.05f,u-e.last);
            e.last=u;
            e.hex=delta>(first ? .00825f : last ? .0125f : .01f);
            e.angle=tau*(first ? 4 : last ? 20 : 5)*u;
            if (!first && !full) {
                float x=delta/(last ? .0375f : .01f);
                float y=x*x*x*x;
                e.noise=unsigned((last ? bounded(y)*(500+250*machines.chance()) :
                                          y*(7+10*machines.chance()))+.5f);
                e.frozen=machines.chance()<(last ? delta*delta*60 : delta*.25f);
            }
            if (first && t>5) {
                e.start(F::Second);
                playAt(Fx::MotorTwo,player.pos);
            } else if (last && t>8) {
                e.stage=F::Crash;
                e.time=0;
            } else if (!first && !last && t>(full ? 4.5f : 4)) {
                e.start(full ? F::Smooth : F::Failure);
                playAt(full ? Fx::MotorOk : Fx::MotorCrash,player.pos);
            }
            break;
        }
        case F::Crash:
            e.frozen=true;
            if (t>2) {
                e.noise=0;
                enter(Act::Restart);
            }
            break;
        case F::Smooth: {
            float f=endQuad(t/10);
            e.angle=tau*18*f;
            e.hex=f>.425f;
            if (t>10) {
                e.start(F::Shine);
                playAt(Fx::HexWhite,player.pos);
            }
            break;
        }
        case F::Shine:
            finalRays(t,dt);
            if (t>4) flow.reboot(*this);
            break;
        default: break;
    }
}

// The two houses load their own exit village. The intro to each movie
// still uses the real village mesh and Gomez's camera, prior to the first cut.
void Game::finalVillage(float dt) {
    auto& e=ending;
    using F=Finale;
    const auto& r=room();
    float t=e.time+=dt;
    auto cue=[&](float at,Fx id) { if (t>=at && t-dt<at) playAt(id,player.pos); };
    if (e.film==F::Wait) {
        player.pose(Idle);
        player.frameIndex=r.atTime(Idle,t);
        e.camera=hero();
        e.camera.x+=.125f;
        e.camera.y+=Player::Height*.5f+2;
        if (!e.full) {
            if (t<=dt) e.origin=camera;
            camera=mix(e.origin,e.camera,smooth(t/.625f));
        }
        if (t>5) {
            e.camera=camera;
            e.cut(e.full ? F::ZoomOut : F::Pixelizer);
        }
        return;
    }
    if (e.full) {
        switch (e.film) {
            case F::ZoomOut: {
                float u=bounded(t/35);
                e.zoom/=(1+.0086f*u*u);
                camera=mix(e.camera,{r.info.width*.5f,r.info.height*.5f,r.info.depth*.5f},sineEase(t/15));
                if (t>33) { e.cut(F::Space); e.radius=1.25f; }
                break;
            }
            case F::Space:
                // The blue frame stays still for two seconds. Radius,
                // point spacing and the three sound cues share the clock
                // that starts after the hold. Keep e.time for the shot.
                if (t-dt<=2) { e.stepTime=.001f; break; }
                t=e.stepTime+=dt;
                e.radius*=1.005f;
                cue(.25f,Fx::BlueZoom);
                cue(7.5f,Fx::CubesAppear);
                cue(24,Fx::CubesFade);
                if (t>26) { e.cut(F::Dots); e.radius=.0625f; e.angle=0; playAt(Fx::DotAppear,player.pos); }
                break;
            case F::Dots:
                if (e.radius<11000) e.radius*=1.00625f;
                if (t<33) {
                    float quantum=dt*sqrtf(fmaxf((e.radius-50)/200,1));
                    e.angle+=quantum*endInSine((t-2)/7);
                    e.stepTime+=quantum*(1+.5f*sinf(t/3));
                }
                cue(4,Fx::DotStart);
                cue(14,Fx::DotsAppear);
                if (t>36) e.cut(F::Noise);
                break;
            case F::Noise:
                if (t>3) { e.cut(F::SwitchOff); playAt(Fx::TvOff,player.pos); }
                break;
            case F::SwitchOff:
                if (t>6.5f) flow.finish(*this);
                break;
            default: break;
        }
        return;
    }
    switch (e.film) {
        case F::Pixelizer: {
            e.stepTime+=dt;
            float size=e.pixelStep*.1f;
            if (e.stepTime>3/fmaxf(1,size*size)) { ++e.pixelStep; e.stepTime=0; }
            float s=sinf(QuarterTurn*bounded(t/57));
            camera.y=e.camera.y-2*s;
            // Start at the village's 2x script zoom and end six blocks across.
            constexpr float span=F::filmWidth/16.f;
            e.zoom=span/(span*.5f-(span*.5f-6)*s*s);
            if (t>57) e.cut(F::GridWait);
            break;
        }
        case F::GridWait: if (t>2) e.cut(F::GridTurn); break;
        case F::GridTurn: if (t>12) e.cut(F::GridAlign); break;
        case F::GridAlign: if (t>12) e.cut(F::GridRise); break;
        case F::GridRise: if (t>12) { e.cut(F::FractalReveal); e.radius=2; } break;
        case F::FractalReveal:
            e.radius*=1.0025f;
            if (t>5) { e.cut(F::FractalSpin); e.radius=4.188076f; }
            break;
        case F::FractalSpin:
            e.radius*=1.0025f+.0725f*bounded(t/18);
            e.angle+=.02f*powf(bounded((t/18-.1f)/.7f),2);
            if (e.radius>40) { e.radius*=.5f; ++e.recycledShells; }
            if (t>18) { e.cut(F::AxisAppear); e.radius*=.5f; }
            break;
        case F::AxisAppear:
            e.radius*=1.075f;
            e.angle+=.02f;
            if (e.radius>20*16384) e.cut(F::AxisPush);
            break;
        case F::AxisPush:
            e.angle+=.025f*(1-bounded(t/6));
            if (t>6) { e.cut(F::Helix); e.radius=3; e.angle=0; }
            break;
        case F::Helix:
            e.radius*=1.015f-.005f*powf(bounded(t/10),2);
            e.angle+=1-endCube(1-.015f*(1-bounded(t/10)));
            if (t>=10) e.cut(F::Strand);
            break;
        case F::Strand:
            e.radius*=1.01f;
            if (t>=7.42f) { e.cut(F::Tetra); e.radius=10; }
            break;
        case F::Tetra:
            e.radius/=1.0025f+.01375f*bounded(t/14);
            if (t>=14) e.cut(F::Align);
            break;
        case F::Align: if (t>12) e.cut(F::Pan); break;
        case F::Pan: if (t>6) e.cut(F::Rotate); break;
        case F::Rotate: if (t>6) { e.cut(F::CubeReveal); e.radius=.001f; e.angle=0; } break;
        case F::CubeReveal:
            e.radius*=1.01f+.04f*powf(1-bounded(t/3),2);
            e.angle+=.0025f*bounded(t/3-1);
            if (t>10) e.cut(F::CubeZoom);
            break;
        case F::CubeZoom:
            e.radius*=1.01f;
            e.angle+=.0025f;
            if (t>12) {
                location=AreaDrum;
                entry=0;
                reset();
                // The solo starts in daylight regardless of the hour at the gate.
                sun.hour=12;
                ++transitions;
                room().side=2;
                e.stage=F::LastVillage;
                e.cut(F::DrumZoom);
                player.left=false;
                player.pose(DrumsIdle);
                e.zoom=128;
                player.pos={15.09375f,12.3125f-Player::Height*.5f,18.33866f};
                camera={15.25f,12.65625f,18.33866f};
            }
            break;
        case F::DrumZoom:
            e.zoom=4/fmaxf(.001f,endCube(sinf(QuarterTurn*bounded(t/6))));
            player.frameIndex=r.atTime(DrumsIdle,t);
            if (t>6) {
                e.cut(F::Solo);
                playAt(Fx::Solo,player.pos);
            }
            break;
        case F::Solo:
            if (player.clip==DrumsIdle || e.stepTime>=r.length(player.clip)) {
                player.pose(Clip(DrumsCrash+int(machines.chance()*5.999f)));
                e.stepTime=0;
            }
            e.stepTime+=dt*(1+3*bounded(t/15));
            player.frameIndex=r.atTime(player.clip,fminf(e.stepTime,r.length(player.clip)-.001f));
            e.angle+=1+.75f*dt*sinf(t);
            if (t>15) { e.cut(F::JumpUp); player.pose(Victory); }
            break;
        case F::JumpUp: {
            float u=bounded(t/4.5f);
            player.frameIndex=r.atTime(Victory,fminf(t,r.length(Victory)-.001f));
            player.pos.y=12.3125f-Player::Height*.5f+8*u*(2-u);
            camera.y=12.65625f+8*u*(2-u);
            e.angle+=1+.75f*dt*sinf(t);
            if (t>4.5f) { e.cut(F::Splash); playAt(Fx::LogoZoom,player.pos); }
            break;
        }
        case F::Splash:
            if (endInSine((1+t*.75f)/5)>=.999f) flow.finish(*this);
            break;
        default: break;
    }
}
