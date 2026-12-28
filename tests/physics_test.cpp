#include "world_fixture.hpp"
#include <cstring>
#include "physics_checks.inc"

int main(int argc,char** argv) {
    bool handling=argc==3 && !std::strcmp(argv[2],"--handling");
    bool grips=argc==3 && !std::strcmp(argv[2],"--grips");
    bool motion=argc==3 && !std::strcmp(argv[2],"--motion");
    bool items=argc==3 && !std::strcmp(argv[2],"--items");
    bool lower=argc==3 && !std::strcmp(argv[2],"--lower");
    bool landing=argc==3 && !std::strcmp(argv[2],"--landing");
    if (argc!=2 && !landing && !items && !lower && !handling && !grips && !motion) return 2;
    load(argv[1]);
    g.replayEpoch=604800;
    if (landing) return landingChecks(g,stdout)!=0;
    if (items) return itemChecks(g,stdout)!=0;
    if (lower) return lowerChecks(g,stdout)!=0;
    if (motion) return motionChecks(g,stdout)!=0;
    if (grips) return gripChecks(g,stdout)!=0;
    return (handling ? handlingChecks(g,stdout) : physicsChecks(g,stdout))!=0;
}
