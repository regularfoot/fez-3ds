#include "room.hpp"
#include <string.h>

namespace fez {

bool Story::read(FILE* f) {
    char magic[4];
    if (!f || fread(magic,1,4,f)!=4 || memcmp(magic,"FZB6",4)
        || fread(&count,4,1,f)!=1 || !count || count>384 || fread(&elder,4,1,f)!=1
        || fread(&mail,sizeof(mail),1,f)!=1 || fread(&summit,sizeof(summit),1,f)!=1
        || fread(&hexa,sizeof(hexa),1,f)!=1 || fread(&origin,sizeof(origin),1,f)!=1
        || fread(&sign,sizeof(sign),1,f)!=1
        || fread(sights,sizeof(Vec3),3,f)!=3 || fread(&villageSize,sizeof(Vec3),1,f)!=1
        || fread(&barycenter,sizeof(Vec3),1,f)!=1 || fread(tutorials,sizeof(Volume),10,f)!=10
        || fread(letterPath,sizeof(Shot),16,f)!=16 || fread(pages,sizeof(Page),count,f)!=count
        || fread(&nodeCount,4,1,f)!=1 || !nodeCount || nodeCount>160 ||
        fread(nodes,sizeof(MapNode),nodeCount,f)!=nodeCount || fgetc(f)!=EOF) return false;
    for (unsigned i=0;i<nodeCount;++i) {
        const auto& n=nodes[i];
        if ((i ? n.parent>=i : n.parent!=0) || (n.level!=UINT32_MAX && n.level>=LocationCount) ||
            !(n.size>0 && n.size<=2) || !n.w || !n.h || n.x+n.w>1024 || n.y+n.h>1024 ||
            !isfinite(n.pos.x+n.pos.y+n.pos.z)) return false;
    }
    for (const auto& shot:letterPath)
        if (!(shot.seconds>0) || shot.before<0 || shot.after<0 || shot.sound>2) return false;
    for (unsigned i=0; i<count; ++i) {
        auto& p=pages[i];
        waitBefore[i]=p.group==DotIntro && (p.focus&0x100u);
        if (waitBefore[i]) p.focus&=~0x100u;
        if (!p.group || p.focus>(p.group>=100 ? 254u : 3u) ||
            !p.topLines || p.topLines>4 || p.name[23]) return false;
        for (auto& line:p.upper) if (line[47]) return false;
    }
    for (unsigned group=Letter; group<=HexEnd; ++group)
        if (find(group)<0) return false;
    return true;
}

int Story::find(unsigned group) const {
    for (unsigned i=0; i<count; ++i)
        if (pages[i].group==group) return int(i);
    return -1;
}

bool Game::lastPage() const {
    if (!speech() || unsigned(page+1)>=story.count) return true;
    const auto& next=story.pages[page+1];
    return next.group!=speech()->group || (next.group>=100 && next.focus!=speech()->focus);
}

// Rendering and interaction use exactly the same point on the NPC patrol.
Pose Game::pose(unsigned i) const {
    const auto& s=room().sprites[i];
    Pose result{s.pos,s.idle,false};
    if (s.type!=Npc) return result;
    if (mailAge>=0 && s.id==story.elder && mailAge<insertAt+14.5f) {
        float step=bounded((mailAge-3)*s.speed/3.9375f);
        result.pos={30.4375f-3.9375f*step,49,10};
        result.left=mailAge>=3;
        if (step>0 && step<1) result.clip=s.walk;
        return result;
    }
    float distance=sqrtf(s.dx*s.dx+s.dz*s.dz);
    if (s.speed>0 && distance>.001f) {
        float duration=distance/s.speed;
        float leg=duration+(s.walk==s.idle ? 0.f : 1.35f);
        float t=fmodf(elapsed+.31f*i,2*leg);
        bool back=t>=leg;
        if (back) t-=leg;
        if (t<duration) result.clip=s.walk;
        float f=fminf(1,t/duration);
        if (back) f=1-f;
        result.pos.x+=s.dx*f;
        result.pos.z+=s.dz*f;
        result.left=back!=(room().across({s.dx,0,s.dz})<0);
    }
    if (int(i)==speaker && page>=0) {
        result.clip=s.talk;
        result.left=room().across(result.pos)>room().across(player.pos);
    }
    return result;
}

unsigned Game::interaction(int* actor) const {
    if (actor) *actor=-1;
    if (!player.grounded || phase!=Playing || turning() || cinematic()) return Silent;
    Vec3 p=player.pos;
    const auto& r=room();
    if (location==Village && !mailRead && story.mail.inside(p,.35f)) return Letter;
    if (location==Village && fabsf(p.x-story.sign.x-.5f)<.9f && fabsf(p.y-story.sign.y)<.2f)
        return Sign;
    unsigned match=Silent;
    float nearest=1.6f;
    for (unsigned i=0; i<r.info.sprites; ++i) {
        const auto& s=r.sprites[i];
        if (s.type!=Npc || fabsf(s.pos.y-p.y)>.55f) continue;
        if (location==Village && s.id==story.elder && story.summit.inside(p)) {
            if (actor) *actor=int(i);
            return Elder;
        }
        Vec3 n=pose(i).pos;
        float dx=fabsf(r.across(n)-r.across(p));
        if (dx>nearest || (location==World && fabsf(r.depth(n)-r.depth(p))>3.f)) continue;
        unsigned group=(location==Village ? 100u : location==World ? 200u : 300u+16*location)+s.id;
        if (story.find(group)<0) continue;
        nearest=dx;
        match=group;
        if (actor) *actor=int(i);
    }
    return match;
}

float Page::promptDelay() const {
    // The small B fades up after the reading interval. Spaces count,
    // punctuation does not. A wrapped boundary replaces one space.
    unsigned n=topLines ? topLines-1 : 0;
    for (unsigned i=0;i<topLines;++i) {
        for (auto* p=upper[i];*p;++p) {
            unsigned c=*p;
            if ((c>=33 && c<=47) || (c>=58 && c<=64) || (c>=91 && c<=96) ||
                (c>=123 && c<=126) || c==0xab || c==0xbb || (c>=0x2010 && c<=0x2027))
                continue;
            ++n;
        }
    }
    return .8f+.03f*n;
}

void Game::talk(unsigned group, int actor) {
    tutorial.show(Label::None);
    page=story.find(group);
    speaker=actor;
    // The village and school NPCs have sequential, repeatable speeches.
    // More than one LCD page can belong to a single SpeechLine.
    if (group>=100 && page>=0 && actor>=0 && unsigned(actor)<room().info.sprites) {
        int i=page;
        while (unsigned(i)<story.count && story.pages[i].group==group) {
            if (story.pages[i].focus==nextLine[actor]) { page=i; break; }
            ++i;
        }
        nextLine[actor]=uint8_t(speech()->focus+1);
    }
    player.speed=player.vertical=0;
    if (actor>=0) player.left=room().across(pose(unsigned(actor)).pos)<room().across(player.pos);
    if (group==Letter) {
        letter={};
        player.pose(GrabTomb);
    } else if (act==Act::Free || act==Act::Meeting) player.pose(Idle);
}

void Game::enter(Act next) {
    act=next;
    actTime=0;
    page=speaker=-1;
    switch (act) {
        case Act::Delivery:
            fieldBlend=0;
            camera=story.letterPath[0].point;
            mailSegment=1;
            mailTime=mailAge=0;
            insertAt=3+3.9375f/.9f;
            for (unsigned i=0;i<room().info.sprites;++i) {
                const auto& s=room().sprites[i];
                if (s.type==Npc && s.id==story.elder && s.speed>0) insertAt=3+3.9375f/s.speed;
            }
            break;
        case Act::Meeting:
        case Act::Warp:
            if (act==Act::Meeting) {
                ritual={};
                ritual.from=camera;
                metElder=true;
            }
            for (unsigned i=0; i<room().info.sprites; ++i)
                if (room().sprites[i].type==Npc && room().sprites[i].id==story.elder)
                    talk(act==Act::Meeting ? Elder : Arrival, int(i));
            break;
        case Act::Rise:
            ritual.rotation=float(M_PI/2);
            player.left=false;
            player.pose(LookUp);
            break;
        case Act::Greeting: talk(HexHello); break;
        case Act::Matrix:
            ritual.orbitSpeed=.00005f;
            break;
        case Act::Gift: talk(HexGift); break;
        case Act::Disappear: player.pose(Floating); break;
        case Act::Burst:
            fez=true;
            player.pose(LookUp);
            break;
        case Act::FirstTurn:
            ritual.rotation=float(M_PI/2);
            ritual.hover=remainderf(ritual.hover,2*float(M_PI))+1;
            player.pose(Victory);
            break;
        case Act::Shatter:
            ritual.generateCubes();
            ritual.orbitSpeed=.00001f;
            ritual.explosion=.0625f;
            ritual.orbit=0;
            tutorial.show(Label::None);
            player.pose(WithFez);
            break;

        case Act::DotSpiral:
            fieldBlend=0;
            tour={};
            tour.from=room().hasFlyover() ? room().flyover :
                      Vec3{story.barycenter.x,story.villageSize.y+4,story.barycenter.z};
            tour.duration=fmaxf(.5f,(tour.from.y-player.pos.y-.46875f)*.45f);
            tour.visible=!room().hiddenDot();
            tour.scale=tour.visible ? 50.f : 0.f;
            tour.travel=1;
            tour.current={room().info.width*.5f,tour.from.y,room().info.depth*.5f};
            spiral(0);
            break;
        case Act::DotTour: talk(DotIntro); break;
        default: break;
    }
}

// DotEffect advances the hue by 0.05 of a revolution each second. Rays
// are simulated once here, not once for each rendering of the same tick.
void DotLight::step(float dt,float turn) {
    auto unit=[&]() {
        seed^=seed<<13; seed^=seed>>17; seed^=seed<<5;
        return (seed>>8)*(1.f/16777216);
    };
    hue+=.3f*dt;
    if (hue>=6) hue-=6;
    if (unit()<1.7647059f*dt && count<48) {
        Ray& r=rays[count++];
        r.length=2+8*unit();
        r.width=.5f+unit()*(r.length/2.5f-.5f);
        r.speed=.1f+1.4f*unit();
        r.hue=6*unit();
        r.angle=unit()*float(2*M_PI);
        r.age=0;
    }
    for (unsigned i=0;i<count;) {
        Ray& r=rays[i];
        r.age+=.15f*dt;
        r.angle+=dt*r.speed*.3f*(1+10*turn);
        if (r.age>1) r=rays[--count];
        else ++i;
    }
}

// The camera's target and Dot's target are distinct. DotHost also filters
// the mesh after evaluating its behaviour. Keep that state across Say,
// SpiralAround, MoveWithCamera and the stops between moves.
static float reach(float amount,float dt) {
    return dt==Tick ? amount : 1-powf(1-amount,dt/Tick);
}

static float facing(float from,float to,float amount) {
    return from+remainderf(to-from,4.f)*amount;
}

static float distance(Vec3 a,Vec3 b) {
    float x=b.x-a.x,y=b.y-a.y,z=b.z-a.z;
    return sqrtf(x*x+y*y+z*z);
}

void Game::spiral(float dt) {
    auto& d=tour;
    float t=sinf(bounded(actTime/d.duration)*float(.5*M_PI));
    float base=room().side*float(.5*M_PI);
    float phi=base+float(M_PI*2)*roundf(d.duration*.1f)*(1-cosf(t*float(.5*M_PI)));
    float w=room().info.width*.5f,h=room().info.depth*.5f;
    float x=w*sinf(phi),z=h*cosf(phi);
    float angle=atan2f(x,z)*float(2/M_PI);
    float rate=dt==0 ? 1.f : reach(.17f,dt);
    Vec3 goal=player.pos;
    goal.y+=Player::Height*.5f+4.f/room().zoom();
    float y=goal.y+(d.from.y-goal.y)*(1-t);
    // Look down the level's center of mass from the first frame. Only
    // Dot starts at the center of the bounding box before flying outward.
    d.center={d.from.x,y,d.from.z};
    d.aim={w+x,y,h+z};
    if (t>.75f) {
        float k=.5f-.5f*cosf((t-.75f)*4*float(M_PI));
        d.center=mix(d.center,goal,k);
        d.aim=d.center;
        d.aim.x+=k*cosf(base);
        d.aim.z-=k*sinf(base);
    } else {
        if (t<.1f) d.aim={w,y,h};
        float right=d.angle*float(M_PI/2);
        d.aim.x+=5*cosf(right);
        d.aim.z-=5*sinf(right);
    }
    camera=mix(camera,d.center,rate);
    d.angle=facing(d.angle,angle,rate);
    if (!dt) d.yaw=d.angle;
    if (actTime>=d.duration) d.angle=room().side;
}

void Game::dotPan(int nextPage) {
    auto& d=tour;
    d.pause=story.waitBefore[nextPage] ? 1.f : 0.f;
    d.nextPage=nextPage;
    if (speech()->focus==story.pages[nextPage].focus) {
        page=-1;
        return;
    }
    d.from=d.current;
    // At time zero use PanOrigin just as MoveWithCamera does. updateDot
    // adds the moving figure eight below, even on this first tick.
    d.aim=d.from;
    d.to=story.sights[story.pages[nextPage].focus-1];
    d.duration=fmaxf(Tick,distance(d.from,d.to)/5);
    enter(Act::DotPan);
}

void Game::moveDot(float dt) {
    auto& d=tour;
    float t=bounded(actTime/d.duration);
    float k=.5f-.5f*cosf(t*float(M_PI));
    d.aim=mix(d.from,d.to,k);
    if (t>=1) {
        d.pause=fmaxf(0,d.pause-dt);
        if (!d.pause) {
            act=Act::DotTour;
            actTime=0;
            page=d.nextPage;
            d.nextPage=-1;
        }
    }
}

void Game::updateDot(float dt) {
    auto& d=tour;
    bool spiral=act==Act::DotSpiral && !room().hiddenDot();
    bool pan=act==Act::DotPan;
    bool talking=speech() && dotSpeech(speech()->group);
    Vec3 origin=player.pos;
    origin.y+=Player::Height*.5f;
    bool active=spiral || pan || act==Act::DotTour || talking;
    if (!active && !d.visible) return;
    if (!d.visible) {
        d={};
        d.visible=true;
        d.current=origin;
        d.yaw=angle();
    }
    d.hiding=!active;
    float follow=reach(.05f,dt);
    d.spin+=dt;
    d.phase+=dt*(1+.5f*sinf(clock/3));
    d.yaw=facing(d.yaw,angle(),follow);
    d.offset=mix(d.offset,room().point(player.left ? -1.5f : 1.5f,0,0),follow);
    bool stopped=act==Act::DotTour && speech() && speech()->focus;
    bool flying=pan && actTime<d.duration;
    if (pan || stopped) {
        // EndMoveTo orbits the exact same volume as the pan. A second,
        // slower camera follows Dot's center, never the figure eight.
        if (!flying) d.aim=d.to;
        d.center=mix(d.center,d.aim,reach(flying ? .05f : .075f,dt));
        camera=mix(camera,d.center,reach(.17f,dt));
        Vec3 offset=room().point(cosf(d.phase),sinf(d.phase*2),0);
        float radius=flying ? .5f : 1.f/3;
        d.aim.x+=offset.x*radius;
        d.aim.y+=offset.y*radius;
        d.aim.z+=offset.z*radius;
    } else if (!spiral || actTime>=d.duration) {
        Vec3 offset=room().point(.1f*cosf(d.phase),.1f*sinf(2*d.phase),0);
        d.aim={origin.x+d.offset.x+offset.x,
               origin.y+Player::Height*.75f+.5f+offset.y,
               origin.z+d.offset.z+offset.z};
    }
    if (d.hiding || d.travel<1) {
        float length=distance(origin,d.aim);
        d.travel=bounded(d.travel+(d.hiding ? -20 : 20)*dt/(length>0 ? length : 1));
    }
    // The transition curves run before the common positional filter.
    d.current=mix(d.current,mix(origin,d.aim,d.travel),follow);
    float scale=.75f+.2f*sinf(d.phase*4/3);
    d.scale+=(scale*d.travel-d.scale)*follow;
    if (d.hiding && d.scale<.01f) d={};
}

Vec3 Game::dot() const {
    return act==Act::Warp ? story.hexa : tour.current;
}

float Game::flash() const {
    if (recovery>0) return .68f*bounded(recovery/.42f);
    if (act==Act::Warp) return bounded(actTime-24);
    if (act==Act::Rise) return powf(1-bounded(actTime/.75f),6);
    if (act==Act::Matrix) {
        if (actTime<10) return powf(bounded((actTime-8)*.5f),6);
        float k=1-bounded((actTime-10)/3);
        return k*k;
    }
    // ScheduleFades starts during the fast expansion. Its second
    // ScreenFade continues over the first 1.5 s of TinyChapeau.
    if (act==Act::BeamGrow && actTime>3 && actTime<3.5f)
        return powf((actTime-3)*2,6);
    if ((act==Act::BeamGrow && actTime>=3.5f) || act==Act::HatFall) {
        float u=bounded(((act==Act::HatFall ? 6.f : 0)+actTime-3.5f)/4);
        return (1-u)*(1-u)*(1-u);
    }
    if (act==Act::Burst) {
        float k=1-bounded(actTime/.125f);
        return k*k*k;
    }
    if (act==Act::Shatter) return 1-bounded(actTime/.75f);
    return 0;
}

// Path 0 of VILLAGEVILLE_2D follows the letter before the ExitDoor action.
// The first node is an initial position. Segment waits belong to their
// destination, and the camera path host emits each hit upon arrival.
void Game::deliver(float dt) {
    actTime+=dt;
    mailTime+=dt;
    fade=1-bounded(actTime/.35f);
    const auto& to=story.letterPath[mailSegment];
    float t=bounded((mailTime-to.before)/to.seconds);
    float k=t;
    if (to.accel && to.decel) {
        float e=.5f-.5f*cosf(float(M_PI)*t);
        k+=(e-t)*(t<.5f ? to.accel : to.decel);
    } else k+=(t*t-t)*(to.accel-to.decel);
    auto target=mix(story.letterPath[mailSegment-1].point,to.point,k);
    camera=mix(camera,target,1-powf(1-10*Tick,dt/Tick));
    float duration=to.seconds+to.before+to.after;
    if (mailTime<duration) return;
    mailTime-=duration;
    if (++mailSegment<16) return;
    enter(Act::Free);
    player.pose(ExitDoor);
    phaseTime=0;
}

Vec3 Game::capsule() const {
    Vec3 box{20.5f,20.75f,23.5f};
    if (mailAge<0) return box;
    float tube=mailAge-insertAt;
    if (tube<12.5f) {
        float x=30.4375f-3.9375f*bounded((mailAge-3)/(insertAt-3));
        float slide=bounded(tube/.5f);
        return {x+(mailAge<3 ? .25f : -.25f)-slide*slide,49.375f+(tube>=0 ? .375f : 0),10};
    }
    float rise=bounded((13.25f-tube)*2);
    box.y+=1-(1-rise)*(1-rise)*(1-rise);
    return box;
}

void Game::updateTips(float dt,Input in) {
    using L=Label;
    auto& t=tutorial;
    if (location==House) {
        if (player.atDoor(room())) {
            if (t.scroll!=L::ENTER_DOOR) t.show(L::ENTER_DOOR);
        } else t.hide(L::ENTER_DOOR);
        return;
    }
    if (location!=Village) return;
    const auto pos=player.pos;
    unsigned now=story.mail.inside(pos) ? 1u<<10 : 0;
    for (unsigned i=0;i<10;++i)
        if (story.tutorials[i].inside(pos)) now|=1u<<i;
    unsigned entered=now&~t.inside,exited=t.inside&~now;
    t.inside=now;
    if (entered&1024 && !mailRead) t.show(L::MAIL_2,4);
    if (exited&1024) {
        if (mailRead) { t.show(L::JUMP); t.waitJump=true; }
        else t.show(L::MAIL);
    }
    if (t.waitJump && in.jump && player.grounded && !in.drop) {
        t.show(L::LOOKAROUND,3);
        t.waitJump=false;
        t.waitLook=true;
    }
    if (t.waitLook && (in.lookX || in.lookY)) {
        t.looked=1;
        t.waitLook=false;
    }
    if (t.looked>0 && (t.looked-=dt)<=0) t.show(L::TALK,4);
    if ((entered&1) && t.scroll==L::None) t.show(L::READ_SIGN);
    if (exited&1) t.hide(L::READ_SIGN);
    if ((entered&2) && !player.grounded && t.scroll==L::None) {
        t.show(L::GRAB_LEDGE,2);
        t.waitLedge=true;
    }
    if (player.hanging>=0 && t.waitLedge) {
        t.show(L::SHIMMY);
        t.waitLedge=false;
        t.waitHoist=true;
    }
    if (player.pulling() && t.waitHoist) { t.show(L::DROP_LEDGE,4); t.waitHoist=false; }
    if ((exited&16) || in.drop) t.hide(L::DROP_LEDGE);
    if (in.drop || (player.hanging>=0 && in.climb<-.45f)) t.hide(L::SHIMMY);
    if ((entered&4) && player.climbing<0) t.show(L::LADDER);
    if (entered&8) t.show(L::VINE);
    if ((exited&4) || player.climbing>=0) t.hide(L::LADDER);
    if ((exited&8) || player.climbing>=0) t.hide(L::VINE);
    if (exited&0x1e0) t.hide(L::OPEN_DOOR);
    if (exited&512) t.hide(L::LOCKED_DOOR);
    if (entered&0x1e0) t.show(L::OPEN_DOOR);
    if (entered&512) t.show(L::LOCKED_DOOR);
}

bool Game::storyStep(Input in, float dt) {
    actTime+=dt;
    if (player.clip==LetGoTomb) {
        player.timer+=dt;
        if (player.timer>=room().length(LetGoTomb)) player.pose(Idle);
        else player.frameIndex=room().atTime(LetGoTomb,player.timer);
        return true;
    }
    if (act==Act::Free && !speech()) {
        if (location==Village && player.grounded && !metElder && story.summit.inside(player.pos)) {
            enter(Act::Meeting);
        } else if (in.interact || in.back) {
            int actor;
            auto group=interaction(&actor);
            if (group==Silent || (group==Letter ? !in.interact : !in.back)) return false;
            if (group==Elder) enter(Act::Meeting);
            else talk(group,actor);
        } else return false;
        return true;
    }

    // Only press edges advance pages. The button that closes the last page
    // must not also jump or open a door.
    if (act>=Act::Warp && act<=Act::Shatter && eldersStep(in,dt)) return true;
    if (const auto* p=speech()) {
        if (p->group==Letter) {
            player.timer=fminf(player.timer+dt,room().length(GrabTomb)-.001f);
            player.frameIndex=room().atTime(GrabTomb,player.timer);
            letter.age=fminf(16,letter.age+dt);
            letter.fade=fminf(.25f,letter.fade+(letter.closing ? -dt : dt));
            if (letter.closing) {
                if (letter.fade<=0) {
                    mailRead=true;
                    change();
                    enter(Act::Free);
                    player.pose(LetGoTomb);
                }
            } else if (in.back || in.jump) {
                if (letter.age<15) letter.age=15;
                else letter.closing=true;
                letter.fade=.25f;
            }
            return true;
        }
        if (in.back) {
            if (!lastPage()) {
                if (act==Act::DotTour && (p->focus!=story.pages[page+1].focus ||
                                         story.waitBefore[page+1])) {
                    dotPan(page+1);
                    return true;
                }
                ++page;
                if (p->group==CoreTour && speech()->focus!=room().side) turn(1,dt);
            }
            else if (act==Act::Free) {
                if (p->group==CoreTour) room().side=room().front();
                enter(Act::Free);
            } else if (act==Act::Meeting) enter(Act::Warp);
            else if (act==Act::Greeting) enter(Act::Beam);
            else if (act==Act::Gift && p->group==HexGift) talk(HexEnd);
            else if (act==Act::Gift) enter(Act::Disappear);
            else if (act==Act::DotTour) {
                dotDone=true;
                change();
                enter(Act::Free);
            }
        }
        return true;
    }

    switch (act) {
        case Act::Restart:
            if (actTime>=7.f) flow.reboot(*this);
            break;
        case Act::DotSpiral:
            spiral(dt);
            if (room().hiddenDot()) {
                if (actTime>=tour.duration) enter(Act::Free);
            } else if (actTime>=tour.duration+1) enter(Act::DotTour);
            break;
        case Act::DotTour:
            if (tour.nextPage>=0 && (tour.pause-=dt)<=0) {
                page=tour.nextPage;
                tour.nextPage=-1;
            }
            break;
        case Act::DotPan: moveDot(dt); break;
        default: break;
    }
    return true;
}

} // namespace fez
