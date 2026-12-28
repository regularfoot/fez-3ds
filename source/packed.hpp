#pragma once
#include "room.hpp"
#include <string.h>

namespace fez::packed {
// A single synchronous reader owns the stream buffer. Close each
// stream before opening the next one. This buffer is separate from the
// compressed 64 KiB block and never allocated from the linear GPU heap.
struct SceneReader {
    alignas(32) char buffer[256*1024];
    FILE* open(const char* path) {
        FILE* file=fopen(path,"rb");
        if (file) setvbuf(file,buffer,_IOFBF,sizeof(buffer));
        return file;
    }
};

// Blocks have no cross-references. Decompress directly into the final
// GPU allocation with one scratch block shared by the synchronous loader.
inline bool sizeField(FILE* file,uint32_t& n) {
    return fread(&n,4,1,file)==1;
}

inline bool length(const uint8_t*& src,const uint8_t* end,size_t& n) {
    if (n!=15) return true;
    unsigned extra;
    do {
        if (src==end) return false;
        extra=*src++;
        n+=extra;
    } while (extra==255);
    return true;
}

inline bool decode(const uint8_t* src,size_t size,uint8_t* out,size_t bytes) {
    auto* end=src+size;
    auto* start=out;
    while (src!=end) {
        uint8_t token=*src++;
        size_t literals=token>>4;
        if (!length(src,end,literals) || literals>size_t(end-src) || literals>bytes) return false;
        // Most vertex tokens contain no literals or just one coordinate byte.
        if (literals>=4) memcpy(out,src,literals);
        else if (literals) {
            out[0]=src[0];
            if (literals>=2) out[1]=src[1];
            if (literals==3) out[2]=src[2];
        }
        out+=literals;
        src+=literals;
        bytes-=literals;
        if (src==end) return bytes==0;
        if (end-src<2) return false;
        size_t offset=src[0]|(unsigned(src[1])<<8);
        src+=2;
        size_t match=token&15;
        if (!offset || offset>size_t(out-start) || !length(src,end,match) || match+4>bytes) return false;
        match+=4;
        bytes-=match;
        // LZ4 permits a match longer than its offset. Each copy must
        // refer only to preceding, already decoded bytes.
        if (offset>=4 && match<=8) {
            // Copy at most two four-byte spans. Each source span ends at
            // or before its destination. The second may reuse bytes from
            // the first, as required for repeated matches. Neither pass
            // reads or writes past the requested match.
            memcpy(out,out-offset,4);
            out+=match;
            if (match>4) memcpy(out-4,out-4-offset,4);
        } else if (offset==1) {
            memset(out,out[-1],match);
            out+=match;
        } else {
            while (match) {
                size_t len=offset<match ? offset : match;
                memcpy(out,out-offset,len);
                match-=len;
                out+=len;
                offset*=2;
            }
        }
    }
    return bytes==0;
}

// A faraway flight yields between independently compressed blocks. No
// scratch pointer survives a yield; ordinary room loads drain in one call.
struct Stream {
    uint8_t* out=nullptr;
    size_t left=0;
    bool begin(FILE* file,void* dest,size_t size) {
        uint32_t bytes=0;
        if (!sizeField(file,bytes) || bytes!=size) return false;
        out=static_cast<uint8_t*>(dest);
        left=size;
        return true;
    }
    bool advance(FILE* file,unsigned blocks=~0u) {
        constexpr unsigned block=65536;
        alignas(32) static uint8_t buffer[block];
        while (left && blocks--) {
            unsigned n=left>block ? block : unsigned(left);
            uint32_t count=0;
            if (!sizeField(file,count) || !count || count>n) return false;
            if (fread(count==n ? out : buffer,1,count,file)!=count) return false;
            if (count<n && !decode(buffer,count,out,n)) return false;
            left-=n;
            out+=n;
        }
        return true;
    }
};

inline bool read(FILE* file,void* dest,size_t size) {
    Stream stream;
    return stream.begin(file,dest,size) && stream.advance(file);
}

// Each batch uses local 16-bit indices within one page. All the
// projected quads use the same pattern, so one page suffices on PICA.
// Arbitrary triangles and wall planes follow the shared prefix.
constexpr unsigned IndexPage=PageSize/4*6;
inline unsigned prefix(const Room& room) {
    return room.quadIndices<IndexPage ? room.quadIndices : IndexPage;
}
inline unsigned indexCount(const Room& room) {
    return prefix(room)+room.info.indices-room.quadIndices+6*room.info.walls;
}
inline unsigned offset(unsigned quads,unsigned index) {
    return index<quads ? index%IndexPage : index-quads+(quads<IndexPage ? quads : IndexPage);
}

inline bool readIndices(FILE* file,const Room& room,uint16_t* indices,bool compact) {
    const auto& h=room.info;
    uint32_t n=0;
    if (!sizeField(file,n) || n%6 || n>h.indices || n/6*4>h.vertices || n!=room.quadIndices) return false;
    unsigned generated=compact ? prefix(room) : n;
    for (unsigned i=0,k=0;i<generated;i+=6) {
        indices[i]=indices[i+3]=uint16_t(k);
        indices[i+1]=uint16_t(k+1);
        indices[i+2]=indices[i+4]=uint16_t(k+2);
        indices[i+5]=uint16_t(k+3);
        k+=4;
        if (k==PageSize) k=0;
    }
    return read(file,generated ? indices+generated : indices,(h.indices+6*h.walls-n)*sizeof(uint16_t)) && fgetc(file)==EOF && !ferror(file);
}

inline bool mesh(FILE* file,const Room& room,Vertex* vertices,uint16_t* indices,bool compact=false) {
    return !fseek(file,room.meshOffset,SEEK_SET) && read(file,vertices,room.info.vertices*sizeof(Vertex)) &&
           readIndices(file,room,indices,compact);
}
} // namespace fez::packed
