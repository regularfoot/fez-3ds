#include "storage.hpp"
#include "room.hpp"
#include "checksum.hpp"
#include <string.h>
#include <sys/stat.h>
#ifdef __3DS__
#include <3ds.h>
#endif

namespace fez::storage {
namespace {
// tools/data_pack.py writes a little-endian index. The digest is read back on
// the desktop. On 3DS check the index, names and sizes without streaming music.
constexpr const char* shared[]={
    "audio.bin","panel.bin","story.bin","stars.bin","glitch.bin",
    "navigation.bin","gomez.bin","shadows.bin","noise.bin","portals.bin","hole-stars.bin","hole-rips.bin"
};
constexpr unsigned common=sizeof(shared)/sizeof(*shared);
constexpr unsigned legacyCount=common+2*LocationCount;
constexpr unsigned viewCount=legacyCount+1;
constexpr unsigned bundleCount=viewCount+2;
constexpr unsigned count=bundleCount+1;
bool hasBundle=false, hasLanguages=false;
unsigned fromDirectory=0;
struct Entry {
    char name[32];
    uint32_t length;
    uint8_t digest[32];
};
struct Index {
    char magic[8];
    uint32_t version, files, checksum;
    Entry table[count];
};
static_assert(sizeof(Entry)==68 && sizeof(Index)==20+count*68);
#ifdef __3DS__
// readdir() discards the file size on this device. Read directory batches
// directly. Any name or size we cannot confirm goes through stat() below.
void scan(const char* root,const Index& index,bool* found,Progress progress,unsigned& done) {
    if (strncmp(root,"sdmc:/",6)) return;
    FS_Archive sd{};
    if (FSUSER_OpenArchive(&sd,ARCHIVE_SDMC,fsMakePath(PATH_EMPTY,""))<0) return;
    Handle dir{};
    if (FSUSER_OpenDirectory(&dir,sd,fsMakePath(PATH_ASCII,root+5))>=0) {
        static FS_DirectoryEntry entries[32];
        u32 n=0;
        while (done<index.files && FSDIR_Read(dir,&n,32,entries)>=0 && n && n<=32) {
            for (unsigned j=0;j<n;++j) {
                const auto& item=entries[j];
                if (item.attributes&FS_ATTRIBUTE_DIRECTORY) continue;
                // All expected names are ASCII. Never truncate a longer name.
                char name[sizeof(Entry::name)];
                unsigned k=0;
                for (;k<sizeof(name) && item.name[k] && item.name[k]<128;++k)
                    name[k]=char(item.name[k]);
                if (k==sizeof(name) || item.name[k]) continue;
                name[k]=0;
                for (unsigned i=0;i<index.files;++i) {
                    const auto& file=index.table[i];
                    if (!found[i] && file.length==item.fileSize && !strcmp(name,file.name)) {
                        found[i]=true;
                        ++done;
                        if (progress) progress(done,index.files);
                        break;
                    }
                }
            }
        }
        FSDIR_Close(dir);
    }
    FSUSER_CloseArchive(sd);
}
#endif
} // namespace

bool bundled() { return hasBundle; }
bool multilingual() { return hasLanguages; }
unsigned scanned() { return fromDirectory; }

Result inspect(const char* root,Progress progress) {
    hasBundle=hasLanguages=false;
    fromDirectory=0;
    char path[512];
    int written=snprintf(path,sizeof(path),"%s/manifest.f3d",root);
    if (written<0 || unsigned(written)>=sizeof(path)) return {Status::Missing,{}};
    FILE* f=fopen(path,"rb");
    if (!f) return {Status::Missing,{}};
    static Index index;
    size_t bytes=fread(&index,1,sizeof(index),f);
    bool valid=fgetc(f)==EOF && !ferror(f);
    fclose(f);
    // Version 13 appends the first-person mesh. A v12 card still boots
    // and uses its original four-sided level data until the owner imports.
    bool legacy=bytes==20+legacyCount*sizeof(Entry) && index.version==12 && index.files==legacyCount;
    bool views=bytes==20+viewCount*sizeof(Entry) && index.version==13 && index.files==viewCount;
    // v15 keeps the v14 file table. The QUANTUM atlas identifies its
    // own surface layout so existing SD installs still load.
    bool bundle=bytes==20+bundleCount*sizeof(Entry) && (index.version==14 || index.version==15) &&
                index.files==bundleCount;
    bool current=bytes==sizeof(index) && index.version==16 && index.files==count;
    if (!valid || (!legacy && !views && !bundle && !current) || memcmp(index.magic,"FEZ3DATA",8) ||
        index.checksum!=crc32(index.table,index.files*sizeof(Entry)))
        return {Status::Incompatible,"manifest.f3d"};
    for (unsigned i=0;i<index.files;++i) {
        const auto& file=index.table[i];
        Result error{Status::Incomplete,{}};
        if (i==bundleCount) {
            strcpy(error.name,"languages.bin");
        } else if (i==viewCount+1) {
            strcpy(error.name,"vistas.bin");
        } else if (i==viewCount) {
            strcpy(error.name,"boot.bin");
        } else if (i==legacyCount) {
            strcpy(error.name,"perspective.bin");
        } else if (i<common) {
            snprintf(error.name,sizeof(error.name),"%s",shared[i]);
        } else {
            unsigned location=(i-common)/2;
            if (i==common+1) strcpy(error.name,"atlas.bin");
            else snprintf(error.name,sizeof(error.name),"%s%s.bin",sceneFiles[location],
                          (i-common)%2 ? "-atlas" : "");
        }
        // Never use an external file name as a path.
        if (memcmp(file.name,error.name,sizeof(file.name)) || !file.length)
            return {Status::Incompatible,"manifest.f3d"};
    }
    bool found[count]{};
    unsigned done=0;
#ifdef __3DS__
    scan(root,index,found,progress,done);
    fromDirectory=done;
#endif
    for (unsigned i=0;i<index.files;++i) {
        if (found[i]) continue;
        const auto& file=index.table[i];
        Result error{Status::Incomplete,{}};
        strcpy(error.name,file.name);
        written=snprintf(path,sizeof(path),"%s/%s",root,error.name);
        struct stat info{};
        if (written<0 || unsigned(written)>=sizeof(path) || stat(path,&info) ||
            !S_ISREG(info.st_mode) || uint64_t(info.st_size)!=file.length)
            return error;
        ++done;
        if (progress) progress(done,index.files);
    }
    hasBundle=bundle || current;
    hasLanguages=current;
    return {Status::Ready,{}};
}
} // namespace fez::storage
