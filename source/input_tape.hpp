#pragma once
// Diagnostic input only. Read one page ahead of the previous LCD sample.
// Keep the application heap independent of the duration of a playthrough.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace fez::probe {
struct InputTape {
    // A console can be put to sleep or the game can be closed between
    // visits to the clock tower. The high bit encodes elapsed real minutes
    // on a neutral sample. No wall clock or game timer is written.
    static constexpr unsigned Suspend=0x8000, Week=7*24*60;
    struct Step {
        uint16_t held,capture;
        unsigned buttons() const { return (held&Suspend) ? 0u : (held&0x4fffu); }
        unsigned slept() const {
            unsigned minutes=held&~Suspend;
            return (held&Suspend) && minutes<=Week ? minutes*60u : 0u;
        }
    };
    static_assert(sizeof(Step)==4);
    static constexpr unsigned Capacity=2048,Limit=1800000;
    Step data[Capacity]{},last{};
    unsigned begin=0,count=0,total=0;
    unsigned version=0;
    FILE* input=nullptr;
    bool failed=false;

    void close() {
        if (input) fclose(input);
        input=nullptr;
    }
    bool open(const char* name) {
        close();
        failed=false;
        begin=count=version=total=0;
        input=fopen(name,"rb");
        if (!input) return false;
        char magic[4];
        uint32_t length=0;
        if (fread(magic,1,4,input)!=4 || memcmp(magic,"FZK",3) ||
            magic[3]<'1' || magic[3]>'3' || fread(&length,4,1,input)!=1 ||
            !length || length>Limit || fseek(input,0,SEEK_END) ||
            ftell(input)!=long(8+length*sizeof(Step)) || fseek(input,8,SEEK_SET)) {
            close();
            return false;
        }
        version=unsigned(magic[3]-'0');
        total=length;
        (*this)[0];
        return !failed;
    }
    // Each capture needs warm-up, the two real LCD transfers and one
    // extra frame for the delayed top screen. Don't prefetch into a new
    // page before the previous tick has been sampled.
    bool drawWindow(unsigned frame) {
        constexpr unsigned warmup=12;
        if (failed || frame<=warmup || frame+warmup>=total) return true;
        if (frame<begin || frame+warmup>=begin+count || (*this)[frame-1].capture) return true;
        for (unsigned i=0;i<=warmup;++i) if (data[frame-begin+i].capture) return true;
        return false;
    }
    Step operator[](unsigned frame) {
        if (failed || frame>=total) return {};
        if (frame<begin && frame+1==begin) return last;
        if (frame<begin || frame>=begin+count) {
            if (frame!=begin+count || !input) {
                failed=true;
                close();
                return {};
            }
            if (count) last=data[count-1];
            begin=frame;
            count=total-begin;
            if (count>Capacity) count=Capacity;
            if (fread(data,sizeof(Step),count,input)!=count) {
                failed=true;
                close();
                return {};
            }
        }
        return data[frame-begin];
    }
};
}
