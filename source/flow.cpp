#include "room.hpp"

namespace fez {
using S=Screen;
void Flow::show(S s,unsigned selected) {
    screen=s;
    if (s==S::Fez) logo.start();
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
    const bool heart=g.location==AreaTempleOfLove;
    smoothBoot=heart || (g.location==AreaHexRebuild && g.ending.count==64);
    if (g.location==AreaHexRebuild) {
        g.location=smoothBoot ? AreaGomezHouseEnd64 : AreaGomezHouseEnd32;
        g.entry=0;
        g.reset();
    } else {
        g.resume(heart);
        checkpoint(g,true);
    }
    show(S::Polytron);
}
void Flow::finish(Game& g) {
    auto& h=g.history;
    h.global|=WorldHistory::CanPlus | (g.doorCubes()>=64 ? WorldHistory::Finished64 : WorldHistory::Finished32);
    // Keep the entire ledger, including the clock epoch and the gate state.
    // The restart point after the credits is deliberately never the void.
    if (active && loaded) {
        Save slotData;
        slotData.capture(g);
        slotData.flags&=~(Save::HasPosition|Save::Behind);
        slotData.location=House3D;
        slotData.portal=slotData.side=slotData.pending=0;
        writeSlot(slot,slotData);
    }
    loaded=paused=fake=smoothBoot=false;
    finalCredits=true;
    show(S::Credits);
}
void Flow::launchPlus(Game& g) {
    Save s=store.slots[slot];
    s.history.global=(s.history.global|WorldHistory::Plus)&~WorldHistory::CanPlus;
    s.flags=Save::Used;
    s.location=House;
    s.portal=s.side=s.pending=0;
    s.progress.visited[World>>5]&=~(1u<<(World&31));
    s.progress.visited[Village>>5]&=~(1u<<(Village&31));
    s.restore(g);
    loaded=true;
    paused=fake=smoothBoot=false;
    play(Cue::Start);
    checkpoint(g,true);
    show(S::Flight);
}
float Flow::indicatorOpacity() const {
    // SaveIndicator fades in and out over .1 s, with .5 s at full opacity.
    return bounded(saveAge/.1f)*bounded((.7f-saveAge)/.1f);
}
bool Flow::writeSlot(unsigned index,const Save& save) {
    pollWrites(true);
    writeError=!store.write(index,save);
    if (!writeError) {
        ++shownSave;
        // A replay without an SD journal never writes a slot.
        if (store.directory[0]) saveAge=0;
    }
    return !writeError;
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
        case S::Main: return plus() ? 6 : 5;
        case S::Pause: return 4;
        case S::Options: return paused ? 3 : 4;
        case S::Slots: case S::CopyFrom: case S::CopyTo:
        case S::Clear: case S::Management: return 3;
        case S::Corrupt: case S::Audio: return 2;
        case S::Settings: return 5+stereoUnlocked+store.multipleLanguages();
        default: return 0;
    }
}
bool Flow::enabled(unsigned i) const {
    switch (screen) {
        case S::Main: return i || (available() && !plus());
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
            else show(S::Main,plus()?2:available()?0:1);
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
            } else if (plus() && choice==2) launchPlus(g);
            else if (choice==2+unsigned(plus())) show(S::Options);
            else if (choice==3+unsigned(plus())) show(S::Credits);
            else if (choice==4+unsigned(plus())) { exitFromMain=true; show(S::ConfirmExit); }
            break;
        case S::Pause:
            if (!choice) back(g);
            else if (choice==1) show(S::Options);
            else if (choice==2) show(S::Credits);
            else show(S::ConfirmReturn);
            break;
        case S::ConfirmReturn:
            checkpoint(g,true);
            pollWrites(true);
            if (!writeError) {
                loaded=paused=false;
                show(S::Main,plus()?2:available()?0:1);
            }
            break;
        case S::ConfirmNew: launch(g,true); break;
        case S::ConfirmExit: play(Cue::Exit); show(S::Exit); break;
        case S::Options:
            if (choice==0) show(S::Controls);
            else if (choice==1) show(S::Settings);
            else if (choice==2) show(S::Audio);
            else { pollWrites(true); show(S::Management); }
            break;
        case S::Settings:
            if (!choice) {
                store.stereo=(stereoUnlocked && store.anaglyph) || !store.stereo;
                if (store.stereo && stereoUnlocked) store.anaglyph=false;
            } else if (choice==2 || choice==3) {
                unsigned& value=choice==2 ? store.frontDepth : store.backDepth;
                value=(value+1)%(Store::MaxDepth+1);
            } else if (choice==4) {
                store.largeText=!store.largeText;
            } else if (languageRow(choice)) {
                store.cycleLanguage(true);
            } else if (stereoUnlocked && choice==5) {
                store.anaglyph=!store.anaglyph;
            }
            else store.worldScale=store.worldScale==Store::MaxScale ? Store::OriginalScale : store.worldScale+1;
            ++version;
            break;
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
        case S::Options: show(paused?S::Pause:S::Main,paused?1:2+unsigned(plus())); break;
        case S::Credits:
            if (finalCredits) { finalCredits=false; show(S::Main,plus()?2:1); }
            else show(paused?S::Pause:S::Main,paused?2:3+unsigned(plus()));
            break;
        case S::Controls: show(S::Options); break;
        case S::Settings: case S::Audio: {
            pollWrites(true);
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
            if (exitFromMain) show(S::Main,4+unsigned(plus()));
            else show(S::Slots,slot);
            break;
        default: break;
    }
}

bool Flow::advance(Game& g,Input in,float dt) {
    time+=dt;
    elapsed+=dt;
    if (saving) pollWrites();
    if (saveAge<.7f) {
        saveAge=saving ? fminf(.6f,saveAge+dt) : saveAge+dt;
        // Hidden frames leave the mesh orientation unchanged between saves.
        if (saveAge<.7f) saveAngle=fmodf(saveAngle+3*dt,float(M_PI*2));
    }
    // During play the glasses can be awarded before the next checkpoint.
    stereoUnlocked=((loaded || paused ? g.history.global : store.slots[slot].history.global)
                    &WorldHistory::Stereo)!=0;
    if (screen==S::Play) {
        if (tileTurning()) return true;
        sinceSave+=dt;
        if (!in.start || g.ending.controls() || g.act==Act::Restart || g.phase!=Playing || g.overlay!=Overlay::None)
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
        if (screen==S::Fez || screen==S::Stars)
            logo.tick(dt,screen==S::Stars ? time : 0,glitch() && (screen==S::Stars || time>=.75f));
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
    if (screen==S::Credits && finalCredits && (time>135 || in.start || in.jump)) {
        back(g);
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
    } else if (abs(d)==2 && screen==S::Settings) {
        if (choice==2 || choice==3) {
            unsigned& value=choice==2 ? store.frontDepth : store.backDepth;
            if ((d<0 && value) || (d>0 && value<Store::MaxDepth)) {
                if (d<0) --value; else ++value;
                play(d>0 ? Cue::Raise : Cue::Lower);
                ++version;
            }
        } else if (languageRow(choice)) {
            store.cycleLanguage(d>0);
            play(d>0 ? Cue::Raise : Cue::Lower);
            ++version;
        } else if (choice!=1) select(g);
        else if ((d<0 && store.worldScale>Store::OriginalScale) || (d>0 && store.worldScale<Store::MaxScale)) {
            if (d<0) --store.worldScale; else ++store.worldScale;
            play(d>0 ? Cue::Raise : Cue::Lower);
            ++version;
        }
    }
    return true;
}
} // namespace fez
