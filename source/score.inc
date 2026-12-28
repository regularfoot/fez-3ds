// The audio thread owns the musical clock. Quantize to samples at each
// boundary, so tempo, delays and repetitions do not depend on frame rate.
namespace {
constexpr unsigned AmbiencePart=1, Fractional=2, Exclusive=4, Cut=8, Muted=16, Below=32, Above=64;

unsigned phaseMask(float hour,bool ambient) {
    if (!ambient) return hour>=21 || hour<2 ? 8 : hour<5 ? 1 : hour<19 ? 2 : 4;
    unsigned bits=0;
    if (hour>=2 && hour<=6) bits|=1;
    if (hour>=5 && hour<=20) bits|=2;
    if (hour>=18 && hour<=22) bits|=4;
    if (hour>=20 || hour<=4) bits|=8;
    return bits;
}
}

bool Mixer::loadScore(unsigned bytes,unsigned fileEffects) {
    if (bytes>sizeof bank) return false;
    for (unsigned k=0;k<plans;++k) {
        auto& p=bank[k];
        auto& h=p.header;
        if (bytes<sizeof h || fread(&h,sizeof h,1,file)!=1 ||
            !h.tempo || h.tempo>500 || !h.meter || h.meter>32 || h.count>MaxParts ||
            h.orderSize>sizeof h.order || h.chord>=fileEffects) return false;
        for (auto note:h.notes) if (note>=fileEffects) return false;
        bytes-=sizeof h;
        unsigned length=h.count*sizeof(LoopSpec);
        if (bytes<length || fread(p.parts,sizeof(LoopSpec),h.count,file)!=h.count) return false;
        bytes-=length;
        unsigned exclusiveCount=0;
        for (unsigned i=0;i<h.count;++i) {
            auto& l=p.parts[i];
            if (l.sound<fileEffects || l.sound>=samples || l.least>l.most || !l.least ||
                l.early>l.late || (!l.bars && !(l.flags&AmbiencePart)) ||
                l.phases>15 || !(l.fade>=0) || !isfinite(l.threshold)) return false;
            if (fileEffects==LegacyEffects) {
                if (l.sound>=LegacyEffects+LegacyTracks) l.sound+=Tracks-LegacyTracks;
                l.sound+=Effects-LegacyEffects;
            }
            if (l.flags&Exclusive) ++exclusiveCount;
        }
        for (unsigned i=0;i<h.orderSize;++i)
            if (!h.order[i] || h.order[i]>exclusiveCount) return false;
    }
    return bytes==0;
}

unsigned Mixer::randomValue() {
    seed=1664525u*seed+1013904223u;
    return seed>>8;
}

void Mixer::updateScore(const ScoreCue& cue,unsigned frames) {
    memset(desired,0,sizeof desired);
    if (!cue.plan || cue.plan>plans) {
        currentPlan=0;
        return;
    }
    auto& p=bank[cue.plan-1];
    const auto& h=p.header;
    unsigned list[MaxParts],count=0;
    for (unsigned i=0;i<h.count;++i)
        if (p.parts[i].flags&Exclusive) list[count++]=i;
    auto choose=[&]() {
        if (!count) return MaxParts;
        if (h.orderSize) return list[h.order[order++%h.orderSize]-1];
        if (h.random) {
            unsigned next=list[randomValue()%count];
            if (count>1 && next==exclusive)
                for (unsigned i=0;i<count;++i) if (list[i]==next) return list[(i+1)%count];
            return next;
        }
        return list[order++%count];
    };
    if (currentPlan!=cue.plan) {
        bool same=currentPlan && h.id && h.id==bank[currentPlan-1].header.id;
        bar=double(Rate)*60*h.meter/h.tempo;
        for (unsigned i=0;i<h.count;++i) {
            const auto& loop=p.parts[i];
            if (same && !(loop.flags&AmbiencePart)) continue;
            parts[i]={};
            parts[i].next=uint64_t(loop.delay*bar+.5);
            oneShot[loop.sound]=!(loop.flags&AmbiencePart);
        }
        if (!same) {
            scoreTime=0;
            order=0;
            exclusive=MaxParts;
            exclusive=choose();
        }
        currentPlan=cue.plan;
    }
    float seconds=float(frames)/Rate;
    for (unsigned i=0;i<h.count;++i) {
        const auto& loop=p.parts[i];
        auto& state=parts[i];
        auto& lane=lanes[Voices+loop.sound-Effects];
        bool ambient=loop.flags&AmbiencePart;
        bool audible=(loop.phases&phaseMask(cue.hour,ambient)) && !(loop.flags&Muted);
        if (loop.flags&Below) audible&=cue.elevation<loop.threshold;
        if (loop.flags&Above) audible&=cue.elevation>=loop.threshold;
        float step=loop.fade>0 ? seconds/loop.fade : 1;
        state.volume=audible ? fminf(1,state.volume+step) : fmaxf(0,state.volume-step);
        if (ambient) {
            desired[loop.sound]=int(cue.ambience*state.volume*1024);
            continue;
        }
        if ((!(loop.flags&Exclusive) || i==exclusive) && scoreTime>=state.next) {
            if (state.playing && !--state.repeats) {
                state.playing=false;
                double gap=loop.flags&Fractional ?
                    loop.early+(loop.late-loop.early)*double(randomValue())/16777216. :
                    double(loop.early+randomValue()%(loop.late-loop.early+1));
                state.next+=uint64_t(gap*bar+.5);
                if (loop.flags&Exclusive) {
                    unsigned j=choose();
                    exclusive=j;
                    if (loop.flags&Cut) lane.pos=lane.end;
                    parts[j].next=state.next;
                }
            }
            if (scoreTime>=state.next && (!(loop.flags&Exclusive) || i==exclusive)) {
                if (!state.playing) {
                    state.repeats=loop.least+randomValue()%(loop.most-loop.least+1);
                    state.playing=true;
                }
                state.start=state.next;
                state.next+=uint64_t(loop.bars*bar+.5);
            }
        }
        // Silent day phases still advance in time. When the phase switches
        // or a stem is unmuted, resume at the same bar as the other stems.
        if (scoreTime>=state.start && (state.playing || state.start || !loop.delay)) {
            uint64_t elapsed=scoreTime-state.start;
            if (elapsed<lane.end && (!(loop.flags&Exclusive) || state.playing || state.start)) {
                lane.pos=unsigned(elapsed);
                desired[loop.sound]=int(cue.music*state.volume*1024);
            } else lane.pos=lane.end;
        }
    }
    scoreTime+=frames;
}
