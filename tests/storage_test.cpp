#include "storage.hpp"
#include <cstdio>
#include <cstring>

int main(int argc,char** argv) {
    if (argc<3 || argc>4) return 2;
    auto result=fez::storage::inspect(argv[1]);
    const char* labels[]={"ready","missing","incompatible","incomplete","load-error"};
    const char* state=labels[int(result.status)];
    if (std::strcmp(state,argv[2]) || (argc==4 && std::strcmp(argv[3],result.name))) {
        std::fprintf(stderr,"Unexpected preflight: %s (%s)\n",state,result.name);
        return 1;
    }
    return 0;
}
