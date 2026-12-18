#include "room.hpp"
#include "audio.hpp"

namespace fez::audio {

void Listener::update(Mix& msg,const Game& g,const Mixer& mixer,float inspect,float dt) {
    using S=Sound;
    const auto& p=g.player;
    bool outside=g.room().outside();
    if (location!=unsigned(g.location)) {
        location=g.location;
        plan=location*2+1+unsigned(!g.known(g.location));
    }
    float duck=g.overlay!=Overlay::None ? .43f : g.cinematic() ? .64f : 1;
    auto stem=[&](S s,float level) { msg.stems[unsigned(s)-Effects]=level; };
    const auto& ui=g.flow;
    auto next=ui.screen;
    bool changed=screen!=unsigned(next);
    screen=unsigned(next);
    float last=changed ? 0 : screenTime;
    screenTime=ui.time;
    if (ui.cueVersion!=cue) {
        cue=ui.cueVersion;
        switch (ui.cue) {
            case Cue::Appear:
                msg.cue(S::Appear,.79f);
                if (ui.tileTurning()) msg.cue(S::TileTurn);
                break;
            case Cue::Resume: msg.cue(S::Disappear); msg.cue(S::TileTurn); break;
            case Cue::Select: msg.cue(S::Confirm); break;
            case Cue::Cancel: msg.cue(S::Cancel); break;
            case Cue::Up: msg.cue(S::CursorUp); break;
            case Cue::Down: msg.cue(S::CursorDown); break;
            case Cue::Raise: msg.cue(S::Increase); break;
            case Cue::Lower: msg.cue(S::Decrease); break;
            case Cue::Start: msg.cue(S::StartGame); break;
            case Cue::Exit: msg.cue(S::ExitGame); break;
            default: break;
        }
    }
    if (next!=Screen::Play && !ui.paused) {
        if (changed) {
            if (next==Screen::Polytron) msg.cue(S::Polytron,.71f);
            if (next==Screen::Trixel) msg.cue(S::TrixelIn,.74f);
            if (next==Screen::SaveNotice || (next==Screen::Fez && ui.fake)) msg.cue(S::Drone,.42f,0,3200);
            if (next==Screen::Stars) msg.cue(S::LogoZoom,.54f);
            if (next==Screen::Flight) msg.cue(S::Stars,.46f);
            if (next==Screen::Zoom) msg.cue(S::ZoomIn,.82f);
        }
        if (next==Screen::Trixel && last<2 && ui.time>=2) msg.cue(S::TrixelOut,.74f);
        if (next==Screen::Fez && ui.fake && (changed || int(last/1.43f)!=int(ui.time/1.43f)))
            msg.cue(S(unsigned(S::Glitch1)+int(ui.time/1.43f)%3),.66f);
        if (!ui.fake && (next==Screen::Fez || next==Screen::Stars || ui.menu()))
            stem(S::Title,.55f);
        active=false;
        return;
    }
    if (!ui.paused) {
        if (g.effect==Reward::Chest || g.presenting()) treasureVolume=fmaxf(.125f,treasureVolume-.4375f*dt);
        else treasureVolume=fminf(1,treasureVolume+.4375f*dt);
    }
    if (ui.paused) duck=.35f;
    else if (treasureVolume<1 || g.effect==Reward::Chest) duck=treasureVolume;
    const auto& warp=g.warp;
    if (warp.travelling) {
        float volume=warp.phase==LesserWarp::Arriving ? bounded(warp.time/2.5f) :
                     warp.phase==LesserWarp::Accelerating ? bounded(1-warp.time/3) : 0;
        duck=volume;
    }
    if (g.act!=Act::Restart && g.act!=Act::Shatter) {
        if (g.location==Elders) {
            if (g.act<=Act::Disappear) stem(S::HexAmbience,(g.speech() ? .21f : .42f)*duck);
            if ((g.act==Act::Disappear && g.actTime>=1) || g.act==Act::BeamGrow ||
                g.act==Act::HatFall || (g.act==Act::Burst && g.actTime<1.25f)) {
                float fade=g.act==Act::Disappear ? sineEase(g.actTime*.5f)-.5f :
                           g.act==Act::Burst ? 1-g.actTime/1.25f :
                           (g.act==Act::HatFall && g.actTime>4) ? 1 : .5f;
                stem(S::Sparkle,.55f*fade);
            }
            if (g.act==Act::FirstTurn) {
                auto level=g.ritual.turns>4 ? 4 : g.ritual.turns;
                stem(S(unsigned(S::Drone1)+level),.55f*g.hexOpacity());
            }
        } else {
            msg.score={plan,float(g.sun.hour),p.pos.y+.46875f,duck*.65f,
                       (outside ? .73f : .47f)*(ui.paused ? .35f : 1)};
        }
    }
    if (ui.paused) return;
    if (warpPhase!=warp.phase) {
        if (warp.phase==LesserWarp::Rising) msg.cue(S::LesserRise);
        if (warp.phase==LesserWarp::Lowering) msg.cue(S::LesserLower);
        if (warp.phase==LesserWarp::Accelerating) msg.cue(S::LesserActivate);
        warpPhase=warp.phase;
    }
    if (warp.spinVolume>0) stem(S::LesserSpin,warp.spinVolume);
    if (chime!=g.collector.chime) {
        chime=g.collector.chime;
        if (g.collector.shining>=0) {
            const auto& r=g.room();
            Vec3 d=g.floatingItem(unsigned(g.collector.shining));
            float x=r.across(d)-r.across(g.camera),y=d.y-g.camera.y;
            float gain=bounded(1-sqrtf(x*x+y*y)/24);
            if (gain>0) msg.cue(S::BitChime,gain,fmaxf(-1,fminf(1,x/12)));
        }
    }
    if (p.clip==Tread) stem(S::Treading,1);
    if (p.sinking && clip!=Flail)
        msg.cue(g.room().info.liquid==Lava ? S::Burn : S::Drown);
    if (p.swimming() && clip!=Tread && clip!=Swim) msg.cue(S::Splash);
    if (p.clip==Swim && p.stroke==.5f) msg.cue(S::SwimStroke);
    // DotHost measures movement in the view plane. During the spiral the
    // sample is relative to the camera. The dialogue pans use the target
    // in the level, then let the loop fade out over two seconds.
    bool spiral=g.act==Act::DotSpiral && !g.room().hiddenDot();
    bool flying=(spiral || g.act==Act::DotPan) && g.actTime<g.tour.duration;
    if (flying) {
        Vec3 pos=g.tour.aim;
        if (spiral) {
            pos.x-=g.camera.x;
            pos.y-=g.camera.y;
            pos.z-=g.camera.z;
        }
        if (!dotMoving) moveVolume=0;
        else {
            float a=g.angle()*float(M_PI/2);
            float dx=(pos.x-dotX)*cosf(a),dy=pos.y-dotY,dz=(pos.z-dotZ)*sinf(a);
            float speed=sqrtf(dx*dx+dy*dy+dz*dz);
            float target=.25f+.75f*bounded(speed*(spiral ? 3 : 10));
            moveVolume+=(target-moveVolume)*(1-powf(.9f,dt/Tick));
        }
        dotX=pos.x;dotY=pos.y;dotZ=pos.z;
        moveTail=spiral ? 0 : 2;
        stem(S::DotMove,moveVolume);
    } else if (moveTail>0) {
        moveTail=fmaxf(0,moveTail-dt);
        stem(S::DotMove,moveVolume*moveTail*.5f);
    }
    dotMoving=flying;
    if (g.tour.visible) stem(S::DotIdle,g.tour.travel);
    bool showing=g.preview.active();
    if (showing && !preview) {
        if (g.preview.scale<.1f) msg.cue(S::DotHello);
        msg.cue(S::DotHey);
    } else if (preview && !showing) msg.cue(S::DotHide,.67f);
    preview=showing;
    if (g.preview.visible()) stem(S::DotIdle,g.preview.travel);
    if (g.overlay!=Overlay::None)
        stem(g.overlay==Overlay::Map ? S::MapAmbience : S::CubeAmbience,.58f);
    if (menu!=unsigned(g.overlay)) {
        if (g.overlay==Overlay::Treasure) msg.cue(S::MapZoomIn);
        else if (menu==unsigned(Overlay::Treasure)) msg.cue(S::MapZoomOut);
        else msg.cue(g.overlay==Overlay::None ? S::MapClose : S::MapOpen);
    } else if (menu) {
        if ((choice&3)!=g.mapSide)
            msg.cue(((g.mapSide-choice)&3)==1 ? S::RotateRight : S::RotateLeft);
        else if (choice/4!=g.cursor) msg.cue(g.overlay==Overlay::Map ? S::MapMagnet : S::Cursor);
        if (zoom!=g.nav.level) msg.cue(zoom<g.nav.level ? S::MapZoomIn : S::MapZoomOut);
    }
    zoom=g.nav.level;
    menu=unsigned(g.overlay);
    choice=g.cursor*4+g.mapSide;
    if (reward!=g.event) {
        reward=g.event;
        tail=false;
        // Resolve the pitch here so a doorway between the pickup and
        // the next NDSP buffer cannot change a note already emitted.
        const auto& song=mixer.bank[plan-1].header;
        switch (g.effect) {
            case Reward::Bit:
                msg.cue(S(song.notes[(g.inventory.bits-1)%8]),1.2f);
                break;
            case Reward::Key: msg.cue(S::Key); break;
            case Reward::OpeningDoor: msg.cue(S::TurnAway); break;
            case Reward::Secret: msg.cue(S::Secret,.83f); break;
            case Reward::Cube: case Reward::Anti: case Reward::Map: msg.cue(S(song.chord),.84f); break;
            case Reward::Denied: msg.cue(S::Denied,.86f); break;
            default: break;
        }
    }
    if (g.effect==Reward::Chest && g.effectTime>=1 && !tail) {
        tail=true;
        msg.cue(S::Chest,.8f);
    }
    if (g.effect==Reward::OpeningDoor && p.frameIndex==7 && cel!=7)
        msg.cue(g.room().doors[g.portal].key() ? S::Unlock : S::OpenDoor);
    if (gateLights!=g.gateLights) msg.cue(S::Light);
    if (gateFades!=g.gateFades) msg.cue(S::Open);
    gateLights=g.gateLights;
    gateFades=g.gateFades;
    if (g.rumble>0) stem(S::GateRumble,g.rumble);
    if (active && phase!=unsigned(g.phase)) {
        if (g.phase==Leaving) msg.cue(S::Enter,1.15f);
        if (g.phase==Arriving && g.act!=Act::Delivery) msg.cue(S::Exit,1.06f);
    }
    if (g.turnDir && g.turnDir!=direction)
        msg.cue(g.turnDir==2 ? S::RotateCenter : g.turnDir>0 ? S::RotateRight : S::RotateLeft,
                1.33f,g.turnDir==2 ? 0 : .22f*g.turnDir);
    if (inspect && !orbit) msg.cue(inspect>0 ? S::RotateRight : S::RotateLeft,.95f);
    bool newAct=act!=unsigned(g.act);
    auto at=[&](float t){ return (newAct || actTime<t) && g.actTime>=t; };
    if (g.act==Act::Rise && at(1.5f)) msg.cue(S::Rise,.58f);
    if (g.act==Act::Beam) {
        if (at(1)) msg.cue(S::HexAlign,.52f);
        if (at(5)) msg.cue(S::BeamAppear,.59f);
        if (at(5.5f)) msg.cue(S::Beam,.68f);
    }
    if (g.act==Act::Matrix) {
        if (at(6.5f)) msg.cue(S::StarTrails,.56f);
        if (at(8)) msg.cue(S::Whiteout,.45f);
    }
    if (g.act==Act::BeamGrow && at(3)) msg.cue(S::BeamGrow,.62f);
    if (g.act==Act::Shatter && at(.25f)) msg.cue(S::Explode,.39f);
    if (g.glitch()>.05f && int(g.actTime*4)!=int(actTime*4)) {
        unsigned i=unsigned(g.actTime*4);
        if (i%7<g.glitch()*6)
            msg.cue(S(unsigned(S::Fault1)+i%3),.25f,((i&1) ? 1 : -1)*.27f);
    }
    actTime=g.actTime;
    if (active && falls!=g.falls) msg.cue(S::Respawn,.78f);
    if (newAct) {
        if (act==unsigned(Act::Delivery)) msg.cue(S::Exit,1.06f);
        if (g.act==Act::Warp) msg.cue(S::Warp,.55f);
        if (g.act==Act::Rise) msg.cue(S::HexSlow,.48f);
        if (g.act==Act::Beam) msg.cue(S::Night,.63f);
        if (g.act==Act::Matrix) msg.cue(S::Matrix,.55f);
        if (g.act==Act::Disappear) msg.cue(S::HexDisappear,.72f);
        if (g.act==Act::BeamGrow) msg.cue(S::TinyBeam,.65f);
        if (g.act==Act::Burst) msg.cue(S::Rays,.69f);
        if (g.act==Act::FirstTurn) msg.cue(S::Award,.79f);
        if (g.act==Act::DotSpiral && !g.room().hiddenDot()) msg.cue(S::DotHello);
        if (act==unsigned(Act::DotTour) && g.act==Act::Free) msg.cue(S::DotHide,.67f);
    }
    if (g.act==Act::Restart && g.actTime>=3) {
        if (!reboot) msg.cue(S::Reboot,.66f);
        reboot=true;
    } else reboot=false;
    if (g.act==Act::Delivery || (mailSegment && g.mailSegment==16)) {
        if (mailSegment && mailSegment!=g.mailSegment && mailSegment<16) {
            unsigned hit=g.story.letterPath[mailSegment].sound;
            if (hit) msg.cue(hit==1 ? S::TubeHit : S::FloorHit);
        }
        if (!inserted && g.mailAge>=g.insertAt) { msg.cue(S::TubeInsert); inserted=true; }
        mailSegment=g.act==Act::Delivery ? g.mailSegment : 0;
    } else { mailSegment=0; inserted=false; }
    unsigned tip=g.tutorial.shown==Label::None || g.tutorial.closing ? 0 : unsigned(g.tutorial.shown);
    if (tip!=scroll) msg.cue(tip ? S::ScrollOpen : S::ScrollClose,.75f);
    scroll=tip;
    if (page!=g.page) {
        msg.quietVoice=true;
        if (auto* line=g.speech()) {
            bool reading=line->group==Letter || line->group==Sign;
            msg.cue(line->group==Letter ? S::TurnAway : reading && page<0 ? S::ScrollOpen : S::Next,.85f);
            if (!reading) {
                S voice=line->zu() ? S::HexVoice : dotSpeech(line->group) ? S::DotVoice :
                        line->group<100 || g.location==GeezerHouse ? S::Geezer :
                        (line->group&1 ? S::Boy : S::Girl);
                msg.cue(voice,line->zu() ? .55f : .94f,0,470+line->topLines*210,(g.page*307)%2870);
            }
        } else if (page>=0 && g.story.pages[page].group==Letter) msg.cue(S::TurnBack,.83f);
    }
    if (g.speech() && g.speech()->group==Letter) {
        unsigned ink=0;
        for (unsigned i=0;i<g.letter.visible() && g.letterText[i];++i)
            ink+=g.letterText[i]>u' ';
        if (ink!=letterInk) msg.cue(S::Letter,.85f);
        letterInk=ink;
    } else letterInk=0;
    if (!g.cinematic() && g.phase==Playing && !g.turning() && !inspect && active &&
        phase==Playing && !direction && falls==g.falls) {
        if (p.clip==Jump && p.vertical>0 && (ground || clip!=Jump)) msg.cue(S::Jump,1.32f);
        if (p.clip==Jump && clip!=Jump && p.vertical<0) msg.cue(S::Drop,.7f);
        if (!ground && p.grounded && p.climbing<0)
            msg.cue(freefall>.95f ? S::HardLand : S::Land,freefall>.95f ? .84f : 1.66f);
        if (clip!=p.clip || cel!=p.frameIndex) {
            unsigned i=p.frameIndex;
            switch (p.clip) {
                case Idle: if (i==1 || i==13) msg.cue(S::Blink); break;
                case Yawn: if (!i) msg.cue(S::Yawn); break;
                case IdleSleep:
                    if (i==1) msg.cue(S::Yawn);
                    if (i==3) msg.cue(S::LayDown);
                    if (i==11 || i==21 || i==31 || i==41) msg.cue(S::Snore);
                    if (i==50) msg.cue(S::WakeUp);
                    if (i==51) msg.cue(S::Blink);
                    break;
                case IdleLook:
                    if (i==1) msg.cue(S::IdleTurnLeft);
                    if (i==7) msg.cue(S::IdleTurnRight);
                    if (i==13) msg.cue(S::IdleTurnUp);
                    if (i==19) msg.cue(S::IdleFaceFront);
                    break;
                case IdlePlay:
                    if (i==2) msg.cue(S::HatGrab);
                    if (i==6 || i==13 || i==20) msg.cue(S::HatThrow);
                    if (i==10 || i==17 || i==24) msg.cue(S::HatCatch);
                    if (i==27) msg.cue(S::HatFinalThrow);
                    if (i==31) msg.cue(S::HatFallOnHead);
                    break;
                case Teeter:
                    if (i==0) msg.cue(S::TeeterBegin);
                    if (i==6) msg.cue(S::TeeterMouthOpen);
                    if (i==9) msg.cue(S::TeeterMouthClose);
                    break;
                case LookUp: if (!i) msg.cue(S::LookUp); break;
                case LookDown: if (!i) msg.cue(S::LookDown); break;
                case LookLeft: if (!i) msg.cue(S::LookLeft); break;
                case LookRight: if (!i) msg.cue(S::LookRight); break;
                case RunTurn: if (!i) msg.cue(S::TurnAround); break;
                default: break;
            }
        }
        if (p.pulling() && clip!=p.clip) msg.cue(S::Hoist);
        if (p.hanging>=0 && hanging<0) msg.cue(S::Grab);
        if ((p.clip==ShimmyBack || p.clip==ShimmyFront) && clip!=p.clip) msg.cue(S::Shimmy);
        if (p.climbing>=0) {
            bool vine=g.room().climbs[p.climbing].vine();
            if (climbing<0) { msg.cue(vine ? S::GrabVine : S::GrabLadder); climb=0; }
            climb+=fabsf(p.pos.y-lastY)+fabsf(p.pos.x-lastX)+fabsf(p.pos.z-lastZ);
            if (climb>=.85f) { msg.cue(vine ? S::Vine : S::Ladder,1.05f); climb=0; }
        }
        if (p.clip==Walk || p.clip==Run) {
            path+=fabsf(p.speed)*dt;
            if (path>.9f) {
                path-=.9f;
                msg.cue(footsteps&1 ? S::WalkRight : S::WalkLeft,1.36f);
                S material=p.surface==3 ? S::Wood1 : p.surface ? S::Stone1 : S::Grass1;
                msg.cue(S(unsigned(material)+footsteps%3),2.45f);
                ++footsteps;
            }
        } else path=.51f;
        if ((p.clip==Jump || p.clip==AirPanic) && p.vertical<0) {
            if (freefall<.84f && freefall+dt>=.84f) msg.cue(S::Air,.47f);
            freefall+=dt;
        } else freefall=0;
        if (outside && g.location!=Core && (chirp-=dt)<0) {
            msg.cue(g.location==Tower ? S::Gull : event%3==0 ? S::Bird : event%3==1 ? S::Chirp : S::Whistle,
                    .72f,event%2 ? -.58f : .55f);
            chirp=6.75f+(event++*7%5);
        }
    }
    page=g.page; climbing=p.climbing; direction=g.turnDir; act=unsigned(g.act);
    clip=unsigned(p.clip); cel=p.frameIndex; phase=unsigned(g.phase); falls=g.falls;
    lastX=p.pos.x; lastY=p.pos.y; lastZ=p.pos.z; hanging=p.hanging;
    ground=p.grounded; fez=g.fez; left=p.left; active=true; orbit=inspect;
}
} // namespace fez::audio
