#include "room.hpp"

namespace fez {
using S=Screen;
void Flow::show(S s,unsigned selected) {
    screen=s;
    choice=selected;
    repeat=time=0;
    direction=0;
    tileAxis=0;
    ++version;
}

void Flow::startTurn() {
    tileSeed^=tileSeed<<13;
    tileSeed^=tileSeed>>17;
    tileSeed^=tileSeed<<5;
    tileAxis=(tileSeed&1 ? -1 : 1)*(tileSeed&2 ? 2 : 1);
}

void Flow::play(Cue id) {
    cue=id;
    ++cueVersion;
}
void Flow::boot(const char* root) {
    store.load(root);
    active=true;
    show(S::White);
}
void Flow::reboot(Game& g) {
    // The second Intro uses FakeLevel=GOMEZ_HOUSE. It plays the company
    // logos and glitch title but bypasses both slot and menu selection.
    fake=true;
    paused=false;
    g.resume(false);
    checkpoint(g,true);
    show(S::Polytron);
}
float Flow::indicatorOpacity() const {
    // SaveIndicator fades in and out over .1 s, with .5 s at full opacity.
    return bounded(saveAge/.1f)*bounded((.7f-saveAge)/.1f);
}
bool Flow::writeSlot(unsigned index,const Save& save) {
    writeError=!store.write(index,save);
    if (!writeError) {
        ++shownSave;
        // A replay without an SD journal never writes a slot.
        if (store.directory[0]) saveAge=0;
    }
    return !writeError;
}
void Flow::checkpoint(Game& g,bool force) {
    if (!loaded || !active || g.location==Elders || g.overlay!=Overlay::None || g.phase!=Playing ||
        (g.act!=Act::Free && g.act!=Act::DotTour &&
        g.act!=Act::DotSpiral) || (g.location==Village && g.fez)) return;
    if (!force && ((g.revision==saved && sinceSave<30) || (writeError && sinceSave<3))) return;
    Save save{};
    save.capture(g);
    if (writeSlot(slot,save)) saved=g.revision;
    sinceSave=0;
}

void Flow::launch(Game& g,bool fresh) {
    if (fresh) g.newGame();
    else store.slots[slot].restore(g);
    loaded=true;
    paused=fake=false;
    play(Cue::Start);
    checkpoint(g,true);
    show(fresh ? S::Flight : S::Play);
}

unsigned Flow::rows() const {
    switch (screen) {
        case S::Main: return 5;
        case S::Pause: return 4;
        case S::Options: return paused ? 3 : 4;
        case S::Slots: case S::CopyFrom: case S::CopyTo:
        case S::Clear: case S::Management: return 3;
        case S::Corrupt: case S::Audio: return 2;
        case S::Settings: return 1;
        default: return 0;
    }
}
bool Flow::enabled(unsigned i) const {
    switch (screen) {
        case S::Main: return i || available();
        case S::CopyFrom: case S::Clear: return store.slots[i].used();
        case S::CopyTo: return i!=source && !store.corrupt[i];
        case S::Management:
            if (i) {
                for (auto& save:store.slots) if (save.used()) return true;
                return false;
            }
            return true;
        default: return true;
    }
}

void Flow::select(Game& g) {
    play(Cue::Select);
    switch (screen) {
        case S::Slots:
            slot=choice;
            if (store.corrupt[slot]) show(S::Corrupt,1);
            else show(S::Main,available()?0:1);
            break;
        case S::Corrupt:
            if (!choice) launch(g,true);
            else show(S::Slots,slot);
            break;
        case S::Main:
            if (choice==0 && available()) launch(g,false);
            else if (choice==1) {
                if (available()) show(S::ConfirmNew);
                else launch(g,true);
            } else if (choice==2) show(S::Options);
            else if (choice==3) show(S::Credits);
            else if (choice==4) { exitFromMain=true; show(S::ConfirmExit); }
            break;
        case S::Pause:
            if (!choice) back(g);
            else if (choice==1) show(S::Options);
            else if (choice==2) show(S::Credits);
            else show(S::ConfirmReturn);
            break;
        case S::ConfirmReturn:
            checkpoint(g,true);
            if (!writeError) {
                loaded=paused=false;
                show(S::Main,available()?0:1);
            }
            break;
        case S::ConfirmNew: launch(g,true); break;
        case S::ConfirmExit: play(Cue::Exit); show(S::Exit); break;
        case S::Options:
            if (choice==0) show(S::Controls);
            else if (choice==1) show(S::Settings);
            else if (choice==2) show(S::Audio);
            else show(S::Management);
            break;
        case S::Settings: store.stereo=!store.stereo; ++version; break;
        case S::Audio: break;
        case S::Management:
            if (choice==0) show(S::Change);
            else {
                show(choice==1 ? S::CopyFrom : S::Clear);
                while (choice+1<Store::Slots && !enabled(choice)) ++choice;
            }
            break;
        case S::Change: show(S::Slots,slot); break;
        case S::CopyFrom:
            source=choice;
            show(S::CopyTo,(choice+1)%Store::Slots);
            if (!enabled(choice)) choice=(choice+1)%Store::Slots;
            if (!enabled(choice)) show(S::Management,1);
            break;
        case S::CopyTo:
            dest=choice;
            if (store.slots[dest].used()) show(S::ConfirmCopy);
            else if (writeSlot(dest,store.slots[source])) show(S::Management,1);
            break;
        case S::ConfirmCopy:
            if (writeSlot(dest,store.slots[source])) show(S::Management,1);
            break;
        case S::Clear: dest=choice; show(S::ConfirmClear); break;
        case S::ConfirmClear:
            if (writeSlot(dest,Save{})) show(S::Management);
            break;
        default: back(g); break;
    }
}

void Flow::back(Game&) {
    play(Cue::Cancel);
    switch (screen) {
        case S::Pause:
            paused=false;
            show(S::Play);
            startTurn();
            play(Cue::Resume);
            break;
        case S::Slots: exitFromMain=false; show(S::ConfirmExit); break;
        case S::Main: case S::Corrupt: show(S::Slots,slot); break;
        case S::Options: show(paused?S::Pause:S::Main,paused?1:2); break;
        case S::Credits: show(paused?S::Pause:S::Main,paused?2:3); break;
        case S::Controls: show(S::Options); break;
        case S::Settings: case S::Audio: {
            writeError=!store.settings();
            show(S::Options,screen==S::Settings?1:2);
            break;
        }
        case S::Management: show(S::Options,3); break;
        case S::Change: show(S::Management); break;
        case S::CopyFrom: case S::Clear: show(S::Management,screen==S::CopyFrom?1:2); break;
        case S::CopyTo: show(S::CopyFrom,source); break;
        case S::ConfirmClear: show(S::Clear,dest); break;
        case S::ConfirmCopy: show(S::CopyTo,dest); break;
        case S::ConfirmReturn: show(S::Pause,3); break;
        case S::ConfirmNew: show(S::Main,1); break;
        case S::ConfirmExit:
            if (exitFromMain) show(S::Main,4);
            else show(S::Slots,slot);
            break;
        default: break;
    }
}

bool Flow::advance(Game& g,Input in,float dt) {
    time+=dt;
    elapsed+=dt;
    if (saveAge<.7f) {
        saveAge+=dt;
        // Hidden frames leave the mesh orientation unchanged between saves.
        if (saveAge<.7f) saveAngle=fmodf(saveAngle+3*dt,float(M_PI*2));
    }
    if (screen==S::Play) {
        if (tileTurning()) return true;
        sinceSave+=dt;
        if (!in.start || g.act==Act::Restart || g.phase!=Playing || g.overlay!=Overlay::None)
            return false;
        checkpoint(g,true);
        paused=true;
        play(Cue::Appear);
        show(S::Pause);
        startTurn();
        return true;
    }
    if (openingPause() && time<.75f) return true;
    if (screen==S::Exit) return true;
    if (screen==S::Flight) {
        if (starTravel()>40) show(S::Zoom);
        return true;
    }
    if (screen==S::Zoom) {
        // IntroZoomIn runs for six seconds before returning control.
        if (time>=6) { fake=false; show(S::Play); }
        return true;
    }
    if (title()) {
        bool skip=in.jump || in.start || in.interact || in.back || in.turn || in.map || in.inventory;
        switch (screen) {
            case S::White: if (time>=.375f) show(S::Polytron); break;
            case S::Polytron: if (time>=3.25f || skip) show(S::Trapdoor); break;
            case S::Trapdoor: if (time>=1.875f || skip) show(S::Trixel); break;
            case S::Trixel:
                if (time>=2.5f || skip) show(fake ? S::Fez : S::SaveNotice);
                break;
            case S::SaveNotice:
                if (time>=3.25f || (skip && (store.sequence[0] || store.sequence[1] ||
                                             store.sequence[2]))) show(S::Fez);
                break;
            case S::Fez: if (time>=.75f && (in.jump || in.start)) show(S::Stars); break;
            case S::Stars:
                if (time>=5) {
                    if (fake) show(S::Flight);
                    else { show(S::Slots,slot); play(Cue::Appear); }
                }
                break;
            default: break;
        }
        return true;
    }
    if (in.back || (screen==S::Pause && in.start)) { back(g); return true; }
    if (in.jump) { select(g); return true; }
    int d=in.climb>.5f ? -1 : in.climb<-.5f ? 1 :
        in.move>.5f ? 2 : in.move<-.5f ? -2 : 0;
    if (!d) { direction=0; return true; }
    if (direction==d) {
        if ((repeat-=dt)>0) return true;
        repeat=.12f;
    } else repeat=.36f;
    direction=d;
    if ((d==1 || d==-1) && rows()>1) {
        for (unsigned j=0;j<rows();++j) {
            choice=unsigned(int(choice)+int(rows())+d)%rows();
            if (enabled(choice)) break;
        }
        play(d>0 ? Cue::Down : Cue::Up);
        ++version;
    } else if (abs(d)==2 && screen==S::Audio) {
        int& volume=choice ? store.music : store.sound;
        if ((d<0 && volume>0) || (d>0 && volume<10)) {
            volume+=d>0 ? 1 : -1;
            play(d>0 ? Cue::Raise : Cue::Lower);
            ++version;
        }
    } else if (abs(d)==2 && screen==S::Settings) select(g);
    return true;
}
} // namespace fez
