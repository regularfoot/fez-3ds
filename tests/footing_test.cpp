#include "world_fixture.hpp"
#include "footing.hpp"
#include <vector>

int main(int argc,char** argv) {
    const bool report=argc==3 && std::string(argv[2])=="--landings";
    if (argc!=2 && !report) return 2;
    load(argv[1]);
    unsigned seams=0,broken=0,affected=0;
    unsigned drops=0,jumps=0,higher=0,failed=0;
    for (unsigned l=0;l<LocationCount;++l) {
        g.newGame();
        begin(l);
        auto& r=g.room();
        // Read the original collision kinds: after loading, authored scenery
        // and a blocked joint are both non-solid. Neither the order of the
        // conversion nor a missed interior row should hide a bad joint.
        std::vector<Platform> raw(r.info.platforms);
        auto file=std::string(argv[1])+"/"+sceneFiles[l]+".bin";
        FILE* f=std::fopen(file.c_str(),"rb");
        auto offset=sizeof(r.info)+sizeof(r.views)+r.info.walls*sizeof(Wall);
        if (!f || std::fseek(f,long(offset),SEEK_SET) ||
            (!raw.empty() && std::fread(raw.data(),sizeof(Platform),raw.size(),f)!=raw.size())) return 2;
        std::fclose(f);
        unsigned before=seams;
        for (unsigned s=0;s<4;++s) {
            r.side=s;
            r.bands=&g.bands;
            auto plane=r.supports();
            g.bands.select(plane.data,plane.size);
            auto masonry=[](const Platform& t) {
                return t.kind==1 && t.hi-t.lo==1 && t.height==16 && t.thickness==32 &&
                       !t.harmful() && !t.motion && !t.shape() && !t.thin();
            };
            if (report) {
                // Inspect actual landings even when the blocker above was
                // discarded by the projection packer. Compare in world space.
                for (const auto& t:plane) {
                    if (!masonry(t) || !t.solid()) continue;
                    float x=t.lo+.5f;
                    if (plane.nearest(x,t.y-.001f)!=&t || r.sealed(s,x,t.y+.001f,t.depth)) continue;
                    Player p{};
                    // A wall push can move Gomez outside the original depth
                    // interval while leaving him grounded on the same joint.
                    if (!landOn(r,p,x,t.y,t.depth)) continue;
                    auto pos=r.point(x,t.y,t.depth);
                    printf("%s %u %g %g %g\n",sceneFiles[l],s,pos.x,pos.y,pos.z);
                    ++drops;
                }
                continue;
            }
            auto start=r.views[s].first;
            auto stop=start+r.views[s].count;
            for (auto i=start;i<stop;++i) {
                const auto& t=raw[i];
                if (!masonry(t)) continue;
                auto first=i;
                while (first>start && raw[first-1].lo==t.lo) --first;
                for (auto j=first;j<stop && raw[j].lo==t.lo;++j) {
                    const auto& u=raw[j];
                    if (u.y!=t.y+1 || u.depth!=t.depth || u.surface!=t.surface || !masonry(u)) continue;
                    ++seams;
                    const auto& live=plane.data[i-start];
                    if ((live.solid() || !live.active()) && ++broken<=20)
                        printf("FAIL seam %s.%u x=%g y=%g depth=%g\n",sceneFiles[l],s,t.lo,t.y,t.depth);
                    break;
                }
            }
            for (const auto& t:plane) {
                if (!t.solid() || (r.info.liquid!=Dry && t.y<r.waterline()-.46875f)) continue;
                const float probes[]={(t.lo+t.hi)*.5f,t.lo+.001f,t.hi-.001f};
                for (float x:probes) {
                    if (plane.nearest(x,t.y-.001f)!=&t || r.sealed(s,x,t.y+.001f,t.depth) ||
                        plane.walls(x,t.y,t.depth).depth>t.depth+.0021f) continue;
                    for (int facing=0;facing<2;++facing) {
                        Player p{};
                        p.left=facing!=0;
                        auto fail=[&](const char* reason) {
                            if (++failed<=20)
                                printf("FAIL %s %s.%u left=%d from %.4f,%.4f,%.4f to %.4f,%.4f,%.4f\n",
                                       reason,sceneFiles[l],s,facing,x,t.y,t.depth,
                                       r.across(p.pos),p.pos.y,r.depth(p.pos));
                        };
                        ++drops;
                        if (!landOn(r,p,x,t.y,t.depth) ||
                            fabsf(r.depth(p.pos)-t.depth)>t.halfDepth()+.003f) {
                            fail("landing");
                            continue;
                        }
                        if (t.motion || t.shape() || t.thin()) continue;
                        float z=r.depth(p.pos);
                        if (!jumpInPlace(r,p) || p.swimming() || p.sinking ||
                            p.hanging!=-1 || p.climbing!=-1) continue;
                        ++jumps;
                        // It is legal to catch a higher platform on the way down.
                        if (p.grounded && p.pos.y>t.y+.001f) ++higher;
                        else if (!p.grounded || fabsf(p.pos.y-t.y)>.001f ||
                                 fabsf(r.depth(p.pos)-z)>.003f || fabsf(r.across(p.pos)-x)>.001f)
                            fail("jump");
                    }
                }
            }
        }
        affected+=seams!=before;
        r.side=0;
    }
    if (report) return drops ? 0 : 1;
    printf("Footing: %u landings, %u jumps (%u higher), %u failed\n",drops,jumps,higher,failed);
    printf("Masonry: %u stacked joints across %u scenes, %u failed\n",seams,affected,broken);
    return !seams || broken || failed || !drops || !jumps;
}
