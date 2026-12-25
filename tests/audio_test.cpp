#include "audio.hpp"
#include "room.hpp"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>

using namespace fez::audio;
static Mixer mixer, small;

static void checkCache(unsigned limit) {
    assert(small.open("build/data/audio.bin",limit));
    assert(small.fxBytes<=limit && small.fxCount<=Effects);
    if (!limit) assert(!small.fx && small.fxCount==0);
    if (limit>=1024*1024) assert(small.fxCount>0 && small.fxCount<mixer.fxCount);
    unsigned count=0;
    for (unsigned i=0;i<Effects;++i) {
        Lane a{},b{};
        a.sound=b.sound=i;
        const auto& s=mixer.sample[i];
        if (small.fxOffset[i]<small.fxBytes) {
            assert(small.fxOffset[i]+small.sample[i+1].offset-s.offset<=small.fxBytes);
            ++count;
        }
        for (a.pos=0;a.pos<s.frames;a.pos=a.decoder.end) {
            b.pos=a.pos;
            assert(mixer.fetch(a) && small.fetch(b));
            assert(a.decoder.end==b.decoder.end);
            assert(!std::memcmp(a.decoder.pcm,b.decoder.pcm,s.perBlock()*s.channels*sizeof(int16_t)));
        }
    }
    assert(count==small.fxCount);
    small.close();
    std::printf("OK: %u cached effects with %u bytes, all %u effects match block by block\n",
                count,limit,Effects);
}
int main(int argc,char** argv) {
    {
        OutputGain level{};
        int samples[512]{};
        uint16_t gains[256]{};
        level.envelope(samples,256,gains);
        assert(gains[0]==432 && gains[255]==432);
        // Both channels get the same linear boost below the limiter.
        samples[0]=8192*1024;
        samples[1]=-4096*1024;
        level.envelope(samples,256,gains);
        assert((int64_t(samples[0])*gains[0]>>18)==13824);
        assert((int64_t(samples[1])*gains[0]>>18)==-6912);
        samples[2*100+1]=-40000*1024;
        level.envelope(samples,256,gains);
        assert(gains[60]==432 && gains[99]<200 && gains[100]==181);
        assert(gains[255]>181 && gains[255]<200);
        samples[201]=0;
        for (int i=0;i<24;++i) level.envelope(samples,256,gains);
        assert(gains[255]==432);
    }
    static_assert(effectBudget(29*1024*1024)==Resident);
    assert(mixer.open("build/data/audio.bin",effectBudget(43*1024*1024)));
    assert(mixer.fxCount==Effects);
    static_assert(supportedPlans(RoomPlans) && supportedPlans(RoomPlans+2));
    static_assert(!supportedPlans(RoomPlans+1) && !supportedPlans(RoomPlans+4));
    // Older supported SD banks contain only the two plans per room.
    assert(mixer.plans==RoomPlans ||
           (mixer.plans==RoomPlans+2 && mixer.bank[Film32Plan-1].header.count>0));
    {
        assert(small.open("build/data/audio.bin",0));
        Mix silent{};
        silent.cue(Sound::Jump);
        silent.stems[unsigned(Sound::Ambience)-Effects]=1;
        silent.volumes(0,0);
        int16_t out[BufferFrames*2];
        small.render(silent,out,BufferFrames);
        small.close();
        for (auto v:out) assert(v==0);
    }
    checkCache(Resident);
    checkCache(0);
    checkCache(1024*1024+53);
    checkCache(2*1024*1024);
    {
        unsigned last=0;
        for (int i=0;i<32;++i) {
            mixer.play({Sound::CodeMachineInput,1,0,0,0});
            assert(mixer.lanes[0].rate>63200 && mixer.lanes[0].rate<67900 && mixer.lanes[0].rate!=last);
            unsigned playing=0;
            for (unsigned k=0;k<Voices;++k)
                playing+=mixer.lanes[k].sound==unsigned(Sound::CodeMachineInput) &&
                         mixer.lanes[k].pos<mixer.lanes[k].end;
            assert(playing==1);
            last=mixer.lanes[0].rate;
        }
        mixer.lanes[0].end=0;
        mixer.play({Sound::ThunderDistant2,.75f,-.5f,0,0});
        mixer.play({Sound::ThunderRumble,1,.25f,0,0});
        auto& far=mixer.lanes[0];
        auto& near=mixer.lanes[1];
        assert(far.rate>=63200 && far.rate<=67900 && far.left>far.right);
        assert(near.rate>=64400 && near.rate<=66700 && near.left<near.right);
        mixer.play({Sound::Thunder4,1,.25f,0,0});
        assert(near.sound==unsigned(Sound::Thunder4) && far.end>0);
        far.end=near.end=0;
    }
    auto score=[](unsigned room,bool first=false) -> const ScoreHeader& {
        return mixer.bank[2*room+first].header;
    };
    const auto& village=score(fez::World);
    const auto& tower=score(fez::Tower,true);
    const auto& walls=score(fez::TwoWalls);
    for (unsigned i=0;i<8;++i) {
        assert(village.notes[i]==unsigned(Sound::NoteA2)+i);
        assert(tower.notes[i]==village.notes[i]);
    }
    assert(village.chord==unsigned(Sound::ChordA) && tower.chord==village.chord);
    assert(score(fez::Tower).notes[0]==unsigned(Sound::NoteC2));
    assert(score(fez::Nature).notes[3]==unsigned(Sound::NoteG2));
    assert(score(fez::Arch).notes[3]==unsigned(Sound::NoteF2));
    assert(walls.notes[5]==unsigned(Sound::NoteC3) && walls.notes[7]==unsigned(Sound::NoteDsharp3));
    assert(walls.chord==unsigned(Sound::ChordDsharp));
    FILE* preview=nullptr;
    if (argc==2) { preview=std::fopen(argv[1],"wb"); assert(preview); }
    // Read every predictor and sample, including the last partial block.
    for (unsigned i=0;i<mixer.samples;++i) {
        auto& sample=mixer.sample[i];
        Lane lane{};
        lane.sound=i;
        unsigned peak=0;
        for (lane.pos=0;lane.pos<sample.frames;lane.pos=lane.decoder.end) {
            assert(mixer.fetch(lane));
            for (unsigned j=0;j<sample.perBlock()*sample.channels;++j) {
                unsigned v=std::abs(int(lane.decoder.pcm[j]));
                if (v>peak) peak=v;
            }
        }
        if (Sound(i)==Sound::MapAmbience || Sound(i)==Sound::CubeAmbience ||
            Sound(i)==Sound::GomezPush ||
            (Sound(i)>=Sound::HatGrab && Sound(i)<=Sound::IdleFaceFront) ||
            (Sound(i)>=Sound::TeeterBegin && Sound(i)<=Sound::TeeterMouthClose)) {
            // These GOG XNBs contain the same 5513-sample, 44.1 kHz bed
            // of dither with peak 7. GomezPush is identical to HatGrab.
            // PushPickup carries the actual crate sound and is checked below.
            assert(sample.frames>=3000 && sample.frames<=3001 && peak<=8);
        } else {
            if (peak<64) std::fprintf(stderr,"quiet %u = %u\n",i,peak);
            assert(peak>=64);
        }
    }
    int16_t output[2*400];
    unsigned stereo=0;
    for (unsigned frame=0;frame<60*360;++frame) {
        Mix m{};
        auto volume=[&](Sound s,float v) { m.stems[unsigned(s)-Effects]=v; };
        volume(Sound::Ambience,1.34f);
        if (frame<60*28) {
            volume(Sound::Bed,.68f);
            volume(Sound::Drums,.67f);
        } else volume(Sound::Departure,.67f);
        if (frame==30) m.cue(Sound::Jump,1.32f);
        if (frame==100) m.cue(Sound::Land,1.66f);
        if (frame==147) m.cue(Sound::RotateRight,1.33f,.22f);
        if (frame==220) m.cue(Sound::RotateLeft,1.33f,-.22f);
        if (frame>60*5 && frame%45==0 && frame<=60*11) {
            unsigned note=(frame/45-7)%8;
            m.cue(Sound(village.notes[note]),.89f);
        }
        if (frame==60*11) m.cue(Sound(village.chord),.85f);
        mixer.render(m,output,400);
        if (preview && frame<60*16) assert(std::fwrite(output,1,sizeof output,preview)==sizeof output);
        for (int i=0;i<400;++i) stereo+=output[2*i]!=output[2*i+1];
    }
    if (preview) std::fclose(preview);
    assert(stereo>Rate*250 && mixer.peak>4000 && mixer.clipped<Rate/8);
    // Visit every level in both directions. This exercises the sound change
    // at a doorway, the first-visit arrangements and all times of day.
    unsigned played=0;
    for (unsigned k=1;k<=mixer.plans;++k) {
        Mix m{};
        m.score.plan=k;
        m.score.ambience=m.score.music=.7f;
        for (unsigned frame=0;frame<240;++frame) {
            m.score.hour=float(frame/10);
            m.score.elevation=frame*.5f;
            mixer.render(m,output,400);
            assert(mixer.currentPlan==k);
            for (auto v:output) played+=v!=0;
        }
    }
    assert(mixer.errors==0 && played>0);
    std::printf("OK: %u SFX, %u music/ambience stems, %u arrangements, 6 min stream, peak %u, %u samples limited\n",
                Effects,mixer.samples-Effects,mixer.plans,mixer.peak,mixer.clipped);
    mixer.close();
}
