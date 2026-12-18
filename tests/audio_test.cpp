#include "audio.hpp"
#include "room.hpp"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cmath>

using namespace fez::audio;
static Mixer mixer;
int main(int argc,char** argv) {
    assert(mixer.open("build/data/audio.bin"));
    assert(mixer.plans==fez::LocationCount*2);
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
            (Sound(i)>=Sound::HatGrab && Sound(i)<=Sound::IdleFaceFront) ||
            (Sound(i)>=Sound::TeeterBegin && Sound(i)<=Sound::TeeterMouthClose)) {
            // These GOG XNBs contain the same 5513-sample, 44.1 kHz bed
            // of dither with peak 7. Check the quiet source stayed quiet.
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
