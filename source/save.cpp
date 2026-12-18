#include "checksum.hpp"
#include "room.hpp"
#include <string.h>
#include <sys/stat.h>

namespace fez {
namespace {
struct Record {
    char magic[4];
    uint32_t serial,index;
    Save save;
    uint32_t checksum;
};
static_assert(sizeof(Save)==(3*MaxLevels+MaxLevels/32+1+13)*4,"save ABI");
static_assert(sizeof(Record)==sizeof(Save)+16,"record ABI");
struct Options {
    char magic[4];
    uint32_t sound,music,stereo,checksum;
};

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
    return !(flags&~63u) && location<LocationCount && location!=Elders && portal<16 && side<4 &&
           !(pending&~((1u<<(SecretPassage+1))-1)) &&
           isfinite(x) && isfinite(y) && isfinite(z) && hour>=0 && hour<24 &&
           seconds>=0 && isfinite(seconds) && (!(flags&MetDot) || (flags&GotFez));
}

void Save::capture(const Game& g) {
    progress=g.progress;
    flags=Used;
    if (g.mailRead) flags|=LetterRead;
    if (g.fez) flags|=GotFez;
    if (g.dotDone) flags|=MetDot;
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
    if (auto* line=g.speech();line && line->group>=FirstBit && line->group<=SecretPassage)
        pending|=1u<<line->group;
}

// Reattach a save to a static landing from the current revision of the
// imported level. Never resume an interrupted turn, a moving lift or a fall.
void Save::restore(Game& g) const {
    g.newGame();
    if (!used() || !valid()) return;
    g.progress=progress;
    g.location=location;
    auto& r=g.room();
    g.entry=portal<r.info.portals ? portal : 0;
    g.mailRead=flags&LetterRead;
    g.metElder=g.fez=flags&GotFez;
    g.dotDone=flags&MetDot;
    g.playTime=seconds;
    g.sun.hour=hour;
    g.recount();
    g.reset();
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
            r.side=r.doors[g.entry].side;
            pos=r.doorway(g.entry);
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
            if (!get(f,&rec,sizeof(rec)) || memcmp(rec.magic,"F3S2",4) ||
                rec.index!=i || (rec.serial&1)!=j || !rec.serial ||
                crc32(&rec,sizeof(rec)-4)!=rec.checksum || !rec.save.valid()) continue;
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
    snprintf(path,sizeof(path),"%s/settings.v1",root);
    Options o{};
    if (get(fopen(path,"rb"),&o,sizeof(o)) && !memcmp(o.magic,"FSO1",4) &&
        o.sound<=10 && o.music<=10 && o.stereo<=1 && o.checksum==crc32(&o,sizeof(o)-4)) {
        sound=int(o.sound);
        music=int(o.music);
        stereo=o.stereo;
    }
}

bool Store::write(unsigned index,const Save& save) {
    if (index>=Slots || !save.valid()) return false;
    Record rec{{'F','3','S','2'},sequence[index]+1,index,save,0};
    rec.checksum=crc32(&rec,sizeof(rec)-4);
    if (directory[0]) {
        char path[288];
        filename(path,directory,index,rec.serial);
        if (!put(path,&rec,sizeof(rec))) return false;
        Record check{};
        if (!get(fopen(path,"rb"),&check,sizeof(check)) || memcmp(&rec,&check,sizeof(rec))) return false;
    }
    slots[index]=save;
    sequence[index]=rec.serial;
    corrupt[index]=false;
    return true;
}

bool Store::settings() const {
    if (!directory[0]) return true;
    char path[288];
    snprintf(path,sizeof(path),"%s/settings.v1",directory);
    Options o{{'F','S','O','1'},unsigned(sound),unsigned(music),unsigned(stereo),0};
    o.checksum=crc32(&o,sizeof(o)-4);
    return put(path,&o,sizeof(o));
}
} // namespace fez
