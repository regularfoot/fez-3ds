#include "room.hpp"
#include "audio.hpp"
#include <string.h>

namespace fez {

// FEZ velocities are per physics step. The port stores triles per second.
// Convert once, keeping the 17 ms fixed-step values for both rooms and sky.
constexpr float JumpImpulse=.15f*1.025f/Tick;
constexpr float Gravity=3.15f*.15f/Tick;
constexpr float JumpThrust=.6f*1.025f*.5f/Tick;
constexpr float Terminal=.4f/Tick;

// Decode only the current row of water and the spray. The source
// indices have already been put in 8x8 Morton order by the importer.
void Cascade::decode(uint32_t* tex,unsigned frame) const {
    bool spray=frame>=192;
    unsigned width=spray ? 16 : 12;
    const auto* src=cels[frame];
    for (unsigned y=spray ? 4 : 0;y<(spray ? 7u : 4u);++y) {
        uint32_t* dst=tex+y*128*8;
        for (unsigned j=0;j<width*16;++j) {
            unsigned indices=*src++;
            for (unsigned i=0;i<4;++i) {
                *dst++=colors[indices&3];
                indices>>=2;
            }
        }
    }
}

unsigned Cascade::frame(bool splash,float age,float opening) {
    // The animation switches both sheets when the 128-frame curtain
    // finishes. The last splash cels are longer and are cut at that cue.
    unsigned base=splash ? 192 : 0,loop=splash ? 16 : 32;
    float duration=splash ? .11f : .05f;
    if (opening<0) return base+unsigned(age/duration)%loop;
    if (opening>=6.4f) return base+loop*5+unsigned((opening-6.4f)/duration)%loop;
    unsigned i=unsigned(opening/duration);
    return base+loop+(i<loop*4 ? i : loop*4-1);
}

GomezLibrary gomez;
bool GomezLibrary::load(const char* root) {
    char path[512];
    int n=snprintf(path,sizeof(path),"%s/gomez.bin",root);
    if (n<0 || unsigned(n)>=sizeof(path)) return false;
    FILE* f=fopen(path,"rb");
    if (!f) return false;
    struct Header { char magic[4]; uint32_t count,cells,bytes,colors; } h{};
    bool good=fread(&h,sizeof(h),1,f)==1 && !memcmp(h.magic,"FGM1",4) &&
        h.count==ClipCount && h.colors && h.colors<=256 && h.cells && h.bytes &&
        fread(palette,4,h.colors,f)==h.colors && fread(ranges,sizeof(ranges),1,f)==1 &&
        cels.read(f,h.cells) && pixels.read(f,h.bytes) && fgetc(f)==EOF;
    fclose(f);
    if (!good) return false;
    for (unsigned i=0;i<h.bytes;++i) if (pixels[i]>=h.colors) return false;
    for (unsigned i=0;i<h.cells;++i) {
        const auto& c=cels[i];
        const auto& a=c.frame;
        if (c.offset>=h.bytes || a.x || a.y || !a.w || !a.h || a.w>64 || a.h>64 ||
            a.w*a.h>int(h.bytes-c.offset) || !(a.seconds>0 && a.seconds<16)) return false;
    }
    for (unsigned b=0;b<2;++b) {
        for (unsigned k=0;k<ClipCount;++k) {
            auto r=ranges[b][k];
            if (r.begin>=h.cells || r.count>h.cells-r.begin || !r.count) return false;
            float seconds=0;
            for (unsigned j=0;j<r.count;++j) seconds+=cels[r.begin+j].frame.seconds;
            duration[b][k]=seconds;
        }
        if (ranges[b][Jump].count<8 || ranges[b][IdleSleep].count!=60) return false;
    }
    return true;
}

unsigned Room::atTime(Clip clip,float seconds) const {
    float t=fmodf(seconds,length(clip));
    auto n=count(clip);
    unsigned i=0;
    while (i+1<n && t>=frame(clip,i).seconds) {
        t-=frame(clip,i).seconds;
        ++i;
    }
    return i;
}

// Four matching rows across two adjacent columns cover the joint even
// at the edge of a narrow facade. Count occluders (2) and pending joints
// (3) as masonry, for the mixed solid/occluder case.
static bool wallColumn(Supports plane,const Platform& tile,float lo) {
    unsigned rows=0;
    for (const auto& q:plane.contacts(lo+.5f,lo+.5f)) {
        if (q.thin() || q.shape() || q.motion || q.hi<=lo+.5f) continue;
        if (q.front()>tile.front() && q.bottom()<tile.y+1 && q.y>tile.bottom()) return false;
        if (q.lo!=lo || q.hi!=lo+1 || q.depth!=tile.depth || q.thickness!=32 ||
            q.height!=16 || q.surface!=tile.surface || q.kind<1 || q.kind>3) continue;
        if (q.y==tile.y-1) rows|=1;
        if (q.y==tile.y) rows|=2;
        if (q.y==tile.y+1) rows|=4;
        if (q.y==tile.y+2) rows|=8;
    }
    return rows==15;
}

#include "solid_caps.inc"
static bool wallInterior(Supports plane,const Platform& tile,bool masonry,unsigned scene) {
    // A flush stack hides the lower top. Kind 3 is a top already
    // marked in this pass, so traversal order cannot change the result.
    // In sewers the alternating brick courses can include one blocking
    // face between two top-only rows. Require a matching cap above it.
    auto column=plane.contacts(tile.lo+.5f,tile.lo+.5f);
    auto flush=[&](const Platform& p,float y) {
        return !p.motion && !p.shape() && !p.thin() && !p.harmful() && !p.maskOnly() &&
               p.lo==tile.lo && p.hi==tile.hi && p.depth==tile.depth &&
               p.height==16 && p.thickness==32 && p.bottom()==y;
    };
    for (const auto& upper:column) {
        if (!flush(upper,tile.y)) continue;
        // A change of footstep sound (e.g. metal over brick) need not
        // expose a ledge. F3DD also has unit bounds on recessed models.
        if ((upper.kind==1 || upper.kind==3) &&
            (upper.surface==tile.surface || closedCap(scene,tile.surface,upper.surface))) return true;
        if (!masonry || upper.kind!=2) continue;
        for (const auto& cap:column)
            if ((cap.kind==1 || cap.kind==3) && cap.surface==tile.surface && flush(cap,upper.y)) return true;
    }
    return wallColumn(plane,tile,tile.lo) &&
           (wallColumn(plane,tile,tile.lo-1) || wallColumn(plane,tile,tile.hi));
}

bool Room::read(FILE* f) {
    if (!f || fread(&info,sizeof(info),1,f)!=1 || memcmp(info.magic,"F3DD",4)
        || info.location>=LocationCount || info.target>=LocationCount || info.front>3 || !zoom() || zoom()>8
        || startHour()>=24 || (hourOnce() && startHour()<0)
        || info.liquid>6 || !isfinite(info.water) || !(info.width>0 && info.depth>0)
        || !(info.panX>=0 && info.panX<=1 && info.panY>=0 && info.panY<=1)
        || (info.atlas!=512 && info.atlas!=1024) || info.vertices>PageCount*PageSize
        || info.indices>1600000 || info.indices%3
        || (info.location==AreaHexRebuild ? (!info.vertices || !info.indices || info.platforms || info.walls) :
            (!info.vertices || (!info.walls && !info.indices) || !info.platforms))
        || !info.clips || ((info.location==Village || info.location==Elders) && info.clips<=Boot)
        || bool(info.batches)!=bool(info.indices) || !(info.height>0)
        || (standalone() ? info.portals!=0 : !info.portals ||
            !(info.doorLeft<info.doorRight) || !(info.doorBottom<info.doorTop))) return false;
    if (fread(views,sizeof(Projection),4,f)!=4 || !walls.read(f,info.walls)
        || !platforms.read(f,info.platforms) || !clips.read(f,info.clips)
        || !frames.read(f,info.frames) || !batches.read(f,info.batches)
        || !climbs.read(f,info.climbs) || !sprites.read(f,info.sprites)
        || !doors.read(f,info.portals) || !items.read(f,info.items)
        || !motions.read(f,info.motions) || !secrets.read(f,info.secrets)
        || !tunnels.read(f,info.tunnels)) return false;
    for (unsigned i=0;i<info.tunnels;++i) {
        const auto& t=tunnels[i];
        if (!(t.mask&15) || (t.pipe() && (t.destination()>=LocationCount || t.destination()==info.location))
            || !(t.low.x<t.high.x && t.low.y<t.high.y && t.low.z<t.high.z))
            return false;
    }
    if (!passages.read(f,info.location==AreaCrypt ? CryptCount : 0)) return false;
    if (passages.data) for (unsigned j=0;j<CryptCount;++j) {
        const auto& d=passages[j];
        if (d.id!=j+2 || d.side>=4 || !(d.left<d.right && d.bottom<d.top) ||
            !isfinite(d.left+d.right+d.bottom+d.top+d.depth)) return false;
    }
    if (hasFlyover() && (fread(&flyover,sizeof(flyover),1,f)!=1 ||
                        !(flyover.y>0) || !isfinite(flyover.x+flyover.y+flyover.z))) return false;
    if (hasGate() && (fread(&gateOrigin,sizeof(gateOrigin),1,f)!=1 ||
                      fread(&warpTarget,sizeof(warpTarget),1,f)!=1 || warpTarget>=LocationCount ||
                      !isfinite(gateOrigin.x+gateOrigin.y+gateOrigin.z))) return false;
    sky={};
    if (hasLayers() && (fread(&sky,sizeof(sky),1,f)!=1 || sky.flags>3 || !sky.count || sky.count>8 ||
        !isfinite(sky.baseX+sky.wind+sky.baseHeight+sky.stepY+sky.stepX+
                  sky.scrollX+sky.scrollY+sky.spacing+sky.windParallax+sky.windDistance))) return false;
    if (rainy() && (fread(&roofCount,4,1,f)!=1 || !roofCount || !roofs.read(f,roofCount)))
        return false;
    if (fread(&quadIndices,4,1,f)!=1 || quadIndices>info.indices || quadIndices%6 ||
        quadIndices/6*4>info.vertices || fread(&beamCount,4,1,f)!=1 || !beams.read(f,beamCount))
        return false;
    for (unsigned i=0;i<beamCount;++i) {
        const auto& b=beams[i];
        if (b.clip>=info.clips || !(b.width>0 && b.height>0) ||
            !isfinite(b.pos.x+b.pos.y+b.pos.z+b.width+b.height+
                      b.rotation[0]+b.rotation[1]+b.rotation[2]+b.rotation[3])) return false;
    }
    unsigned giant=0;
    if (fread(&planeCount,4,1,f)!=1 || fread(&giant,4,1,f)!=1 || planeCount>info.sprites ||
        !planes.read(f,planeCount) || !cascade.read(f,giant)) return false;
    for (unsigned i=0;i<planeCount;++i) {
        const auto& p=planes[i];
        if ((p.neon() && i>=128) || (p.actor()==79 && !giant) || !isfinite(p.rotation[0]+p.rotation[1]+p.rotation[2]+p.rotation[3]))
            return false;
    }
    if (!profiles.read(f,profileCount())) return false;
    for (unsigned i=0;i<profileCount();++i) {
        const auto& a=profiles[i];
        if (a.clip[0] || (!a.clip[NpcClips::Idle] && !a.clip[NpcClips::Walk]) ||
            bool(a.clip[NpcClips::Hide])!=bool(a.clip[NpcClips::ComeOut]) ||
            bool(a.clip[NpcClips::TakeOff])!=bool(a.clip[NpcClips::Fly]) ||
            !isfinite(a.dy) || a.soundAction>=13 || a.sound>=audio::Effects ||
            (a.soundAction && !a.clip[a.soundAction])) return false;
        for (auto k:a.clip) if (k>=info.clips) return false;
    }
    if (fread(&bodyCount,4,1,f)!=1 || fread(&shapeCount,4,1,f)!=1 ||
        fread(&actionCount,4,1,f)!=1 || !bodies.read(f,bodyCount) ||
        !shapes.read(f,shapeCount) || !actions.read(f,actionCount) || !regions.read(f,regionCount())) return false;
    for (unsigned i=0;i<regionCount();++i) {
        const auto& v=regions[i];
        if (!v.sides || v.sides>15 || !(v.low.x<v.high.x && v.low.y<v.high.y && v.low.z<v.high.z) ||
            !isfinite(v.low.x+v.low.y+v.low.z+v.high.x+v.high.y+v.high.z)) return false;
    }
    for (unsigned i=0;i<bodyCount;++i) {
        const auto& b=bodies[i];
        if (b.link>info.motions || !isfinite(b.pos.x+b.pos.y+b.pos.z+
            b.pivot.x+b.pivot.y+b.pivot.z+b.params[0]+b.params[1]+b.params[2]+b.params[3]) ||
            (b.actor==ClockHand && b.flags>3) ||
            (b.actor==Orrery && (info.location!=AreaOrrery || b.extra>i ||
             (b.extra && bodies[b.extra-1].actor!=Orrery)))) return false;
        if (b.actor==Crystal && (!cmy() || b.params[0]<=0 || b.params[0]>500 ||
            (b.extra&65535u)>audio::Effects || (b.extra>>16)>audio::Effects ||
            ((b.flags>>16)&~b.flags))) return false;
        if (b.actor==Rail) {
            if (!b.extra || b.extra>=bodyCount-i || b.params[0]<=0 || b.params[1]<=0 ||
                (b.flags&~0x1ffffu)) return false;
            Vec3 from=b.pos;
            for (unsigned j=1;j<=b.extra;++j) {
                const auto& edge=bodies[i+j];
                if (edge.actor!=RailEdge || edge.group!=b.group || edge.id!=j-1 ||
                    from.x!=edge.pos.x || from.y!=edge.pos.y || from.z!=edge.pos.z) return false;
                if (edge.flags==15 ? !(edge.params[0]>0) :
                    ((edge.flags!=5 && edge.flags!=10) || edge.params[0]!=0)) return false;
                from=edge.pivot;
            }
        }
    }
    for (unsigned i=0;i<shapeCount;++i) {
        const auto& s=shapes[i];
        if (s.body>=bodyCount || !(s.size.x>0 && s.size.y>0 && s.size.z>0) ||
            !isfinite(s.center.x+s.center.y+s.center.z+s.size.x+s.size.y+s.size.z)) return false;
        for (auto face:s.face) if (face>4) return false;
    }
    for (unsigned i=0;i<actionCount;++i) {
        const auto& a=actions[i];
        if (!a.trigger || a.trigger>ScriptAction::StartInside || !a.op || a.op>ScriptAction::SetWaterHeight || a.delay<0 ||
            !isfinite(a.delay+a.x+a.y+a.z)) return false;
    }
    meshOffset=ftell(f);
    if (meshOffset<0) return false;

    water=info.water;
    side=front();
    bool turns=rotatable();
    for (unsigned i=0;i<bodyCount && !turns;++i) {
        auto actor=bodies[i].actor;
        turns=actor==Valve || actor==Bolt || actor==Timeswitch || actor==Tombstone;
    }
    unsigned supportsRead=0, climbsRead=0;
    for (unsigned i=0; i<4; ++i) {
        const auto& v=views[i];
        bool needed=turns || i==side;
        for (unsigned j=0;j<info.portals;++j) needed|=doors[j].side==i;
        if (v.first!=supportsRead || v.count>info.platforms-supportsRead ||
            v.climb!=climbsRead || v.climbs>info.climbs-climbsRead ||
            (bool(v.count)!=(info.platforms && needed))) return false;
        supportsRead+=v.count;
        climbsRead+=v.climbs;
    }
    if (supportsRead!=info.platforms || climbsRead!=info.climbs) return false;
    for (unsigned i=0; i<info.frames; ++i) {
        const auto& a = frames[i];
        if (!a.w || !a.h || a.x+a.w>info.atlas || a.y+a.h>info.atlas ||
            !(a.seconds>0 && a.seconds<=10)) return false;
    }
    for (unsigned i=0; i<info.clips; ++i) {
        const auto& s = clips[i];
        if (!s.count || s.begin>=info.frames || s.count>info.frames-s.begin) return false;
        duration[i]=0;
        for (unsigned j=0; j<s.count; ++j) duration[i]+=frame(i, j).seconds;
    }
    if (info.location==Village || info.location==Elders) {
        const auto& boot=frame(Boot,0);
        if (boot.w!=512 || boot.h!=360) return false;
    }
    // v14 LIGHTHOUSE_HOUSE_A packed the 60 panel triangles at the end of
    // the room mesh. Split only that legacy layout, preserving the original
    // index and vertex offsets so existing SD packs need no re-import.
    if (info.location==AreaLighthouseHouseA && info.portals==2 && info.batches==3 &&
        doors[1].target==AreaLighthouseSpin && doors[1].side==2 && doors[1].hinged() &&
        batches[0].object==Static && batches[0].count==11496 && batches[1].object==Lid+1 &&
        batches[2].object==GoldMesh && !quadIndices) {
        Batch old[]={batches[0],batches[1],batches[2]};
        if (!batches.allocate(4)) return false;
        info.batches=4;
        batches[0]=old[0];
        batches[0].count-=180;
        batches[1]={{7,1,11.875f},{8,3,12},batches[0].count,180,old[0].page,old[0].mask,2};
        batches[2]=old[1];
        batches[3]=old[2];
    }
    unsigned first = 0;
    unsigned heartMask=0;
    for (unsigned i=0; i<info.batches; ++i) {
        const auto& b = batches[i];
        if (b.object>=HeartMesh && b.object<Dynamic) {
            if (info.location!=AreaTempleOfLove || b.object>=HeartMesh+8 ||
                b.mask || b.count!=36 || first<quadIndices) return false;
            unsigned bit=1u<<(b.object-HeartMesh);
            if (heartMask&bit) return false;
            heartMask|=bit;
        }
        if (b.start!=first || !b.count || b.count%3 || b.count>info.indices-first
            || b.page>=PageCount || b.page*PageSize>=info.vertices
            || (first<quadIndices && (first+b.count>quadIndices || b.count%6 ||
                first/(PageSize/4*6)!=b.page || (first+b.count-1)/(PageSize/4*6)!=b.page))
            || (b.object>=Dynamic && b.object-Dynamic>=bodyCount)
            || (b.object>=Recess && b.object<HeartMesh && b.object-Recess>=info.portals)
            || (b.object>=Lid && b.object<Recess &&
                (b.object-Lid>=info.items || items[b.object-Lid].kind!=Chest))
            || (b.object>0 && b.object<=16 && b.object>info.portals)
            || (b.object==LesserGate && !lesserGate())
            || (b.object>=Moving && b.object<GoldMesh && b.object-Moving>=info.motions)
            || (!b.mask && b.object!=Hexahedron && b.object<GoldMesh)
            || !(b.low.x<=b.high.x && b.low.y<=b.high.y && b.low.z<=b.high.z)) return false;
        first+=b.count;
    }
    if (first!=info.indices || (info.location==AreaTempleOfLove && heartMask!=255)) return false;
    interiorPixels=0;
    if (!outside() && info.portals) {
        // Preserve the village framing. Taller interiors need a smaller
        // integer scale to keep the roof and every threshold on the LCD.
        float half=0;
        for (unsigned j=0;j<info.batches;++j) {
            const auto& box=batches[j];
            if (box.object==Static)
                half=fmaxf(half,fmaxf(box.high.y-info.focus.y,info.focus.y-box.low.y));
        }
        for (unsigned j=0;j<info.portals;++j)
            half=fmaxf(half,fabsf(info.focus.y-doors[j].bottom));
        unsigned target=zoom()>=5 ? 32 : zoom()==4 ? 26 : 20;
        interiorPixels=unsigned(fminf(target,119/fmaxf(1,half)));
    }
    for (unsigned i=0;i<info.portals;++i) {
        const auto& d=doors[i];
        if (d.side>=4 || !views[d.side].count || d.target>=LocationCount ||
            (d.passage() && !d.motion()) || d.motion()>info.motions ||
            !(d.left<d.right && d.bottom<d.top) || entrance(d.id)!=int(i)) return false;
        if (d.motion() && !d.passage()) {
            const auto& m=motions[d.motion()-1];
            if (!m.triggered() || !m.persistent() || m.end!=2 || !m.count || m.count>3 ||
                fabsf(m.steps[m.count-1].lift)<2) return false;
        }
    }
    for (unsigned i=0;i<info.items;++i) {
        const auto& it=items[i];
        if (it.motion>info.motions || it.source()>FromRitual ||
            (it.looseGold() ? it.side>15 || !it.side : it.side>3) ||
            !isfinite(it.pos.x+it.pos.y+it.pos.z) ||
            (it.actor()==TreasureMap && it.variant>=9) ||
            (it.source()==FromClock && it.variant>=4)) return false;
        switch (it.actor()) {
            case GoldBit: case WholeCube: case SmallKey: case NumberCube: case LetterCube:
            case TriSkull: case Tome: case AntiCube: case TreasureMap: case HeartPiece: break;
            default: return false;
        }
    }
    for (unsigned i=0;i<info.motions;++i) {
        const auto& m=motions[i];
        if (!m.count || m.count>3 || m.end>2 || m.flags>15 || !isfinite(m.offset)) return false;
        for (unsigned j=0;j<m.count;++j) {
            const auto& s=m.steps[j];
            if (!(s.seconds>0 && s.before>=0 && s.after>=0 && s.acceleration>=0 &&
                  s.acceleration<=1 && s.deceleration>=0 && s.deceleration<=1 && s.jitter>=0) ||
                !isfinite(s.lift+s.duration()+s.jitter)) return false;
        }
        started[i]=-1;
        seek[i]=returnLift[i]=0;
    }
    for (unsigned i=0;i<info.secrets;++i)
        if ((secrets[i].item>=info.items && secrets[i].item!=16+i) ||
            !secrets[i].length || secrets[i].length>16 || secrets[i].sides>15) return false;
    unsigned clouds=0,firstCloud=0,layers=0,gateSprites=0,opticCount=0,displays=0,patrolCount=0;
    for (unsigned i=0; i<info.sprites; ++i) {
        const auto& s = sprites[i];
        if (s.type>EffectSprite || s.idle>=info.clips || s.walk>=info.clips || s.talk>=info.clips) return false;
        if (s.type==Npc && (s.voice()>12 || (!s.patrol())!=s.owl() ||
            (s.actor() && !s.owl() && !s.ghost()) || (s.actor() && s.voice()) ||
            (s.owl() && info.location==AreaOwl && s.npc()>=4))) return false;
        if (unsigned n=s.patrol()) {
            if (n!=++patrolCount || n>profileCount() ||
                !(s.speed>0 && s.speed<10) || !isfinite(s.dx+s.dz+s.pos.x+s.pos.y+s.pos.z)) return false;
            const auto& k=profiles[n-1];
            unsigned idle=k.clip[NpcClips::Idle],walk=k.clip[NpcClips::Walk];
            if (s.idle!=(idle ? idle : walk) || s.walk!=(walk ? walk : idle)) return false;
            if (s.animal() ? (!idle || !walk) :
                (!k.clip[NpcClips::Talk] || s.talk!=k.clip[NpcClips::Talk] || k.soundAction)) return false;
        }
        if (s.type==Decoration && (((s.id>>16)&255)>info.motions || (s.id>>24)>=planeCount ||
            !(s.dx>0 && s.dz>0 && s.speed>0) || !isfinite(s.dx+s.dz+s.speed) ||
            s.dz>128*s.speed)) return false;
        if (s.type==EffectSprite && s.id>=12 && s.id<=14) gateSprites|=1u<<(s.id-12);
        if (s.type==EffectSprite && s.id==24) {
            if (info.location!=AreaCodeMachine || !isfinite(s.pos.x+s.pos.y+s.pos.z+s.dx+s.dz+s.speed) ||
                !(s.dx>0 && s.dz>0 && s.speed>0) || ++displays>1) return false;
            display=i;
        }
        if (s.type==EffectSprite && s.id>=21 && s.id<=23) {
            if (info.location!=AreaTelescope || s.id!=21+opticCount) return false;
            if (s.id==21) {
                if (!isfinite(s.pos.x+s.pos.y+s.pos.z) || !(s.dx>=0 && s.dx<bodyCount) ||
                    unsigned(s.dx)!=s.dx || bodies[unsigned(s.dx)].actor!=Pivot) return false;
                eyepiece=i;
            }
            if (i!=eyepiece+opticCount++) return false;
            auto valid=[&](unsigned clip) {
                const auto& f=frame(clip,0);
                unsigned size=s.id==23 ? 256 : 160;
                return f.w==size && f.h==size;
            };
            if (!valid(s.idle) || !valid(s.walk) || !valid(s.talk)) return false;
        }
        if (s.type==Cloud) {
            if (!clouds) firstCloud=i;
            if (i!=firstCloud+clouds || s.id!=clouds || ++clouds>CloudField::MaxMasks ||
                (s.dx!=0 && s.dx!=1) || !(s.dz>=0 && s.dz<=1) ||
                !(s.speed>=0 && s.speed<=1)) return false;
        }
        if (s.type==SkyLayer && (s.id!=layers++ || !(s.pos.x>=1 && s.pos.x<=64 &&
            s.pos.y>=1 && s.pos.y<=64 && s.dx>=0 && s.dx<=1 && s.dz>=0 && s.dz<=1))) return false;
    }
    if (info.location==AreaCodeMachine && displays!=1) return false;
    if (info.location==AreaTelescope && opticCount!=3) return false;
    if (layers!=sky.count || patrolCount!=profileCount() || (lesserGate() && gateSprites!=7)) return false;
    unsigned effects=info.location==Elders ? 14 : info.location==Village ? 2 : 0;
    if (info.sprites<effects) return false;
    for (unsigned i=0;i<effects;++i)
        if (sprites[i].type!=EffectSprite || sprites[i].id!=i) return false;
    minimumY=info.height;
    maxWidth=0;
    for (unsigned i=0; i<info.platforms; ++i) {
        const auto& p = platforms[i];
        if (!(p.lo<p.hi && isfinite(p.y+p.depth+p.lo+p.hi)) || !p.height || !p.thickness ||
            (p.flags&32768) || p.shape()>shapeCount || (p.maskOnly() && p.kind!=2) ||
            p.motion>info.motions || (p.kind>4 || (p.kind==3 && !p.shape()))) return false;
        if (p.solid()) minimumY=fminf(minimumY,p.y);
        maxWidth=fmaxf(maxWidth,p.hi-p.lo);
    }
    // Most columns are solid scenery. The active table is usually a few
    // dozen indices, even in towers with thousands of collision entries.
    movingRange[0]=0;
    for (unsigned view=0;view<4;++view) {
        const auto& v=views[view];
        unsigned count=movingRange[view];
        for (unsigned j=v.first;j<v.first+v.count;++j)
            count+=platforms[j].motion || platforms[j].shape();
        movingRange[view+1]=count;
    }
    if (!movable.allocate(movingRange[4])) return false;
    for (unsigned i=0;i<4;++i) indexMovable(i);
    for (const auto& view:views)
        for (unsigned i=view.first+1;i<view.first+view.count;++i)
            if (platforms[i-1].lo>platforms[i].lo) return false;
    // Facades are built from stacked top-only triles. Shared
    // horizontal faces inside a column occlude, but cannot support feet.
    // Never bake in a destructible neighbour: its top can be revealed.
    const bool mine=info.location==AreaMineA || info.location==AreaMineWrap ||
                    info.location==AreaMineBombPillar;
    {
        for (unsigned side=0;side<4;++side) {
            const auto& view=views[side];
            unsigned end=view.first+view.count;
            for (unsigned first=view.first,last;first<end;first=last) {
                last=first+1;
                while (last<end && platforms[last].lo==platforms[first].lo) ++last;
                for (unsigned i=first;i<last;++i) {
                    auto& p=platforms[i];
                    if (p.kind!=1 || p.motion || p.shape() || p.thin() || p.harmful()) continue;
                    if (!mine) {
                        if (p.height==16 && p.thickness==32 && p.hi-p.lo==1 &&
                            wallInterior(supports(side),p,info.liquid==Sewer,info.location)) p.kind=3;
                        continue;
                    }
                    for (unsigned j=first;j<last;++j) {
                        const auto& above=platforms[j];
                        if (above.bottom()!=p.y || above.depth!=p.depth || above.hi!=p.hi ||
                            above.thickness!=p.thickness || above.motion || above.shape() ||
                            above.thin()) continue;
                        if (above.kind==2 && info.location==AreaMineWrap) {
                            // A decorative inset can interrupt a continuous column.
                            // Require matching masonry immediately above the inset.
                            bool capped=false;
                            for (unsigned k=first;k<last;++k) {
                                const auto& cap=platforms[k];
                                if (!cap.motion && !cap.shape() && !cap.thin() &&
                                    (cap.kind==1 || cap.kind==3) && cap.surface==p.surface &&
                                    cap.bottom()==above.y && cap.depth==p.depth &&
                                    cap.hi==p.hi && cap.thickness==p.thickness) {
                                    capped=true;
                                    break;
                                }
                            }
                            if (!capped) continue;
                        } else if ((above.kind!=1 && above.kind!=3) || above.surface!=p.surface) continue;
                        p.kind=3; // pending conversion, still a facade for the next row
                        break;
                    }
                }
            }
            for (unsigned i=view.first;i<end;++i)
                if (!platforms[i].shape() && platforms[i].kind==3) platforms[i].kind=2;
        }
    }
    // A flush None face still covers the row below. F3DD can omit it
    // when a nearer occluder wins the same ray. Resolve the original
    // exterior joints once, leaving the rear layers and moving props alone.
    for (unsigned i=firstJoint[info.location];i<firstJoint[info.location+1];++i) {
        const auto& joint=wallJoints[i];
        Vec3 at={joint.x+.5f,float(joint.y),joint.z+.5f};
        for (unsigned view=0;view<4;++view) {
            if (!(joint.views&(1u<<view))) continue;
            float x=across(view,at),d=depth(view,at);
            for (const auto& p:supports(view).contacts(x,x)) {
                if (p.kind!=1 || p.motion || p.shape() || p.thin() || p.harmful() ||
                    p.height!=16 || p.thickness!=32 || p.y!=at.y || p.depth!=d ||
                    p.lo!=x-.5f || p.hi!=x+.5f) continue;
                platforms[&p-platforms.data].kind=2;
            }
        }
    }
    bool mobile=false;
    for (unsigned view=0;view<4;++view) {
        const auto& v=views[view];
        for (unsigned i=v.climb;i<v.climb+v.climbs;++i) {
            auto& c=climbs[i];
            if (!(c.lo<c.hi && c.bottom<c.top && isfinite(c.depth)) ||
                ((c.actor&255)!=1 && !c.vine())) return false;
            if (c.side() || c.body()>=int(bodyCount) || c.motion()>info.motions ||
                (c.motion() && c.body()>=0)) return false;
            c.orient(view);
            mobile|=c.body()>=0 || c.motion();
        }
    }
    if (!initialClimbs.allocate(mobile ? info.climbs : 0)) return false;
    if (mobile)
        for (unsigned i=0;i<info.climbs;++i) initialClimbs[i]=climbs[i];
    return true;
}

const Frame& Room::frame(unsigned clip, unsigned number) const {
    return frames[clips[clip].begin + number % clips[clip].count];
}

unsigned Room::atTime(unsigned clip, float seconds) const {
    float t=fmodf(seconds, duration[clip]);
    unsigned i=0;
    while (i+1<clips[clip].count && t>=frame(clip,i).seconds) {
        t-=frame(clip,i).seconds;
        ++i;
    }
    return i;
}

int Room::entrance(unsigned volume) const {
    for (unsigned i=0;i<info.portals;++i)
        if (doors[i].id==volume) return int(i);
    return -1;
}

// The export sorts each camera projection by left edge. Keep movement
// queries proportional to the few columns swept by the feet, including
// the moving triles, instead of testing every tile in the level.
void ContactBands::select(const Platform* platforms,unsigned size) {
    if (platforms==base && size==count) return;
    if (size<384 || size>Limit) { base=nullptr;count=0;return; }
    base=platforms;
    count=size;
    for (unsigned i=0;i<count;++i) {
        if (!(i%Stride)) extents[i/Stride]={INFINITY,-INFINITY};
        expand(i,base[i]);
    }
}

ContactBands::Range Supports::window(float lo,float hi,float low,float high) const {
    auto range=contacts(lo,hi);
    if (!bands || data!=bands->base || size!=bands->count || range.size<ContactBands::Stride)
        return {range.begin(),range.end(),nullptr,0,low,high};
    unsigned i=unsigned(range.data-data);
    constexpr unsigned n=ContactBands::Stride;
    return {range.begin(),range.end(),bands->extents+i/n,n-i%n,low,high};
}

Supports Supports::contacts(float lo,float hi) const {
    if (!size) return *this;
    auto range=*this;
    unsigned begin=0,end=range.size;
    float first=lo-maxWidth;
    while (begin<end) {
        unsigned i=(begin+end)/2;
        if (range.data[i].lo<first) begin=i+1;
        else end=i;
    }
    unsigned upper=range.size;
    while (end<upper) {
        unsigned i=(end+upper)/2;
        if (range.data[i].lo<=hi) end=i+1;
        else upper=i;
    }
    return {range.data+begin,end-begin,maxWidth,rear};
}

const Platform* Supports::rider(unsigned motion,float x,float y,float depth) const {
    // A moving group is a real 3D attachment. A nearer face crossing
    // the same screen-space ray must not exchange it for another floor.
    if (!motion) return nullptr;
    for (const auto& p:window(x,x,y-.002f,y+.002f))
        if (p.motion==motion && x<p.hi && p.solid() && fabsf(p.y-y)<.001f &&
            fabsf(depth-p.depth)<=p.halfDepth()+.0001f) return &p;
    return nullptr;
}

const Platform* Supports::nearest(float x,float y) const {
    const Platform *deep=nullptr,*surface=nullptr;
    for (const auto& p:window(x,x,y,y)) {
        if (!p.active() || x>=p.hi || y>=p.y || y<p.bottom()) continue;
        auto& best=p.thin() ? surface : deep;
        if (!best || p.front()>best->front()) best=&p;
    }
    return deep ? deep : surface;
}

const Platform* Supports::floorAt(float x,float y,float depth,float previousY,
                                  const float* previousOffsets) const {
    // CollisionManager.CollidePoint tests ActualInstanceAt first for a
    // background entity. Only a missed landing uses the opposite ray.
    // In particular a non-solid face behind a roof cannot hide that roof
    // from a player whose feet are physically on it.
    if (rear) {
        for (const auto& p:window(x,x,y,y)) {
            if (x>=p.hi || !p.solid() || fabsf(p.depth-depth)>p.halfDepth() ||
                y<p.bottom() || y>=p.y || p.previousTop(previousOffsets)>previousY+.00001f) continue;
            return &p;
        }
    }
    const auto* face=nearest(x,y);
    if (!face || !face->solid()) return nullptr;
    // Keep an actual floor under the same foot if the visible top
    // continues. If that layer ends, clamp to the nearest visible block.
    // Never choose a different, hidden shelf just because its Z is close.
    if (fabsf(face->depth-depth)<=face->halfDepth()) return face;
    for (const auto& p:window(x,x,face->y-.001f,face->y+.001f)) {
        if (x>=p.hi || !p.solid() || fabsf(p.depth-depth)>p.halfDepth() ||
            fabsf(p.y-face->y)>.0001f || p.motion!=face->motion) continue;
        return &p;
    }
    return face;
}

bool Supports::exposed(const Platform& tile,float x) const {
    x=fminf(tile.hi-.001f,fmaxf(tile.lo+.001f,x));
    auto* p=nearest(x,tile.y-.001f);
    return p && p->solid() && fabsf(p->y-tile.y)<.0001f && p->motion==tile.motion;
}

bool Supports::supportsFeet(const Platform& tile,float x,float depth) const {
    return tile.active() && ((rear && fabsf(tile.depth-depth)<=tile.halfDepth()) || exposed(tile,x));
}

// A destructible face can be non-solid yet mask contacts until syncBodies.
bool Room::sealed(unsigned view,float x,float y,float depth) const {
    if (!bodyCount) return false;
    for (const auto& p:supports(view).window(x,x,y,y)) {
        if (!p.shape() || (p.flags&32768) || x<p.lo || x>=p.hi ||
            y<p.bottom() || y>=p.y || p.front()<=depth+.001f) continue;
        auto actor=bodies[shapes[p.shape()-1].body].actor;
        if (actor==Breakable || actor==PermanentWall || actor==TntWall) return true;
    }
    return false;
}

float Room::frontAt(float x,float y) const {
    float depth=-1000;
    for (const auto& p:supports().window(x,x,y,y)) {
        if (!p.active() || p.maskOnly() || (p.thin() && !(p.flags&2)) || x>=p.hi || y>=p.y || y<p.bottom()) continue;
        depth=fmaxf(depth,p.front());
    }
    return depth;
}

// PhysicsManager.HugWalls probes the four corners, ignoring immaterial
// objects, ordinary thin decorations and the fully solid side blockers.
// In a cardinal view the player's size along the depth axis is one trile.
Supports::WallHit Supports::walls(float x,float feet,float depth) const {
    WallHit result{depth,false,false};
    constexpr float half=Player::Radius-.001f;
    float samples[]={x-half,x+half};
    for (float u:samples) {
        const Platform* low=nullptr;
        const Platform* high=nullptr;
        for (const auto& p:window(u,u,feet,feet+Player::Height)) {
            if (!p.active() || u>=p.hi || (p.thin() && !(p.flags&2))) continue;
            auto check=[&](const Platform*& nearest,float y) {
                if (y>=p.bottom() && y<p.y && (!nearest || p.front()>nearest->front())) nearest=&p;
            };
            check(low,feet+.001f);
            check(high,feet+Player::Height-.001f);
        }
        const Platform* hits[]={low,high};
        for (auto hit:hits) {
            // An empty model can still be the collision volume for a
            // solid art object. It cannot be stood on, but its front
            // plane separates Gomez from the furniture behind him.
            if (!hit || (hit->kind!=1 && hit->kind!=2)) continue;
            result.any=true;
            float contact=hit->front()+.502f;
            // A penetration larger than the combined half sizes is on
            // the other side. The separation margin is two thousandths.
            if (contact-depth>hit->halfDepth()+.5f) result.behind=true;
            result.depth=fmaxf(result.depth,contact);
        }
    }
    return result;
}

void Player::determineBackground(const Room& r) {
    background=r.rotatable() && r.supports().walls(r.across(pos),pos.y,r.depth(pos)).behind;
}

void Player::hugWalls(const Room& r,const Vec3* previous) {
    const float sign=background ? -1.f : 1.f;
    float x=sign*r.across(pos),depth=sign*r.depth(pos);
    auto plane=r.collision(background);
    if (grounded && motion && plane.rider(motion,x,pos.y,depth)) {
        determineBackground(r);
        return;
    }
    // Interior art has collision volumes separate from the visible
    // mesh. Walk into them using the previous frame's corner probes,
    // centred two trixels ahead of the sprite. Keep rear contacts on
    // their own support and resolve landings at the current height.
    float center=x,feet=pos.y;
    // At rest that offset can probe a different piece of furniture.
    if (!r.outside() && grounded && !background && previous && r.across(*previous)!=x) {
        center=r.across(*previous)+(left ? -.125f : .125f);
        feet=previous->y;
    }
    auto hit=plane.walls(center,feet,depth);
    // DetermineInBackground is run in full on a turn. In motion we
    // only leave the back when all four corners have cleared the wall.
    // Grounded rear contacts never push Gomez through his own support.
    if (background) {
        if (!hit.any) {
            // A jump can cross a seam where only the front face blocks
            // the four corners. Re-test from the camera before releasing
            // the rear plane, or the next tick pulls us through the wall.
            determineBackground(r);
            return;
        }
        if (grounded) return;
    }
    float near=hit.depth;
    if (near<=depth) return;
    // A rear jump over its launch tile must not snap across the shaft
    // to the opposite wall while its feet are off the ground.
    if (r.info.location==AreaMineWrap && background && !grounded && pos.y>=departure && near-depth>1.f) {
        auto floor=plane.floorAt(x,departure-.001f,depth,departure);
        if (floor && fabsf(floor->y-departure)<.001f &&
            fabsf(floor->depth-depth)<=floor->halfDepth()) return;
    }
    // At a shared top choose a real supporting tile on this side of the
    // wall. Snapping back to the old support here would undo the push.
    if (grounded) {
        auto support=plane.floorAt(x,pos.y-.001f,near,pos.y);
        if (support && fabsf(support->y-pos.y)<.001f && support->depth>near &&
            support->depth-near>support->halfDepth()) near=support->depth;
    }
    pos=r.point(sign*x,pos.y,sign*near);
}

Vec3 Room::doorway(const Door& d) const {
    float center=d.center(), depth=d.depth;
    float nearest=1000;
    for (const auto& p:supports(d.side)) {
        if (!p.solid() || center<p.lo || center>=p.hi || p.y!=d.bottom) continue;
        // The volume straddles the wall. Its nearest support may be on
        // the hidden side of a sliding panel, behind the actual exit.
        if (d.passage() && (p.depth<d.gateDepth() || p.motion==d.motion())) continue;
        float diff=fabsf(d.depth-p.depth);
        if (diff<nearest) { depth=p.depth; nearest=diff; }
    }
    return unproject(d.side,center,d.bottom,depth);
}

Vec3 Room::itemPos(unsigned i) const {
    auto p=items[i].pos;
    p.y+=offsets[items[i].motion];
    return p;
}

float Motion::duration() const {
    float span=0;
    for (unsigned j=0;j<count;++j) span+=steps[j].duration();
    return end==0 ? 2*span : span;
}

float Motion::sample(float elapsed, unsigned seed, bool* sticky) const {
    if (sticky) *sticky=false;
    float t=elapsed-offset;
    if (t<=0) return 0;
    float span=duration();
    if (end==2 && t>=span) return steps[count-1].lift;
    t=fmodf(t,span);
    // Bounce retraces the complete path, reversing waits and easing too.
    if (!end && t>span*.5f) t=span-t;
    float start=0;
    for (unsigned j=0;j<count;++j) {
        const auto& s=steps[j];
        if (t<s.duration()) {
            float u=bounded((t-s.before)/s.seconds);
            // The desktop treats the ends of a shaking path as sticky:
            // jitter there does not count as a vertical sweep.
            if (sticky) *sticky=s.jitter && (u<.1f || u>.9f);
            if (s.acceleration && s.deceleration)
                u+=(sineEase(u)-u)*(u<.5f ? s.acceleration : s.deceleration);
            else u+=u*(1-u)*(s.deceleration-s.acceleration);
            float lift=start+(s.lift-start)*u;
            if (s.jitter && u>0 && u<1) {
                unsigned n=seed+group*0x85ebca6bu;
                n^=n<<13; n^=n>>17; n^=n<<5;
                lift+=s.jitter*((n&65535)/32767.5f-1);
            }
            return lift;
        }
        start=s.lift;
        t-=s.duration();
    }
    return start;
}

void Room::indexMovable(unsigned view) {
    unsigned i=movingRange[view];
    unsigned end=movingRange[view+1];
    const auto& v=views[view];
    for (unsigned j=v.first;i<end && j<v.first+v.count;++j) {
        const auto& p=platforms[j];
        // VISITOR has thousands of drum contacts and just two watchers.
        // Keep scripted lifts (including mixed shapes) in projection order.
        if (p.motion) movable[i++]=j;
        else if (p.shape()) {
            if (bodies[shapes[p.shape()-1].body].actor==RotatingGroup) movable[--end]=j;
            else movable[i++]=j;
        }
    }
    rotatingStart[view]=end;
}

void Room::movePlatforms(float elapsed,bool advance) {
    if (!info.motions) return;
    for (unsigned i=0;i<info.motions;++i) {
        const auto& m=motions[i];
        float t=m.triggered() ? (started[i]==-2 ? m.duration()+m.offset :
                                 started[i]<0 ? 0 : elapsed-started[i]+seek[i]) : elapsed;
        if (reversing[i]) t=fmaxf(0,m.duration()+2*m.offset-t);
        bool sticky;
        float offset=m.sample(t,unsigned(elapsed/Tick),&sticky)+returnLift[i];
        // Loading or seeking a room is not a physics step.
        previousOffsets[i+1]=advance && !sticky ? offsets[i+1] : offset;
        offsets[i+1]=offset;
    }
    if (initialClimbs.data) {
        for (unsigned i=0;i<info.climbs;++i) {
            auto& c=climbs[i];
            if (!c.motion()) continue;
            c.bottom=initialClimbs[i].bottom+offsets[c.motion()];
            c.top=initialClimbs[i].top+offsets[c.motion()];
        }
    }
    for (unsigned view=0;view<4;++view)
        for (unsigned i=movingRange[view];i<rotatingStart[view];++i) {
            auto& p=platforms[movable[i]];
            if (p.motion) p.y=p.base+offsets[p.motion];
        }
}

void Player::reset(const Room& room) {
    *this = Player{};
    idleRandom^=room.info.location*0x85ebca6bu;
    bool house=room.info.location==House || room.info.location==House3D ||
               room.info.location==AreaGomezHouseEnd32 || room.info.location==AreaGomezHouseEnd64;
    pos = house || !room.info.portals ? room.info.spawn : room.doorway();
    if (!house) clip=Idle;
}

void Player::pose(Clip next) {
    if (clip==next) return;
    climbIntro=Idle;
    clip=next;
    frameIndex=0;
    timer=0;
    if (clip!=Idle) idleTime=0;
    if (clip!=Jump) descending=landing=false;
}

bool Room::pivotObstructs(const Door& d) const {
    // Test the ray to the volume against the actual pivoted triles. The
    // globe and the bookcase have invisible collision-only shells. Their
    // faces block a doorway even when they are not walkable surfaces.
    float x=d.center(),y=d.bottom+.5f;
    if (!shapeCount) return false;
    for (const auto& p:supports(d.side).contacts(x,x)) {
        if (!p.active() || !p.shape() || x>=p.hi || y<p.bottom() || y>=p.y ||
            p.front()+.25f<d.depth) continue;
        unsigned actor=bodies[shapes[p.shape()-1].body].actor;
        if (actor==Pivot || actor==Bookcase) return true;
    }
    return false;
}

int Player::door(const Room& room) const {
    if (!grounded || windup) return -1;
    float x=room.across(pos);
    for (unsigned i=0;i<room.info.portals;++i) {
        const auto& d=room.doors[i];
        if (room.side==d.side && x>=d.left && x<d.right && pos.y>=d.bottom && pos.y<d.top &&
            (!background || fabsf(room.depth(pos)-d.depth)<1.f))
            return int(i);
    }
    return -1;
}

int Player::cryptDoor(const Room& room) const {
    if (!room.passages.data || !grounded || windup) return -1;
    float x=room.across(pos);
    for (unsigned j=0;j<Room::CryptCount;++j) {
        const auto& d=room.passages[j];
        if (room.side==d.side && x>=d.left && x<d.right && pos.y>=d.bottom && pos.y<d.top &&
            (!background || fabsf(room.depth(pos)-d.depth)<1.f)) return int(j);
    }
    return -1;
}

bool Player::atDoor(const Room& room) const {
    return door(room)>=0 || cryptDoor(room)>=0;
}

static float approach(float x, float target, float change) {
    return x < target ? fminf(x+change, target) : fmaxf(x-change, target);
}


static bool movingIntoLadder(unsigned view,float move) {
    return (view==1 && move>.5f) || (view==3 && move<-.5f);
}

int Player::nearbyClimb(const Room& room, float direction, float move) const {
    // The ladder inside the globe uses the same climb data as outdoor walls.
    if (!room.info.climbs) return -1;
    int index=-1;
    float best=1;
    for (unsigned i=0;direction && i<room.info.climbs;++i) {
        const auto& c=room.climbs[i];
        if (c.side()!=room.side) continue;
        float offset=fabsf((c.lo+c.hi)*.5f-room.across(pos));
        if (offset>.7f || offset>best || pos.y<c.bottom-.35f || pos.y>c.top+.12f) continue;
        float sample=fmaxf(c.bottom+.01f,fminf(c.top-.01f,pos.y+Height*.5f));
        if (background ? fabsf(room.depth(pos)-c.depth)>1.f :
            room.frontAt((c.lo+c.hi)*.5f,sample)>c.depth+.501f) continue;
        if (offset==best && index>=0 && room.climbs[index].depth>c.depth) continue;
        if (direction>0 && pos.y>=c.limit()-.01f) continue;
        if (direction<0 && pos.y<=c.bottom+.01f) continue;
        index=int(i);
        best=offset;
    }
    if (index>=0 || direction<0) return index;
    // Side approaches use the projected ladder centre. Only an airborne
    // player can grab by moving into its face without pressing Up.
    float closest=-1e6f;
    for (unsigned i=0;i<room.info.climbs;++i) {
        const auto& c=room.climbs[i];
        if (c.side()==room.side || pos.y<c.bottom-.35f || pos.y>=c.limit()-.01f) continue;
        unsigned view=(room.side+4-c.side())&3;
        if (c.vine()) {
            if (!direction) continue;
        } else {
            if (!(view&1)) continue;
            if (!direction && (grounded || !movingIntoLadder(view,move))) continue;
        }
        Vec3 at=Room::unproject(c.side(),(c.lo+c.hi)*.5f,pos.y,c.depth);
        float x=room.across(at),z=room.depth(at);
        if (fabsf(room.across(pos)-x)>.5f) continue;
        float sample=fmaxf(c.bottom+.01f,pos.y+Height*.5f);
        if (background ? fabsf(room.depth(pos)-z)>.51f : room.frontAt(x,sample)>z+.501f) continue;
        if (z>closest) {
            closest=z;
            index=int(i);
        }
    }
    return index;
}

bool Player::turnAllowed() const {
    // Match the action locks of the camera controller. Grabbing a corner,
    // a ladder or a vine is stable. Moving hand over hand on a ledge is not.
    return !freeFall && !sinking && !windup && !pulling() && !changingGrip() &&
           clip!=ShimmyBack && clip!=ShimmyFront &&
           clip!=EnterDoor && clip!=ExitDoor && clip!=Wakeup && clip!=UnlockDoor &&
           clip!=OpenChest && clip!=Victory;
}

static bool verticalClimb(Clip clip) {
    return clip==Climb || clip==ClimbSide || clip==ClimbFront;
}

void Player::rotateGrip(const Room& room) {
    Clip previous=clip;
    float phase=timer;
    unsigned view=(room.side+4-gripSide)&3;
    if (climbing>=0) {
        if (view&1) left=view==3;
        pose((view&1) ? ClimbSide : view==2 ? ClimbFront : Climb);
        // All vertical views share the same normalized hand/foot cycle.
        if (clip!=previous && verticalClimb(previous)) {
            timer=phase;
            frameIndex=unsigned(timer*room.count(clip));
        }
    } else if (hanging>=0) {
        view=(room.side+4-ledgeFace())&3;
        if (view&1) {
            // A straight grip turns onto the exposed side. An original
            // corner catch may itself have started behind an obstruction.
            if (previous==HangBack || previous==HangFront ||
                previous==ShimmyFront || previous==ShimmyBack) background=false;
            left=view==3;
            // Distance along the facing direction from the collision anchor
            // to the lip. Keep it through the pull after releasing hanging.
            lipReach=corner ? CornerClearance : -room.platforms[hanging].halfDepth();
            pose(Corner);
        } else {
            background=view==2;
            pose(background ? HangFront : HangBack);
        }
        // Turning changes the view of a single grab. Preserve its progress
        // and never lock lateral movement again for an already settled grip.
        if (clip!=previous && (previous==HangBack || previous==HangFront ||
                              previous==Corner || previous==ShimmyFront || previous==ShimmyBack)) {
            float end=room.length(clip)-.0001f;
            float oldEnd=room.length(previous)-.0001f;
            timer=(previous==ShimmyFront || previous==ShimmyBack || phase>=oldEnd)
                ? end : phase/oldEnd*end;
            frameIndex=room.atTime(clip,timer);
        }
    }
}

void Player::launch(float factor) {
    takeoffView=-1;
    descending=landing=false;
    vertical=JumpImpulse*factor*((1.325f+.675f*gravity)*.5f);
    grounded=false;
    grace=jumpQueue=windup=sinceJump=0;
    motion=0;
    // Carry owns the takeoff frame and its clock through the impulse.
    if (!carrying) {
        pose(Jump);
        timer=.06f;
    }
}

void Player::moveHorizontal(float move,float dt) {
    // MovementHelper scales ground thrust more strongly than friction.
    // Fall retains ordinary air steering but scales the minimum speed cap.
    const float traction=.25f+.75f*gravity;
    const float damping=.6f+.4f*gravity;
    if (grounded) {
        runTime=fabsf(move)>.5f ? runTime+dt : 0;
        float thrust=carrying==2 ? 2.35f : carrying ? 4.0869565f : runTime>.2f ? 5.875f : 4.7f;
        speed=(speed+.15f*thrust*move*dt/Tick*traction)*(1.f-.15f*damping);
        if (fabsf(speed)<.01f) speed=0;
        float limit=5.093625f*(carrying==2 ? .7f : 1.f);
        airLimit=fminf(limit,fmaxf(limit/1.5f*traction,fabsf(speed)));
    } else {
        speed+=.15f*4.7f*.15f*move*dt/Tick;
        speed=(1.f-.0025f*damping)*fminf(airLimit,fmaxf(-airLimit,speed));
    }
}

float Player::sweep(const Supports& plane,float along,float next) {
    float radius=collisionRadius(),height=collisionHeight();
    for (const auto& p:plane.window(next-radius,next+radius,pos.y,pos.y+height)) {
        if (!p.active() || p.kind || p.y<=pos.y || p.bottom()>=pos.y+height || !plane.exposed(p,next)) continue;
        if (along<=p.lo-radius && next>p.lo-radius) { next=p.lo-radius; speed=0; }
        if (along>=p.hi+radius && next<p.hi+radius) { next=p.hi+radius; speed=0; }
    }
    return next;
}

void Player::detach(Input input,bool jump) {
    climbing=hanging=-1;
    corner=0;
    regrab=.28f;
    grace=jumpQueue=0;
    departure=pos.y;
    if (jump) launch(.775f);
    else { sinceJump=1; vertical=-.25f; }
    speed=input.move*3.2f;
    motion=0;
    grounded=false;
    pose(Jump);
}

// A vine trile occupies the cell immediately outside the wall. Two
// perpendicular strips belong to the same corner when their *inner*
// edges meet in 3D. A screen-space match can pick a different facade.
static int adjoiningVine(const Room& room,const Climbable& from,int direction,float y) {
    unsigned side=(from.side()+4+direction)&3;
    float edge=direction>0 ? from.hi : from.lo;
    Vec3 a=Room::unproject(from.side(),edge,0,from.depth-.5f);
    for (unsigned i=0;i<room.info.climbs;++i) {
        const auto& to=room.climbs[i];
        if (!to.vine() || to.side()!=side || y<to.bottom-.12f || y>to.limit()+.12f) continue;
        Vec3 b=Room::unproject(side,direction>0 ? to.lo : to.hi,0,to.depth-.5f);
        if (fabsf(a.x-b.x)<.02f && fabsf(a.z-b.z)<.02f) return int(i);
    }
    return -1;
}

static float traverseVine(Player& p,const Room& room,Input input,float dt,float& x) {
    unsigned view=(room.side+4-p.gripSide)&3;
    float move=input.move;
    const auto& initial=room.climbs[p.climbing];
    if (view&1) {
        // Edge-on: only the input pointing back at the wall can bring
        // Gomez onto its next face. Holding the outward direction leaves
        // him hanging in profile. Try the face in front of this view first.
        if (fabsf(move)<=.5f || (view==1)!=(move>0)) return 0;
        int direction=view==1 ? 1 : -1;
        for (int attempt=0;attempt<2;++attempt,direction=-direction) {
            float edge=direction>0 ? initial.hi : initial.lo;
            if (fabsf(x-edge)>.51f) continue;
            int adjacent=adjoiningVine(room,initial,direction,p.pos.y);
            if (adjacent<0) continue;
            p.climbing=adjacent;
            p.gripSide=room.climbs[adjacent].side();
            view=(room.side+4-p.gripSide)&3;
            x=Room::across(p.gripSide,p.pos)+(move>0 ? .1f : -.1f)*(view==2 ? -1 : 1);
            break;
        }
        if (view&1) return 0;
    }
    const auto& strip=room.climbs[p.climbing];
    p.left=move<0;
    const bool horizontal=fabsf(input.climb)<=.25f;
    p.pose(horizontal ? (view==2 ? AcrossFront : AcrossBack) : (view==2 ? ClimbFront : Climb));
    // The sideways stroke accelerates within the current animation cycle.
    float cycle=p.timer;
    float phase=fmodf(cycle+.3f,1.f);
    float step=move*dt*(4.7f*.475f*.75f*.9975f)*(phase+.2f)*(view==2 ? -1.f : 1.f);
    int direction=step>0 ? 1 : -1;
    float edge=direction>0 ? strip.hi : strip.lo;
    float dest=x+step;
    if ((dest-edge)*direction>0) {
        // First continue across any coplanar strip, even on a separate
        // moving body. Do not lose the offset between joined cells.
        for (unsigned i=0;i<room.info.climbs;++i) {
            const auto& to=room.climbs[i];
            if (to.side()!=p.gripSide || !to.vine() || fabsf(to.depth-strip.depth)>=.6f ||
                dest<to.lo || dest>to.hi || p.pos.y<to.bottom-.12f || p.pos.y>to.limit()+.12f) continue;
            p.climbing=int(i);
            break;
        }
        if (&room.climbs[p.climbing]==&strip) {
            int adjacent=adjoiningVine(room,strip,direction,p.pos.y);
            if (adjacent>=0) {
                // In the village the hands stay on the original face for
                // the first 0.2 trile past the edge. Then the side pose
                // owns the neighbouring trile until movement or a turn.
                if ((x-edge)*direction>=.2f-.0001f) {
                    const auto& next=room.climbs[adjacent];
                    p.climbing=adjacent;
                    p.gripSide=next.side();
                    x=(next.lo+next.hi)*.5f;
                    return 0;
                }
            } else dest=edge-direction*.01f;
        }
    }
    float dx=dest-x;
    x=dest;
    return dx;
}


// Loop phase is measured in frames, weighted by the active frame's duration.
static void advanceGripCycle(Player& p,const Room& room,float elapsed) {
    unsigned frames=room.count(p.clip);
    p.timer+=elapsed/room.frame(p.clip,p.frameIndex).seconds*(1.f/frames);
    p.timer-=floorf(p.timer);
    if (p.timer>=1.f) p.timer=0; // Rounding just below zero on descent.
    p.frameIndex=unsigned(p.timer*frames);
}

bool Player::climbStep(const Room& room, Input input, float dt) {
    float direction=fabsf(input.climb)>.45f ? input.climb : 0;
    bool attaching=climbing<0;
    bool fromGround=grounded;
    if (climbIntro!=Idle) {
        climbIntroTime+=dt;
        if (climbIntroTime>=room.length(climbIntro)) climbIntro=Idle;
    }
    if (attaching && !input.jump && !regrab &&
        (direction || (!grounded && fabsf(input.move)>.5f))) {
        climbing=nearbyClimb(room,direction,input.move);
        if (climbing>=0) {
            grounded=freeFall=false;
            motion=0;
            speed=vertical=idleTime=grace=jumpQueue=0;
            ignoreHeight=-1000;
            const auto& grip=room.climbs[climbing];
            gripSide=grip.side();
            if ((room.side^gripSide)&1)
                pos=Room::unproject(gripSide,(grip.lo+grip.hi)*.5f,pos.y,grip.depth);
            pose(Climb);
        }
    }
    if (climbing<0) return false;
    const auto& c=room.climbs[climbing];
    unsigned approachSide=(room.side+4-gripSide)&3;
    bool intoLadder=movingIntoLadder(approachSide,input.move);
    if (input.jump || (!c.vine() && !intoLadder && fabsf(input.move)>.5f)) {
        detach(input,input.jump && !input.drop);
        return false;
    }
    // Move on the wall's original axes, even when the camera is edge-on.
    Clip previous=clip;
    float x=Room::across(gripSide,pos),dx=0;
    if (c.vine()) {
        if (fabsf(input.move)>.25f) dx=traverseVine(*this,room,input,dt,x);
    } else if (room.side==gripSide)
        x=approach(x,(c.lo+c.hi)*.5f,dt*6);
    float amount=fabsf(input.climb)>.25f ? input.climb : 0;
    // A rotating drum owns only its own strip of vines. Two strips
    // become one continuous climb when their faces line up. Keep the
    // grip on the drum under the hands as they cross the join.
    bool joinedBelow=false;
    const auto& strip=room.climbs[climbing];
    if (strip.vine() && ((amount>0 && pos.y>=strip.limit()-.001f) ||
                         (amount<0 && pos.y<=strip.bottom+.1f))) {
        for (unsigned i=0;i<room.info.climbs;++i) {
            const auto& other=room.climbs[i];
            if (!other.vine() || other.side()!=gripSide || x<other.lo || x>=other.hi ||
                fabsf(other.depth-strip.depth)>.02f || i==unsigned(climbing)) continue;
            if (amount>0 && fabsf(other.bottom-strip.top)<.02f) {
                climbing=int(i);
                break;
            }
            if (amount<0 && fabsf(other.top-strip.bottom)<.02f) {
                if (pos.y<=other.limit()+.001f) climbing=int(i);
                else joinedBelow=true;
                break;
            }
        }
    }
    const auto& wall=room.climbs[climbing];
    pos=Room::unproject(gripSide,x,pos.y,wall.depth);
    if (wall.vine() && amount>0 && pos.y>=wall.limit()) amount=0;
    // No horizontal spring on vines. Rest on the last animation cel
    // and keep the sub-trile position even while rotating the camera.
    bool lateral=fabsf(dx)>.0001f;
    bool holdSideways=wall.vine() && !amount && !((room.side^gripSide)&1) &&
                      (clip==AcrossFront || clip==AcrossBack);
    if (!lateral && !holdSideways) rotateGrip(room);
    // Two strokes per cycle. Ladders reverse the animation on descent,
    // while vines follow the combined magnitude of the two input axes.
    float stroke=fabsf(fmodf(timer*2.f,1.f)-.5f)*1.4f+.25f;
    pos.y+=amount*4.7f*(wall.vine() ? .475f : .425f)*dt*stroke;
    if (wall.vine()) {
        pos.y=fminf(wall.limit(),pos.y);
        bool sideways=clip==AcrossBack || clip==AcrossFront;
        float rate=fminf(1.f,fabsf(amount)+(lateral ? fabsf(input.move) : 0.f));
        if (rate && (!sideways || clip==previous)) advanceGripCycle(*this,room,dt*rate);
    } else if (amount) advanceGripCycle(*this,room,amount>0 ? dt : -dt);
    // The exported ladder top is the dismount height. Its last rung
    // can still connect to a strip one cell higher in this projection.
    if (!wall.vine() && ((amount>0 && pos.y>=wall.top) ||
                         (amount<0 && pos.y<=wall.bottom))) {
        int target=-1;
        float best=-1e6f;
        const float u=room.across(pos);
        for (unsigned i=0;i<room.info.climbs;++i) {
            const auto& to=room.climbs[i];
            if (to.vine() || int(i)==climbing) continue;
            float gap=amount>0 ? to.bottom-wall.top : wall.bottom-to.top;
            if (fabsf(gap)>.01f && fabsf(gap-1.f)>.01f) continue;
            Vec3 at=Room::unproject(to.side(),(to.lo+to.hi)*.5f,pos.y,to.depth);
            float z=room.depth(at);
            if (fabsf(room.across(at)-u)>.02f || z<=best) continue;
            float sample=amount>0 ? to.bottom+.1f : to.top-.1f;
            if (room.frontAt(u,sample)>z+.501f || room.sealed(room.side,u,sample,z)) continue;
            best=z;
            target=int(i);
        }
        if (target>=0) {
            const auto& to=room.climbs[target];
            if (amount>0 && pos.y<to.bottom) return true;
            climbing=target;
            gripSide=to.side();
            pos=Room::unproject(gripSide,(to.lo+to.hi)*.5f,pos.y,to.depth);
            determineBackground(room);
            rotateGrip(room);
            return true;
        }
    }
    // A side-on ladder may end beside a platform rather than underneath
    // it. Keep the last rung until the player presses towards that platform.
    // Prefer a continuing ladder (above) and an ordinary walk-off floor.
    if (!wall.vine() && (approachSide&1) && amount>=0 && pos.y>=wall.top &&
        !background && !wall.motion() && wall.body()<0) {
        float dest=room.across(pos)+(left ? -11.f : 11.f)/16;
        auto plane=room.supports();
        auto below=plane.nearest(room.across(pos),wall.top-.001f);
        auto floor=plane.nearest(dest,wall.top-.001f);
        if ((!below || !below->solid()) && floor && floor->solid() &&
            !floor->motion && !floor->harmful() && !floor->shape() && !floor->maskOnly() &&
            fabsf(floor->y-wall.top)<.001f && !plane.nearest(dest,wall.top+.01f) &&
            !plane.nearest(dest,wall.top+Height)) {
            pos.y=wall.top;
            if (intoLadder) {
                hoistFrom=pos;
                hoistTo=room.point(dest,wall.top,floor->depth);
                climbing=-1;
                motion=0;
                pose(OverLadder);
            }
            return true;
        }
    }
    if ((!wall.vine() && pos.y>=wall.top && amount>0) || (pos.y<=wall.bottom && amount<0 && !joinedBelow)) {
        pos.y=amount>0 ? wall.top : wall.bottom;
        departure=pos.y;
        climbing=-1;
        regrab=.18f;
        pose(Idle);
        return false;
    }
    if (attaching && direction>=0 && verticalClimb(clip)) {
        climbIntroTime=0;
        if (fromGround)
            climbIntro=clip==ClimbSide ? ToSideClimb : clip==ClimbFront ? ToFrontClimb : ToBackClimb;
        else if (clip!=ClimbFront) // No forward-facing jump-to-climb sheet.
            climbIntro=clip==ClimbSide ? JumpToSide : JumpToBack;
    }
    return true;
}

void Player::hold(const Room& r,const Platform& tile,float x,int edge) {
    hanging=int(&tile-r.platforms.data);
    gripSide=background ? r.side^2 : r.side;
    corner=edge;
    motion=tile.motion;
    hoistTo=Room::unproject(gripSide,fmaxf(tile.lo+.12f,fminf(tile.hi-.12f,x)),tile.y,tile.depth);
    pos=Room::unproject(gripSide,edge ? (edge<0 ? tile.lo-CornerClearance : tile.hi+CornerClearance) : x,
                        tile.y-.93f,tile.depth);
    freeFall=grounded=false;
    speed=vertical=idleTime=grace=jumpQueue=0;
    rotateGrip(r);
}

static bool openCorner(const Supports& plane,const Platform& tile,int edge) {
    if (!tile.solid() || tile.harmful() || tile.motion || tile.shape() || tile.maskOnly()) return false;
    float lip=edge<0 ? tile.lo : tile.hi;
    float outside=lip+edge*Player::CornerClearance;
    return plane.exposed(tile,lip-edge*.01f) &&
           !plane.nearest(outside,tile.y-.01f) && !plane.nearest(outside,tile.y-.92f);
}

bool Player::ledgeStep(const Room& room, Input input, float dt) {
    bool down=input.climb<-.45f,up=input.climb>.45f;
    bool pressed=down && !downHeld,raised=up && !upHeld;
    downHeld=down;
    upHeld=up;
    if (pulling()) {
        timer+=dt;
        float t=timer/room.length(clip);
        if (t>=1) {
            pos=hoistTo;
            grounded=true;
            departure=pos.y;
            pose(Idle);
        } else {
            pos=mix(hoistFrom,hoistTo,smooth(t));
            frameIndex=room.atTime(clip,timer);
        }
        return true;
    }
    if (hanging<0) {
        // Lower over an exposed edge only from the balancing pose. A+Down
        // still falls through the platform, and ladders take precedence.
        if (!pressed || clip!=Teeter || !grounded || background || input.jump || input.drop ||
            fabsf(input.move)>.1f || !room.outside() || nearbyClimb(room,-1)>=0) return false;
        int edge=left ? -1 : 1;
        float x=room.across(pos);
        auto plane=room.supports();
        // A quarter-block trim can be narrower than the foot probe.
        // Reach back to the supporting foot only if the hand is over air.
        auto tile=plane.nearest(x-edge*CornerClearance,pos.y-.001f);
        if (!tile) tile=plane.nearest(x-edge*(Radius-.001f),pos.y-.001f);
        if (!tile || fabsf(tile->y-pos.y)>.001f ||
            fabsf(x-(edge<0 ? tile->lo : tile->hi))>Radius || !openCorner(plane,*tile,edge))
            return false;
        hold(room,*tile,x,edge);
        left=edge<0;
        pose(LowerCorner);
        return true;
    }
    unsigned view=(room.side+4-ledgeFace())&3;
    // DropDown requires a neutral horizontal axis even during a descent.
    bool release=(pressed || input.drop) && fabsf(input.move)<.0001f;
    if (changingGrip() && !(clip==Lower && release)) {
        timer+=dt*(clip==LowerCorner ? 1.25f : 1.f);
        if (timer<room.length(clip)) {
            frameIndex=room.atTime(clip,timer);
            return true;
        }
        if (clip==CornerToBack) {
            const auto& tile=room.platforms[hanging];
            float x=corner<0 ? tile.lo+.12f : tile.hi-.12f;
            hold(room,tile,x,0);
        } else rotateGrip(room);
        // Finish on the settled grab without replaying the catch.
        timer=room.length(clip)-.0001f;
        frameIndex=room.count(clip)-1;
        return true;
    }
    // Only a side-on grip can launch away from the wall. A on a
    // straight grab or during a shimmy pulls up even with a direction.
    bool jump=input.jump && !input.drop && !down;
    bool away=clip==Corner && (left ? input.move>.25f : input.move<-.25f);
    if (release || (jump && away)) {
        ignoreHeight=hoistTo.y;
        detach(input,jump);
        return false;
    }
    // A held Up completes the grab first. During a shimmy only a fresh
    // press should interrupt the hand-over-hand cycle.
    bool sliding=clip==ShimmyFront || clip==ShimmyBack;
    if (jump || raised || (up && !sliding && timer>=room.length(clip)-.0001f)) {
        hoistFrom=pos;
        hanging=-1;
        pose(clip==Corner ? PullCorner : view==2 ? PullFront : Hoist);
        corner=0;
        return true;
    }
    if (corner && clip==Corner && room.side==gripSide && input.move*corner<-.25f &&
        timer>=room.length(Corner)-.0001f) {
        const auto& tile=room.platforms[hanging];
        if (tile.kind==1 && openCorner(room.supports(),tile,corner)) {
            pose(CornerToBack);
            return true;
        }
    }
    bool catching=(clip==HangBack || clip==HangFront) && timer<room.length(clip)-.0001f;
    if (!(view&1) && !catching && fabsf(input.move)>.25f) {
        float sign=background ? -1.f : 1.f;
        auto plane=room.collision(background);
        const Platform* current=&room.platforms[hanging];
        if (corner) {
            // Keep the original anchor for a turn back. Only the first
            // lateral step needs the same block in the new projection.
            float here=sign*room.across(pos);
            float lip=sign*room.depth(pos)-CornerClearance;
            current=nullptr;
            for (const auto& face:plane.window(here,here,hoistTo.y-.01f,hoistTo.y+.01f)) {
                if (!face.active() || face.kind!=1 || face.motion!=motion ||
                    here<face.lo || here>=face.hi || fabsf(face.y-hoistTo.y)>.001f ||
                    fabsf(face.front()-lip)>.001f) continue;
                current=&face;
                break;
            }
            if (!current) return true;
        }
        Clip shimmy=view==2 ? ShimmyFront : ShimmyBack;
        float phase=clip==shimmy ? timer : 0.f;
        float stroke=1.f+2.f*bounded(fabsf(3.f/fmaxf(1.f,room.count(shimmy)-1.f)-phase));
        float next=sign*(room.across(pos)+input.move*dt*4.7f*.15f*.9975f*stroke);
        const Platform* best=nullptr;
        for (const auto& ledge:plane.window(next,next,hoistTo.y-.05f,hoistTo.y+.05f)) {
            if (!ledge.active() || ledge.kind!=1 || fabsf(ledge.y-hoistTo.y)>.04f ||
                next<ledge.lo || next>=ledge.hi || fabsf(ledge.depth-current->depth)>.6f) continue;
            // Half-block rows can overlap in projection. Follow the lip
            // under the hands even if a parallel row comes first in the map.
            float gap=fabsf(ledge.front()-current->front());
            if (best && gap>=fabsf(best->front()-current->front())) continue;
            if (!plane.supportsFeet(ledge,next,current->depth)) continue;
            // A same-height row can continue inside a protruding wall.
            // Stop at that seam, but preserve grips already behind cover
            // (including a lift moving past another row).
            if (!background && &ledge!=current) {
                const auto* face=plane.nearest(next,ledge.y-.001f);
                if (face && face->front()>ledge.front()+.001f &&
                    plane.nearest(room.across(pos),hoistTo.y-.001f)==current) continue;
            }
            best=&ledge;
            if (gap<.001f) break;
        }
        if (best) {
            hanging=int(best-room.platforms.data);
            // The new lip drives both hands and the pull-up destination.
            motion=best->motion;
            gripSide=ledgeFace();
            pos=room.point(sign*next,best->y-.93f,sign*best->depth);
            hoistTo=room.point(sign*next,best->y,sign*best->depth);
            corner=0;
            left=input.move<0;
            pose(shimmy);
            advanceGripCycle(*this,room,fabsf(input.move)*dt);
            return true;
        }
        // Only round the end of the held face. A depth discontinuity or
        // a wall blocking the next handhold is not a free corner.
        int edge=input.move*sign<0 ? -1 : 1;
        const auto& tile=*current;
        float lip=edge<0 ? tile.lo : tile.hi;
        if (tile.kind==1 && (next-lip)*edge>=0 && fabsf(next-lip)<.1f &&
            openCorner(plane,tile,edge)) {
            hold(room,tile,lip,edge);
            pose(view==2 ? FrontToCorner : BackToCorner);
            return true;
        }
    }
    rotateGrip(room);
    // The grab is a one-shot animation. Rest on its final frame when
    // shimmying stops, without replaying the catch on every release.
    float end=room.length(clip)-.0001f;
    timer=sliding ? end : fminf(end,timer+dt);
    frameIndex=room.atTime(clip,timer);
    return true;
}

bool Player::swimStep(const Room& room,Input input,float dt) {
    // Position in Swim.TestConditions is the centre of Gomez, while the
    // 3DS collision code stores his feet. Keep the visual ripples separate.
    const float line=room.waterline()-.46875f;
    // Fall runs before Swim on desktop, even below the surface.
    float fall=vertical-Gravity*gravity*dt;
    if (leavingWater) {
        leavingWater=false;
        if (!grounded) {
            fall*=.5f;
            vertical=fall+Gravity*gravity*dt;
        }
    }
    const bool entering=!swimming() && !sinking;
    if (entering) {
        if (pos.y>=line || vertical>0 || windup || hanging>=0 || climbing>=0 || pulling()) return false;
        sinking=room.toxic();
        splashPos=pos;
        splashPos.y=room.waterline();
        splashSpeed=fabsf(vertical);
        splashAge=stroke=immersion=0;
        fall*=.5f;
        sinceJump=1;
        motion=0;
        grounded=freeFall=false;
        jumpQueue=grace=0;
        if (sinking) {
            vertical=-.005f/Tick;
            speed=0;
        }
    }
    immersion+=dt;
    if (sinking) {
        pose(Flail);
        pos.y+=vertical*dt;
    } else if (input.jump && !entering) {
        // Jump schedules the impulse before Swim runs. During the windup
        // the actor is already jumping and cannot re-enter the water.
        pose(Jump);
        windup=.06f;
        departure=pos.y;
        regrab=.15f;
        jumpQueue=0;
        return false;
    } else {
        float depth=line-pos.y;
        if (depth<=0 && (fabsf(fall)*Tick>.02f || grounded)) {
            // Resume normal airborne physics. Swim.End damps velocity
            // on the following tick, after the next gravity step.
            leavingWater=true;
            departure=pos.y;
            return false;
        }
        vertical=fall;
        if (depth>0) {
            vertical+=Gravity*dt;
            if (depth>.025f) vertical+=depth*.006f/Tick;
            else pos.y=line;
        }
        vertical=fmaxf(-Terminal,fminf(Terminal,vertical));
        bool moving=fabsf(input.move)>.01f;
        pose(moving ? Swim : Tread);
        stroke-=dt;
        if (moving) {
            if (stroke<=0) {
                stroke=.5f;
                splashPos=pos;
                splashPos.y=room.waterline();
                splashAge=0;
                splashSpeed=0;
            }
            left=input.move<0;
            float pulse=1-cosf(stroke*float(M_PI/2));
            // Air control remains active between the half-second strokes.
            speed+=.15f*4.7f*input.move*(.15f+pulse)*dt/Tick;
        }
        speed*=.925f;
        auto plane=room.collision(background);
        float sign=background ? -1.f : 1.f;
        float u=sign*room.across(pos), next=u+sign*speed*dt;
        // Do not cross solid banks. Jumping uses normal wall and edge
        // collision, including the original top-only grass platforms.
        for (const auto& p:plane.window(next-Radius,next+Radius,pos.y,pos.y+Height)) {
            if (!p.active() || p.kind || p.y<=pos.y || p.bottom()>=pos.y+Height || !plane.exposed(p,next)) continue;
            if (u<=p.lo-Radius && next>p.lo-Radius) { next=p.lo-Radius; speed=0; }
            if (u>=p.hi+Radius && next<p.hi+Radius) { next=p.hi+Radius; speed=0; }
        }
        float y=pos.y+vertical*dt;
        pos=room.point(sign*next,y,room.depth(pos));
        if (background) hugWalls(room);
        departure=y;
    }
    timer+=dt;
    frameIndex=room.atTime(clip,timer);
    return true;
}

// LowerToStraightLedge probes one unit down from just inside the
// supporting trile. A stacked floor means a direct drop instead of a grab.
static bool freeBelowLip(const Supports& plane,const Platform& tile) {
    float x=(tile.lo+tile.hi)*.5f,y=tile.y-.002f*(tile.height/16.f)-1;
    constexpr float samples[]={-Player::Radius,Player::Radius,0};
    for (float dx:samples) {
        auto below=plane.nearest(x+dx,y);
        if (below && below->solid()) return false;
    }
    return true;
}

void Player::tick(const Room& room, Input input, float dt) {
    ceiling=false;
    if (grounded || hanging>=0 || climbing>=0 || pulling() || swimming() || sinking)
        takeoffView=-1;
    gravity=room.info.location==AreaPyramid ? .25f : 1;
    regrab=fmaxf(0,regrab-dt);
    if (room.info.liquid) {
        splashAge+=dt;
        if (swimStep(room,input,dt)) return;
    }
    // The first sample is Pressed. Subsequent Down samples add thrust
    // to velocity, while gravity, ceilings and the normal landing test
    // still apply. The last powered position is the origin of the fall.
    // A throwing follow-through still owns the hands after release.
    const bool handsFree=!carrying && clip!=Throw && clip!=ThrowHeavy;
    bool powered=jetpack && input.jumpHeld && !input.jump;
    if (powered) {
        if (grounded || climbing>=0 || hanging>=0 || pulling() || windup) {
            vertical=0;
            motion=0;
            grounded=false;
            climbing=hanging=-1;
            pose(Jump);
            timer=room.frame(Jump,0).seconds;
        }
        freeFall=descending=landing=false;
        grace=windup=jumpQueue=0;
        sinceJump=1;
        departure=pos.y;
        vertical+=.15f*1.025f*.075f/Tick;
    } else if (handsFree && !windup && (ledgeStep(room,input,dt) || climbStep(room,input,dt))) return;
    if (grounded) {
        grace=.1f;
        departure=pos.y;
        freeFall=false;
    } else grace=fmaxf(0,grace-dt);
    jumpQueue=fmaxf(0,jumpQueue-dt);
    if (input.jump && !input.drop && (grounded || !regrab) && !windup) jumpQueue=.11f;

    const bool ready = clip!=Wakeup || input.jump || fabsf(input.move)>.1f;
    const bool wasGrounded=grounded;
    // WalkRun selects the animation before MovementHelper updates its timer.
    const bool wasRunning=runTime>.2f;
    if (ready) {
        const float radius=collisionRadius(),height=collisionHeight();
        // LevelManager traces from the opposite end of the same column
        // in the background. Reflect both horizontal axes, leaving HID,
        // render orientation and world coordinates unchanged.
        auto plane=room.collision(background);
        float sign=background ? -1.f : 1.f;
        float along=sign*room.across(pos), depth=sign*room.depth(pos);
        moveHorizontal(input.move,dt);
        if (grounded && (clip==Run || clip==Walk) && fabsf(input.move)>.1f && left!=(input.move<0))
            pose(RunTurn);
        if (clip==RunTurn && (fabsf(input.move)<.1f || left==(input.move<0) ||
                              timer>=room.length(RunTurn) || !grounded || input.jump)) {
            left=!left;
            pose(Idle);
        }
        if (clip!=RunTurn && fabsf(input.move)>.1f) left=input.move<0;
        if (grounded && input.jump && input.drop) {
            const Platform* drop=nullptr;
            bool solid=false;
            const float offsets[]={0,-radius+.001f,radius-.001f};
            for (float dx:offsets) {
                // Feet keep their row while walking across a broad floor.
                // Lowering needs the exposed lip so both hands and the
                // pull-up destination stay on the camera side of the slab.
                auto p=handsFree && !background ? plane.nearest(along+dx,pos.y-.001f) :
                       plane.floorAt(along+dx,pos.y-.001f,depth,pos.y);
                if (!p || !p->solid() || fabsf(p->y-pos.y)>=.001f) continue;
                if (p->kind==1) { drop=p; break; }
                solid=true;
            }
            // Down only reserves the jump button on a top-only face.
            // A blocked descent there must not turn into a jump either.
            if (!drop && solid && !windup) jumpQueue=.11f;
            if (room.info.location==Village && pos.y<=room.info.spawn.y) drop=nullptr;
            // With a load Carry handles the drop directly. Empty hands
            // require a stationary input on the foreground face.
            if (handsFree && (background || fabsf(input.move)>.0001f)) drop=nullptr;
            if (drop && handsFree && !drop->harmful() &&
                (clip==Idle || clip==Walk || clip==Run || glancing() || landing) &&
                freeBelowLip(plane,*drop)) {
                int ladder=nearbyClimb(room,-1);
                if (ladder<0 || room.climbs[ladder].vine()) {
                    hold(room,*drop,along,0);
                    pose(Lower);
                    return;
                }
                // A ladder on the visible surface owns the descent.
                drop=nullptr;
            }
            if (drop) {
                ignoreHeight=pos.y;
                regrab=.15f;
                vertical=-1;
                grounded=false;
                grace=jumpQueue=windup=0;
                sinceJump=1;
                motion=0;
            }
        }
        if (grace>0 && jumpQueue>0 && !windup) {
            windup=carrying ? room.frame(carrying==1 ? CarryJump : CarryHeavyJump,0).seconds : .06f;
            jumpQueue=0;
            pose(Jump);
            descending=landing=false;
            timer=0;
        }
        if (windup>0 && (windup-=dt)<=0) {
            bool fixed=grounded && !motion && !jetpack;
            launch(carrying ? .885f/1.025f*(carrying==2 ? .75f : 1) : 1);
            if (fixed) {
                takeoffView=int(room.side)+(background ? 4 : 0);
                takeoffDepth=depth;
            }
        }
        float next=sweep(plane,along,along+sign*speed*dt);
        if (next!=along || takeoffView!=int(room.side)+(background ? 4 : 0) || powered)
            takeoffView=-1;
        // Both impulses start on the ground. Carry.JumpAftertouch runs
        // through the flight cels, even on the way down.
        if (sinceJump!=0) vertical=fmaxf(-Terminal,vertical-Gravity*gravity*dt);
        if (!grounded && (!wasGrounded || sinceJump>0) && input.jumpHeld) {
            if (carrying && (clip==CarryJump || clip==CarryHeavyJump) &&
                frameIndex>0 && frameIndex<(carrying==1 ? 6u : 7u))
                vertical+=.885f*.25f/Tick*dt;
            else if (!carrying && sinceJump<.25f && vertical>0)
                vertical+=JumpThrust*(.6f+.4f*gravity)*dt;
        }
        // Inherit the last upward movement of a stopped or detached
        // support. Apply the player's vertical limit after the impulse.
        if (releaseDelta>0) {
            vertical=fminf(Terminal,vertical+.85f*releaseDelta/Tick);
            releaseDelta=0;
            if (vertical>0 && grounded) {
                grounded=false;
                motion=0;
                grace=windup=jumpQueue=0;
                pose(Jump);
                timer=.06f;
                descending=landing=false;
            }
        }
        sinceJump+=dt;
        float y=pos.y+vertical*dt;
        bool walking=grounded;
        grounded=false;
        const Platform* support=nullptr;
        const Platform* ledge=nullptr;
        // The middle and the two feet each cast their own ray. Resolve
        // occlusion before considering collision type, height or motion.
        const float reach=(left!=background) ? -radius+.001f : radius-.001f;
        auto covered=[&](const Platform& p,float x) {
            x=fminf(p.hi-.001f,fmaxf(p.lo+.001f,x));
            return room.sealed(background ? room.side^2 : room.side,x,p.y+.001f,p.depth);
        };
        const float samples[]={next,next-reach,next+reach};
        // A thin step can disappear behind the next riser by the end of
        // the tick. Probe at the crossing itself, on the original row.
        // A higher landing still wins, and a removed or covered floor
        // cannot be recreated from the stored depth.
        const Platform* origin=nullptr;
        if (takeoffView>=0 && vertical<=0 && pos.y>=departure && y<=departure) {
            for (float x:samples) {
                auto p=plane.floorAt(x,departure-.0001f,takeoffDepth,departure);
                if (p && p->y==departure && p->y!=ignoreHeight && !p->motion &&
                    !p->shape() && !p->thin() &&
                    fabsf(p->depth-takeoffDepth)<=p->halfDepth() && !covered(*p,x)) {
                    origin=p;
                    break;
                }
            }
            takeoffView=-1;
        }
        // Match SolidCollision: test the old feet against the old top,
        // then the new feet against the new top. Riders already moved.
        const float* oldLifts=walking ? nullptr : room.previousOffsets;
        for (float x:samples) {
            if (vertical<=0) {
                auto p=walking ? plane.rider(motion,x,pos.y,depth) : nullptr;
                if (!p) p=plane.floorAt(x,y-.0001f,depth,pos.y,oldLifts);
                if (p && pos.y+.00001f>=p->previousTop(oldLifts) && y<=p->y &&
                    p->y!=ignoreHeight && ((background && (walking || (room.info.location==AreaMineWrap && fabsf(p->y-departure)<.001f)) &&
                    fabsf(p->depth-depth)<=p->halfDepth()) ||
                    !covered(*p,x)) && (!support || p->y>support->y ||
                    (p->y==support->y && fabsf(p->depth-depth)<=p->halfDepth() &&
                     fabsf(support->depth-depth)>support->halfDepth()))) support=p;
            } else {
                auto p=plane.nearest(x,y+height);
                if (p && !p->kind && pos.y+height<=p->bottom() && y+height>=p->bottom()) {
                    y=p->bottom()-height;
                    ceiling=true;
                    vertical=0;
                }
            }
        }
        if (origin && (!support || support->y<=origin->y)) {
            support=origin;
            depth=takeoffDepth;
        }
        if (support && background && depth-support->depth>support->halfDepth()) {
            // Once both feet have left the original row, the first solid
            // trile on the opposite ray may be on the camera side of a
            // thin wall (the rail in LAVA). Do not land through the wall.
            auto wall=room.supports().walls(-next,support->y,-depth);
            if (wall.behind && -support->depth>=wall.depth-.25f) support=nullptr;
        }
        // GrabCornerLedge also accepts a solid wall and platforms which
        // forbid a straight grab. The near foot has to meet the exposed
        // corner while the upper corner and the approach cell are clear.
        // On a solid face the horizontal sweep has already zeroed speed.
        if (!walking && !support && handsFree && !freeFall && !regrab) {
            float toward=(left!=background) ? -1.f : 1.f;
            if (sign*toward*input.move>.1f || sign*toward*speed*dt>.025f) {
                float foot=next+toward*(radius+.001f);
                const auto* low=plane.nearest(foot,y+.001f);
                // TopNoStraightLedge permits a corner grab even on indoor
                // shelves. Keep the solid room shell out of this check.
                if (low && low->active() && (low->kind==4 || (room.outside() && low->kind==0)) &&
                    low->y!=ignoreHeight && (vertical<=0 || low->y-departure>=1.25f)) {
                    float lip=toward>0 ? low->lo : low->hi;
                    float dx=next-lip,dy=y+.5f*height-low->y;
                    if (dx*dx+dy*dy<.35f*.35f) {
                        auto* high=plane.nearest(foot,y+height-.001f);
                        auto* adjacent=plane.nearest(lip-toward*.5f,low->y-.5f);
                        if (high!=low && (!high || high->kind) &&
                            (!adjacent || !adjacent->solid()) && plane.supportsFeet(*low,foot,depth) && !covered(*low,foot)) {
                            hold(room,*low,next,toward>0 ? -1 : 1);
                            return;
                        }
                    }
                }
            }
        }
        if (!support && handsFree && !regrab && !freeFall && input.climb>.45f) {
            auto p=plane.nearest(next,y+.001f);
            auto top=plane.nearest(next,y+height-.001f);
            if (p && p->kind==1 && !covered(*p,next) && (!top || top->kind) && p->y>y && p->y!=ignoreHeight &&
                (vertical<=0 || p->y-departure>=1.25f)) ledge=p;
        }
        if (support) {
            takeoffView=-1;
            y=support->y;
            if (fabsf(depth-support->depth)>support->halfDepth()) depth=support->depth;
            surface=support->surface&127;
            motion=support->motion;
            vertical=0;
            grounded=true;
            if (!walking) jetpack=false;
            sinceJump=1;

        } else if (ledge) {
            hold(room,*ledge,next,0);
            return;
        } else if (handsFree && !regrab && !freeFall && room.outside() && vertical<=0) {
            // Catch an exposed edge with the hands. A deliberate drop must
            // pass through the original floor without grabbing it again.
            int edge=sign*speed>0 ? -1 : 1;
            for (const auto& p:plane.window(next-radius-.2f,next+radius+.2f,pos.y,pos.y+1)) {
                // The pyramid stacks hundreds of ledges in the same column.
                // Reject distant lips before casting a second depth ray.
                if (p.kind!=1 || !p.active() || p.y==ignoreHeight || covered(p,next)) continue;
                if (walking && input.climb<-.45f && p.y==pos.y && fabsf(p.depth-depth)<.6f &&
                    along>=p.lo-radius && along<=p.hi+radius && plane.supportsFeet(p,next,depth)) {
                    int end=sign*speed<0 ? -1 : 1;
                    float u=end<0 ? p.lo+.001f : p.hi-.001f;
                    auto* face=background ? &p : plane.nearest(u,p.y-.001f);
                    if (!face || face->kind!=1 || face->y!=p.y || face->motion!=p.motion ||
                        (end<0 ? face->lo!=p.lo : face->hi!=p.hi) || covered(*face,u)) continue;
                    hold(room,*face,next,end);
                    return;
                }
                float lip=edge<0 ? p.lo : p.hi;
                if (walking || fabsf(speed)<.5f || input.climb<-.25f || p.y<=departure ||
                    vertical< -5.f || p.y<=pos.y+.08f || p.y>pos.y+.91f ||
                    (next-lip)*edge<-.05f || (next-lip)*edge>.26f ||
                    !plane.supportsFeet(p,next,depth)) continue;
                // Several triles can share a projected corner. Reject
                // hidden copies regardless of what is next to the lip.
                if (!background && plane.nearest(lip-edge*.001f,p.y-.001f)!=&p) continue;
                bool exposed=true;
                for (const auto& q:plane.window(lip,lip,p.y,p.y))
                    if (q.solid() && q.y==p.y && (edge<0 ? q.hi==lip : q.lo==lip) &&
                        plane.exposed(q,lip)) { exposed=false; break; }
                if (exposed) { hold(room,p,next,edge); return; }
            }
        }
        if (!grounded) motion=0;
        if (!ignoreFall && !grounded && departure-y>fallLimit(room) && room.outside()) freeFall=true;
        Vec3 previous=pos;
        pos=room.point(sign*next,y,sign*depth);
        hugWalls(room,walking && grounded ? &previous : nullptr);
        if (pos.y<ignoreHeight-.1f) ignoreHeight=-1000;
    }
    if (!carrying) animate(room,input,dt,wasGrounded,wasRunning);
}

void Player::rest(const Room& room,const Input& input,float dt) {
    Clip request=Idle;
    if (input.lookY<-.4f) request=LookDown;
    else if (input.lookY>.4f) request=LookUp;
    else if (fabsf(input.lookX)>.4f) request=(input.lookX<0)!=left ? LookLeft : LookRight;
    else if (glancing() && (input.lookX || input.lookY)) request=clip;
    if (glancing() || request!=Idle) {
        if (!glancing()) pose(request);
        // Re-engaging the same direction during the return must restore
        // the held pose instead of freezing a half-turned head.
        if (request==clip && frameIndex>4) timer=room.length(clip)*.50f;
        // LookAround holds the middle cel until the stick is released,
        // then advances the return at 1.25x before another look can begin.
        if (frameIndex<4 || (frameIndex==4 && timer<room.length(clip)*.50f)) timer+=dt;
        else if (clip!=request) timer+=dt*1.25f;
        if (timer>=room.length(clip)) pose(request);
        frameIndex=room.atTime(clip,timer);
        return;
    }
    auto plane=room.collision(background);
    float sign=background ? -1.f : 1.f;
    const float x=sign*room.across(pos),d=sign*room.depth(pos);
    auto floorHere=[&](float u) {
        const auto* floor=plane.floorAt(u,pos.y-.001f,d,pos.y);
        return floor && fabsf(floor->y-pos.y)<.04f;
    };
    if (!input.move && !motion && floorHere(x-Radius+.001f)!=floorHere(x+Radius-.001f)) {
        const int edge=floorHere(x+.31f) ? -1 : 1;
        const auto* p=plane.floorAt(x-edge*.31f,pos.y-.001f,d,pos.y);
        if (p && (x-(edge<0 ? p->lo : p->hi))*edge>-.05f) {
            const auto* lower=plane.floorAt(x+.45f*edge,pos.y-1.001f,d,pos.y);
            if (!lower || lower->y<pos.y-1.01f) {
                pose(Teeter);
                timer+=dt;
                frameIndex=room.atTime(clip,timer);
                return;
            }
        }
    }
    if (specialIdle()) {
        timer+=dt;
        if (timer<room.length(clip)) { frameIndex=room.atTime(clip,timer); return; }
    }
    pose(Idle);
    // Idle.ScheduleSpecialIdle chooses a fresh delay, then cycles through
    // the same actions even if an earlier special was interrupted.
    if (idleTime<=0) {
        idleRandom^=idleRandom<<13; idleRandom^=idleRandom>>17; idleRandom^=idleRandom<<5;
        idleTime=7+2.f*(idleRandom&65535)/65536;
    }
    if ((idleTime-=dt)<=0) {
        previousIdle=previousIdle==Yawn ? IdleSleep : previousIdle==IdleSleep ? IdleLook :
            previousIdle==IdleLook && !room.bare(Idle) ? IdlePlay : Yawn;
        pose(previousIdle);
        return;
    }
    timer=fmodf(timer+dt,room.length(Idle));
    frameIndex=room.atTime(Idle,timer);
}

void Player::animate(const Room& room,const Input& input,float dt,bool wasGrounded,bool wasRunning) {
    if (clip==Wakeup && !input.jump && fabsf(input.move)<=.1f) {
        timer+=dt;
        if (timer>=room.length(Wakeup)) pose(Idle);
        else frameIndex=room.atTime(clip,timer);
        return;
    }
    if (freeFall) {
        pose(AirPanic);
        timer+=dt;
        frameIndex=room.atTime(clip,timer);
        return;
    }
    // Jumping, falling and landing are three ranges of the same sheet.
    if (!grounded || windup) {
        pose(Jump);
        landing=false;
        if (windup) { frameIndex=0; return; }
        if (jetpack && input.jumpHeld && !input.jump) {
            timer+=dt;
            frameIndex=room.atTime(Jump,timer);
            if (frameIndex<1) frameIndex=1;
            if (frameIndex>4) frameIndex=4;
            return;
        }
        if (vertical<=0 && !descending) {
            descending=true;
            timer=0;
            for (unsigned i=0;i<4;++i) timer+=room.frame(Jump,i).seconds;
        }
        timer=fminf(timer+dt,room.length(Jump)-.001f);
        frameIndex=room.atTime(clip,timer);
        unsigned end=descending ? 5 : 4;
        if (frameIndex>end) frameIndex=end;
        return;
    }
    if (!wasGrounded && clip==Jump) {
        landing=true;
        timer=0;
        for (unsigned i=0;i<6;++i) timer+=room.frame(Jump,i).seconds;
    }
    if (landing && clip==Jump) {
        timer+=dt;
        if (timer<room.length(Jump)) { frameIndex=room.atTime(Jump,timer); return; }
        landing=descending=false;
    }
    if (clip==RunTurn) {
        timer=fminf(timer+dt*(1.f+gravity)*.5f,room.length(clip));
        frameIndex=room.atTime(clip,fminf(timer,room.length(clip)-.001f));
        return;
    }
    if (fabsf(speed)>.05f || fabsf(input.move)>.01f) {
        Clip next=wasRunning ? Run : Walk;
        bool startRun=next==Run && clip==Walk;
        pose(next);
        if (startRun) timer=room.frame(Run,0).seconds;
        float u=1-bounded(fabsf(input.move)*2);
        timer=fmodf(timer+dt*(clip==Run ? 1.25f : 1-u*u*u)*(1.f+gravity)*.5f,room.length(clip));
        frameIndex=room.atTime(clip,timer);
        return;
    }
    rest(room,input,dt);
}

} // namespace fez
