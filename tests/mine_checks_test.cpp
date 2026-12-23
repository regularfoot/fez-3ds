#include "world_fixture.hpp"
#include "mine_checks.inc"

int main(int argc,char** argv) {
    if (argc!=2) return 2;
    load(argv[1]);
    return checks(g,stdout);
}
