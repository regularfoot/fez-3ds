// Standalone Homebrew Launcher utility. No game data or user-selected paths.
#ifdef __3DS__
#include <3ds.h>
#include <malloc.h>
#else
#include <netinet/in.h>
#include <sys/socket.h>
#endif
#include <arpa/inet.h>
#include <poll.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "sha256.h"

namespace {
using Byte=uint8_t;
constexpr unsigned Limit=8*1024*1024;
constexpr char live[]="fez-physics.3dsx",stage[]="physics.part",backup[]="physics.bak";
#ifdef __3DS__
#define SD_ROOT "sdmc:/"
#else
#define SD_ROOT "../../"
#endif
constexpr char cia[]=SD_ROOT "cias/FEZ-Physics.cia",ciaPart[]=SD_ROOT "cias/FEZ-Physics.part",
               ciaBackup[]=SD_ROOT "cias/FEZ-Physics.bak";
constexpr const char* logs[]={"fez-physics.log","fez-render.log","fez-trials.log",
    "fez-trace.csv","fez-stall.log","fez-error.txt","fez-audio.txt"};

bool transfer(int fd,void* data,unsigned n,bool writing=false) {
    auto* p=static_cast<Byte*>(data);
    while (n) {
        pollfd event{fd,short(writing ? POLLOUT : POLLIN),0};
        if (poll(&event,1,15000)<=0) return false;
        int count=n>16384 ? 16384 : int(n);
        int k=writing ? send(fd,p,count,0) : recv(fd,p,count,0);
        if (k<=0) return false;
        p+=k;
        n-=k;
    }
    return true;
}

// HMAC-SHA256 over a fixed-size record. Both endpoints supply a nonce.
struct Session {
    Byte key[32],nonces[64];
    void tag(Byte role,const Byte digest[32],Byte out[32]) const {
        Byte inner[64+1+64+32],outer[64+32];
        for (unsigned i=0;i<64;i++) {
            Byte k=i<32 ? key[i] : 0;
            inner[i]=k^0x36;
            outer[i]=k^0x5c;
        }
        inner[64]=role;
        memcpy(inner+65,nonces,64);
        memcpy(inner+129,digest,32);
        recompui_sha256_compute(inner,sizeof(inner),outer+64);
        recompui_sha256_compute(outer,sizeof(outer),out);
    }
};
bool exists(const char* name) {
    FILE* f=fopen(name,"rb");
    if (!f) return false;
    fclose(f);
    return true;
}
bool recover() {
    return (exists(live) || !exists(backup) || rename(backup,live)==0) &&
           (exists(cia) || !exists(ciaBackup) || rename(ciaBackup,cia)==0);
}
bool install(Byte* data,unsigned n,const Byte expected[32]) {
    Byte digest[32];
    recompui_sha256_compute(data,n,digest);
    if (memcmp(digest,expected,32)) return false;
    // Only the separate Physics title produced by home/mini.sh --physics.
    constexpr Byte id[]={0,0x43,0x3e,0x0f,0,0,4,0};
    bool package=n>=0x3a20 && !memcmp(data,"\x20\x20\0\0",4) &&
        !memcmp(data+0x3a00,"NCCH",4) && !memcmp(data+0x3a18,id,8);
    if (!package && memcmp(data,"3DSX",4)) return false;
    const char* dest=package ? cia : live;
    const char* temp=package ? ciaPart : stage;
    const char* prev=package ? ciaBackup : backup;
    FILE* f=fopen(temp,"wb");
    if (!f) return false;
    bool ok=fwrite(data,1,n,f)==n;
    if (fclose(f) || !ok) return false;
    f=fopen(temp,"rb");
    if (!f) return false;
    ok=fread(data,1,n,f)==n && fgetc(f)==EOF && !ferror(f);
    fclose(f);
    if (!ok) return false;
    recompui_sha256_compute(data,n,digest);
    if (memcmp(digest,expected,32)) return false;
    if (exists(dest)) {
        if (exists(prev) && remove(prev)) return false;
        if (rename(dest,prev)) return false;
    }
    if (!rename(temp,dest)) {
        if (package) printf("Install /cias/FEZ-Physics.cia in FBI.\n");
        return true;
    }
    recover();
    return false;
}
bool syncOnce(int fd,Session& s,Byte* data) {
    Byte digest[32],tag[32],request[32];
    if (!transfer(fd,s.nonces,32,true) || !transfer(fd,s.nonces+32,32) ||
        !transfer(fd,digest,32) || !transfer(fd,request,32)) return false;
    s.tag('M',digest,tag);
    volatile unsigned diff=0;
    for (unsigned i=0;i<32;++i) diff|=tag[i]^request[i];
    if (diff) return false;
    s.tag('D',digest,tag);
    if (!transfer(fd,tag,32,true)) return false;
    printf("Sending reports...\n");
    for (unsigned i=0;i<sizeof(logs)/sizeof(*logs);++i) {
        char path[64];
        snprintf(path,sizeof(path),SD_ROOT "%s",logs[i]);
        FILE* f=fopen(path,"rb");
        unsigned n=0;
        if (f) {
            n=fread(data,1,1024*1024,f);
            bool ok=!ferror(f) && fgetc(f)==EOF;
            fclose(f);
            if (!ok) return false;
        }
        Byte hash[32];
        recompui_sha256_compute(data,n,hash);
        s.tag(Byte(i),hash,tag);
        uint32_t size=htonl(n);
        if (!transfer(fd,&size,4,true) || !transfer(fd,data,n,true) ||
            !transfer(fd,tag,32,true)) return false;
    }
    uint32_t size;
    if (!transfer(fd,&size,4)) return false;
    unsigned n=ntohl(size);
    if (n) {
        printf("Receiving Physics (%u KiB)...\n",n/1024);
        if (n<32 || n>Limit || !transfer(fd,data,n) || !install(data,n,digest)) return false;
        printf("Physics updated and verified.\n");
    } else {
        Byte empty[32]={};
        if (memcmp(empty,digest,32)) return false;
    }
    s.tag('K',digest,tag);
    return transfer(fd,tag,32,true);
}
#ifdef __3DS__
bool serve() {
    if (chdir("sdmc:/3ds/fez-physics") || !recover()) return false;
    Session s{};
    FILE* key=fopen(SD_ROOT "3ds/fez-sync/pair.bin","rb");
    if (!key) return false;
    bool ok=fread(s.key,1,32,key)==32;
    fclose(key);
    if (!ok || R_FAILED(psInit())) return false;
    ok=R_SUCCEEDED(PS_GenerateRandomBytes(s.nonces,32));
    psExit();
    if (!ok) return false;
    int server=socket(AF_INET,SOCK_STREAM,0);
    if (server<0) return false;
    sockaddr_in addr{};
    addr.sin_family=AF_INET;
    addr.sin_port=htons(37463);
    addr.sin_addr.s_addr=gethostid();
    if (!addr.sin_addr.s_addr || bind(server,(sockaddr*)&addr,sizeof(addr)) || listen(server,1)) {
        close(server);
        return false;
    }
    printf("FEZ Sync    %s\nRun FEZ-Sync.command on your Mac.\nSTART cancels.\n",inet_ntoa(addr.sin_addr));
    int client=-1;
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown()&KEY_START) { close(server); return true; }
        pollfd event{server,POLLIN,0};
        int ready=poll(&event,1,100);
        if (ready<0) break;
        if (!ready) continue;
        client=accept(server,nullptr,nullptr);
        break;
    }
    close(server);
    if (client<0) return false;
    auto* data=static_cast<Byte*>(malloc(Limit));
    ok=data && syncOnce(client,s,data);
    free(data);
    close(client);
    return ok;
}
#endif
}
#ifdef __3DS__
int main() {
    gfxInitDefault();
    consoleInit(GFX_TOP,nullptr);
    auto* mem=static_cast<uint32_t*>(memalign(4096,1024*1024));
    bool net=mem && R_SUCCEEDED(socInit(mem,1024*1024));
    bool ok=net && serve();
    if (net) socExit();
    free(mem);
    printf("%s\nSTART to exit.\n",ok ? "Done." : "Sync failed. Check Wi-Fi, key and SD.");
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown()&KEY_START) break;
        gspWaitForVBlank();
    }
    gfxExit();
    return 0;
}
#endif
