#include "room.hpp"

namespace fez {
namespace {
float quadratic(float t) {
    t=bounded(t);
    return t<.5f ? 2*t*t : 1-2*(1-t)*(1-t);
}
float cubic(float t) {
    t=bounded(t);
    return t<.5f ? 4*t*t*t : 1-4*(1-t)*(1-t)*(1-t);
}
float rise(float t) { return cubic((t-1.5f)*.2f); }
float backOut(float t) { return quadratic((t-1)*.5f); }
}

float Ceremony::randomWord() {
    matrixSeed^=matrixSeed<<13;
    matrixSeed^=matrixSeed>>17;
    matrixSeed^=matrixSeed<<5;
    return (matrixSeed>>8)*(1.f/16777216);
}

void Ceremony::matrix(const Room& r,float t,float dt) {
    // The emit probability also controls the size of each group. The
    // source stores local centres in MatrixMesh, not screen coordinates.
    float chance=.05f+(t>10 ? 1-(t-10)/3 : 2*powf(t*.1f,6));
    if (randomWord()<chance) {
        for (int j=0;j<=int(floorf(chance)) && wordCount<160;++j) {
            unsigned glyph=2+unsigned(randomWord()*8);
            auto& f=r.frame(r.sprites[glyph].idle,0);
            float x=(randomWord()-.5f)*(beamWidth-f.w/16.f);
            float low=fmaxf(1,t/3);
            float speed=low+(3*t-low)*randomWord();
            words[wordCount++]={x,beamHeight-1-f.h/32.f,speed,glyph};
        }
    }
    for (unsigned i=0;i<wordCount;) {
        auto& w=words[i];
        w.y-=dt*w.speed;
        w.speed*=1+dt*.5f;
        if (w.y < -beamHeight) w=words[--wordCount];
        else ++i;
    }
}

void Ceremony::sparkle(const Room& r,float dt,bool spawning) {
    // One random instant in each 1/12-second interval. The spawn volume
    // is fixed when ELDERS loads, four triles toward the viewer.
    if (spawning) {
        nextBatch-=dt;
        nextSpark-=dt;
        if (nextSpark<=0 && sparkCount<200) {
            Vec3 center=Room::unproject(r.front(),0,Player::Height*.5f,4);
            Vec3 pos={r.info.spawn.x+center.x+randomWord()*2-1,
                      r.info.spawn.y+center.y+5+randomWord()*15,
                      r.info.spawn.z+center.z+randomWord()*2-1};
            auto channel=[&](){return .5f+.2f*randomWord();};
            sparks[sparkCount++]={pos,{channel(),channel(),channel()},
                                 -.25f-randomWord()*.5f,.2f*randomWord()-.1f,0};
            nextSpark=fmaxf(nextBatch,0)+randomWord()/12;
            nextBatch+=1.f/12;
        }
    }
    float drag=exp2f(-dt*.1f);
    for (unsigned i=0;i<sparkCount;) {
        auto& p=sparks[i];
        p.age+=dt;
        if (p.age>=15) { p=sparks[--sparkCount]; continue; }
        p.speed*=drag;
        p.drift*=drag;
        p.pos.y+=dt*p.speed;
        p.pos.z+=dt*p.drift;
        ++i;
    }
}

void Ceremony::summon(float t,float dt) {
    if (t<14.75f) {
        float s=fmaxf(t-2,0)*.2f;
        float rate=1+s*s*s*s;
        if (t>2 && t<12 && (nextWave-=dt)<=0) {
            waves[wave++%64]=5;
            nextWave=rate>15 ? 0 : nextWave+1.28f/(rate*rate);
        }
        for (auto& radius:waves) {
            if (radius<=1) continue;
            radius-=dt*rate;
        }
    } else {
        float u=1-bounded((t-14.75f)/9.75f);
        float speed=13*powf(1-u*u,6);
        dotAngle-=speed*dt;
        phi+=powf(speed,1.125f)*dt;
    }
}

float Ceremony::chance() {
    random^=random<<13;
    random^=random>>17;
    random^=random<<5;
    return (random&0xffff)/65536.f;
}

void Ceremony::spinRays(float dt) {
    // The full version uses untextured blades, each on its own plane.
    // The X scale doubles on every UpdateRays call, including at birth.
    if (streakCount<150 && chance()<.25f) {
        float half=chance()<.75f ? .05f : .25f;
        streaks[streakCount++]={-chance()*float(M_PI),chance()*float(2*M_PI),half,0,1};
    }
    for (unsigned i=0;i<streakCount;++i) {
        auto& ray=streaks[i];
        ray.age+=dt*.15f;
        // The entire orthographic frustum fits inside this length. Limit
        // off-screen coordinates for PICA before exponentiation overflows.
        ray.length=fminf(128,2*ray.length);
    }
}

void Ceremony::burst(float t,float dt) {
    // Sample one distribution per simulation tick. Both eyes see the
    // same coloured beams, including the ones fading at the horizon.
    bool wide=t>.25f;
    if (t<2.5f && rayCount<150 && chance()<(wide ? .5f : .25f)) {
        auto& ray=rays[rayCount++];
        ray.angle=chance()*float(M_PI);
        ray.half=chance()*.09375f;
        ray.speed=(.5f+chance())*(wide ? 6 : 3);
        if (chance()<.5f) ray.speed=-ray.speed;
        ray.age=0;
        ray.opacity=1;
        ray.length=55;
    }
    unsigned count=0;
    for (unsigned i=0;i<rayCount;++i) {
        Ray a=rays[i];
        a.angle+=a.speed*.01f;
        a.age+=dt;
        a.speed*=.975f;
        if (a.angle-a.half<.1f || a.angle+a.half>float(M_PI)-.1f) a.opacity*=.8f;
        else if (a.age>1) a.opacity*=.9f;
        else a.opacity=1;
        if (t>2.5f) { a.opacity*=.6f; a.length*=.6f; }
        if (a.angle>=a.half && a.angle<=float(M_PI)+a.half && a.opacity>=.004f)
            rays[count++]=a;
    }
    rayCount=count;
}

void Ceremony::generateCubes() {
    spinSteps=0;
    spread=0;
    for (unsigned i=0;i<64;++i) {
        Vec3 offset={float(i>>4)-1.5f,float((i>>2)&3)-1.5f,float(i&3)-1.5f};
        for (unsigned small=0;small<2;++small) {
            auto& shard=shards[i+64*small];
            float radius=small ? .5f+.5f*chance() : 1;
            shard.origin={offset.x*radius,offset.y*radius,offset.z*radius};
            shard.yaw=int(chance()*4)*float(M_PI/2);
            float speed=.5f+chance()*4.5f;
            shard.direction={offset.x*speed,offset.y*speed,offset.z*speed};
            float x=chance()*2-1,y=chance()*2-1,z=chance()*2-1;
            float norm=sqrtf(x*x+y*y+z*z);
            shard.axis=norm>0 ? Vec3{x/norm,y/norm,z/norm} : Vec3{0,1,0};
            shard.speed=chance()*float(M_PI/1000);
        }
    }
}

float Ceremony::Faults::next() {
    // Separate stream: drawing glitches cannot change the path of a cube.
    seed=1664525u*seed+1013904223u;
    return (seed>>8)*(1.f/16777216);
}

unsigned Ceremony::Faults::countAt(float time) {
    float t=bounded(time/13);
    float t2=t*t,t5=t2*t2*t;
    return 2+unsigned(400*t5*t5+.5f);
}

void Ceremony::Faults::animate(unsigned count,float dropout) {
    active=count<Capacity ? count : Capacity;
    auto limit=[](int n,int lo,int hi) { return n<lo ? lo : n>hi ? hi : n; };
    auto place=[&](Block& b) {
        b.x=int(next()*62)-8;
        b.y=int(next()*38)-8;
    };
    while (allocated<active) {
        auto& b=blocks[allocated++];
        place(b);
        int a=1+int(next()*4),d=1+int(next()*2);
        bool tall=next()>.75f;
        b.width=tall ? d : a;
        b.height=tall ? a : d;
        b.u=uint8_t(next()*32);
        b.v=uint8_t(next()*32);
    }
    if (next()<.05f) rate=10*(1-cosf(next()*float(M_PI/2)));
    for (unsigned i=0;i<active;++i) {
        auto& b=blocks[i];
        if (b.hidden && --b.hidden) continue;
        if (next()<dropout) b.hidden=1+uint8_t(next()*29);
        if (next()<.075f*rate) {
            b.u=limit(b.u+int(next()*5)-2,0,31);
            b.v=limit(b.v+int(next()*3)-1,0,31);
        }
        if (next()<.075f*rate) {
            bool tall=b.width<b.height;
            b.width=limit(b.width+int(next()*3)-1,1,tall ? 2 : 4);
            b.height=limit(b.height+int(next()*3)-1,1,tall ? 4 : 2);
            if (next()<.75f) {
                b.x=limit(b.x+int(next()*3)-1,-8,54);
                b.y=limit(b.y+int(next()*3)-1,-8,30);
            }
        }
        if (next()<.015f*rate) place(b);
    }
}

void Ceremony::Faults::shatter(const Ceremony& h,float time) {
    // Freeze the same picture for both eyes. The fixed-step clock and
    // audio still reach the simulated reboot exactly fifteen seconds in.
    if (hold) {
        if (time<=13) --hold;
        return;
    }
    orbit=h.orbit;
    spread=h.spread;
    steps=h.spinSteps;
    animate(countAt(time),.04f);
    float chance=time<8 ? 0 : time<10 ? .001f : time<11 ? .1f : time<=13 ? .01f : 1;
    if (chance>0 && next()<chance) hold=1+unsigned(next()*29);
}

void Ceremony::addSpin(int direction) {
    // A quarter-turn changes the target speed. Reversals preserve
    // momentum but reverse the rotation of the hexahedron.
    spin=fabsf(spin);
    target=fabsf(target);
    if (spin<3) { spin+=3; target+=4; }
    else target*=3;
    spin*=direction;
    target*=direction;
    ++turns;
}

float Game::zoom() const {
    float target=targetZoom();
    if (framingTime<=0 || (ending.controls() && ending.stage!=Finale::Capture) || location==Elders) return target;
    return target+(framingFrom-target)*smooth(framingTime);
}

float Game::targetZoom() const {
    if (ending.stage==Finale::LastVillage && (ending.film==Finale::Space || ending.film>=Finale::Dots))
        return 2;
    if (ending.rebuild() || ending.stage==Finale::LastVillage) return fmaxf(.0001f,ending.zoom);
    // The stargate's rings must stay above the two exits in the same shot.
    if (levelLocksZoom()) return float(room().zoom());
    // The LCD preference only frames exploration. Preserve the authored
    // starting scale for camera paths and their subsequent zoom keyframes.
    const bool film=filmCamera();
    const float field=film ? float(room().zoom()) : room().fieldZoom(flow.store.worldScale);
    if (presenting() || returnView>0) {
        float u=presenting() ? smooth(effectTime/.5f) : smooth(returnView);
        return field+(4-field)*u;
    }
    const float t=actTime;
    switch (act) {
        case Act::Meeting: return field+(3-field)*quadratic(t*.5f);
        case Act::Warp: return 3;
        case Act::Rise: return 3-rise(t);
        case Act::HatFall: return t>4 ? 15 : 2;
        case Act::Burst: return t>2.5f ? 10 : t>.25f ? 1 : 15;
        case Act::Yay: return 10;
        case Act::FirstTurn: return 10-8*backOut(t);
        default: {
            if (location==Elders) return 2;
            const float wide=room().zoom();
            return wide+(field-wide)*smooth(fieldBlend);
        }
    }
}

float Game::pixelsPerUnit() const {
    // Fit 720 script lines into 240 LCD lines, including both exit villages.
    return zoom()*(16.f/3);
}

float Game::hexOpacity() const {
    if (location!=Elders || act<Act::Rise) return 0;
    if (act<=Act::Gift) return 1;
    if (act==Act::Disappear) return 1-sineEase(actTime*.5f);
    if (act==Act::FirstTurn) return quadratic(actTime-3);
    return 0;
}

Vec3 Game::gem() const {
    if (act==Act::Warp) return story.hexa;
    Vec3 center=story.origin;
    if (act==Act::Rise) center.y+=3.5f+4.5f*rise(actTime);
    else if (act==Act::FirstTurn || act==Act::Shatter) {
        center=room().info.spawn;
        center.y+=8.46875f+.25f*sinf(ritual.hover);
    } else center.y+=8+.25f*sinf(ritual.hover);
    return center;
}

Vec3 Game::hero() const {
    Vec3 p=player.pos;
    if (player.clip==OverLadder) {
        // The seven frames already contain the horizontal travel.
        const auto& r=room();
        return r.point(r.across(player.hoistFrom)+(player.left ? -6.f : 6.f)/16,
                       player.hoistTo.y-1.f/16,r.depth(p));
    }
    if (player.clip==Lower) {
        // The entire descent is in the sheet. Its final cel has one more
        // transparent row under the feet than the resting back grab.
        p.y=player.hoistTo.y-10.f/16;
        return p;
    }
    if (player.changingGrip()) {
        const auto& r=room();
        float facing=player.left ? -1.f : 1.f;
        float lip=r.across(p)+(player.clip==LowerCorner ? -facing : facing)*player.lipReach;
        float offset=player.clip==LowerCorner ? -2.5f : player.clip==CornerToBack ? -4.f : -2.f;
        return r.point(lip+facing*offset/16,player.hoistTo.y-9.f/16,r.depth(p));
    }
    if (player.clip==HangBack || player.clip==HangFront ||
        player.clip==ShimmyBack || player.clip==ShimmyFront ||
        player.clip==Hoist || player.clip==PullFront) {
        // Anchor the entire sequence to the lip, not to the collision feet.
        // PullFront omits the transparent bottom row of the other sheets.
        float padding=player.clip==PullFront ? 8.f : 9.f;
        p.y=player.hoistTo.y-padding/16.f;
        return p;
    }
    if (player.clip==Corner || player.clip==PullCorner) {
        // The corner sheets contain the whole climb. Their origin stays at
        // the block lip while the collision body moves onto the platform.
        // Both sheets have a 32-pixel padded height and a -1.5 px Y offset,
        // putting the bottom 9 trixels below the lip in the desktop renderer.
        const auto& r=room();
        bool pull=player.clip==PullCorner;
        const auto& from=pull ? player.hoistFrom : player.pos;
        float offset=player.lipReach+(pull ? 2.5f : -1.f)/16;
        return r.point(r.across(from)+(player.left ? -offset : offset),
                       player.hoistTo.y-9.f/16,r.depth(p));
    }
    // The ending villages keep the entry anchor inside the open door.
    // The shot starts one block outside it on the front of the porch.
    if (ending.stage==Finale::LastVillage && endingVillage()) p.z+=1;
    if (player.clip>=DrumsIdle && player.clip<=DrumsTwirl) p.y+=.5f/16;
    if (presenting()) {
        Vec3 origin=effectPos;
        if (effect!=Reward::Map) { origin.x-=.5f; origin.z-=.5f; }
        return room().point(room().across(p),p.y+rewardLift,room().depth(origin)+2.f);
    }
    if (effect==Reward::Chest)
        return room().point(room().across(p),p.y,room().depth(effectPos)+1.5f);
    if (act>=Act::Beam && act<=Act::Disappear) {
        float s=bounded((actTime-5.5f)/3);
        float lift=act==Act::Beam ? sinf(s*float(M_PI/2)) :
                   act==Act::Disappear ? 1-sineEase(actTime*.5f) : 1;
        p.y+=3*lift;
    }
    return p;
}

float Game::hatStep() const {
    if (act!=Act::HatFall) return 1;
    float t=bounded(actTime/20);
    return .5f*(sinf(t*float(M_PI/2))+1-(1-t)*(1-t));
}

Vec3 Game::hat() const {
    // Both meshes use the same feet origin. The red texels in LookUp
    // span [-4,0) horizontally and [16,19) vertically in trixels.
    Vec3 p=player.pos;
    const auto& r=room();
    float f=hatStep();
    if (glasses()) {
        // The glasses are a 1 by 1/4 plane. Their anchor is lower and
        // shifted along world Z, independent of the front face.
        Vec3 point=r.point(r.across(p)+(player.left ? .25f : -.25f)*f,
                           p.y+20.46875f+(.796875f-20.46875f)*f,r.depth(p)+4);
        point.z-=.21875f*f;
        return point;
    }
    return r.point(r.across(p)+(player.left ? 2.f : -2.f)*f/16,
                   p.y+20.46875f+(17.5f/16-20.46875f)*f,r.depth(p)+4);
}

void Game::eldersCamera() {
    float t=actTime;
    if (act==Act::Meeting) {
        camera=mix(ritual.from,story.hexa,quadratic(t*.5f));
        return;
    }
    if (act==Act::Warp) {
        camera=story.hexa;
        if (t>3 && t<13) {
            float amplitude=.25f*(13-t)*.1f;
            camera.x+=amplitude*sinf(133*t);
            camera.y+=amplitude*sinf(157*t);
        }
        return;
    }
    camera=room().info.spawn;
    camera.y+=4.46875f;
    if (act==Act::Rise) camera.y+=4*rise(t);
    else if ((act==Act::HatFall && t>4) || (act==Act::Burst && t<=.25f)) {
        camera=hat();
        camera.y-=.25f;
    } else if (act==Act::Burst && t<=2.5f) camera.y+=15;
    else if (act==Act::Burst || act==Act::Yay) camera.y-=3;
    else if (act==Act::FirstTurn) {
        float u=bounded((t-1)*.5f);
        camera.y+=7*u*u-3;
        // Keep the original cubic buildup of the camera shake. Limit
        // the displacement on the 240-line LCD so it stays within two
        // pixels at the stop, and move the room and the cube together.
        float s=bounded(fabsf(ritual.spin)/100);
        float shake=s*s*s*(2.f/pixelsPerUnit());
        camera.x+=shake*sinf(23*t);
        camera.z+=shake*sinf(29*t);
        camera.y+=shake*sinf(31*t);
    } else camera.y+=4;
}

float Game::glitch() const {
    if (ending.rebuild()) return ending.noise/400.f;
    return act==Act::FirstTurn || act==Act::Shatter ? ritual.faults.active/400.f : 0;
}

bool Game::eldersStep(Input in,float dt) {
    auto& h=ritual;
    auto& tip=tutorial;
    float t=actTime;
    if (act>=Act::Greeting && act<=Act::Gift) h.hover+=dt*.5f;
    if (act==Act::Matrix && t<10) h.trailTime+=dt;
    else if (act>=Act::Matrix && h.trailTime>0) h.trailTime=fmaxf(0,h.trailTime-2*dt);
    if ((act==Act::Disappear && t>=1) || act==Act::BeamGrow || act==Act::HatFall)
        h.sparkle(room(),dt,true);
    else if (act==Act::Burst && t<.1f) h.sparkle(room(),dt,false);
    else h.sparkCount=0;
    switch (act) {
        case Act::Warp:
            // NowLoadingHexahedron: outline, wire, solid, Dot, spin,
            // rays, white fill. The last Geezer line is asynchronous.
            h.summon(t,dt);
            if (page>=0 && (t>=3 || in.back)) page=speaker=-1;
            if (t>=3) player.pose(LookUp);
            if (t>=25) {
                location=Elders;
                entry=portal=0;
                reset();
                enter(Act::Rise);
            }
            break;
        case Act::Rise:
            if (h.spin>.5f) h.spin*=.98f;
            h.rotation+=h.spin*.01f;
            if (t>=6.5f) enter(Act::Greeting);
            break;
        case Act::Greeting:
            h.rotation+=h.spin*.01f;
            return false;
        case Act::Beam: {
            if (t<4.5f) h.rotation+=h.spin*.01f;
            float s=1-bounded((t-5)*.5f);
            h.beamOpacity=.425f*(1-s*s);
            if (t>5 && h.randomWord()<powf(s,10)) h.beamOpacity=.5f*h.randomWord();
            h.beamHeight=gem().y-Ceremony::beamFloor;
            h.beamOrigin=Ceremony::beamFloor+h.beamHeight*.5f;
            if (t>=5.5f) player.pose(Floating);
            if (t>=8.5f) enter(Act::Matrix);
            break;
        }
        case Act::Matrix:
            h.matrix(room(),t,dt);
            h.beamOrigin=(gem().y+Ceremony::beamFloor)*.5f;
            if (t<10) {
                if (h.orbitSpeed<.07f) h.orbitSpeed*=1.0175f;
                h.orbit+=h.orbitSpeed;
                h.finalOrbit=h.orbit;
            } else {
                float u=1-bounded((t-10)/3);
                h.orbit=h.finalOrbit+(roundf(h.finalOrbit+60*h.orbitSpeed)-h.finalOrbit)*(1-u*u);
            }
            if (t>=14) { h.orbit=0; enter(Act::Gift); }
            break;
        case Act::Gift: return false;
        case Act::Disappear:
            if (t>=2) enter(Act::BeamGrow);
            break;
        case Act::BeamGrow:
            if (t>=2) player.pose(LookUp);
            if (t>=6) enter(Act::HatFall);
            break;
        case Act::HatFall:
            if (glasses() && t>4) player.pose(Idle);
            if (t>=19.75f) enter(Act::Burst);
            break;
        case Act::Burst:
            h.burst(t,dt);
            if (t>=3) enter(Act::Yay);
            break;
        case Act::Yay:
            if (t>=1) {
                if (history.global&(WorldHistory::Finished32|WorldHistory::Finished64))
                    history.global|=WorldHistory::FirstPerson;
                if (history.global&WorldHistory::Finished64) history.global|=WorldHistory::Stereo;
                enter(Act::FirstTurn);
            }
            break;
        case Act::FirstTurn:
            if (t>room().length(Victory)) player.pose(WithFez);
            if (t>=3 && !h.turns && tip.scroll==Label::None)
                tip.show(!glasses() ? Label::ROTATE_INSTRUCTIONS :
                         history.global&WorldHistory::Stereo ? Label::STEREO_INSTRUCTIONS :
                                                               Label::FPVIEW_INSTRUCTIONS);
            if (in.turn && canRotate()) {
                h.addSpin(in.turn);
                if (tip.scroll!=Label::None && !tip.time) tip.time=2;
                turn(in.turn,dt);
            } else if (turning()) turn(0,dt);
            if (t<2) break;
            h.hover+=dt*.5f;
            if (fabsf(h.spin)<fabsf(h.target))
                h.spin=copysignf(fminf(fabsf(h.spin)*(1+dt),fabsf(h.target)),h.spin);
            if (fabsf(h.spin)>32) {
                h.target*=1+dt;
                h.spinRays(2*dt);
                if (fabsf(h.spin)>50) {
                    h.spinRays(dt);
                    h.spinRays(dt);
                }
            }
            if (t>=3) h.rotation+=h.spin*.01f;
            if (fabsf(h.spin)>30) {
                float k=bounded((fabsf(h.spin)-30)/98);
                h.faults.animate(unsigned(k*75+.5f),.1f*(1-k));
            }
            if (!turning() && fabsf(h.spin)>=105) enter(Act::Shatter);
            break;
        case Act::Shatter:
            if (t>.25f) {
                h.explosion*=.95f;
                h.spread+=.005f+h.explosion+h.orbitSpeed/3;
                ++h.spinSteps;
            }
            h.orbitSpeed*=1.01f;
            if (t<10) h.orbitSpeed=fminf(h.orbitSpeed,.004f);
            h.orbit+=h.orbitSpeed+h.explosion*.2f;
            if (t<1) {
                for (unsigned i=0;i<h.streakCount;++i)
                    h.streaks[i].length=fminf(128,h.streaks[i].length*1.5f);
            } else h.streakCount=0;
            h.faults.shatter(h,t);
            if (t>=15) enter(Act::Restart);
            break;
        default: break;
    }
    return true;
}
} // namespace fez
