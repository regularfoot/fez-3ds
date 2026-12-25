#pragma once
#include <stdio.h>

namespace fez::reports {
// Keep the current files usable by the original Sync receiver. It transfers
// seven fixed files, so carry the other launch's completed run in a footer.
inline bool copy(FILE* out,const char* path) {
    FILE* in=fopen(path,"rb");
    if (!in) return false;
    char data[1024];
    bool ok=true;
    while (auto n=fread(data,1,sizeof(data),in)) {
        if (fwrite(data,1,n,out)!=n) { ok=false; break; }
    }
    ok=ok && !ferror(in);
    fclose(in);
    return ok;
}

inline bool archive(bool homebrew) {
    const char* cia="sdmc:/fez-last-cia.txt";
    const char* launcher="sdmc:/fez-last-3dsx.txt";
    const char* current=homebrew ? launcher : cia;
    const char* other=homebrew ? cia : launcher;
    const char* render="sdmc:/fez-render.log";
    FILE* out=fopen(current,"wb");
    if (!out) return false;
    fprintf(out,"\nFEZ-OTHER %s\n",homebrew ? "3dsx" : "cia");
    bool ok=copy(out,"sdmc:/fez-physics.log") &&
            fputs("\nFEZ-RENDER\n",out)>=0 && copy(out,render) &&
            fputs("\nFEZ-TRIALS\n",out)>=0 && copy(out,"sdmc:/fez-trials.log") &&
            fputs("\nFEZ-END\n",out)>=0;
    if (fclose(out) || !ok) {
        remove(current);
        return false;
    }
    FILE* prior=fopen(other,"rb");
    if (!prior) return true;
    fclose(prior);
    out=fopen(render,"ab");
    if (!out) return false;
    ok=copy(out,other);
    return !fclose(out) && ok;
}
} // namespace fez::reports
