#include "storage.hpp"
#include "room.hpp"
#include "checksum.hpp"
#include <string.h>
#include <sys/stat.h>

namespace fez::storage {
namespace {
// tools/data_pack.py writes a little-endian index. The digest is read back on
// the desktop. On 3DS check the index, names and sizes without streaming music.
constexpr const char* shared[]={
    "audio.bin","panel.bin","story.bin","stars.bin","glitch.bin",
    "navigation.bin","gomez.bin","shadows.bin"
};
constexpr unsigned common=sizeof(shared)/sizeof(*shared);
constexpr unsigned count=common+2*LocationCount;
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
} // namespace

Result inspect(const char* root) {
    char path[512];
    int written=snprintf(path,sizeof(path),"%s/manifest.f3d",root);
    if (written<0 || unsigned(written)>=sizeof(path)) return {Status::Missing,{}};
    FILE* f=fopen(path,"rb");
    if (!f) return {Status::Missing,{}};
    Index index;
    bool valid=fread(&index,sizeof(index),1,f)==1 && fgetc(f)==EOF && !ferror(f);
    fclose(f);
    if (!valid || memcmp(index.magic,"FEZ3DATA",8) || index.version!=1 ||
        index.files!=count || index.checksum!=crc32(index.table,sizeof(index.table)))
        return {Status::Incompatible,"manifest.f3d"};
    for (unsigned i=0;i<count;++i) {
        const auto& file=index.table[i];
        Result error{Status::Incomplete,{}};
        if (i<common) {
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
        written=snprintf(path,sizeof(path),"%s/%s",root,error.name);
        struct stat info{};
        if (written<0 || unsigned(written)>=sizeof(path) || stat(path,&info) ||
            !S_ISREG(info.st_mode) || uint64_t(info.st_size)!=file.length)
            return error;
    }
    return {Status::Ready,{}};
}
} // namespace fez::storage
