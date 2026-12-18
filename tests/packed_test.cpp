#include "packed.hpp"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

using namespace fez;
static uint32_t crc32(const void* ptr,size_t n) {
    auto* p=static_cast<const uint8_t*>(ptr);
    uint32_t crc=0xffffffff;
    static uint32_t table[256]{};
    if (!table[1]) for (unsigned i=0;i<256;++i) {
        uint32_t x=i;
        for (int j=0;j<8;++j) x=(x>>1)^(0xedb88320u*(x&1));
        table[i]=x;
    }
    for (size_t i=0;i<n;++i) crc=(crc>>8)^table[(crc^p[i])&255];
    return ~crc;
}

static void checkCopies() {
    // Two literal runs separated by matches. Vary their alignment,
    // including lengths 4..8 where the two 4-byte destinations overlap.
    for (unsigned distance=1;distance<=14;++distance) {
        for (unsigned length=4;length<=18;++length) {
            for (unsigned tail=0;tail<=14;++tail) {
                std::vector<uint8_t> data,expected;
                data.push_back(uint8_t((distance<<4)|(length-4)));
                for (unsigned i=0;i<distance;++i) {
                    data.push_back(uint8_t(i+33));
                    expected.push_back(data.back());
                }
                data.push_back(uint8_t(distance));
                data.push_back(0);
                for (unsigned i=0;i<length;++i) expected.push_back(uint8_t(33+i%distance));
                data.push_back(uint8_t(tail<<4));
                for (unsigned i=0;i<tail;++i) {
                    data.push_back(uint8_t(220-i));
                    expected.push_back(data.back());
                }
                std::vector<uint8_t> decoded(expected.size()+2,77);
                assert(packed::decode(data.data(),data.size(),decoded.data()+1,expected.size()));
                assert(decoded.front()==77 && decoded.back()==77);
                assert(!memcmp(expected.data(),decoded.data()+1,expected.size()));
                assert(!packed::decode(data.data(),data.size(),decoded.data()+1,expected.size()-1));
            }
        }
    }
}

int main(int argc,char** argv) {
    assert(argc==2);
    checkCopies();
    static packed::SceneReader reader;
    const uint8_t repeat[]={0x23,'A','B',2,0,0x10,'!'};
    uint8_t dst[10]{};
    assert(packed::decode(repeat,sizeof(repeat),dst,10));
    assert(!memcmp(dst,"ABABABABA!",10));
    for (unsigned n=0;n<sizeof(repeat);++n) assert(!packed::decode(repeat,n,dst,10));
    assert(!packed::decode(repeat,sizeof(repeat),dst,9));
    const uint8_t bad[]={0x1f,'A',0,0,255};
    assert(!packed::decode(bad,sizeof(bad),dst,10));
    auto root=std::string(argv[1])+"/";
    for (unsigned i=0;i<LocationCount;++i) {
        Room r;
        auto name=std::string(sceneFiles[i]);
        auto* f=std::fopen((root+name+".bin").c_str(),"rb");
        if (!f || !r.read(f)) {
            std::fprintf(stderr,"Unreadable scene %s\n",name.c_str());
            return 1;
        }
        auto& h=r.info;
        assert(h.location==i);
        if (i==Tower) {
            assert(h.motions==4);
            for (unsigned j=0;j<h.motions;++j) {
                const auto& m=r.motions[j];
                assert(m.lift==2 && m.seconds==4);
                r.movePlatforms(0);
                assert(r.offsets[j+1]==0);
                r.movePlatforms(m.offset);
                assert(r.offsets[j+1]==0);
                r.movePlatforms(m.offset+m.seconds);
                assert(r.offsets[j+1]==m.lift);
                float foot=-1000, low=1000, high=-1000;
                for (unsigned k=0;k<h.platforms;++k) {
                    const auto& p=r.platforms[k];
                    if (p.motion==j+1) {
                        assert(p.y==p.base+m.lift);
                        foot=fmaxf(foot,p.base);
                    }
                }
                for (unsigned k=0;k<h.batches;++k) {
                    const auto& b=r.batches[k];
                    if (b.object==Moving+j) {
                        low=fminf(low,b.low.y);
                        high=fmaxf(high,b.high.y);
                    }
                }
                // Grassy triles alone reach the top but not the carved
                // stone two units below it. Catch a lost AttachedGroup.
                assert(foot>0 && low<=foot-1.95f && high>=foot);
                r.movePlatforms(m.offset+2*m.seconds);
                assert(r.offsets[j+1]==0);
            }
        }
        std::vector<Vertex> vertices(h.vertices);
        std::vector<uint16_t> indices(h.indices+h.walls*6);
        assert(packed::mesh(f,r,vertices.data(),indices.data()));
        std::fclose(f);
        {
            f=reader.open((root+name+".bin").c_str());
            std::vector<Vertex> another(vertices.size());
            std::vector<uint16_t> checks(indices.size());
            assert(f && packed::mesh(f,r,another.data(),checks.data()));
            std::fclose(f);
            assert(!memcmp(vertices.data(),another.data(),vertices.size()*sizeof(Vertex)));
            assert(indices==checks);
        }
        for (unsigned j=0;j<h.batches;++j) {
            const auto& b=r.batches[j];
            for (unsigned k=b.start;k<b.start+b.count;++k) {
                unsigned v=b.page*PageSize+indices[k];
                assert(indices[k]<PageSize && v<h.vertices && vertices[v].w==64);
            }
        }
        unsigned chests=0;
        for (unsigned j=0;j<h.items;++j) if (r.items[j].kind==Chest) {
            ++chests;
            unsigned lids=0,horizontal=0;
            for (unsigned k=0;k<h.batches;++k) {
                const auto& b=r.batches[k];
                if (b.object!=Lid+j) continue;
                ++lids;
                assert(b.mask==255);
                for (unsigned q=b.start;q<b.start+b.count;q+=3) {
                    unsigned base=b.page*PageSize;
                    auto y=vertices[base+indices[q]].y;
                    if (y==vertices[base+indices[q+1]].y && y==vertices[base+indices[q+2]].y)
                        ++horizontal;
                }
            }
            assert(lids==1 && horizontal>0);
        }
        if (name=="arch") assert(chests==2);
        if (name=="world" || name=="parlor") assert(chests==1);
        f=std::fopen((root+(i?name+"-":"")+"atlas.bin").c_str(),"rb");
        std::vector<uint8_t> pixels(h.atlas*h.atlas*4);
        assert(f && packed::read(f,pixels.data(),pixels.size()));
        std::vector<uint8_t> sky;
        if (h.flags&32) {
            sky.resize(512*512*4);
            assert(packed::read(f,sky.data(),sky.size()));
        }
        assert(fgetc(f)==EOF && !ferror(f));
        std::fclose(f);
        {
            f=reader.open((root+(i?name+"-":"")+"atlas.bin").c_str());
            std::vector<uint8_t> check(pixels.size());
            assert(f && packed::read(f,check.data(),check.size()) && check==pixels);
            if (!sky.empty()) {
                check.resize(sky.size());
                assert(packed::read(f,check.data(),check.size()) && check==sky);
            }
            assert(fgetc(f)==EOF && !ferror(f));
            std::fclose(f);
        }
        std::printf("%s %u %u %u %u\n",name.c_str(),unsigned(crc32(vertices.data(),vertices.size()*16)),
                    unsigned(crc32(indices.data(),indices.size()*2)),unsigned(crc32(pixels.data(),pixels.size())),
                    unsigned(crc32(sky.data(),sky.size())));
    }
}
