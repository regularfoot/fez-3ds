#include "world_fixture.hpp"
#include "physics_checks.inc"

int main(int argc,char** argv) {
    if (argc!=2) return 2;
    load(argv[1]);
    g.replayEpoch=604800;
    return physicsChecks(g,stdout)!=0;
}
