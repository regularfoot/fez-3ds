// Sweep the static supports of every outdoor projection. This is a geometry
// test. shadow.txt separately reaches one of these roofs with normal inputs.
#include "room.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>

using namespace fez;

static void readScene(Room& room,const char* root,unsigned level) {
    auto name=std::string(root)+"/"+sceneFiles[level]+".bin";
    FILE* file=std::fopen(name.c_str(),"rb");
    assert(file && room.read(file));
    std::fclose(file);
}

// The imported lift groups stand in the open. Test a rider at eight
// phases of the motion and turn through all views without walking.
static void lifts(const char* root) {
    static Game game;
    unsigned groups=0,steps=0,turns=0,launches=0,contacts=0;
    for (unsigned level=0;level<LocationCount;++level) {
        game.location=level;
        auto& r=game.room();
        readScene(r,root,level);
        if (!r.info.motions || !r.rotatable() || !r.outside()) continue;
        groups+=r.info.motions;
        for (unsigned side=0;side<4;++side) for (const Platform& tile:r.supports(side)) {
            if (!tile.solid() || !tile.motion || tile.thin()) continue;
            const auto& m=r.motions[tile.motion-1];
            float mid=(tile.lo+tile.hi)*.5f;
            for (int phase=0;phase<8;++phase) {
                game.motionTime=m.offset+m.steps[0].seconds*phase*.25f;
                r.movePlatforms(game.motionTime);
                if (!r.supports(side).exposed(tile,mid)) continue;
                r.side=side;
                auto& p=game.player;
                p=Player{};
                auto origin=r.point(mid,tile.y,tile.depth);
                p.pos=origin;
                p.pose(Idle);
                p.tick(r,{},Tick);
                assert(p.grounded && p.motion==tile.motion);
                for (int turn=0;turn<4;++turn) {
                    if (turn) {
                        game.turn(1,Tick);
                        while (game.turning()) game.turn(0,Tick);
                        ++turns;
                    }
                    for (int i=0;i<36;++i) {
                        game.moveEnvironment(Tick);
                        float release=p.releaseDelta;
                        bool rear=p.background;
                        p.tick(r,{},Tick);
                        // Pistons intentionally eject the rider at the
                        // end of the fast upward stroke. Validate both
                        // conservation of momentum and the speed limit.
                        if (m.piston() && release>.01f) {
                            float expected=fminf(.4f/Tick,.85f*release/Tick-.4725f);
                            assert(!p.grounded && !p.motion && fabsf(p.vertical-expected)<.001f);
                            assert(fabsf(p.pos.y-(tile.y+expected*Tick))<.001f);
                            assert(fabsf(r.across(origin)-r.across(p.pos))<.001f);
                            float sign=rear ? -1.f : 1.f;
                            float depth=sign*r.depth(origin);
                            auto hit=r.collision(rear).walls(sign*r.across(origin),p.pos.y,depth);
                            if (fabsf(depth-sign*r.depth(p.pos))>.001f) {
                                // Only the lip above the last cave piston
                                // overlaps the ascending player's corners.
                                assert(level==AreaPivotThreeCave && tile.motion==3 && hit.any);
                                assert(fabsf(hit.depth-sign*r.depth(p.pos))<.001f);
                                assert(fabsf(hit.depth-depth-.627f)<.003f);
                                ++contacts;
                            }
                            ++launches;
                            turn=4;
                            break;
                        }
                        assert(p.grounded && p.motion==tile.motion && fabsf(p.pos.y-tile.y)<.001f);
                        assert(fabsf(p.pos.x-origin.x)<.001f && fabsf(p.pos.z-origin.z)<.001f);
                        ++steps;
                    }
                }
            }
        }
    }
    assert(groups==83 && turns>=20880 && steps>=1006840 && launches==836 && contacts==4);
    std::printf("OK: %u moving groups, %u turns, %u rider steps, %u piston launches\n",
                groups,turns,steps,launches);
}

// Walk and reverse after a real quarter turn from five points including
// the edges. Projected floors may meet across a gap in depth. Gomez may
// change supports there only after the last foot clears his original one.
static void edges(const char* root) {
    static Game game;
    unsigned turns=0,steps=0,scenes=0,transfers=0;
    for (unsigned level=0;level<LocationCount;++level) {
        game.location=level;
        auto& r=game.room();
        readScene(r,root,level);
        if (!r.rotatable() || !r.outside()) continue;
        unsigned before=turns;
        for (unsigned side=0;side<4;++side) for (const Platform& tile:r.supports(side)) {
            if (!tile.solid() || tile.motion || tile.thin()) continue;
            for (float fraction:{.01f,.25f,.5f,.75f,.99f}) {
                float x=tile.lo+fraction*(tile.hi-tile.lo);
                if (!r.supports(side).exposed(tile,x)) continue;
                r.side=side;
                Player start{};
                start.pos=r.point(x,tile.y,tile.depth);
                start.pose(Idle);
                start.tick(r,{},Tick);
                if (!start.grounded || fabsf(r.depth(start.pos)-tile.depth)>.1f) continue;
                for (int direction:{-1,1}) {
                    r.side=side;
                    game.player=start;
                    game.turn(direction,Tick);
                    while (game.turning()) game.turn(0,Tick);
                    float z=r.depth(start.pos);
                    if (!r.supports().walls(r.across(start.pos),start.pos.y,z).behind) continue;
                    ++turns;
                    assert(game.player.grounded && game.player.background &&
                           fabsf(r.depth(game.player.pos)-z)<.001f);
                    for (int sign:{-1,1}) {
                        auto p=game.player;
                        Input input{};
                        input.move=sign;
                        for (int i=0;i<38;++i) {
                            if (i==17) input.move=-input.move;
                            float old=r.depth(p.pos);
                            p.tick(r,input,Tick);
                            if (!p.grounded || fabsf(p.pos.y-tile.y)>.001f) break;
                            auto hit=r.supports().walls(r.across(p.pos),p.pos.y,z);
                            if (!hit.behind) break;
                            ++steps;
                            assert(p.background && r.depth(p.pos)<hit.depth-.25f);
                            if (fabsf(r.depth(p.pos)-old)<.001f) continue;
                            ++transfers;
                            auto plane=r.collision(true);
                            float center=-r.across(p.pos),foot=Player::Radius-.001f;
                            for (float u:{center,center-foot,center+foot}) {
                                for (const auto& t:plane.contacts(u,u)) {
                                    if (u>=t.hi || !t.solid() || fabsf(t.y-tile.y)>.0001f) continue;
                                    assert(fabsf(t.depth+old)>t.halfDepth());
                                }
                            }
                        }
                    }
                }
            }
        }
        if (turns>before) ++scenes;
    }
    assert(turns>=68000 && scenes>=18 && steps>4500000 && transfers>5000);
    std::printf("OK: %u quarter-turns behind cover, %u scenes, %u steps, "
                "%u transfers after both feet clear the previous support\n",turns,scenes,steps,transfers);
}

int main(int argc,char** argv) {
    if (argc==3 && std::string(argv[2])=="--edges") {
        assert(gomez.load(argv[1]));
        edges(argv[1]);
        return 0;
    }
    bool analog=argc==3 && std::string(argv[2])=="--circle-pad";
    bool jumps=analog || (argc==3 && std::string(argv[2])=="--jumps");
    assert((argc==2 || jumps) && gomez.load(argv[1]));
    if (argc==2) lifts(argv[1]);
    // Test both sides of the run threshold and the first value outside
    // the HID dead zone. Include a reversal while jumping and two on foot.
    constexpr int pad[]={145,26,54,72,73,117};
    unsigned tested=0,steps=0,scenes=0,airborne=0;
    for (unsigned level=0;level<LocationCount;++level) {
        Room r;
        readScene(r,argv[1],level);
        if (!r.rotatable() || !r.outside()) continue;
        unsigned before=tested;
        for (unsigned side=0;side<4;++side) for (const Platform& tile:r.supports(side)) {
            if (!tile.solid() || tile.motion || tile.thin()) continue;
            const float x=(tile.hi+tile.lo)*.5f;
            if (!r.supports(side).exposed(tile,x)) continue;
            r.side=side;
            Player start{};
            start.pos=r.point(x,tile.y,tile.depth);
            start.pose(Idle);
            start.tick(r,{},Tick);
            if (!start.grounded || fabsf(r.depth(start.pos)-tile.depth)>.1f) continue;
            for (unsigned angle=1;angle<4;++angle) {
                r.side=(side+angle)%4;
                auto rear=start;
                float z=r.depth(start.pos);
                auto wall=[&](Vec3 pos) {
                    // Query occlusion at the original depth independently
                    // of the current player's selected collision plane.
                    return r.supports().walls(r.across(pos),pos.y,z);
                };
                if (!wall(start.pos).behind) continue;
                ++tested;
                rear.determineBackground(r);
                rear.hugWalls(r);
                assert(rear.background && fabsf(r.depth(rear.pos)-z)<.001f);
                auto settled=rear;
                settled.tick(r,{},Tick);
                assert(settled.grounded && settled.background &&
                       fabsf(settled.pos.y-tile.y)<.001f && fabsf(r.depth(settled.pos)-z)<.001f);
                for (unsigned k=0;k<(analog ? 6u : 1u);++k) for (float sign:{1.f,-1.f}) {
                    float direction=sign*pad[k]/145.f;
                    auto p=rear;
                    Input input{};
                    input.move=direction;
                    for (int i=0;i<(analog ? 68 : 42);++i) {
                        if (analog && (i==21 || i==44)) input.move=-input.move;
                        p.tick(r,input,Tick);
                        if (!p.grounded || p.pos.y!=tile.y) break;
                        auto hit=wall(p.pos);
                        if (!hit.behind) break;
                        ++steps;
                        if (!p.background || r.depth(p.pos)>=hit.depth-.25f) {
                            std::fprintf(stderr,"%s: side %u -> %u, depth %.3f -> %.3f at %.3f,%.3f,%.3f\n",
                                sceneFiles[level],side,r.side,z,r.depth(p.pos),p.pos.x,p.pos.y,p.pos.z);
                            return 1;
                        }
                    }
                    if (!jumps) continue;
                    for (int launch:{0,9}) {
                        auto jumper=rear;
                        input.move=direction;
                        for (int i=0;i<72;++i) {
                            input.jump=i==launch;
                            input.jumpHeld=i>=launch && i<launch+18;
                            if (analog && i==launch+12) input.move=-input.move;
                            float old=r.depth(jumper.pos);
                            jumper.tick(r,input,Tick);
                            if (jumper.climbing>=0 || jumper.hanging>=0) break;
                            auto hit=r.supports().walls(r.across(jumper.pos),jumper.pos.y,old);
                            if (!hit.behind) break;
                            // A landing can legally select a new projected floor.
                            if (jumper.grounded) continue;
                            ++airborne;
                            if (!jumper.background || r.depth(jumper.pos)>=hit.depth-.01f) {
                                std::fprintf(stderr,"%s: jump %u -> %u, frame %d, depth %.3f -> %.3f\n",
                                    sceneFiles[level],side,r.side,i,old,r.depth(jumper.pos));
                                return 1;
                            }
                        }
                    }
                }
            }
        }
        if (tested>before) ++scenes;
    }
    assert(scenes>=18 && tested>24000 && steps>1600000);
    std::printf("OK: %u rear positions across %u scenes, %u grounded steps behind cover\n",tested,scenes,steps);
    if (jumps) {
        assert(airborne>3800000);
        std::printf("OK: %u airborne steps behind cover, standing and running jumps in both directions\n",airborne);
    }
    if (analog) {
        assert(steps>18000000 && airborne>23000000);
        std::puts("OK: Circle Pad 26, 54, 72, 73, 117, 145 of 145, reversing on the floor and in the air");
    }
}
