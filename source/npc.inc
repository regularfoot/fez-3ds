// The path parameter belongs to the NPC. Rotating changes the projected
// length and the walk sign, but must never teleport it to the other endpoint.
void Game::resetNpcs() {
    auto& r=room();
    for (unsigned i=0;i<r.info.sprites;++i) {
        const auto& s=r.sprites[i];
        unsigned slot=s.patrol();
        if (!slot) continue;
        auto& a=patrols[slot-1];
        const auto& k=r.profiles[slot-1];
        a=Patrol{};
        a.sprite=i;
        if (!k.clip[NpcClips::Idle]) a.action=NpcClips::Walk;
        // Don't consume any random values from puzzle, weather or loot streams.
        a.seed=history.created^(location*0x85ebca6bu)^(s.npc()*0x9e3779b9u)^(transitions*113u);
        a.progress=a.next()*(1.f/16777216);
        a.timer=2+a.next()%3;
        float t=a.progress;
        a.pos={s.pos.x+t*s.dx,s.pos.y+t*k.dy,s.pos.z+t*s.dz};
    }
}

void Game::updateNpcs(float dt) {
    using W=NpcClips;
    auto& r=room();
    float scale=1/fmaxf(zoom(),.01f);
    const float halfW=37.5f*scale,halfH=22.5f*scale;
    for (unsigned i=0;i<r.profileCount();++i) {
        auto& a=patrols[i];
        if (a.action==W::Gone) continue;
        const auto& s=r.sprites[a.sprite];
        const auto& k=r.profiles[i];
        float offset=r.across({s.dx,0,s.dz});
        if (a.view!=r.side) {
            a.view=r.side;
            if (offset) a.walked=fabsf(offset);
            const auto* p=r.supports().nearest(r.across(a.pos),a.pos.y);
            a.behind=p && r.depth(a.pos)<p->front();
        }
        auto visible=[&](float x,float y) {
            return fabsf(r.across(a.pos)-r.across(camera))<=halfW+x &&
                   fabsf(a.pos.y-camera.y)<=halfH+y;
        };
        auto change=[&](W::Action action) {
            if (a.action==action) return;
            a.phase=0;
            a.action=action;
            if (action!=W::Gone && k.soundAction==action) playAt(Fx(k.sound),a.pos);
        };
        auto reverse=[&] {
            a.left=!a.left;
            change(k.clip[W::Walk] ? W::Walk : W::Idle);
        };
        auto turn=[&] {
            if (k.clip[W::Turn]) change(W::Turn);
            else reverse();
        };
        auto idle=[&] {
            if (a.action==W::Idle2 || a.action==W::Idle3) {
                change(W::Idle);
                return;
            }
            unsigned n=1+bool(k.clip[W::Idle2])+bool(k.clip[W::Idle3]);
            unsigned pick=a.next()%n;
            change(!pick ? W::Idle : (pick==1 && k.clip[W::Idle2]) ? W::Idle2 : W::Idle3);
        };
        auto choose=[&] {
            a.timer=2+a.next()%3;
            if (!k.clip[W::Walk]) {
                if (a.next()&1) idle();
                else turn();
            } else if (k.clip[W::Idle] && (a.next()&1)) idle();
            else if (a.progress<=0 || a.progress>=1) {
                if (k.clip[W::Idle] && (a.next()&1)) idle();
                else turn();
            } else if (k.clip[W::Turn] && (a.next()&1)) turn();
            else change(W::Walk);
        };
        if (int(a.sprite)==speaker && pendingSpeech) {
            change(k.clip[W::Idle] ? W::Idle : W::Talk);
            a.left=r.across(a.pos)>speakerTarget;
        } else if (int(a.sprite)==speaker && page>=0) {
            change(W::Talk);
            a.left=r.across(a.pos)>r.across(player.pos);
        } else if (a.action==W::Talk) choose();
        else if (a.action==W::Idle || a.action==W::Idle3 || a.action==W::Walk) {
            a.timer-=dt;
            if (a.timer<0) choose();
        } else if (a.phase>=r.length(k.clip[a.action])) {
            if (a.action==W::Burrow) { change(W::Gone); continue; }
            if (a.action==W::Turn) {
                a.timer=2+a.next()%3;
                reverse();
            } else if (a.action==W::TakeOff) change(W::Fly);
            else if (a.action==W::ComeOut || a.action==W::Idle2) choose();
        }
        if (a.action==W::Walk) {
            float direction=offset>0 ? 1.f : offset<0 ? -1.f : 0.f;
            float t=a.progress+direction*(a.left ? -1.f : 1.f)*dt*s.speed*a.speed/
                               (a.walked ? a.walked : 1.f);
            a.progress=bounded(t);
            if (t!=a.progress) choose();
            t=a.progress;
            a.pos={s.pos.x+t*s.dx,s.pos.y+t*k.dy,s.pos.z+t*s.dz};
        }
        if (a.action==W::TakeOff || a.action==W::Fly) {
            // Preserve a bird's travel along the previous axis when the
            // camera swings through a right angle during flight.
            if (fabsf(r.across(a.heading))<.1f) {
                Vec3 toward=r.point(a.left ? -1.f : 1.f,0,0);
                a.heading.x+=toward.x;
                a.heading.z+=toward.z;
            }
            a.left=r.across(a.heading)<0;
            a.flight+=(1-a.flight)/30;
            float progress=a.phase/r.length(k.clip[a.action]);
            float flap=1-fmodf(progress+.75f,1);
            float dx=4*dt*a.flight*(.6f+.4f*flap);
            a.pos.x+=dx*a.heading.x;
            a.pos.z+=dx*a.heading.z;
            a.pos.y+=3*dt*a.flight*(.4f+.6f*flap);
            const auto* p=r.supports().nearest(r.across(a.pos),a.pos.y);
            if (p) {
                float face=p->depth+(a.behind ? -1 : 1)*p->halfDepth();
                if (a.behind ? r.depth(a.pos)>face : r.depth(a.pos)<face)
                    a.pos=r.point(r.across(a.pos),a.pos.y,face+(a.behind ? -1 : 1));
            }
            auto cel=a.cel(r,k.clip[a.action]);
            if (cel==0 && a.lastFlightFrame) playAt(Fx::BirdFly,a.pos);
            a.lastFlightFrame=cel;
            if (!visible(1,1)) { change(W::Gone); continue; }
        }
        const auto& box=r.frame(k.clip[a.action],0);
        if (s.animal() && player.clip!=IdleSleep && visible(box.w/16.f,box.h/16.f)) {
            float x=r.across(player.pos)-r.across(a.pos),y=fabsf(player.pos.y-a.pos.y);
            float distance=fabsf(x)+y;
            a.speed=2-bounded(distance/3);
            if (a.action!=W::Turn && a.action!=W::Burrow && a.action!=W::ComeOut &&
                a.action!=W::TakeOff && a.action!=W::Fly) {
                if (fabsf(x)>3 || y>1) {
                    if (a.action==W::Hide) change(W::ComeOut);
                } else if (distance<1) {
                    if (k.clip[W::Burrow]) {
                        change(W::Burrow);
                        playAt(Fx::Burrow,a.pos);
                    } else if (k.clip[W::Hide]) {
                        if (a.action!=W::Hide) playAt(Fx::CritterHide,a.pos);
                        change(W::Hide);
                    } else if (k.clip[W::TakeOff]) {
                        change(W::TakeOff);
                        playAt(Fx::BirdTakeOff,a.pos);
                    } else change(W::Idle);
                } else if (a.action==W::Hide) {
                    change(W::ComeOut);
                    playAt(Fx::CritterComeOut,a.pos);
                } else if (a.left!=(x*offset>0)) turn();
                else change(W::Walk);
            }
        }
        const float duration=r.length(k.clip[a.action]);
        a.phase+=dt*((a.action==W::Walk || a.action==W::Turn) ? a.speed : 1.f);
        if (a.phase>=duration) {
            if (a.action==W::Walk || a.action==W::Idle || a.action==W::Idle3 || a.action==W::Fly || a.action==W::Talk)
                a.phase=fmodf(a.phase,duration);
            else a.phase=duration;
        }
    }
}
