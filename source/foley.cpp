#include "room.hpp"
#include "audio.hpp"

namespace fez::audio {

static unsigned roomPlan(const Game& g,unsigned room) {
    return room*2+1+unsigned(!g.known(room));
}

unsigned transitionPlan(const Game& g) {
    unsigned to=LocationCount;
    if (g.phase==Leaving && g.crypt.from<0 && g.portal<g.room().info.portals)
        to=g.room().doors[g.portal].target;
    else if (g.pipe.phase==PipeRide::Intake || g.pipe.phase==PipeRide::FadeOut)
        to=g.pipe.target;
    else if (g.warp.travelling && g.warp.phase<=LesserWarp::Whiteout)
        to=g.warp.major ? g.warp.destination : g.room().warpTarget;
    return to<LocationCount && to!=g.location ? roomPlan(g,to) : 0;
}

void Listener::update(Mix& msg,const Game& g,const Mixer& mixer,float inspect,float dt,bool intermediate) {
    using S=Sound;
    const auto& p=g.player;
    bool outside=g.room().outside();
    bool sameRoom=location==unsigned(g.location);
    if (!sameRoom) {
        waterFade=0;
        location=g.location;
        plan=roomPlan(g,location);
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
    // Coalesce a column of simultaneous wall explosions into one hit.
    if (g.soundSequence-worldSequence>Game::CueCapacity)
        worldSequence=g.soundSequence-Game::CueCapacity;
    while (worldSequence!=g.soundSequence) {
        const auto& cue=g.sounds[worldSequence++%Game::CueCapacity];
        if (next!=Screen::Play || ui.paused) continue;
        unsigned i=0;
        while (i<msg.count && msg.events[i].sound!=cue.id) ++i;
        if (i==msg.count) msg.cue(cue.id,cue.gain,cue.pan,0,0,cue.pitch);
        else if (msg.events[i].level<cue.gain) {
            msg.events[i].level=cue.gain;
            msg.events[i].pan=cue.pan;
            msg.events[i].pitch=cue.pitch;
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
        if (logoPulse!=ui.logo.sequence) {
            logoPulse=ui.logo.sequence;
            if ((next==Screen::Fez || next==Screen::Stars) && ui.glitch())
                for (unsigned i=0;i<3;++i) if (ui.logo.sounds&(1u<<i))
                    msg.cue(S(unsigned(S::Glitch1)+i),.66f);
        }
        if (!ui.fake && !ui.finalCredits && (next==Screen::Fez || next==Screen::Stars || ui.menu()))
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
    if (!ui.paused) {
        const auto& r=g.room();
        const auto& a=g.machines;
        // The level motor stops with the liquid, even while the handle
        // is still held. Only WATER_WHEEL uses it outside the sewers.
        if (a.waterSpeed>0 && (r.info.liquid==Sewer || g.location==AreaWaterWheel))
            stem(S::SewageLevel,duck);
        float line=r.water-.5f;
        if (r.info.liquid==Sewer) stem(S::SewageBubbling,duck*attenuation(0,line-g.camera.y));
        if (r.info.liquid!=Dry && r.planeCount) {
            waterFade=bounded(waterFade+(g.phase==Leaving || p.clip==EnterDoor ? -.5f : .5f)*dt);
            // Share the nearest audible stream instead of mixing many
            // copies of the same loop. A submerged outlet makes no noise.
            float strongest=0;
            if (!intermediate) for (unsigned i=0;i<r.info.sprites;++i) {
                const auto& s=r.sprites[i];
                if (s.type!=Decoration) continue;
                unsigned actor=r.planes[s.id>>24].actor();
                if (actor!=46 && actor!=47) continue;
                float top=s.pos.y+r.offsets[(s.id>>16)&255]+s.dz*.5f;
                float height=top-line;
                if (height<=0 || height>s.dz) continue;
                float x=r.across(s.pos)-r.across(g.camera);
                strongest=fmaxf(strongest,bounded(height*.5f)*attenuation(x,line-g.camera.y));
            }
            stem(S::SewageFall,duck*strongest*waterFade);
        }
        if (g.atWaterfall()) {
            float blend=bounded(g.waterfall/6);
            float dx=r.across(p.pos)-r.across({16,14,10});
            float vol=bounded(1-(hypotf(dx,p.pos.y-14)-5)/20)*bounded(g.elapsed*.5f)*duck;
            stem(S::BigWaterfallClosed,(1-blend)*vol);
            stem(S::BigWaterfallOpen,blend*vol);
        }
        const auto& e=g.ending;
        if (e.stage==Finale::Summit || e.stage==Finale::Capture) {
            float gain=bounded(1-(fabsf(e.origin.y-p.pos.y)-3)/20);
            if (e.stage==Finale::Capture) {
                gain*=bounded(1-e.time/1.5f);
                duck*=bounded(1-e.time/5);
            }
            stem(S::MotherDrone,gain);
        }
        if (e.rebuild() && g.act!=Act::Restart) {
            if (e.stage==Finale::Zoom)
                stem(S::HexDrone,1-cosf(bounded(e.time/11)*float(M_PI/2)));
            else if (!e.hex) stem(S::HexDrone,.625f);
            else stem(S::HexAku,e.stage==Finale::Shine ? bounded(1-e.time/2) : 1);
        }
        if (e.stage==Finale::LastVillage) {
            if (e.film==Finale::ZoomOut) duck=1-.9f*bounded(e.time/33);
            if (e.film==Finale::Pixelizer) duck=1-.9f*bounded(e.time/57)*bounded(e.time/57);
            if (e.film==Finale::Dots && e.time>=29) stem(S::TvNoise,bounded((e.time-29)/7));
            if (e.film==Finale::Noise) stem(S::TvNoise,1);
        }
        if (g.location==AreaClock && g.puzzle.ticking>0) stem(S::TickTockLoop,.65f*duck*g.puzzle.ticking);
        if (a.hand.phase==Handling::Pushing && p.clip==Push) {
            stem(S::GomezPush,.78f*duck);
            if (a.hand.index>=0 && fabsf(r.across(a.poses[a.hand.index].velocity))>.05f)
                stem(S::PushPickup,.8f*duck);
        }
        if (!intermediate) for (unsigned i=0;i<r.bodyCount;++i) {
            const auto& b=r.bodies[i];
            const auto& m=a.poses[i];
            if (m.hidden) continue;
            S id;
            float gain=1;
            if (b.actor==Rail && m.stage==1) id=S::RailIdle;
            else if (b.actor==Watcher && m.stage==2) id=S::WatcherMove;
            else if (b.actor==Watcher && m.stage==4) id=S::WatcherWithdraw;
            else if (b.actor==Timeswitch && m.amount>0 && a.handle!=int(i))
                id=S::TimeSwitchWindBack;
            else if (b.actor==Geyser && m.displacement.y>.01f) {
                id=S::GeyserLoop;
                gain=.8f*bounded(m.displacement.y*.5f);
            } else if (b.actor==SuckBlock && (m.stage==1 || m.stage==2)) id=S::SuckBlockSuck;
            else continue;
            auto at=m.center(b);
            float dx=r.across(g.camera)-r.across(at);
            float level=gain*duck*attenuation(dx,g.camera.y-at.y);
            auto& out=msg.stems[unsigned(id)-Effects];
            out=fmaxf(out,level);
        }
    }
    const auto& warp=g.warp;
    if (warp.travelling) {
        float volume=warp.phase==LesserWarp::Arriving ? bounded(warp.time/warp.fadeDuration()) :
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
        } else if (g.ending.stage==Finale::LastVillage && !g.ending.full &&
                   g.ending.film>=Finale::GridWait && g.ending.film<=Finale::DrumZoom) {
            // Keep the film clock across the room reset before the drum solo.
            msg.score={Film32Plan,12,0,.65f,0};
        } else if (!g.ending.rebuild() && (g.ending.stage!=Finale::LastVillage ||
                   g.ending.film==Finale::ZoomOut || g.ending.film==Finale::Wait ||
                   g.ending.film==Finale::Pixelizer)) {
            msg.score={plan,float(g.sun.hour),p.pos.y+.46875f,duck*.65f,
                       (outside ? .73f : .47f)*(ui.paused ? .35f : 1)};
        }
    }
    if (ui.paused) return;
    if (g.heart.phase==Game::Heart::Shine) {
        msg.score.music*=bounded(1-g.heart.time/4);
        msg.score.ambience=0;
    }
    if (g.location==IndustrialCity && g.air.flash) msg.score.ambience=0;
    if (g.holes.enabled && g.holes.buzz>0) stem(S::BlackHoleBuzz,g.holes.buzz*duck);
    if (g.puzzle.fork>=0) {
        stem(S::ForkRumble,g.puzzle.volume*duck);
        msg.forkPan=g.puzzle.pan;
        msg.score.music*=g.puzzle.music;
        msg.score.ambience*=g.puzzle.music;
    }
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
            msg.cue(S::BitChime,attenuation(x,y),fmaxf(-1,fminf(1,x*g.zoom()/25)));
        }
    }
    if (p.clip==Tread) stem(S::Treading,1);
    if (p.sinking && clip!=Flail)
        msg.cue(g.room().info.liquid==Lava ? S::Burn : S::Drown);
    if (p.swimming() && clip!=Tread && clip!=Swim) msg.cue(S::Splash);
    if (p.clip==Swim && p.stroke>0 && (!sameRoom || p.stroke>stroke)) msg.cue(S::SwimStroke);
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
                msg.cue(S(song.notes[(g.inventory.bits-1)%8]));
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
    if (g.effect==Reward::OpeningDoor && p.clip==UnlockDoor && p.frameIndex>=7 &&
        (clip!=UnlockDoor || cel<7))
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
        if ((act==unsigned(Act::DotTour) || act==unsigned(Act::DotPan)) && g.act==Act::Free)
            msg.cue(S::DotHide,.67f);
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
    const auto* actor=g.speaker>=0 && unsigned(g.speaker)<g.room().info.sprites ?
                      &g.room().sprites[g.speaker] : nullptr;
    bool local=actor && (actor->voice() || actor->ghost() || actor->owl());
    if (local && g.speech() && !ui.paused && !actor->owl()) {
        // A talk loop belongs to a source speech line, not to the parity of
        // a page number. Allow the same 100 ms ease out after the final glyph.
        float remain=.2f+.075f*g.speech()->spokenLength()-g.pageTime;
        if (remain>0) stem(actor->ghost() ? S::GhostTalk :
                          S(unsigned(S::ZuMan)+actor->voice()-1),bounded(remain*10)*.9f);
    }
    if (page!=g.page) {
        msg.quietVoice=true;
        if (auto* line=g.speech()) {
            bool reading=line->group==Letter || line->group==Sign;
            msg.cue(line->group==Letter ? S::TurnAway : reading && page<0 ? S::ScrollOpen : S::Next,.85f);
            if (local && actor->owl()) msg.cue(S::OwlHoot);
            if (!reading && !local) {
                S voice=line->zu() ? S::HexVoice : dotSpeech(line->group) ? S::DotVoice : S::Geezer;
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
    if (!g.cinematic() && g.phase==Playing && !g.turning() && !inspect && active && sameRoom &&
        phase==Playing && !direction && falls==g.falls) {
        // Fall.Update uses the velocity per physics step and cubic ease-in.
        if (!p.grounded && p.vertical<0 && (p.clip==Jump || p.clip==AirPanic ||
            p.clip==CarryJump || p.clip==CarryHeavyJump)) {
            float v=bounded(-p.vertical*Tick/.4f);
            msg.fall=uint16_t(1024*v*v*v);
        }
        auto surfaceHit=[&](unsigned surface) {
            S material=surface==0 ? S::Grass1 : surface==1 ? S::Metal1 :
                       surface==3 ? S::Wood1 : S::Stone1;
            msg.cue(S(unsigned(material)+contacts%(material==S::Metal1 ? 6 : 3)),2.45f);
            ++contacts;
        };
        if (p.vertical>0 && ((p.clip==Jump && (ground || clip!=Jump)) ||
            (ground && (p.clip==CarryJump || p.clip==CarryHeavyJump)))) msg.cue(S::Jump,1.32f);
        // Walking off a platform is not a ledge release. The strip index
        // is already cleared by detach, so use the last attached material.
        if (p.clip==Jump && clip!=Jump && p.vertical<0) {
            if (climbing>=0) msg.cue(onVine ? S::DropVine : S::DropLadder);
            else if (hanging>=0) msg.cue(S::Drop,.7f);
        }
        bool pulled=clip==Hoist || clip==PullFront || clip==PullCorner || clip==OverLadder;
        if (p.clip==Die && clip!=Die) msg.cue(S::HardLand,.84f);
        else if (!ground && p.grounded && p.climbing<0 && !pulled && climbing<0) {
            msg.cue(S::Land,1.66f);
            surfaceHit(p.surface);
        }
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
        // A rendered frame can cover several physics ticks. Fire once
        // when crossing the contact cel, including wrap and ladder descent.
        auto contact=[&](unsigned frame,bool reverse=false) {
            unsigned now=p.frameIndex;
            if (clip!=p.clip) return now==frame;
            if (reverse) return cel>=now ? now<=frame && frame<cel : now<=frame || frame<cel;
            return cel<=now ? cel<frame && frame<=now : frame>cel || frame<=now;
        };
        auto reached=[&](float time) {
            return p.timer>=time && (clip!=p.clip || poseTime<time);
        };
        if (p.pulling()) {
            if (clip!=p.clip) msg.cue(p.clip==OverLadder ? S::ClimbOverLadder :
                                      p.clip==PullCorner ? S::ClimbCorner : S::Hoist);
            if (p.clip==PullCorner && contact(5)) surfaceHit(gripSurface);
            if (p.clip==OverLadder ? contact(5) : reached(p.clip==PullCorner ? .58f : .5f))
                msg.cue(S::LedgeLand);
        }
        if (p.clip==Lower || p.clip==LowerCorner) {
            if (clip!=p.clip) msg.cue(S::LowerLedge);
            // LowerCorner advances 1.25 seconds of animation per second.
            if (reached(p.clip==Lower ? .3f : .58f*1.25f)) msg.cue(S::Grab);
        } else if (p.clip==FrontToCorner || p.clip==BackToCorner || p.clip==CornerToBack) {
            if (clip!=p.clip) msg.cue(S::LedgeCorner);
        } else if ((p.clip==HangFront || p.clip==HangBack || p.clip==Corner) &&
                   p.hanging>=0 && reached(.1f) && (clip==p.clip || hanging<0)) {
            msg.cue(S::Grab);
        }
        if ((p.clip==ShimmyBack || p.clip==ShimmyFront) && contact(2)) msg.cue(S::Shimmy);
        if (p.climbing>=0) {
            bool vine=g.room().climbs[p.climbing].vine();
            bool across=p.clip==AcrossFront || p.clip==AcrossBack;
            bool reverse=!vine && p.pos.y<lastY;
            if (climbing<0) msg.cue(vine ? S::GrabVine : S::GrabLadder);
            else if (across ? contact(0) : (contact(1,reverse) || contact(4,reverse)))
                msg.cue(vine ? S::Vine : S::Ladder,1.05f);
        }
        if (p.grounded && ((p.clip==Walk && (contact(1) || contact(4))) ||
                           (p.clip==Run && (contact(0) || contact(3))) ||
                           (p.clip==CarryWalk && (contact(3) || contact(7))) ||
                           (p.clip==CarryHeavyWalk && (contact(0) || contact(4))))) {
            // Surface hits on landing must not advance the walking foot.
            msg.cue(leftStep ? S::WalkLeft : S::WalkRight,1.36f);
            leftStep=!leftStep;
            surfaceHit(p.surface);
        }
        if (p.clip==AirPanic && clip!=AirPanic) msg.cue(S::Air,.47f);
    }
    if (!p.grounded || (p.clip!=Walk && p.clip!=Run && p.clip!=CarryWalk && p.clip!=CarryHeavyWalk))
        leftStep=false;
    page=g.page; climbing=p.climbing; direction=g.turnDir; act=unsigned(g.act);
    clip=unsigned(p.clip); cel=p.frameIndex; phase=unsigned(g.phase); falls=g.falls;
    poseTime=p.timer; stroke=p.stroke;
    if (unsigned(p.hanging)<g.room().info.platforms) gripSurface=g.room().platforms[p.hanging].surface&127;
    onVine=unsigned(p.climbing)<g.room().info.climbs && g.room().climbs[p.climbing].vine();
    lastY=p.pos.y; hanging=p.hanging;
    ground=p.grounded; fez=g.fez; left=p.left; active=true; orbit=inspect;
}
} // namespace fez::audio
