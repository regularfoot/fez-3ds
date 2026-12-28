#include "world_fixture.hpp"
#include "footing.hpp"
#include <vector>
#include "solid_caps.inc"

int main(int argc,char** argv) {
    const bool report=argc==3 && std::string(argv[2])=="--landings";
    if (argc!=2 && !report) return 2;
    load(argv[1]);
    unsigned seams=0,mixed=0,broken=0,affected=0;
    unsigned masked=0,badMask=0;
    unsigned grips=0,interior=0,corners=0,shimmies=0,buried=0;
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
            // A None face can be missing from the packed projection.
            // Locate its lower tile independently in the unmodified rows.
            for (unsigned j=firstJoint[l];j<firstJoint[l+1];++j) {
                const auto& joint=wallJoints[j];
                if (!(joint.views&(1u<<s))) continue;
                const Platform* row=nullptr;
                for (auto i=start;i<stop;++i) {
                    const auto& t=raw[i];
                    if (t.y!=joint.y || !masonry(t)) continue;
                    auto cell=r.point(t.lo+.5f,t.y,t.depth);
                    if (cell.x==joint.x+.5f && cell.z==joint.z+.5f) {
                        row=&plane.data[i-start];
                        break;
                    }
                }
                ++masked;
                auto fail=[&](const char* reason) {
                    if (++badMask<=20) printf("FAIL wall-%s %s.%u (%u,%u,%u)\n",
                        reason,sceneFiles[l],s,joint.x,joint.y,joint.z);
                };
                if (!row || row->solid() || !row->active()) { fail("mask"); continue; }
                float y=row->y;
                for (int dx=-3;dx<=3;++dx) {
                    float x=row->lo+.5f+dx*.115f;
                    // At the edge one foot may legitimately touch a
                    // neighbouring platform at exactly the same height.
                    auto neighbour=[&](float foot) {
                        auto t=plane.nearest(foot,y-.001f);
                        return t && t!=row && t->solid() && t->y==y &&
                               !r.sealed(s,foot,y+.001f,t->depth);
                    };
                    constexpr float reach=Player::Radius-.001f;
                    bool step=neighbour(x-reach) || neighbour(x+reach);
                    for (int dz=-2;dz<=2;++dz) {
                        float depth=row->depth+dz*.19f;
                        Player drop{};
                        if (landOn(r,drop,x,y,depth) && !step) fail("landing");
                        Player rising{};
                        rising.pos=r.point(x,y-.93f,depth);
                        rising.pose(Jump);
                        rising.vertical=1;
                        rising.grounded=false;
                        rising.departure=rising.pos.y-2;
                        Input up{};
                        up.climb=1;
                        rising.tick(r,up,Tick);
                        if (rising.hanging>=0 && rising.hoistTo.y==y) fail("grab");
                    }
                }
            }
            for (auto i=start;i<stop;++i) {
                const auto& t=raw[i];
                if (!masonry(t)) continue;
                auto first=i;
                while (first>start && raw[first-1].lo==t.lo) --first;
                for (auto j=first;j<stop && raw[j].lo==t.lo;++j) {
                    const auto& u=raw[j];
                    if (u.y!=t.y+1 || u.depth!=t.depth || !masonry(u)) continue;
                    if (u.surface!=t.surface) {
                        if (!closedCap(l,t.surface,u.surface)) continue;
                        ++mixed;
                    }
                    ++seams;
                    const auto& live=plane.data[i-start];
                    if ((live.solid() || !live.active()) && ++broken<=20)
                        printf("FAIL seam %s.%u x=%g y=%g depth=%g\n",sceneFiles[l],s,t.lo,t.y,t.depth);
                    break;
                }
            }
            for (const auto& t:plane) {
                if (!t.solid() || (r.info.liquid!=Dry && t.y<r.waterline()-.46875f)) continue;
                // Try lowering from every possible standing row, including
                // the ones hidden behind the outer row of a wide platform.
                float mid=(t.lo+t.hi)*.5f;
                if (t.kind==1 && !t.maskOnly() && !t.harmful() &&
                    plane.floorAt(mid,t.y-.001f,t.depth,t.y)==&t) {
                    for (int edge=-1;edge<=1;++edge) {
                        float x=edge<0 ? t.lo : edge>0 ? t.hi : mid;
                        if (edge && (!r.outside() || plane.nearest(x+edge*.2f,t.y-.01f))) continue;
                        Player p{};
                        p.pos=r.point(x,t.y,t.depth);
                        p.left=edge<0;
                        p.pose(edge ? Teeter : Idle);
                        p.tick(r,{0,!edge,!edge,-1},Tick);
                        // Ladders, solid undersides and non-grabbable faces
                        // can legitimately prevent a descent.
                        if (p.clip!=Lower && p.clip!=LowerCorner) continue;
                        ++grips;
                        corners+=edge!=0;
                        // On narrow trim the foot can rest on a different
                        // trile than the hand. Sample just inside the grip.
                        float lip=edge ? r.across(p.pos)-edge*Player::CornerClearance : x;
                        const auto* rim=plane.nearest(lip-edge*.001f,t.y-.001f);
                        if (rim && rim->front()>t.front()) ++interior;
                        if (fabsf(lip-x)>Player::Radius+.001f || p.hanging<0 ||
                            !rim || rim!=&r.platforms[p.hanging] ||
                            r.depth(p.pos)!=rim->depth || r.depth(p.hoistTo)!=rim->depth) {
                            if (++buried<=12) printf("FAIL grip %s.%u x=%g y=%g from=%g to=%g edge=%d\n",
                                sceneFiles[l],s,x,t.y,t.depth,r.depth(p.pos),edge);
                        }
                    }
                    for (int dir:{-1,1}) {
                        float x=dir<0 ? t.lo+.002f : t.hi-.002f;
                        if (plane.nearest(x,t.y-.001f)!=&t || r.sealed(s,x,t.y+.001f,t.depth)) continue;
                        Player p{};
                        p.pos=r.point(x,t.y,t.depth);
                        p.left=dir<0;
                        p.pose(Idle);
                        p.tick(r,{0,true,true,-1},Tick);
                        if (p.clip!=Lower || p.hanging<0) continue;
                        // Skip the descent animation and move one stroke
                        // across the seam from the settled grip.
                        p.rotateGrip(r);
                        p.timer=r.length(HangBack);
                        p.tick(r,{float(dir)},Tick);
                        if (p.clip!=ShimmyBack || p.hanging<0) continue;
                        ++shimmies;
                        auto& held=r.platforms[p.hanging];
                        auto* front=plane.nearest(r.across(p.pos),held.y-.001f);
                        if (front && front->front()>held.front()+.001f && ++buried<=12)
                            printf("FAIL shimmy %s.%u x=%g y=%g depth=%g\n",sceneFiles[l],s,x,t.y,held.depth);
                    }
                }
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
    printf("Masonry: %u stacked joints (%u mixed) across %u scenes, %u failed\n",seams,mixed,affected,broken);
    printf("Walls: %u exterior joints including views, %u failed\n",masked,badMask);
    printf("Grips: %u descents, %u from interior rows, %u corners, %u shimmies, %u buried\n",
           grips,interior,corners,shimmies,buried);
    return !masked || badMask || !seams || !mixed || broken || failed || !drops || !jumps || !interior || !corners || !shimmies || buried;
}
