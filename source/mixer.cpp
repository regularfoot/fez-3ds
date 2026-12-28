#include "audio.hpp"
#include "room.hpp"
#include <stdlib.h>
#include <string.h>
#include <math.h>

namespace fez::audio {
namespace {
constexpr int steps[]={
    7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,
    97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,
    724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,
    3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,
    15289,16818,18500,20350,22385,24623,27086,29794,32767
};
constexpr int shift[]={-1,-1,-1,-1,2,4,6,8};
int clamp(int x,int a,int b) { return x<a ? a : x>b ? b : x; }

// IMA WAV stores a predictor for each channel followed by groups of eight
// samples per channel. Blocks are independent, including after a loop/seek.
bool decode(const uint8_t* p, unsigned channels, int16_t* out) {
    for (unsigned c=0;c<channels;++c) {
        int value=int16_t(p[c*4]|(p[c*4+1]<<8)), index=p[c*4+2];
        if (index>88) return false;
        int16_t* dst=out+c;
        *dst=value;
        const uint8_t* src=p+channels*4+c*4;
        for (unsigned n=0;n<Block/(4*channels)-1;++n,src+=channels*4) {
            for (unsigned i=0;i<8;++i) {
                unsigned code=(src[i/2]>>((i&1)*4))&15;
                int delta=steps[index]*int((code&7)*2+1)>>3;
                value=clamp(value+(code&8 ? -delta : delta),-32768,32767);
                index=clamp(index+shift[code&7],0,88);
                dst+=channels;
                *dst=int16_t(value);
            }
        }
    }
    return true;
}
}

#include "score.inc"

bool Mixer::open(const char* path,unsigned budget) {
    gain={};
    file=fopen(path,"rb");
    if (!file) return false;
    uint32_t header[7];
    if (fread(header,sizeof header,1,file)!=1 || memcmp(header,"FZA3",4) ||
        header[1]!=Rate) return false;
    const unsigned fileEffects=header[2];
    const unsigned fixed=header[3];
    bool legacy=fileEffects==LegacyEffects && fixed==LegacyEffects+LegacyTracks;
    if ((!legacy && (fileEffects!=Effects || fixed!=Total)) ||
        header[4]<fixed || header[4]>MaxSamples-(Total-fixed) ||
        header[5]>MaxPlans || !supportedPlans(header[5])) return false;
    samples=header[4];
    plans=header[5];
    if (fread(sample,sizeof(Sample),samples,file)!=samples || !loadScore(header[6],fileEffects) ||
        fseek(file,0,SEEK_END)!=0) return false;
    long size=ftell(file);
    if (size<=0 || size>256*1024*1024) return false;
    unsigned next=(sizeof header+sizeof(Sample)*samples+header[6]+Block-1)/Block*Block;
    for (unsigned i=0;i<samples;++i) {
        const auto& s=sample[i];
        if ((s.channels!=1 && (i<fileEffects || s.channels!=2)) || !s.frames || s.frames>Rate*1800 ||
            s.offset!=next || !(s.gain>=0 && s.gain<=4)) return false;
        next+=s.bytes();
        if (next>unsigned(size)) return false;
    }
    if (next!=unsigned(size)) return false;
    // The full world can leave less than 8 MiB on an Old 3DS. Reserve
    // headroom for DSP setup, the worker and subsequent file operations.
    // The page cache can also play every effect with zero preload space.
    unsigned bytes=sample[fileEffects].offset-sample[0].offset;
    if (bytes>ExtendedResident) bytes=ExtendedResident;
    if (bytes>budget) bytes=budget;
    bytes-=bytes%Block;
    fxBytes=fxCount=0;
    memset(fxOffset,0xff,sizeof fxOffset);
    if (bytes) {
        if (void* headroom=malloc(1024*1024)) {
            constexpr unsigned step=256*1024;
            while (bytes) {
                fx=(uint8_t*)malloc(bytes);
                if (fx) break;
                bytes=(bytes-1)/step*step;
            }
            free(headroom);
        } else bytes=0;
    }
    // Fit complete short effects first. Keep the sample table and all
    // ADPCM blocks intact, including those played from the SD stream.
    while (bytes-fxBytes>=Block) {
        unsigned chosen=fileEffects,length=~0u;
        for (unsigned i=0;i<fileEffects;++i) {
            unsigned n=sample[i+1].offset-sample[i].offset;
            if (fxOffset[i]==~0u && n<length) { chosen=i; length=n; }
        }
        if (chosen==fileEffects || length>bytes-fxBytes) break;
        fxOffset[chosen]=fxBytes;
        fxBytes+=length;
        ++fxCount;
    }
    // Read in file order so adjacent effects require only one seek.
    unsigned cursor=0;
    for (unsigned i=0;i<fileEffects;++i) {
        if (fxOffset[i]==~0u) continue;
        unsigned at=sample[i].offset, n=sample[i+1].offset-at;
        if ((cursor!=at && fseek(file,at,SEEK_SET)!=0) || fread(fx+fxOffset[i],1,n,file)!=n)
            return false;
        cursor=at+n;
    }
    // Keep old SD packs playable. Insert silent stream slots before the
    // level-specific tracks and use stone for the missing metal variants.
    if (legacy) {
        memmove(sample+Total,sample+fixed,(samples-fixed)*sizeof(Sample));
        memmove(sample+Effects,sample+fileEffects,LegacyTracks*sizeof(Sample));
        samples+=Total-fixed;
        for (unsigned i=Effects+LegacyTracks;i<Total;++i) {
            sample[i]=sample[Effects];
            sample[i].gain=0;
        }
        for (unsigned i=fileEffects;i<Effects;++i) {
            unsigned stone=unsigned(Sound::Stone1)+(i-fileEffects)%3;
            sample[i]=sample[stone];
            fxOffset[i]=fxOffset[stone];
            if (fxOffset[i]<fxBytes) ++fxCount;
        }
    }
    auto& wind=lanes[Voices+samples-Effects];
    wind.sound=unsigned(Sound::FallThroughAir);
    wind.end=sample[wind.sound].frames;
    wind.left=wind.right=wind.pos=wind.decoder.end=0;
    currentPlan=0;
    lastCue={};
    cacheClock=pageReads=0;
    for (auto& buf:cache) buf.first=buf.end=buf.stamp=buf.requested=0;
    for (unsigned i=0;i<samples-Effects;++i) {
        auto& lane=lanes[Voices+i];
        lane.left=lane.right=lane.pos=lane.decoder.end=0;
        lane.sound=Effects+i;
        lane.end=sample[Effects+i].frames;
    }
    return true;
}

void Mixer::close() {
    if (file) fclose(file);
    file=nullptr;
    free(fx);
    fx=nullptr;
}

Stream* Mixer::cached(unsigned address) {
    for (auto& page:cache)
        if (address>=page.first && address<page.end) return &page;
    return nullptr;
}

Stream* Mixer::reserve(const Sample& s,unsigned block) {
    if (!file || !s.channels) return nullptr;
    unsigned bytes=s.bytes();
    if (block>=bytes/Block) return nullptr;
    Stream* page=nullptr;
    for (auto& slot:cache)
        if (!slot.requested && (!page || slot.stamp<page->stamp)) page=&slot;
    if (!page) return nullptr;
    bytes-=Block*block;
    if (bytes>sizeof page->bytes) bytes=sizeof page->bytes;
    // Hide the old range and pin the slot until the mixer publishes it.
    page->first=s.offset+Block*block;
    page->end=page->stamp=0;
    page->requested=bytes;
    return page;
}

bool Stream::read(FILE* input) {
    return requested && fseek(input,first,SEEK_SET)==0 &&
           fread(bytes,1,requested,input)==requested;
}

Stream* Mixer::publish(Stream* page,bool loaded) {
    unsigned bytes=page->requested;
    page->requested=0;
    if (!loaded) return nullptr;
    ++pageReads;
    // A late background read may have been overtaken by a demand read.
    if (auto* hit=cached(page->first)) return hit;
    page->end=page->first+bytes;
    page->stamp=++cacheClock;
    return page;
}

Stream* Mixer::nextPage(unsigned destination) {
    // Stereo streams consume 16 KiB in 673 ms. Several loops can reach
    // their page boundary together. Read just the most urgent page while
    // the DSP queue is full, leaving playback and decoder cursors alone.
    constexpr unsigned lead=Rate/2;
    const Sample* next=nullptr;
    unsigned best=lead+1,block=0,active=0;
    for (unsigned i=Effects;i<samples;++i) {
        const auto& lane=lanes[Voices+i-Effects];
        if (!lane.left || !lane.end) continue;
        if (++active>StreamPages/2) return nullptr;
        const auto& s=sample[i];
        // The last page may contain only a few milliseconds. Schedule
        // the wrap by the sample deadline even before we enter that page.
        if (!oneShot[i] && lane.pos<=lane.end && lane.end-lane.pos<best && !cached(s.offset)) {
            next=&s;
            best=lane.end-lane.pos;
            block=0;
        }
        if (lane.pos>=lane.end) continue;
        unsigned stride=s.perBlock(),at=lane.pos/stride,remaining=0;
        if (auto* page=cached(s.offset+at*Block)) {
            at=(page->end-s.offset)/Block;
            unsigned end=at*stride;
            if (end>=lane.end) continue;
            remaining=end-lane.pos;
            if (remaining>=best || cached(s.offset+at*Block)) continue;
        }
        next=&s;
        block=at;
        best=remaining;
    }
    // A scheduled stem can seek back to block zero before its file
    // ends. Look at the clock without consuming any random decisions.
    if (currentPlan && lastCue.music>0) {
        const auto& p=bank[currentPlan-1];
        for (unsigned j=0;j<p.header.count;++j) {
            const auto& part=p.parts[j];
            const auto& state=parts[j];
            if ((part.flags&(AmbiencePart|Muted)) || !state.volume ||
                ((part.flags&Exclusive) && j!=exclusive) ||
                (state.playing && state.repeats==1 && part.early)) continue;
            auto until=state.next>scoreTime ? state.next-scoreTime : 0;
            if (until>=best || cached(sample[part.sound].offset)) continue;
            next=&sample[part.sound];
            block=0;
            best=unsigned(until);
        }
    }
    if (next) return reserve(*next,block);
    // Use the door animation to warm the arriving room. A shared song
    // continues at its existing clock, even on tracks muted in this room.
    if (!destination || destination>plans || destination==currentPlan) return nullptr;
    const auto& p=bank[destination-1];
    bool same=currentPlan && p.header.id && p.header.id==bank[currentPlan-1].header.id;
    for (unsigned j=0;j<p.header.count;++j) {
        const auto& part=p.parts[j];
        bool ambient=part.flags&AmbiencePart;
        if ((part.flags&Muted) || !(part.phases&phaseMask(lastCue.hour,ambient)) ||
            !(ambient ? lastCue.ambience : lastCue.music)) continue;
        if (++active>StreamPages/2) break;
        const auto& s=sample[part.sound];
        const auto& lane=lanes[Voices+part.sound-Effects];
        unsigned pos=(same || ambient) && lane.pos<lane.end ? lane.pos : 0;
        unsigned stride=s.perBlock(),start=pos/stride;
        auto* page=cached(s.offset+start*Block);
        if (!page) return reserve(s,start);
        // A muted stem of the same song advances all through the door
        // animation. Its current page can end just as it becomes audible.
        if (same && !ambient && lane.pos<lane.end) {
            unsigned at=(page->end-s.offset)/Block;
            if (at*stride<lane.end && at*stride-pos<=lead && !cached(page->end))
                return reserve(s,at);
        }
    }
    return nullptr;
}

bool Mixer::prefetch(unsigned destination) {
    auto* page=nextPage(destination);
    return page && publish(page,page->read(file));
}

bool Mixer::fetch(Lane& lane) {
    auto& d=lane.decoder;
    if (lane.pos>=d.start && lane.pos<d.end) return true;
    const auto& s=sample[lane.sound];
    unsigned block=lane.pos/s.perBlock();
    unsigned address=s.offset+Block*block;
    const uint8_t* bytes;
    if (lane.sound<Effects && fxOffset[lane.sound]<fxBytes)
        bytes=fx+fxOffset[lane.sound]+Block*block;
    else {
        auto* page=cached(address);
        if (page) page->stamp=++cacheClock;
        else {
            page=reserve(s,block);
            if (!page) return false;
            page=publish(page,page->read(file));
            if (!page) return false;
        }
        bytes=page->bytes+(address-page->first);
    }
    if (!decode(bytes,s.channels,d.pcm)) return false;
    d.start=block*s.perBlock();
    d.end=d.start+s.perBlock();
    return true;
}

void Mix::volumes(float sound,float music) {
    // Looping effects live in the streaming part of the bank too. Their
    // level follows Sound Effects, including the voices and the tuning forks.
    static constexpr bool effect[]={
#define SFX(id, path, length)
#define BGM(id, path, length) path[0]=='@' || unsigned(Sound::id)<=unsigned(Sound::Core),
#include "sounds.inc"
#undef SFX
#undef BGM
    };
    static_assert(sizeof(effect)/sizeof(*effect)==Tracks);
    sound*=sound;
    music*=music;
    for (unsigned i=0;i<Tracks;++i) stems[i]*=effect[i] ? sound : music;
    fall=uint16_t(fall*sound);
    score.music*=music;
    score.ambience*=sound;
    for (unsigned i=0;i<count;++i)
        events[i].level*=events[i].sound==Sound::Solo ? music : sound;
}

unsigned Mix::enqueue(const Mix& frame) {
    // A worker buffer can span several game frames. Persistent controls
    // use the newest value, one-shot events must survive until consumed.
    memcpy(stems,frame.stems,sizeof(stems));
    score=frame.score;
    forkPan=frame.forkPan;
    fall=frame.fall;
    quietVoice|=frame.quietVoice;
    unsigned i=0;
    while (i<frame.count && count<sizeof(events)/sizeof(*events))
        events[count++]=frame.events[i++];
    return frame.count-i;
}

void Mix::cue(Sound sound,float level,float pan,unsigned length,unsigned skip,int16_t pitch) {
    if (count<12 && unsigned(sound)<Total)
        events[count++]={sound,level,pan,length*Rate/1000,skip*Rate/1000,pitch};
}

void Mixer::play(const Event& e) {
    unsigned id=unsigned(e.sound);
    if (id>=Total) return;
    if (e.sound>=Sound::Thunder1 && e.sound<=Sound::Thunder4)
        for (unsigned i=0;i<Voices;++i) if (lanes[i].sound==unsigned(Sound::ThunderRumble)) lanes[i].end=0;
    if (e.sound==Sound::HardLand || e.sound==Sound::Respawn)
        for (auto& lane:lanes) if (lane.sound==unsigned(Sound::Air)) lane.end=0;
    if (e.sound==Sound::CodeMachineInput || e.sound==Sound::ThunderRumble)
        for (unsigned i=0;i<Voices;++i) if (lanes[i].sound==id) lanes[i].end=0;
    Lane* next=nullptr;
    for (unsigned i=0;i<Voices;++i) {
        auto& l=lanes[i];
        if (l.end<=l.pos) { next=&l; break; }
        if (!next || l.left+l.right<next->left+next->right) next=&l;
    }
    auto& l=*next;
    const auto& s=sample[id];
    if (id<Effects) ++started[id];
    l.sound=id;
    l.rate=e.pitch ? unsigned(65536*exp2f(e.pitch/16384.f)+.5f) : 65536;
    l.fraction=0;
    // Keep pitch on the voice. Distant thunder can outlive a close strike.
    bool storm=e.sound>=Sound::Thunder1 && e.sound<=Sound::ThunderRumble;
    bool blast=e.sound==Sound::BombExplode || e.sound==Sound::TntExplode;
    if (storm || blast || e.sound==Sound::CodeMachineInput) {
        float range=blast || (storm && (e.sound<Sound::ThunderDistant1 || e.sound==Sound::ThunderRumble))
                    ? .05f : .1f;
        unsigned phase=started[id]*2654435769u;
        l.rate=unsigned(65536*exp2f(range*(float(phase>>16)/65535-.5f))+.5f);
    }
    l.pos=e.skip<s.frames ? e.skip : 0;
    l.end=e.length && e.length<s.frames-l.pos ? l.pos+e.length : s.frames;
    l.decoder.end=0;
    l.voice=id>=unsigned(Sound::Geezer) && id<=unsigned(Sound::DotVoice);
    float gain=1024*fminf(1.f,e.level*s.gain);
    l.left=int(gain*(1-fmaxf(0,e.pan)));
    l.right=int(gain*(1+fminf(0,e.pan)));
}

void Mixer::render(const Mix& msg,int16_t* out,unsigned frames) {
    lastCue=msg.score;
    if (msg.quietVoice)
        for (unsigned i=0;i<Voices;++i) {
            auto& lane=lanes[i];
            if (lane.voice && lane.end>lane.pos+240) lane.end=lane.pos+240;
        }
    for (unsigned i=0;i<msg.count;++i) play(msg.events[i]);
    // Use FEZ's simultaneous-emitter gain curve for chained blasts. Keep
    // each detonation's position, pitch and tail on its own voice.
    auto blast=[](const Lane& l) {
        return l.pos<l.end && (l.sound==unsigned(Sound::BombExplode) ||
                               l.sound==unsigned(Sound::TntExplode));
    };
    unsigned blasts=0;
    for (unsigned i=0;i<Voices;++i) blasts+=blast(lanes[i]);
    float weight=blasts>1 ? (2.f-1.f/blasts)/blasts : 1;
    while (frames) {
        constexpr unsigned chunk=256;
        unsigned n=frames<chunk ? frames : chunk;
        int sum[chunk*2]={};
        updateScore(msg.score,n);
        const unsigned wind=Voices+samples-Effects;
        for (unsigned i=0;i<=wind;++i) {
            auto& l=lanes[i];
            bool stream=i>=Voices;
            int target=0;
            if (i==wind) {
                if (!msg.fall && !l.left) { l.pos=0; continue; }
                target=int(msg.fall*sample[l.sound].gain);
            } else if (stream) {
                target=desired[l.sound];
                // Looped effects use the same SoundLevels as one-shot
                // effects. Actual music files are packed at unity gain.
                if (l.sound<Total) target+=int(msg.stems[i-Voices]*sample[l.sound].gain*1024);
                if (!target && !l.left) continue;
            } else if (l.pos>=l.end) continue;
            unsigned channels=sample[l.sound].channels;
            int fxLeft=l.left,fxRight=l.right;
            if (!stream && blast(l) && blasts>1) {
                fxLeft=int(l.left*weight);
                fxRight=int(l.right*weight);
            }
            unsigned written=0;
            while (written<n) {
                if (l.pos>=l.end) {
                    if (!stream || oneShot[l.sound]) {
                        if (stream) l.left=l.right=0;
                        break;
                    }
                    l.pos=0;
                }
                if (!fetch(l)) { ++errors; break; }
                if (l.rate!=65536) {
                    const auto* at=l.decoder.pcm+(l.pos-l.decoder.start)*channels;
                    auto value=[&](unsigned channel) {
                        int a=at[channel];
                        int b=l.pos+1<l.decoder.end && l.pos+1<l.end ? at[channel+channels] : a;
                        int v=a+(b-a)*int(l.fraction>>1)/32768;
                        unsigned tail=l.end-l.pos;
                        return tail<240 ? v*int(tail)/240 : v;
                    };
                    sum[written*2]+=fxLeft*value(0);
                    sum[written*2+1]+=fxRight*value(channels-1);
                    ++written;
                    l.fraction+=l.rate;
                    l.pos+=l.fraction>>16;
                    l.fraction&=65535;
                    continue;
                }
                unsigned count=n-written;
                if (count>l.decoder.end-l.pos) count=l.decoder.end-l.pos;
                if (count>l.end-l.pos) count=l.end-l.pos;
                const auto* src=l.decoder.pcm+(l.pos-l.decoder.start)*channels;
                // Fade the fall loop in about 100 ms. Keep music ramps independent.
                int ramp=i==wind ? 4 : 1;
                for (unsigned j=0;j<count;++j) {
                    if (stream && (j&7)==0) l.right=l.left+=clamp(target-l.left,-ramp,ramp);
                    int left=stream ? l.left : fxLeft, right=stream ? l.right : fxRight;
                    if (l.sound==unsigned(Sound::ForkRumble)) {
                        if (msg.forkPan>0) left=0;
                        if (msg.forkPan<0) right=0;
                    }
                    unsigned remaining=l.end-l.pos-j;
                    if (remaining<240) {
                        left=left*int(remaining)/240;
                        right=right*int(remaining)/240;
                    }
                    sum[(written+j)*2]+=left*src[0];
                    sum[(written+j)*2+1]+=right*src[channels-1];
                    src+=channels;
                }
                written+=count;
                l.pos+=count;
            }
        }
        uint16_t gains[chunk];
        gain.envelope(sum,n,gains);
        for (unsigned j=0;j<2*n;++j) {
            int value=int((int64_t(sum[j])*gains[j/2])>>18);
            unsigned magnitude=unsigned(abs(value));
            if (magnitude>peak) peak=magnitude;
            if (magnitude>32767) ++clipped;
            // Keep normal signals linear and roll off overlapping loud events.
            if (magnitude>26000) {
                int extra=int(magnitude)-26000;
                int limited=26000+int(int64_t(extra)*6700/(extra+6700));
                value=value<0 ? -limited : limited;
            }
            *out++=int16_t(value);
        }
        frames-=n;
    }
}
} // namespace fez::audio
