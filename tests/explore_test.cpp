#include "world_fixture.hpp"
#include "explore.hpp"
#include <fstream>
#include <sstream>
#include <iostream>
#include <set>

namespace {
using namespace testpad;
std::string runs(const Buttons& tape) {
    std::ostringstream line;
    for (unsigned i=0;i<tape.size();) {
        unsigned j=i+1;
        while (j<tape.size() && tape[i]==tape[j]) ++j;
        line<<' '<<tape[i]<<':'<<j-i;
        i=j;
    }
    return line.str();
}
void prepare(unsigned l,unsigned entry) {
    arrival(g,l,entry);
}
bool replay(Buttons& tape,Target target,unsigned l,const std::vector<unsigned>& rooms={}) {
    RouteProgress route{l,rooms.data(),unsigned(rooms.size())};
    unsigned held=0;
    for (auto v:tape) {
        g.tick(decode(v,held));
        held=v;
        if (!route.advance(g)) return false;
    }
    return route.complete(g,l) && target.done(g);
}
bool search(unsigned l,unsigned entry,Target target,unsigned max,bool fine) {
    prepare(l,entry);
    Search probe(g,target,max,0,fine);
    Buttons tape;
    bool ok=probe.solve(tape);
    if (ok) {
        prepare(l,entry);
        if (!replay(tape,probe.goal,l)) {
            std::cerr<<"Branch replay divergence in "<<sceneFiles[l]<<" "<<entry<<" "
                     <<target.kind<<target.index<<runs(tape)<<std::endl;
            std::abort();
        }
    }
    std::cout<<(ok ? "ok " : "miss ")<<sceneFiles[l]<<' '<<entry<<' '<<target.kind<<target.index
             <<' '<<probe.expanded<<' '<<probe.frames;
    if (ok) std::cout<<runs(tape);
    else std::cout<<' '<<probe.best<<' '<<probe.nearest.x<<','<<probe.nearest.y<<','<<probe.nearest.z
                  <<runs(probe.closest);
    std::cout<<std::endl;
    return ok;
}
int verify(const std::string& file) {
    std::ifstream input(file);
    assert(input.good());
    unsigned items=0,doors=0,frames=0,bad=0;
    std::set<unsigned> rooms;
    std::set<std::pair<unsigned,std::string>> seen;
    std::string line;
    while (std::getline(input,line)) {
        std::istringstream parser(line.substr(0,line.find('#')));
        std::string name,label;
        unsigned l=0,entry;
        if (!(parser>>name)) continue;
        while (l<LocationCount && name!=sceneFiles[l]) ++l;
        std::string start;
        assert(l<LocationCount && parser>>start>>label);
        std::istringstream route(start);
        assert(route>>entry);
        std::vector<unsigned> via;
        std::string scene;
        if (!route.eof()) assert(route.get()=='>' && start.back()!='>');
        while (std::getline(route,scene,'>')) {
            unsigned id=0;
            while (id<LocationCount && scene!=sceneFiles[id]) ++id;
            assert(id<LocationCount);
            via.push_back(id);
        }
        assert(route.eof() && (via.empty() || via.back()==l));
        const auto& r=g.levels[l];
        assert(entry<r.info.portals && label.size()>=2);
        Target target{label[0],unsigned(stoul(label.substr(1)))};
        if (target.kind=='i') {
            assert(target.index<r.info.items && !r.items[target.index].source());
            ++items;
        } else {
            assert(target.kind=='d' && target.index<r.info.portals && entry!=target.index);
            ++doors;
        }
        assert(seen.emplace(l,label).second);
        rooms.insert(l);
        Buttons tape;
        char colon;
        unsigned mask,ticks;
        while (parser>>mask) {
            assert(parser>>colon>>ticks && colon==':' && mask<4096 && ticks && ticks<=3600);
            assert((mask&(Left|Right))!=(Left|Right) && (mask&(Up|Down))!=(Up|Down));
            tape.insert(tape.end(),ticks,uint16_t(mask));
        }
        assert(!tape.empty() && parser.eof());
        prepare(l,entry);
        if (target.done(g) || !replay(tape,target,l,via)) {
            std::cerr<<"diverged "<<name<<' '<<label<<" from "<<entry<<" at "<<g.player.pos.x
                     <<','<<g.player.pos.y<<','<<g.player.pos.z<<" side "<<g.room().side<<'\n';
            ++bad;
        }
        frames+=unsigned(tape.size());
    }
    assert(items>100 && doors>150 && rooms.size()>90);
    if (bad) return 1;
    std::cout<<"OK: "<<items<<" pickups and "<<doors<<" doorway approaches across "<<rooms.size()
             <<" arrival fixtures, "<<frames<<" controller ticks, no falls\n";
    return 0;
}
void exercise(const std::string& query,const std::string& what,unsigned max,bool fine,int first) {
    unsigned total=0,passed=0;
    for (unsigned l=0;l<LocationCount;++l) {
        if (query=="tail") { if (l<AreaSkull) continue; }
        else if (query!="*" && sceneFiles[l]!=query) continue;
        auto& r=g.levels[l];
        if (!r.info.portals || l==AreaVillageville3DEnd32 || l==AreaVillageville3DEnd64) continue;
        auto tryGoal=[&](Target goal) {
            unsigned k=first<0 ? 0u : unsigned(first);
            if (k>=r.info.portals) return;
            unsigned stop=first<0 ? r.info.portals : k+1;
            ++total;
            for (;k<stop;++k) {
                if (goal.kind=='d' && goal.index==k) continue;
                if (search(l,k,goal,max,fine)) { ++passed; break; }
            }
        };
        if (what=="all" || what=="i") {
            for (unsigned j=0;j<r.info.items;++j) if (!r.items[j].source()) tryGoal({'i',j});
        }
        if (what=="all" || what=="d") {
            if (r.info.portals>1) for (unsigned j=0;j<r.info.portals;++j) tryGoal({'d',j});
        }
        if (what=="summit" && l==AreaPyramid) tryGoal({'s',0,{25,167.5f,25}});
        if (what.size()>1 && isdigit(what[1])) tryGoal({what[0],unsigned(stoul(what.substr(1)))});
    }
    std::cerr<<passed<<"/"<<total<<" with real controller input from arrival fixtures"<<std::endl;
}
}
int main(int argc,char** argv) {
    assert(argc>=4);
    load(argv[1]);
    if (std::string(argv[2])=="--verify") return verify(argv[3]);
    assert(argc>=5);
    exercise(argv[2],argv[3],std::stoul(argv[4]),argc>5 && atoi(argv[5]),argc>6 ? atoi(argv[6]) : -1);
}
