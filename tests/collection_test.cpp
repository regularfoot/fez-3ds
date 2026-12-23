// Count the items actually persisted by the controller run. A map node
// turning gold alone cannot catch a reward attached to the wrong room.
#include "world_fixture.hpp"
#include "checksum.hpp"
#include <cstring>
#include <fstream>

namespace {
using namespace fez;
struct Snapshot {
    char magic[4];
    uint32_t sequence,index;
    Save save;
    uint32_t checksum;
};
static_assert(sizeof(Snapshot)==sizeof(Save)+16);

struct Ledger {
    unsigned first=0,last=0;
    uint32_t mask=0;
    int node=-1;
} rooms[LocationCount];

void read(const char* root,unsigned serial,Save& last) {
    Snapshot entry{};
    std::ifstream in(std::string(root)+"/"+std::to_string(serial)+".bin",std::ios::binary);
    assert(in.read(reinterpret_cast<char*>(&entry),sizeof(entry)) && in.peek()==EOF);
    assert(!std::memcmp(entry.magic,"F3S3",4) && entry.sequence==serial && !entry.index);
    assert(crc32(&entry,sizeof(entry)-4)==entry.checksum);
    assert(entry.save.used() && entry.save.valid());
    for (unsigned l=0;l<LocationCount;++l) {
        auto& ledger=rooms[l];
        uint32_t next=entry.save.progress.collected[l];
        assert((next&ledger.mask)==ledger.mask && !(next>>g.levels[l].info.items));
        if (next!=ledger.mask) {
            if (!ledger.first) ledger.first=serial;
            ledger.last=serial;
            ledger.mask=next;
        }
    }
    last=entry.save;
}

void report(const char* name) {
    std::ofstream out(name);
    assert(out.good());
    out<<"scene,node,firstSave,lastSave,flags,bits,loose,inside,antiFlags,hearts,maps,artifacts,keys,chests\n";
    unsigned total=0,bits=0,loose=0,inside=0,anti=0,hearts=0,maps=0,artifacts=0;
    unsigned keys=0,chests=0,qrCity=0,qrSewer=0;
    for (unsigned i=0;i<g.story.nodeCount;++i) {
        assert(g.complete(i));
        unsigned level=g.story.nodes[i].level;
        assert(level<LocationCount && rooms[level].node==-1);
        rooms[level].node=int(i);
    }
    for (unsigned l=0;l<LocationCount;++l) {
        const auto& r=g.levels[l];
        const auto& row=rooms[l];
        assert(row.mask==g.progress.collected[l]);
        // Only the 138 map nodes contribute to the collection. Unlinked
        // layouts and the inaccessible key behind the flat prologue do not.
        if (row.node>=0) assert(row.mask==((1u<<r.info.items)-1));
        else assert(!row.mask);
        unsigned b=0,c=0,d=0,a=0,h=0,m=0,v=0,k=0,t=0;
        for (unsigned j=0;j<r.info.items;++j) if (row.mask&(1u<<j)) {
            const auto& item=r.items[j];
            ++total;
            b+=item.actor()==GoldBit;
            c+=item.kind==WholeCube;
            d+=item.kind==Chest && item.actor()==WholeCube;
            a+=item.actor()==AntiCube;
            h+=item.actor()==HeartPiece;
            m+=item.actor()==TreasureMap;
            v+=item.artifact();
            k+=item.actor()==SmallKey;
            t+=item.kind==Chest;
        }
        if (l==Parlor || l==AreaZuHouseQr) qrCity+=a;
        if (l==AreaSewerQr || l==AreaZuThroneRuins || l==AreaZuHouseEmpty) qrSewer+=a;
        bits+=b; loose+=c; inside+=d; anti+=a; hearts+=h; maps+=m; artifacts+=v;
        keys+=k; chests+=t;
        out<<sceneFiles[l]<<','<<row.node<<','<<row.first<<','<<row.last<<','<<__builtin_popcount(row.mask)
           <<','<<b<<','<<c<<','<<d<<','<<a<<','<<h<<','<<m<<','<<v<<','<<k<<','<<t<<'\n';
    }
    out.close();
    assert(out.good());
    assert(total==202 && bits==128 && loose==14 && inside==2 && keys==8 && chests==24);
    assert(hearts==3 && maps==9 && artifacts==4 && g.owlCount()==4);
    // Each of the two shared QR puzzles stores its state at more than one
    // drawing. The achievement code is a global reward with no room item.
    assert(qrCity==2 && qrSewer==3 && anti==34);
    assert(anti-(qrCity-1)-(qrSewer-1)+1==g.inventory.anti);
    assert(g.history.global&WorldHistory::Achievement);
    assert(bits+8*(loose+inside)==g.inventory.bits && g.inventory.cubes()==64);
    assert(g.inventory.mapMask==511 && g.inventory.artifactMask==15 && g.inventory.hearts==3);
    assert(g.story.nodeCount==138 && g.completedNodes()==138);
}
}

int main(int argc,char** argv) {
    assert(argc==5);
    load(argv[1]);
    unsigned count=std::strtoul(argv[3],nullptr,10);
    assert(count>900 && count<10000);
    Save last{};
    for (unsigned n=1;n<=count;++n) read(argv[2],n,last);
    last.restore(g);
    assert(g.location==AreaTempleOfLove);
    report(argv[4]);
    std::printf("OK: %u snapshots, 202 persistent item flags, 128 bits, 14+2 cubes, "
                "31+1 anti-cubes, 24 chests, 8 keys, all 138 map rooms\n",count);
}
