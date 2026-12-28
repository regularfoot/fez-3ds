#include "checksum.hpp"
#include "room.hpp"
#include <string.h>
#include <sys/stat.h>
#include <stddef.h>
#include <fcntl.h>
#include <unistd.h>
#ifdef __3DS__
#include <3ds.h>
#else
#include <future>
#include <chrono>
#endif

namespace fez {
namespace {
struct Record {
    char magic[4];
    uint32_t serial,index;
    Save save;
    uint32_t checksum;
};
constexpr size_t legacySize=(3*MaxLevels+MaxLevels/32+1+13)*4;
static_assert(offsetof(Save,history)==legacySize,"F3S2 save ABI");
static_assert(sizeof(Save)==legacySize+sizeof(WorldHistory),"F3S3 save ABI");
static_assert(sizeof(Record)==sizeof(Save)+16,"record ABI");
struct Options {
    char magic[4];
    uint32_t sound,music,stereo,scale,checksum;
};
static_assert(sizeof(Options)==24);

bool put(const char* path,const void* bytes,size_t size) {
    FILE* out=fopen(path,"wb");
    if (!out) return false;
    bool ok=fwrite(bytes,1,size,out)==size && fflush(out)==0;
    return fclose(out)==0 && ok;
}
bool get(FILE* f,void* dest,size_t size) {
    if (!f) return false;
    bool ok=fread(dest,1,size,f)==size && fgetc(f)==EOF && !ferror(f);
    fclose(f);
    return ok;
}
void filename(char* path,const char* root,unsigned index,unsigned serial) {
    snprintf(path,288,"%s/slot%u.%c",root,index+1,(serial&1)?'a':'b');
}
} // namespace

bool Save::valid() const {
    return !(flags&~255u) && (!(flags&FromPipe) || location==AreaWell2) &&
           location<LocationCount && location!=Elders && portal<16 && side<4 &&
           !(pending&~(((1u<<(ArchHelp+1))-1)&~(1u<<MapHelp))) &&
           isfinite(x) && isfinite(y) && isfinite(z) && hour>=0 && hour<24 &&
           seconds>=0 && isfinite(seconds) && (!(flags&MetDot) || (flags&GotFez));
}

void Save::capture(const Game& g) {
    progress=g.progress;
    history=g.history;
    flags=Used;
    if (g.mailRead) flags|=LetterRead;
    if (g.fez) flags|=GotFez;
    if (g.dotDone) flags|=MetDot;
    if (g.pipe.arrived && g.location==AreaWell2) flags|=FromPipe;
    if (g.holes.enabled) flags|=HolesActive;
    location=g.location;
    portal=g.entry;
    side=g.safeSide;
    x=g.safe.x;
    y=g.safe.y;
    z=g.safe.z;
    if (location!=House && location!=House3D) flags|=HasPosition;
    if ((flags&HasPosition) && g.safeBackground) flags|=Behind;
    hour=fminf(23.999998f,float(g.sun.hour));
    seconds=g.playTime;
    bits=g.inventory.bits;
    anti=g.inventory.anti;
    keys=g.inventory.keys;
    pending=g.pending;
    if (g.tour.script && !g.tour.returning) pending|=1u<<g.tour.script;
    if (auto* line=g.speech();line && dotSpeech(line->group) &&
        line->group!=DotIntro && line->group!=MapHelp)
        pending|=1u<<line->group;
}

// Reattach a save to a static landing from the current revision of the
// imported level. Never resume an interrupted turn, a moving lift or a fall.
void Save::restore(Game& g) const {
    g.newGame();
    if (!used() || !valid()) return;
    g.progress=progress;
    uint32_t fallback=g.history.created;
    g.history=history;
    if (!g.history.created) g.history.created=fallback;
    g.location=location;
    auto& r=g.room();
    g.entry=portal<r.info.portals ? portal : 0;
    g.mailRead=flags&LetterRead;
    g.metElder=g.fez=flags&GotFez;
    g.dotDone=flags&MetDot;
    g.playTime=seconds;
    // A previous build stored the parlor QR before its second location
    // was imported. Reconnect both ways of claiming that reward.
    for (unsigned j=0;j<g.levels[Parlor].info.items;++j)
        if (g.progress.collected[Parlor]&(1u<<j)) g.markAliases(Parlor,j);
    g.recount();
    g.reset();
    g.sun.hour=hour;
    // Continuing a saved visit must not switch a safe landing into a trap.
    // Older slots have no roll and retain just the mandatory holes.
    if (g.story.holeCount(location))
        g.holes.enabled=(flags&HolesActive) || g.mandatoryHoles();
    if (flags&FromPipe) {
        g.parkRails(16);
        g.pipe.arrived=true;
    }
    g.pending=pending;
    if (flags&HasPosition) {
        r.side=side;
        Vec3 pos{x,y,z};
        bool valid=false;
        bool back=(flags&Behind) && r.rotatable();
        float sign=back ? -1.f : 1.f;
        float u=sign*r.across(pos),depth=sign*r.depth(pos);
        auto plane=r.collision(back);
        for (const auto& p:plane.contacts(u-Player::Radius,u+Player::Radius)) {
            if (p.motion || !p.solid() || fabsf(y-p.y)>.03f ||
                u<p.lo-Player::Radius || u>p.hi+Player::Radius || !plane.supportsFeet(p,u,depth)) continue;
            // A corner can touch a wall beside the supporting tile. In the
            // tower HugWalls then holds Gomez 1.002 triles from its centre.
            // Accept that exact contact, without widening the tolerance
            // for unrelated floors or moving a rear save through a wall.
            if (fabsf(depth-p.depth)>.8f && (back || depth<p.depth ||
                fabsf(plane.walls(u,p.y,p.depth).depth-depth)>.001f)) continue;
            pos.y=p.y;
            g.player.surface=p.surface;
            valid=true;
            break;
        }
        if (!valid) {
            r.side=r.info.portals ? r.doors[g.entry].side : r.front();
            pos=r.info.portals ? r.doorway(g.entry) : r.info.spawn;
        }
        g.player.pos=pos;
        g.player.background=valid && back;
        g.player.pose(Idle);
        g.markGround();
        if (r.outside() || r.pan()) {
            g.camera=pos;
            g.camera.y+=.5f+4.f/g.zoom();
        }
    }
    g.settleWater();
    g.entryActions();
    if (location==Village && !g.mailRead) g.tutorial.show(Label::MAIL);
    if (location==World && !g.dotDone) g.enter(Act::DotSpiral);
}

void Store::load(const char* root) {
    if (!root || !root[0] || strlen(root)>=sizeof(directory)) return;
    strcpy(directory,root);
    mkdir(directory,0777);
    char path[288];
    for (unsigned i=0;i<Slots;++i) {
        bool seen=false;
        for (unsigned j=0;j<2;++j) {
            filename(path,root,i,j);
            FILE* f=fopen(path,"rb");
            if (!f) continue;
            seen=true;
            Record rec{};
            const size_t n=fread(&rec,1,sizeof(rec),f);
            const bool exact=fgetc(f)==EOF && !ferror(f);
            fclose(f);
            if (!exact || rec.index!=i || (rec.serial&1)!=j || !rec.serial) continue;
            if (n==legacySize+16 && !memcmp(rec.magic,"F3S2",4)) {
                // In the old layout the trailing CRC occupies the first
                // four bytes of history. Never trust a partially read slot.
                if (crc32(&rec,n-4)!=rec.save.history.created) continue;
                rec.save.history={};
            } else if (n!=sizeof(rec) || memcmp(rec.magic,"F3S3",4) ||
                       crc32(&rec,n-4)!=rec.checksum) continue;
            if (!rec.save.valid()) continue;
            if (sequence[i]<rec.serial) {
                slots[i]=rec.save;
                sequence[i]=rec.serial;
            }
        }
        corrupt[i]=seen && !sequence[i];
    }
    // Read the previous build's milestone only if slot one has never
    // existed. Its file is kept intact. A cleared slot stays cleared.
    if (!sequence[0] && !corrupt[0]) {
        snprintf(path,sizeof(path),"%s/intro.v1",root);
        char step=0;
        if (get(fopen(path,"rb"),&step,1) && (step=='1' || step=='2')) {
            auto& s=slots[0];
            s.location=House3D;
            s.flags=Save::Used|Save::GotFez|Save::LetterRead;
            s.progress.visit(House3D);
            if (step=='2') {
                s.flags|=Save::MetDot;
                s.progress.visit(World);
            }
        }
    }
    // Older multilingual builds use the same two ASCII bytes. Keep the
    // preference separate from the FSO1..5 settings and slot journals.
    language=LanguageCount;
    char tag[2]{};
    snprintf(path,sizeof(path),"%s/language.v1",root);
    if (get(fopen(path,"rb"),tag,sizeof(tag)))
        for (unsigned i=0;i<LanguageCount;++i)
            if (!memcmp(tag,Languages[i],2)) language=i;
    snprintf(path,sizeof(path),"%s/settings.v1",root);
    Options o{};
    FILE* options=fopen(path,"rb");
    if (!options) return;
    size_t bytes=fread(&o,1,sizeof(o),options);
    bool complete=fgetc(options)==EOF && !ferror(options);
    fclose(options);
    // FSO4 stores the two 0..10 depth values above the original mode bits.
    // FSO5 adds a text-size flag above the unchanged FSO4 fields.
    bool sized=bytes==sizeof(o) && !memcmp(o.magic,"FSO5",4);
    bool split=sized || (bytes==sizeof(o) && !memcmp(o.magic,"FSO4",4));
    bool extended=split || (bytes==sizeof(o) && !memcmp(o.magic,"FSO3",4));
    unsigned front=split ? (o.stereo>>2)&15 : DefaultFront;
    unsigned back=split ? (o.stereo>>6)&15 : DefaultBack;
    if (front>MaxDepth || back>MaxDepth) return;
    if (!complete || o.sound>10 || o.music>10 || o.stereo>(sized ? 2047u : split ? 1023u : extended ? 3u : 1u)) return;
    // FSO1 ends at byte 20, where the stored CRC occupies the new scale field.
    bool legacy=bytes==20 && !memcmp(o.magic,"FSO1",4) && o.scale==crc32(&o,16);
    bool current=bytes==sizeof(o) && (extended || !memcmp(o.magic,"FSO2",4)) &&
                 o.scale>=OriginalScale && o.scale<=MaxScale && o.checksum==crc32(&o,sizeof(o)-4);
    if (legacy || current) {
        sound=int(o.sound);
        music=int(o.music);
        frontDepth=front;
        backDepth=back;
        stereo=o.stereo&1;
        anaglyph=extended && (o.stereo&2);
        if (sized) largeText=(o.stereo&1024u)!=0;
        worldScale=legacy ? DefaultScale : o.scale;
    }
}

namespace {
// Overwrite only the older journal page. Avoid freeing and re-allocating
// its FAT chain for every checkpoint. Repair an oversized page separately.
bool persist(const char* root,unsigned index,uint32_t serial,const Save& save) {
    Record rec{{'F','3','S','3'},serial,index,save,0};
    rec.checksum=crc32(&rec,sizeof(rec)-4);
    char path[288];
    filename(path,root,index,serial);
    int fd=open(path,O_WRONLY|O_CREAT,0666);
    if (fd<0) return false;
    struct stat st{};
    bool ok=fstat(fd,&st)==0;
    if (ok && st.st_size>off_t(sizeof(rec))) {
        if (close(fd)!=0) return false;
        fd=open(path,O_WRONLY|O_TRUNC);
        if (fd<0) return false;
    }
    ok=ok && ::write(fd,&rec,sizeof(rec))==ssize_t(sizeof(rec));
    if (close(fd)!=0 || !ok) return false;
    Record check{};
    return get(fopen(path,"rb"),&check,sizeof(check)) && !memcmp(&rec,&check,sizeof(rec));
}

void commit(Store& store,unsigned index,const Save& save) {
    store.slots[index]=save;
    ++store.sequence[index];
    store.corrupt[index]=false;
}

struct Snapshot {
    Save save{};
    unsigned index=0,revision=0;
};

// One producer, one writer. The worker never reads mutable game state.
// Only the main thread touches pending, the slot ledger and the UI.
struct Writer {
    Flow* owner=nullptr;
    Snapshot current{},pending{};
    bool queued=false;
    uint32_t serial=0;
    char root[sizeof(Store::directory)]{};
    bool run() const { return persist(root,current.index,serial,current.save); }
#ifdef __3DS__
    Thread thread=nullptr;
    LightEvent wake{},done{};
    bool quit=false,result=false;
    static void service(void* param) {
        auto& self=*static_cast<Writer*>(param);
        for (;;) {
            LightEvent_Wait(&self.wake);
            if (self.quit) return;
            self.result=self.run();
            LightEvent_Signal(&self.done);
        }
    }
    bool start() {
        quit=false;
        LightEvent_Init(&wake,RESET_ONESHOT);
        LightEvent_Init(&done,RESET_ONESHOT);
        thread=threadCreate(service,this,32768,0x31,-2,false);
        return thread!=nullptr;
    }
    void submit() { LightEvent_Signal(&wake); }
    bool collect(bool wait,bool& ok) {
        if (wait) LightEvent_Wait(&done);
        else if (!LightEvent_TryWait(&done)) return false;
        ok=result;
        return true;
    }
    void stop() {
        quit=true;
        LightEvent_Signal(&wake);
        threadJoin(thread,U64_MAX);
        threadFree(thread);
        thread=nullptr;
    }
#else
    std::future<bool> result;
    bool start() { return true; }
    void submit() { result=std::async(std::launch::async,[this]{ return run(); }); }
    bool collect(bool wait,bool& ok) {
        if (!wait && result.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return false;
        ok=result.get();
        return true;
    }
    void stop() {}
#endif
    void dispatch() {
        current=pending;
        queued=false;
        // A failed attempt must retry the same page, never the good one.
        serial=owner->store.sequence[current.index]+1;
        owner->saving=true;
        submit();
    }
};
Writer writer;
} // namespace

bool Store::write(unsigned index,const Save& save) {
    if (index>=Slots || !save.valid()) return false;
    if (directory[0] && !persist(directory,index,sequence[index]+1,save)) return false;
    commit(*this,index,save);
    return true;
}

void Flow::startWriter() {
    if (!store.directory[0] || writer.owner || !writer.start()) return;
    strcpy(writer.root,store.directory);
    writer.owner=this;
}

void Flow::pollWrites(bool wait) {
    while (saving && writer.owner==this) {
        bool ok;
        if (!writer.collect(wait,ok)) return;
        saving=false;
        writeError=!ok;
        if (ok) {
            commit(store,writer.current.index,writer.current.save);
            saved=writer.current.revision;
            ++shownSave;
        } else sinceSave=0;
        if (writer.queued) writer.dispatch();
    }
}

void Flow::stopWriter() {
    if (writer.owner!=this) return;
    pollWrites(true);
    writer.stop();
    writer.owner=nullptr;
}

void Flow::checkpoint(Game& g,bool force) {
    if (!loaded || !active || g.location==Elders || g.endingLevel() || g.location==AreaDrum ||
        g.ending.controls() || g.pipe.phase!=PipeRide::Off || g.pipe.landing ||
        g.overlay!=Overlay::None || g.phase!=Playing ||
        (g.act!=Act::Free && g.act!=Act::DotTour &&
        g.act!=Act::DotSpiral) || (g.location==Village && g.fez)) return;
    if (!force) {
        unsigned latest=saving ? (writer.queued ? writer.pending : writer.current).revision : saved;
        if (writeError && sinceSave<3) return;
        if (g.revision==latest && (saving || (!writeError && sinceSave<30))) return;
    }
    Save save{};
    save.capture(g);
    if (writer.owner==this && (screen==Screen::Play || screen==Screen::ConfirmReturn)) {
        if (slot>=Store::Slots || !save.valid()) { writeError=true; sinceSave=0; return; }
        // Confirming a return from pause usually has exactly the same state.
        const auto& latest=saving ? (writer.queued ? writer.pending : writer.current).save : store.slots[slot];
        if (!writeError && !memcmp(&latest,&save,sizeof(save))) {
            if (!saving) saved=g.revision;
            sinceSave=0;
            return;
        }
        writer.pending={save,slot,g.revision};
        if (!saving) {
            saveAge=0;
            writer.dispatch();
        } else writer.queued=true;
    } else if (writeSlot(slot,save)) saved=g.revision;
    sinceSave=0;
}

bool Store::settings() const {
    if (!directory[0]) return true;
    char path[288];
    snprintf(path,sizeof(path),"%s/settings.v1",directory);
    if (worldScale<OriginalScale || worldScale>MaxScale) return false;
    // Both text sizes are explicit in FSO5. Older records have no size
    // field, so writing them for 1x would lose that choice on reload.
    Options o{{'F','S','O','5'},unsigned(sound),unsigned(music),unsigned(stereo),worldScale,0};
    if (frontDepth>MaxDepth || backDepth>MaxDepth) return false;
    if (largeText) o.stereo|=1024u;
    o.stereo|=(frontDepth<<2)|(backDepth<<6)|(anaglyph ? 2u : 0u);
    o.checksum=crc32(&o,sizeof(o)-4);
    if (!put(path,&o,sizeof(o))) return false;
    if (!multipleLanguages()) return true;
    if (language>=LanguageCount || !(languageMask&(1u<<language))) return false;
    snprintf(path,sizeof(path),"%s/language.v1",directory);
    char tag[2]{};
    if (get(fopen(path,"rb"),tag,sizeof(tag)) && !memcmp(tag,Languages[language],2)) return true;
    return put(path,Languages[language],2);
}
} // namespace fez
