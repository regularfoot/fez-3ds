#pragma once
#include <stdint.h>
#include <stdio.h>
#include <math.h>

namespace fez { struct Game; }
namespace fez::audio {
enum class Sound : uint16_t {
#define SFX(id, path, length) id,
#define BGM(id, path, length) id,
#include "sounds.inc"
#undef SFX
#undef BGM
    Count
};
constexpr unsigned Rate=24000, BufferFrames=384, Block=512, Effects=unsigned(Sound::Ambience),
                   Total=unsigned(Sound::Count), Tracks=Total-Effects, Voices=10;
// First FZA3 revision, before metal contacts and the three sewer loops.
constexpr unsigned LegacyEffects=unsigned(Sound::Metal1),
                   LegacyTracks=unsigned(Sound::SewageBubbling)-Effects;
constexpr unsigned Resident=8*1024*1024;
// Large application profiles can keep the entire effects bank resident.
// The mixer still checks the actual allocation and falls back to streaming.
constexpr unsigned ExtendedResident=12*1024*1024;
constexpr unsigned effectBudget(unsigned heap) {
    return heap>=40*1024*1024 ? ExtendedResident : Resident;
}
static_assert(Resident%Block==0);
constexpr unsigned MaxSamples=473, MaxPlans=384, MaxParts=32, StreamPages=24;
struct ScoreCue {
    unsigned plan=0;
    float hour=12, elevation=0, music=0, ambience=0;
};
struct LoopSpec {
    uint16_t sound, bars, delay, least, most, early, late;
    uint8_t phases,flags;
    float threshold,fade;
};
struct ScoreHeader {
    uint16_t id,tempo,meter,count,orderSize,random;
    uint8_t order[24];
    uint16_t notes[8],chord;
};
static_assert(sizeof(LoopSpec)==24 && sizeof(ScoreHeader)==54,"music bank layout");
struct ScorePlan { ScoreHeader header; LoopSpec parts[MaxParts]; };
struct PartState {
    uint64_t next=0, start=0;
    unsigned repeats=0;
    bool playing=false;
    float volume=0;
};
struct Sample {
    uint32_t offset, frames, channels;
    float gain;
    unsigned perBlock() const { return Block*2/channels-7; }
    unsigned bytes() const { return Block*((frames+perBlock()-1)/perBlock()); }
};
inline float attenuation(float dx,float dy) {
    float square=dx*dx+dy*dy;
    return square<=100 ? 1.f-.004f*square : 3.f/(sqrtf(square)-5.f);
}
// FZM used a 32-bit sample number. Its upper half was always zero, so
// old recordings retain unity pitch. The new field uses Q14 octaves.
struct Event {
    Sound sound;
    int16_t pitch;
    float level, pan;
    unsigned length, skip;
    constexpr Event(Sound id={},float volume=0,float balance=0,unsigned duration=0,
                    unsigned start=0,int16_t octaves=0)
        : sound(id),pitch(octaves),level(volume),pan(balance),length(duration),skip(start) {}
};
static_assert(sizeof(Event)==20,"FZM event layout");
struct Mix {
    float stems[Tracks]{};
    ScoreCue score{};
    bool quietVoice=false;
    int8_t forkPan=0; // Discrete left/right motor, in the FZM record's padding.
    uint16_t fall=0; // Q10 volume in the final two bytes of FZM padding.
    unsigned count=0;
    Event events[12]{};
    void cue(Sound sound,float level=1,float pan=0,unsigned length=0,unsigned skip=0,int16_t pitch=0);
    void volumes(float sound,float music);
    unsigned enqueue(const Mix& frame);
};
struct Mixer;
struct Listener {
    unsigned letterInk=0, gripSurface=0;
    int page=-1, climbing=-1, hanging=-1, direction=0;
    unsigned act=0, clip=0, cel=~0u, phase=0, falls=0, contacts=0;
    unsigned reward=0, menu=0, choice=0, mailSegment=0, scroll=0, chime=0;
    bool inserted=false;
    unsigned screen=0,cue=0,logoPulse=0;
    int zoom=2;
    float screenTime=0,actTime=0,poseTime=0;
    float treasureVolume=1, waterFade=0;
    float dotX=0,dotY=0,dotZ=0,moveVolume=0,moveTail=0;
    bool dotMoving=false;
    unsigned location=~0u,plan=0;
    bool reboot=false;
    bool tail=false, preview=false;
    unsigned gateLights=0,gateFades=0;
    unsigned warpPhase=0,worldSequence=0;
    float stroke=0, lastY=0, orbit=0;
    bool onVine=false, leftStep=false;
    bool ground=true, fez=false, active=false, left=false;
    void update(Mix& msg,const Game& g,const Mixer& mixer,float inspect,float dt,bool intermediate=false);
};
struct Decoder {
    uint32_t start=0, end=0;
    int16_t pcm[1024]{};
};
struct Lane {
    Decoder decoder;
    unsigned pos=0, end=0, sound=0;
    unsigned rate=65536,fraction=0;
    int left=0, right=0;
    bool voice=false;
};
struct Stream {
    uint8_t bytes[16384];
    unsigned first=0, end=0, stamp=0, requested=0;
    bool read(FILE* file);
};
// Gain shared by both channels, with up to 1 ms look-ahead inside the
// existing decoder block. No extra buffering or shift in cue timing.
struct OutputGain {
    // Q8 gain, 20% above the original 360. Preserve the peak ceiling
    // and the limiter timing as the available gain range changes.
    static constexpr int normal=432, floorGain=181, target=27000;
    static constexpr int range=normal-floorGain;
    static constexpr int attack=(range+Rate/1000-1)/(Rate/1000);
    static constexpr int ramp=(Rate*240/1000+range/2)/range;
    int current=normal*ramp;
    void envelope(const int* stereo,unsigned n,uint16_t* gain) {
        int ceiling=normal;
        for (unsigned i=n;i--;) {
            int l=stereo[2*i],r=stereo[2*i+1];
            unsigned a=l<0 ? 0u-unsigned(l) : unsigned(l);
            unsigned b=r<0 ? 0u-unsigned(r) : unsigned(r);
            unsigned high=a>b ? a : b;
            // Shift Q10 sums to Q8 before dividing to stay in 32 bits.
            if (high>unsigned((int64_t(target)<<18)/normal)) {
                int safe=int((unsigned(target)<<16)/(high>>2));
                if (safe<ceiling) ceiling=safe<floorGain ? floorGain : safe;
            }
            gain[i]=uint16_t(ceiling);
            if (ceiling<normal) {
                ceiling+=attack;
                if (ceiling>normal) ceiling=normal;
            }
        }
        // Return to full gain over ~240 ms after a loud transient.
        for (unsigned i=0;i<n;++i) {
            if (current<normal*ramp) ++current;
            if (current>gain[i]*ramp) current=gain[i]*ramp;
            gain[i]=uint16_t(current/ramp);
        }
    }
};

struct Mixer {
    OutputGain gain{};
    Sample sample[MaxSamples]{};
    FILE* file=nullptr;
    uint8_t* fx=nullptr;
    unsigned fxOffset[Effects]{}, fxBytes=0, fxCount=0;
    Lane lanes[Voices+MaxSamples-Effects+1]{}; // Last active lane loops FallThroughAir.
    Stream cache[StreamPages]{};
    unsigned cacheClock=0,pageReads=0;
    unsigned samples=0,plans=0,currentPlan=0,seed=1;
    ScoreCue lastCue{};
    ScorePlan bank[MaxPlans]{};
    PartState parts[MaxParts]{};
    uint64_t scoreTime=0;
    double bar=0;
    unsigned exclusive=MaxParts,order=0;
    int desired[MaxSamples]{};
    bool oneShot[MaxSamples]{};
    unsigned started[Effects]{}, errors=0, peak=0, clipped=0;
    bool loadScore(unsigned bytes,unsigned fileEffects);
    void updateScore(const ScoreCue& cue,unsigned frames);
    unsigned randomValue();
    bool open(const char* path,unsigned budget=Resident);
    void close();
    void play(const Event& e);
    Stream* cached(unsigned address);
    Stream* reserve(const Sample& s,unsigned block);
    Stream* publish(Stream* page,bool loaded);
    Stream* nextPage(unsigned destination=0);
    bool prefetch(unsigned destination=0);
    bool fetch(Lane& lane);
    void render(const Mix& msg,int16_t* output,unsigned frames);
};
unsigned transitionPlan(const Game& game);
bool start(bool probe);
void syncCrystals(Game& game);
void update(const Game& g,float inspect,float dt,bool intermediate=false);
void report(FILE* out);
void stop();
} // namespace fez::audio
