// Decode the optional diagnostic recording from the 3DS build. The host
// replays exactly the audio calls that correspond to captured frames.
#include "audio.hpp"
#include "film.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>

using namespace fez::audio;
static Mixer mixer;
static capture::View view;
using capture::require;

static void eye(FILE* input,FILE* output) {
    view.read(input,!output);
    if (output) require(std::fwrite(view.video,1,sizeof view.video,output)==sizeof view.video,"Video write");
}

int main(int argc,char** argv) {
    require(argc==5 || argc==6,"film input.fzm audio.bin pcm.s16le packed.bgr|--sound|--video [ticks]");
    unsigned long limit=0;
    if (argc==6) {
        char* end=nullptr;
        limit=std::strtoul(argv[5],&end,10);
        require(end && *end==0 && limit>0 && limit<UINT32_MAX,"Invalid tick count");
    }
    FILE *f=std::fopen(argv[1],"rb");
    uint32_t header[4]{};
    constexpr unsigned addedBytes=(Tracks-LegacyTracks)*sizeof(float);
    require(f && std::fread(header,4,4,f)==4 &&
            (header[0]==0x314d5a46 || header[0]==0x324d5a46) &&
            (header[3]==sizeof(Mix) || header[3]==sizeof(Mix)-addedBytes),
            "Wrong diagnostic capture");
    const unsigned stride=header[0]==0x324d5a46 ? 1u : 2u;
    unsigned long start=0;
    if (const char* text=std::getenv("FEZ_START")) {
        char* end=nullptr;
        start=std::strtoul(text,&end,10);
        require(end && end!=text && !*end && start<UINT32_MAX && start%stride==0 &&
                (!limit || start<limit),"Invalid first tick or capture alignment");
    }
    unsigned rate=header[1], eyes=header[2], frame=0;
    require((rate==400 || rate==408) && (eyes==1 || eyes==2),"Invalid timing");
    const bool soundOnly=!std::strcmp(argv[4],"--sound");
    const bool videoOnly=!std::strcmp(argv[4],"--video");
    const char* which=std::getenv("FEZ_EYE");
    unsigned first=0,last=eyes;
    if (videoOnly && which && !std::strcmp(which,"left")) last=1;
    if (videoOnly && which && !std::strcmp(which,"right")) first=1;
    require(first<last,"Right eye missing");
    if (!videoOnly) require(mixer.open(argv[2]),"Missing original sound bank");
    FILE *audio=videoOnly ? nullptr : std::fopen(argv[3],"wb");
    FILE *out=soundOnly ? nullptr : videoOnly ? stdout : std::fopen(argv[4],"wb");
    require((videoOnly || audio) && (soundOnly || out),"Output files");
    int16_t pcm[408*2];
    while (!limit || frame<limit) {
        Mix m{};
        size_t n=std::fread(&m,1,header[3],f);
        if (!n && std::feof(f)) {
            require(!limit,"Recording shorter than requested");
            break;
        }
        require(n==header[3],"Truncated audio frame");
        if (n<sizeof(m)) {
            auto* p=reinterpret_cast<unsigned char*>(&m)+sizeof(float)*LegacyTracks;
            std::memmove(p+addedBytes,p,n-sizeof(float)*LegacyTracks);
            std::memset(p,0,addedBytes);
            m.fall=0;
        }
        require(m.count<=12,"Invalid audio frame");
        if (n<sizeof(m)) for (unsigned i=0;i<m.count;++i) {
            auto& e=m.events[i];
            unsigned id=unsigned(e.sound);
            require(id<LegacyEffects+LegacyTracks,"Invalid legacy sound");
            if (id>=LegacyEffects) e.sound=Sound(id+Effects-LegacyEffects);
        }
        for (auto v:m.stems) require(v>=0 && v<10,"Invalid gain");
        if (!(frame%stride)) for (unsigned i=0;i<eyes;++i)
            eye(f,frame>=start && i>=first && i<last ? out : nullptr);
        if (videoOnly) { ++frame; continue; }
        unsigned peak=mixer.peak;
        mixer.render(m,pcm,rate);
        if (mixer.peak>peak && mixer.peak>31000) {
            std::fprintf(stderr,"%.3fs: peak %u, active voices",frame*rate/24000.,mixer.peak);
            for (auto& lane:mixer.lanes)
                if (lane.pos<lane.end && lane.left) std::fprintf(stderr," %u=%d",lane.sound,lane.left);
            std::fputc('\n',stderr);
        }
        // Keep the music and loops in sync on extracts. Only discard
        // earlier samples after the mixer has consumed their commands.
        if (frame>=start) require(std::fwrite(pcm,4,rate,audio)==rate,"Audio write");
        ++frame;
    }
    require((!audio || !std::fclose(audio)) && (!out || !std::fclose(out)) && !std::fclose(f),"Close");
    if (videoOnly) return 0;
    require(!mixer.errors && frame>start && mixer.peak>0,"Mixer failure or empty capture");
    frame-=unsigned(start);
    std::printf("%u frames at 24000/%u, %u eye(s), %.3f seconds, peak %u, %u limited\n",
                (frame+stride-1)/stride,rate*stride,eyes,frame*rate/24000.,mixer.peak,mixer.clipped);
    mixer.close();
}
