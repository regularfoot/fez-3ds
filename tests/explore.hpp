#pragma once
// Host-only search for short input sequences. The public executable has
// no search state, teleport command, path files or level selector.
#include "approach.hpp"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <queue>
#include <unordered_map>
#include <vector>

namespace testpad {
using Buttons=std::vector<uint16_t>;
struct Target {
    char kind;   // d: doorway, i: item, p: point, v: volume
    unsigned index;
    Vec3 point{};
    int requiredSide=-1;
    float tolerance=.45f;
    bool handling() const { return kind=='b' || kind=='t' || kind=='g' || kind=='a'; }
    bool done(const Game& g) const {
        const auto& r=g.room();
        const auto& p=g.player;
        if (kind=='n') {
            int speaker=-1;
            return g.interaction(&speaker)!=Silent && speaker==int(index);
        }
        if (kind=='b') return g.machines.hand.index==int(index) &&
                             g.machines.hand.phase==Handling::Holding;
        if (kind=='a') return r.bodies[index].actor==SuckBlock &&
            g.machines.poses[index].stage==3 && g.machines.poses[index].slot==int(index);
        if (kind=='g') {
            const auto& m=g.machines.poses[index];
            auto pos=m.center(r.bodies[index]);
            if (g.machines.blockTime>0 && g.location==AreaZuZuish) return true;
            return !m.disabled && m.grounded && !g.turning() &&
                   g.machines.hand.phase==Handling::None && (m.quarter&3)==int(point.z) &&
                   fabsf(pos.x-point.x)<.0157f && fabsf(pos.y-57.5f)<.0157f &&
                   fabsf(m.velocity.x)+fabsf(m.velocity.y)+fabsf(m.velocity.z)<.02f;
        }
        if (kind=='t') {
            const auto& m=g.machines.poses[index];
            if (m.hidden || !m.grounded || m.disabled || g.machines.hand.phase!=Handling::None ||
                (requiredSide>=0 && r.side!=unsigned(requiredSide)) || g.turning()) return false;
            Vec3 v=m.center(r.bodies[index]);
            return std::hypot(v.x-point.x,v.y-point.y,v.z-point.z)<=tolerance &&
                   fabsf(m.velocity.x)+fabsf(m.velocity.z)<.02f;
        }
        if (kind=='r') return p.grounded && !g.turning() && g.standingOn()==int(index);
        if (kind=='i' || kind=='d') return reached(g,kind,index);
        if (kind=='k') return p.cryptDoor(r)==int(index) && !g.cinematic() && !g.turning();
        if (requiredSide>=0 && r.side!=unsigned(requiredSide)) return false;
        if (kind=='c') return p.climbing>=0 && p.pos.y>=point.y &&
                               fabsf(r.across(p.pos)-r.across(point))<tolerance;
        if (kind=='y') return p.grounded && p.pos.y>=point.y;
        if (kind=='s') return g.ending.stage==Finale::Capture;
        if (kind=='v') return p.grounded && !g.turning() && g.inPattern(r.secrets[index]);
        return p.grounded && !g.turning() && fabsf(p.pos.y-point.y)<.2f &&
               fabsf(r.across(p.pos)-r.across(point))<tolerance &&
               (kind!='z' || fabsf(r.depth(p.pos)-r.depth(point))<tolerance);
    }
    void initialize(const Game& g) {
        const auto& r=g.room();
        if (kind=='n') {
            point=r.sprites[index].pos;
        } else if (kind=='a') {
            const auto& b=r.bodies[index];
            point={b.params[0],b.params[1],b.params[2]};
            requiredSide=b.flags&3;
        } else if (kind=='r') {
            point=g.machines.poses[index].center(r.bodies[index]);
            point.y+=.5f;
        } else if (kind=='b') {
            point=g.machines.poses[index].center(r.bodies[index]);
            point.y-=.5f;
        } else if (kind=='v') {
            const auto& s=r.secrets[index];
            point=mix(s.low,s.high,.5f);
            point.y-=Player::Height*.5f;
            if (__builtin_popcount(s.sides)==1) requiredSide=__builtin_ctz(s.sides);
        } else if (kind=='i') {
            const auto& item=r.items[index];
            point=g.floatingItem(index);
            point.y-=Player::Height*.5f;
            if (item.kind==Chest) requiredSide=int(item.side);
            else if (item.looseGold() && __builtin_popcount(item.side)==1)
                requiredSide=__builtin_ctz(item.side);
        } else if (kind=='d' || kind=='k') {
            const auto& d=kind=='d' ? r.doors[index] : r.passages[index];
            point=r.doorway(d);
            requiredSide=int(d.side);
        }
    }
    float score(const Game& g) const {
        auto& p=g.player;
        auto& r=g.room();
        if (handling()) {
            auto& m=g.machines.poses[index];
            Vec3 v=m.center(r.bodies[index]);
            float dist=fabsf(r.across(p.pos)-r.across(v));
            float near=fmaxf(0,dist-1.1f)+.12f*fabsf(r.depth(p.pos)-r.depth(v))+
                        1.65f*fabsf(v.y-p.pos.y-.5f)+(p.background ? .5f : 0);
            if (kind=='b') return near;
            if (kind=='g') {
                int turns=(m.quarter-int(point.z))&3;
                float angle=float(turns==3 ? 1 : turns);
                float y=fabsf(v.y-57.5f);
                if (m.disabled) return fabsf(v.x-point.x)+1.4f*angle+.9f*y;
                return fabsf(v.x-point.x)+2.4f*angle+2*y+.5f*near+2;
            }
            if (kind=='a' && m.stage==2 && m.slot==int(index)) return -1;
            float u=fabsf(r.across(point)-r.across(v));
            float d=fabsf(r.depth(point)-r.depth(v));
            float y=point.y-v.y;
            float vertical=fabsf(y)*(y>0 ? 2.f : 1.f);
            if (m.disabled) return u+.47f*d+vertical+1.25f;
            float off=requiredSide>=0 && unsigned(requiredSide)!=r.side ? 1.f : 0;
            if (kind=='a' && !off) d*=.15f;
            return u+d+vertical+off+(m.grounded ? 1.8f+.5f*near : 0.f);
        }
        float dx=fabsf(p.pos.x-point.x),dz=fabsf(p.pos.z-point.z);
        float dy=kind=='r' ? g.machines.poses[index].center(r.bodies[index]).y+.5f-p.pos.y : point.y-p.pos.y;
        float dd=requiredSide<0 ? 0 : (requiredSide-int(r.side)+4)%4;
        float side=(r.side&1) ? dz : dx;
        float other=(r.side&1) ? dx : dz;
        float along=requiredSide<0 ? fminf(side,other+1.6f) : (requiredSide&1 ? dz : dx);
        if (!r.rotatable()) along=side;
        if (kind=='y') along=0;
        if ((kind=='c' || kind=='n') && p.background) along+=2;
        if (kind=='i' && r.items[index].looseGold()) {
            unsigned mask=r.items[index].side;
            unsigned face=r.side^(p.background ? 2 : 0);
            if (!(mask&(1u<<face))) {
                dd=(mask&(1u<<(face^2))) ? 1.65f : 1;
                if ((mask&5)==0) along=dz;
                if ((mask&10)==0) along=dx;
            } else {
                along=side; dd=0;
            }
        }
        float elevation=fabsf(dy)*(dy>0 ? 1.45f : .89f);
        float velocity=dy>1 && p.vertical<0 ? .4f : dy<0 && p.vertical>0 ? .5f : 0;
        return along+elevation+velocity+fminf(dd,4-dd)*1.12f+
               .025f*(dx+dz)+(p.background ? .32f : 0);
    }
};

// Snapshot only value fields. Room geometry, speech, the user's journal
// and imported assets are never copied. Rebuild the contacts for any
// mechanism whose displacement changed while exploring a sibling.
struct Rollback {
    struct Field { uint8_t* addr; size_t length; };
    std::vector<Field> fields;
    size_t size=0;
    Game& g;
    Room& r;
    unsigned level;
    void add(void* addr,size_t length) {
        if (length) fields.push_back({static_cast<uint8_t*>(addr),length});
        size+=length;
    }
    template<class A,class B> void range(A& first,B& last) {
        add(&first,reinterpret_cast<uintptr_t>(&last)-reinterpret_cast<uintptr_t>(&first));
    }
    explicit Rollback(Game& game) : g(game),r(g.room()),level(g.location) {
        // Only trivially copyable members lie within these ranges.
        range(g.player,g.ritual);
        range(g.tour,g.ending);
        if (g.ending.stage!=Finale::Off) add(&g.ending,sizeof(g.ending));
        range(g.gates,g.flow);
        range(g.playTime,g.machines);
        add(g.machines.poses,r.bodyCount*sizeof(BodyPose));
        add(g.machines.timers,r.actionCount*sizeof(float));
        range(g.machines.riderStart,g.combination);
        add(g.combination,sizeof(g.combination));
        range(r.started,r.secrets);
        add(&r.side,sizeof(r.side));
        add(&r.maxWidth,sizeof(r.maxWidth));
        add(&g.soundSequence,sizeof(g.soundSequence));
        add(g.sounds,sizeof(g.sounds));
        // Solver branches can advance the autosave and UI timers. Keep
        // their time out of the verified controller replay and its CRCs.
        range(g.flow.screen,g.flow.finalCredits);
        add(&g.flow.finalCredits,sizeof(g.flow.finalCredits));
    }
    using Buffer=std::vector<uint8_t>;
    Buffer save() const {
        Buffer buffer(size);
        auto* p=buffer.data();
        for (auto f:fields) { std::memcpy(p,f.addr,f.length); p+=f.length; }
        return buffer;
    }
    void restore(const Buffer& buffer) const {
        assert(buffer.size()==size);
        const auto* p=buffer.data();
        bool changed[256]{};
        for (auto f:fields) {
            if (f.addr==reinterpret_cast<uint8_t*>(g.machines.poses) && r.shapeCount) {
                for (unsigned j=0;j<r.bodyCount;++j) {
                    BodyPose to;
                    std::memcpy(&to,p+j*sizeof(to),sizeof(to));
                    const auto& from=g.machines.poses[j];
                    changed[j]=to.disabled!=from.disabled || to.quarter!=from.quarter ||
                        memcmp(&from.displacement,&to.displacement,sizeof(Vec3));
                }
            }
            std::memcpy(f.addr,p,f.length);
            p+=f.length;
        }
        assert(g.location==level);
        if (r.info.motions) r.movePlatforms(g.motionTime);
        if (r.shapeCount) {
            for (unsigned i=0;i<r.bodyCount;++i) g.machines.poses[i].dirty|=changed[i];
            g.syncBodies();
        }
    }
};
struct Move { unsigned held,ticks; };
struct Node {
    unsigned parent,depth;
    Move move;
    float score;
    unsigned order;
    bool operator<(const Node& n) const {
        return score!=n.score ? score>n.score : order>n.order;
    }
};
struct State {
    Rollback::Buffer data;
    unsigned parent;
    Move move;
};

struct Search {
    Game& g;
    Room& r;
    Target goal;
    unsigned limit;
    unsigned attempts=0,expanded=0,frames=0;
    float best=1e6f;
    Vec3 nearest{};
    Buttons closest;
    Rollback rollback;
    std::vector<State> states;
    std::priority_queue<Node> todo;
    std::unordered_map<uint64_t,unsigned> seen;
    const unsigned startFalls,initial;
    bool fine;
    bool avoidPickups=false;
    // A second queue gives a turn to new walkable perches, including
    // ledges away from the destination. Near the apex of an unreachable
    // jump the straight-line heuristic alone exhausts the search budget.
    std::priority_queue<Node> ledges;
    std::unordered_map<uint64_t,float> perches;
    std::unordered_map<unsigned,bool> visited;
    uint64_t perch() const {
        auto& p=g.player;
        uint64_t id=uint64_t(int(p.pos.x+.5f)&0x3ff);
        id=(id<<10)|(int(p.pos.z+.5f)&0x3ff);
        id=(id<<12)|(int(p.pos.y*2+.5f)&0xfff);
        id=(id<<3)|(r.side<<1)|p.background;
        return (id<<3)|(p.grounded?1:0)|(p.climbing>=0?2:0)|(p.hanging>=0?4:0);
    }
    Search(Game& game,Target target,unsigned budget,unsigned held=0,bool detailed=false)
      :g(game),r(game.room()),goal(target),limit(budget),rollback(g),
       startFalls(g.falls),initial(held),fine(detailed) { goal.initialize(g); }
    uint64_t key(unsigned held) const {
        const auto& p=g.player;
        uint64_t h=14695981039346656037ull;
        auto add=[&](int n) { h=(h^uint32_t(n))*1099511628211ull; };
        add(int(r.side)); add(p.background); add(p.grounded);
        add(int(std::lround((fine ? 5 : 2)*p.pos.x)));
        add(int(std::lround((fine ? 5 : 2)*p.pos.z)));
        add(int(std::lround((fine ? 4 : 2)*p.pos.y)));
        add(int(std::lround(p.speed/(fine ? 1.5f : 3.2f))));
        add(int(std::lround(p.vertical/(fine ? 2.5f : 5.f))));
        add(p.climbing); add(p.hanging); add(p.pulling()); add(p.windup>0);
        add(p.freeFall); add(p.regrab>0); add(p.clip==ShimmyBack || p.clip==ShimmyFront);
        if (p.hanging>=0) {
            // At a shared lip the same direction can mean jump, pull,
            // or shimmy. A fresh Up also differs from holding it.
            add(p.clip); add(p.left); add(p.corner); add(p.gripSide);
            add(p.upHeld); add(p.downHeld);
            add(p.timer>=r.length(p.clip)-.0001f);
        }
        if (g.turning()) add(int(g.turnTime*60)+g.turnDir*100);
        if (r.cmy()) add(int((uint64_t(g.crystalMs)*38%960000)/15000));
        add(p.swimming()); add(p.motion); add(g.page); add(unsigned(g.effect));
        if (g.busy()) add(int(g.effectTime*10));
        if (g.enteringTunnel) add(int(g.turnTime*20));
        if (p.pulling() || p.clip==Wakeup) add(int(p.timer*10));
        if (g.speech()) add(int(g.pageTime*10));
        add(held&(A|X|B)); add(g.progress.collected[g.location]); add(g.machines.hand.index);
        if (goal.handling()) {
            add(g.machines.hand.phase); add(p.left); add(p.carrying);
            for (unsigned j=0;j<r.bodyCount;++j) {
                auto& m=g.machines.poses[j];
                if (r.bodies[j].actor!=Box && r.bodies[j].actor!=SinkBox && j!=goal.index) continue;
                Vec3 pos=m.center(r.bodies[j]);
                add(int(pos.x*3)); add(int(pos.z*3)); add(int(pos.y*3));
                if (goal.kind=='a') { add(m.stage); add(m.slot); }
                add(m.grounded); add(m.quarter); add(int(r.across(m.velocity)));
            }
        }
        if (r.info.motions || g.location==AreaPyramid || r.shapeCount)
            add(p.motion || fine ? int(g.motionTime*2)%42 : int(g.motionTime/3)%6);
        return h;
    }
    bool advance(Move& move,unsigned previous) {
        for (unsigned i=0;i<move.ticks;++i) {
            Input input=decode(move.held,i ? move.held : previous);
            const auto loot=g.progress.collected[g.location];
            g.tick(input);
            ++frames;
            if (avoidPickups && (loot!=g.progress.collected[g.location] || g.presenting())) return false;
            // A lethal landing is grounded before respawn increments falls.
            if (g.player.clip==Die || g.falls!=startFalls || g.location!=rollback.level || g.phase!=Playing ||
                g.player.sinking || g.holes.captive>=0 || g.machines.injury>0 || g.overlay!=Overlay::None) return false;
            if (goal.handling() && g.player.carrying && g.machines.hand.index!=int(goal.index)) return false;
            if (goal.done(g)) { move.ticks=i+1; return true; }
        }
        return true;
    }
    Buttons route(unsigned parent,Move move) const {
        Buttons tape;
        while (true) {
            tape.insert(tape.end(),move.ticks,uint16_t(move.held));
            if (!parent) break;
            auto& s=states[parent];
            move=s.move;
            parent=s.parent;
        }
        std::reverse(tape.begin(),tape.end());
        return tape;
    }
    std::vector<Move> moves(unsigned prev) const {
        std::vector<Move> actions;
        actions.reserve(20);
        auto offer=[&](unsigned held,unsigned ticks) { actions.push_back({held,ticks}); };
        auto& p=g.player;
        if (g.speech()) { offer(prev&B ? 0 : B,6); return actions; }
        if (g.busy()) { offer(0,30); return actions; }
        if (g.turning()) { offer(0,1); return actions; }
        if (p.pulling() || p.clip==Wakeup || g.cinematic()) { offer(0,17); return actions; }
        if (goal.handling()) {
            if (g.machines.hand.busy()) { offer(0,60); return actions; }
            const auto& m=g.machines.poses[goal.index];
            Vec3 pos=m.center(r.bodies[goal.index]);
            float offset=r.across(pos)-r.across(p.pos);
            if (p.carrying) {
                if (!(prev&X)) {
                    offer(X,48);
                    offer(X|(p.left ? Left : Right),56);
                }
                offer(0,10);
                offer(Left,8); offer(Right,8);
            } else if (p.grounded && fabsf(offset)<1.6f && fabsf(pos.y-p.pos.y-.5f)<.525f) {
                if (!(prev&X)) offer(X,82);
                if (goal.kind!='b') {
                    offer(offset<0 ? Left : Right,45);
                    offer(offset<0 ? Left : Right,75);
                }
            } else if (!m.grounded) offer(0,60);
            if (goal.kind!='b' && !p.carrying) offer(0,95);
        }
        if (goal.kind=='i' && g.chest()==int(goal.index)) offer(prev&X ? 0 : X,1);
        if (g.canRotate()) {
            if (!(prev&R)) offer(R,27);
            if (!(prev&L)) offer(L,27);
        }
        bool floor=p.grounded || p.swimming();
        bool onWall=p.hanging>=0 || p.climbing>=0;
        float gap=fabsf(r.across(goal.point)-r.across(p.pos));
        auto stride=unsigned(floor || onWall ? (fine ? 13 : 24) : (fine ? 9 : 15));
        unsigned toward=r.across(goal.point)>=r.across(p.pos) ? Right : Left;
        if (gap<1.6f && gap>.1f) offer(toward,1+unsigned(gap*12));
        offer(Left,stride); offer(Right,stride);
        if (floor && !onWall && !fine) { offer(Left,10); offer(Right,10); }
        if (floor || onWall || p.grace>0) {
            if (!(prev&A)) {
                offer(A|Left,20); offer(A|Right,20); offer(A,15);
                if (goal.point.y<p.pos.y || onWall || fine) offer(A|Down,10);
                if (fine) { offer(A|Left,8); offer(A|Right,8); }
            }
        }
        if (!floor && !onWall && p.vertical<4) {
            offer(Up,16);
            offer(Up|Left,17); offer(Up|Right,17);
        }
        if (r.info.climbs || onWall || p.swimming()) {
            offer(Up,22); offer(Down,18);
            if (p.climbing>=0 || fine) { offer(Up|Left,19); offer(Up|Right,19); }
            if (goal.kind=='c') {
                offer(Up,6); offer(Up,43);
                if (p.grounded || p.climbing>=0) offer(Up|A,25);
            }
        }
        if (!floor && (prev&A) && p.vertical>0) offer(prev,18);
        if (onWall || !floor || prev || r.info.motions || r.shapeCount) offer(0,onWall ? 8 : stride);
        if (r.info.motions) offer(0,60);
        return actions;
    }
    bool solve(Buttons& found) {
        if (goal.done(g)) { found.clear(); return true; }
        states.push_back({rollback.save(),0,{initial,0}});
        todo.push({0,0,{initial,0},0,0});
        bool solved=false;
        while (!todo.empty() && expanded<limit && !solved) {
            bool focus=!ledges.empty() && expanded%3==1;
            auto& queue=focus ? ledges : todo;
            Node n=queue.top(); queue.pop();
            if (!visited.emplace(n.order,true).second) continue;
            rollback.restore(states[n.parent].data);
            unsigned parent=n.parent;
            if (n.depth) {
                bool ok=advance(n.move,states[parent].move.held);
                assert(ok && !goal.done(g));
                parent=unsigned(states.size());
                states.push_back({rollback.save(),n.parent,n.move});
            }
            ++expanded;
            for (auto move:moves(n.move.held)) {
                ++attempts;
                rollback.restore(states[parent].data);
                if (!advance(move,n.move.held)) continue;
                if (goal.done(g)) { found=route(parent,move); solved=true; break; }
                unsigned depth=n.depth+move.ticks;
                uint64_t k=key(move.held);
                auto it=seen.find(k);
                if (it!=seen.end() && it->second<=depth) continue;
                seen[k]=depth;
                float dist=goal.score(g);
                if (dist<best) {
                    best=dist;
                    nearest=g.player.pos;
                    closest=route(parent,move);
                }
                if (g.busy() && g.acquired==goal.index && goal.kind=='i') dist=-50;
                const auto& p=g.player;
                bool contact=p.grounded || p.climbing>=0 || p.hanging>=0;
                float cost=depth*(fine ? .009f : .005f);
                float score=dist+cost+(contact ? 0 : .62f);
                todo.push({parent,depth,move,score,attempts});
                if (contact && !g.turning()) {
                    auto id=perch();
                    float height=goal.point.y-p.pos.y;
                    float bias=goal.kind=='y' ? 0 : fminf(4.f,.28f*dist);
                    float val=fabsf(height)*1.8f+bias+.5f*cost;
                    auto old=perches.find(id);
                    if (old!=perches.end() && old->second-.55f<=val) continue;
                    perches[id]=val;
                    ledges.push({parent,depth,move,val,attempts});
                }
            }
        }
        rollback.restore(states.front().data);
        return solved;
    }
};
}
