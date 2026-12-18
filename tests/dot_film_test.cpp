// Compare consecutive samples of Dot's actual coloured faces, aligned
// using the host projection. This also covers the pauses between HUD pages.
#include "film.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

using capture::require;
static capture::View view;

struct Projection {
    unsigned tick;
    float x,y,left,top,right,bottom;
};

struct Patch {
    static constexpr int radius=9;
    static constexpr int side=2*radius+1;
    float rgb[side*side][3]{};
    bool visible[side*side]{};
    double brightness=0,change=0;

    void sample(const Projection& p,const Patch& previous) {
        // Sample an ellipse wholly inside the tesseract. Adjust the pitch
        // every tick, including the first zoom from larger than the screen.
        int n=0,shared=0;
        for (int v=-radius;v<=radius;++v) for (int u=-radius;u<=radius;++u) {
            if (u*u+v*v>radius*radius) continue;
            float x=p.x-.5f+(p.right-p.left)*u*(.30f/radius);
            float y=p.y-.5f+(p.bottom-p.top)*v*(.30f/radius);
            if (!(x>=0 && x<399 && y>=0 && y<239)) continue;
            int k=u+radius+(v+radius)*side;
            visible[k]=true;
            ++n;
            if (previous.visible[k]) ++shared;
            float dx=x-int(x),dy=y-int(y);
            const auto* px=view.video+3*(240*int(x)+239-int(y));
            for (int j=0;j<3;++j) {
                float a=px[j]*(1-dx)+px[720+j]*dx;
                float b=px[j-3]*(1-dx)+px[720+j-3]*dx;
                float c=a*(1-dy)+b*dy;
                rgb[k][j]=c;
                brightness+=c;
                if (previous.visible[k]) change+=std::abs(c-previous.rgb[k][j]);
            }
        }
        require(n>=24,"Dot outside the LCD");
        brightness/=3*n;
        if (shared) change/=3*shared;
    }
};

int main(int argc,char** argv) {
    require(argc==3 || argc==4,"dot-film-test dot.csv fez-film.bin [first-tick]");
    FILE *projections=std::fopen(argv[1],"r"),*film=std::fopen(argv[2],"rb");
    uint32_t header[4]{};
    require(film && std::fread(header,4,4,film)==4 && header[0]==0x324d5a46 &&
            header[1]==408 && header[2]==2 && header[3]>=268 && header[3]<4096,
            "Expected a full world-film3d60 recording");
    char line[256];
    constexpr char prefix[]="tick,x,y,left,top,right,bottom,";
    require(projections && std::fgets(line,sizeof(line),projections) &&
            !std::strncmp(line,prefix,sizeof(prefix)-1),"Bad Dot track");
    Patch previous[2]{};
    unsigned frame=0,total=0;
    if (argc==4) {
        char* tail=nullptr;
        auto start=std::strtoul(argv[3],&tail,10);
        require(tail!=argv[3] && !*tail && start<=90000,"Invalid first tick");
        frame=unsigned(start);
    }
    std::puts("tick,left,right,changeLeft,changeRight");
    while (std::fgets(line,sizeof(line),projections)) {
        Projection p{};
        require(std::sscanf(line,"%u,%f,%f,%f,%f,%f,%f",&p.tick,&p.x,&p.y,&p.left,
                           &p.top,&p.right,&p.bottom)==7 && (total ? frame==p.tick : frame<=p.tick),
                "Missing projection");
        while (frame<p.tick) {
            require(!std::fseek(film,header[3],SEEK_CUR),"No audio record");
            for (int i=0;i<2;++i) view.read(film,true);
            ++frame;
        }
        require(!std::fseek(film,header[3],SEEK_CUR),"No audio record");
        for (auto& last:previous) {
            view.read(film);
            Patch current{};
            current.sample(p,last);
            last=current;
        }
        std::printf("%u,%.3f,%.3f,%.3f,%.3f\n",frame,previous[0].brightness,previous[1].brightness,
                    previous[0].change,previous[1].change);
        ++total;
        ++frame;
    }
    require(total>(argc==4 ? 1800u : 5000u) && std::feof(projections),"Incomplete Dot track");
    std::fclose(projections);
    std::fclose(film);
}
