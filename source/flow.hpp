#pragma once
#include "title_animation.hpp"
#include "interface.hpp"
#include "language.hpp"
#include <stdint.h>

namespace fez {

struct Game;
struct Input;

// Room IDs are chronological in levels.inc. Leave space for the whole PAK
// graph so adding another connection will not invalidate existing slots.
constexpr unsigned MaxLevels=192;
struct Progress {
    uint32_t collected[MaxLevels]{}, unlocked[MaxLevels]{}, solved[MaxLevels]{};
    uint32_t visited[MaxLevels/32]{}, hints=0;
    bool knows(unsigned id) const { return (visited[id>>5]>>(id&31))&1; }
    void visit(unsigned id) { visited[id>>5]|=1u<<(id&31); }
};

// The original F3S2 payload is an unchanged prefix of Save. New state is
// indexed by the same chronological scene IDs as Progress.
struct WorldHistory {
    uint32_t created=0, global=0;
    uint8_t maps[9]{}, artifacts[4]{}, padding[3]{};
    uint32_t flags[MaxLevels]{}, turns[MaxLevels]{}, destroyed[MaxLevels]{};
    uint16_t moved[MaxLevels]{}, switches[MaxLevels]{};
    enum { Achievement=1, MapCode=2, FirstPerson=4, Plus=8, Finished32=256, Finished64=512, CanPlus=1024, Stereo=2048,
           WaterChanged=4096, HeartReboot=8192 };
    // Persist the change from each room's authored water line. The upper
    // half-word was reserved in previous journals. Units are 1/256 trile.
    float waterOffset() const {
        return global&WaterChanged ? int16_t(global>>16)/256.f : 0;
    }
    void waterOffset(float offset) {
        auto units=int(offset*256+(offset<0 ? -.5f : .5f));
        global=(global&65535u)|WaterChanged|(uint32_t(uint16_t(units))<<16);
    }
};

struct Save {
    enum Bits { Used=1,LetterRead=2,GotFez=4,MetDot=8,HasPosition=16,Behind=32,FromPipe=64,HolesActive=128 };
    Progress progress{};
    uint32_t flags=0,location=0,portal=0,side=0,pending=0;
    float x=0,y=0,z=0,hour=12,seconds=0;
    uint32_t bits=0,keys=0,anti=0;
    WorldHistory history{};
    bool used() const { return (flags&Used)!=0; }
    void capture(const Game& game);
    void restore(Game& game) const;
    bool valid() const;
};

struct Store {
    static constexpr unsigned Slots=3;
    Save slots[Slots]{};
    uint32_t sequence[Slots]{};
    bool corrupt[Slots]{};
    int sound=10,music=10;
    bool stereo=true, anaglyph=false, largeText=true;
    static constexpr unsigned MaxDepth=10, DefaultFront=5, DefaultBack=MaxDepth;
    unsigned frontDepth=DefaultFront, backDepth=DefaultBack;
    // Quarter-size steps give integral LCD pixels per 16-trixel block.
    static constexpr unsigned MinScale=4,DefaultScale=MinScale,MaxScale=8;
    // The position before 1x selects the level camera, not a 0.75x multiplier.
    static constexpr unsigned OriginalScale=MinScale-1;
    unsigned worldScale=DefaultScale;
    unsigned language=LanguageCount, languageMask=0;
    bool multipleLanguages() const { return (languageMask & (languageMask-1))!=0; }
    void cycleLanguage(bool forward) {
        for (unsigned i=0;i<LanguageCount;++i) {
            language=(language+(forward ? 1 : LanguageCount-1))%LanguageCount;
            if (languageMask & (1u<<language)) break;
        }
    }
    char directory[240]{};
    void load(const char* root);
    bool write(unsigned index,const Save& save);
    bool settings() const;
};

enum class Screen : unsigned {
    Play,White,Polytron,Trapdoor,Trixel,SaveNotice,Fez,Stars,Zoom,
    Slots,Main,Pause,Options,Controls,Audio,Settings,Credits,Management,
    CopyFrom,CopyTo,Clear,ConfirmCopy,ConfirmClear,ConfirmNew,ConfirmExit,ConfirmReturn,
    Corrupt,Change,Exit,Flight
};
enum class Cue { None,Appear,Select,Cancel,Up,Down,Raise,Lower,Start,Exit,Resume };

struct Flow {
    Store store{};
    TitleAnimation logo{};
    Screen screen=Screen::Play;
    unsigned slot=0,choice=0,source=0,dest=0,version=0,cueVersion=0,shownSave=0;
    unsigned saved=0;
    Cue cue=Cue::None;
    bool active=false,paused=false,fake=false,loaded=false,writeError=false,exitFromMain=false;
    float time=0,elapsed=0,repeat=0,sinceSave=0;
    float saveAge=.7f,saveAngle=0;
    float indicatorOpacity() const;
    int direction=0;
    int tileAxis=0;
    unsigned tileSeed=0x9ae21d;
    void startTurn();
    bool tileTurning() const { return tileAxis && time*1.5f<1; }
    bool openingPause() const { return tileAxis && screen==Screen::Pause && time<1.15f; }
    bool title() const { return (screen>=Screen::White && screen<=Screen::Stars) || screen==Screen::Flight; }
    float starTravel() const { float t=time/3; return t*t*t*t; }
    float houseScale() const {
        // ZoomInEffect transforms the UVs of the room render target.
        // The inverse of that transform is the rectangle seen on screen.
        float u=time>=6 ? 0 : 1-time/6;
        return 1/(1+199*u*u*u);
    }
    bool menu() const { return screen>=Screen::Slots && screen<Screen::Exit; }
    bool stereoUnlocked=false;
    bool available() const { return store.slots[slot].used(); }
    void boot(const char* path);
    bool smoothBoot=false,finalCredits=false;
    bool plus() const { return (store.slots[slot].history.global&WorldHistory::CanPlus)!=0; }
    bool glitch() const { return fake && !smoothBoot; }
    void reboot(Game& g);
    void finish(Game& g);
    void launchPlus(Game& g);
    void show(Screen s,unsigned selected=0);
    void play(Cue id);
    bool advance(Game& game,Input in,float dt);
    unsigned rows() const;
    bool languageRow(unsigned i) const { return store.multipleLanguages() && i==5u+stereoUnlocked; }
    bool enabled(unsigned row) const;
    void select(Game& game);
    void back(Game& game);
    void launch(Game& game,bool fresh);
    void checkpoint(Game& game,bool force=false);
    void startWriter();
    void pollWrites(bool wait=false);
    void stopWriter();
    bool saving=false;
    bool writeSlot(unsigned index,const Save& save);
};

} // namespace fez
