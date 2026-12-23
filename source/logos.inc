// Orthographic title graphics. Union the samples of adjacent faces before
// resolving, so a projected cube never has a light crack along a shared edge.
struct LogoPoint { float x,y; };
struct LogoRaster {
    uint16_t grid[240][400]{};
    int left=400,right=0,top=240,bottom=0;
    void span(int sy,float x1,float x2) {
        int begin=int(ceilf(fmaxf(0,x1*4-.5f))), end=int(ceilf(fminf(1600,x2*4-.5f)));
        if (begin>=end) return;
        int y=sy/4, shift=(sy&3)*4;
        if (begin/4<left) left=begin/4;
        if ((end+3)/4>right) right=(end+3)/4;
        if (y<top) top=y;
        if (y+1>bottom) bottom=y+1;
        auto& row=grid[y];
        const unsigned nibble=15u<<shift;
        for (int ix=begin/4;ix*4<end;++ix) {
            unsigned mask=nibble;
            if (ix*4<begin) mask&=0xffffu<<(shift+begin-ix*4);
            if (ix*4+4>end) mask&=(1u<<(shift+end-ix*4))-1;
            row[ix]|=mask;
        }
    }
    void quad(LogoPoint a,LogoPoint b,LogoPoint c,LogoPoint d) {
        const LogoPoint p[]={a,b,c,d,a};
        float lo=240,hi=0;
        for (int i=0;i<4;++i) {
            lo=fminf(lo,p[i].y);
            hi=fmaxf(hi,p[i].y);
        }
        int start=int(ceilf(fmaxf(0,lo*4-.5f))), stop=int(ceilf(fminf(960,hi*4-.5f)));
        if (start>=stop) return;
        float slope[4]{};
        for (int i=0;i<4;++i)
            if (p[i].y!=p[i+1].y) slope[i]=(p[i+1].x-p[i].x)/(p[i+1].y-p[i].y);
        for (int j=start;j<stop;++j) {
            float y=(j+.5f)*.25f,x1=400,x2=0;
            for (int i=0;i<4;++i) if ((p[i].y>y)!=(p[i+1].y>y)) {
                float x=p[i].x+(y-p[i].y)*slope[i];
                x1=fminf(x1,x);
                x2=fmaxf(x2,x);
            }
            span(j,x1,x2);
        }
    }
    void resolve(Canvas c,unsigned color) {
        for (int y=top;y<bottom;++y) for (int x=left;x<right;++x) {
            unsigned bits=grid[y][x];
            if (!bits) continue;
            grid[y][x]=0;
            unsigned n=bits==0xffff ? 16 : __builtin_popcount(bits);
            auto& dst=c.tile[Canvas::offset(x,y)];
            // Subtractive mixing on white also preserves all overlaps
            // of the three moving cyan, magenta and yellow planes.
            unsigned prior=dst ? dst : 0xffffffffu;
            dst=255;
            for (unsigned shift=0;shift<24;shift+=8) {
                int old=(prior>>(shift+8))&255;
                int loss=((255-((color>>shift)&255))*n+8)/16;
                if (old>loss) dst|=unsigned(old-loss)<<(shift+8);
            }
        }
        left=400; right=0; top=240; bottom=0;
    }
};
static LogoRaster logo;

static void polytron(Canvas c,float seconds) {
    constexpr unsigned inks[]={0x00aaff,0xffff00,0xff6a00,0};
    float t=bounded(seconds/1.75f);
    for (int i=0;i<4;++i) {
        float b=1-powf(t,float(6-i));
        float a=.86f*(1-b*b*b*b);
        if (a<=0) continue;
        LogoPoint last[2]{};
        int count=int(ceilf(96*bounded((a-.2f)/.6f)));
        for (int j=0;j<=2+count+(a>.8f);++j) {
            LogoPoint next[2];
            float theta=(bounded((a-.2f)/.6f)*3*(j-2)/(count ? count : 1)-1)*float(M_PI/2);
            float sn=sinf(theta),cs=cosf(theta);
            for (int edge=0;edge<2;++edge) {
                float k=(i+edge)*.091f;
                float x=k,y=.5f*bounded(a/.2f);
                if (!j) y=0;
                else if (j>=2 && j<=2+count) {
                    x=.5f+sn*(.5f-k);
                    y=.5f+cs*(.5f-k);
                } else if (j>2+count) {
                    x=.5f-.136f*bounded((a-.8f)/.0544f);
                    y=k;
                }
                next[edge]={126.25f+x*145.833333f,172.5f-y*145.833333f};
            }
            if (j && (j!=2 || a>.2f))
                logo.quad(last[0],last[1],next[1],next[0]);
            last[0]=next[0]; last[1]=next[1];
        }
        logo.resolve(c,inks[i]);
    }
}

static void trixel(Canvas c,float seconds) {
    if (seconds<=.25f || seconds>=2.5f) return;
    float enter=bounded(1-seconds),exit=bounded(2*(seconds-2));
    float d=6*enter*enter-4*exit*exit;
    // Orthographic projection along (-1,1,-1) in the 960 x 540 intro.
    // Screen Y increases down. Each mesh plane has its own travel axis.
    constexpr float scale=400.f/960*270;
    constexpr float dx=scale*.75f*.7071067812f,dy=scale*.75f*.4082482905f;
    constexpr float cx=200+dx/6,cy=120+dy*7/6;
    auto plane=[&](unsigned color,float x,float y,float ax,float ay,float bx,float by) {
        logo.quad({x,y},{x+ax,y+ay},{x+ax+bx,y+ay+by},{x+bx,y+by});
        logo.resolve(c,color);
    };
    plane(0xff00ff,cx-dx*(1+d),cy-dy*(2+d),dx,dy,0,2*dy);
    plane(0xffff00,cx-dx,cy-dy*(1+2*d),dx,-dy,dx,dy);
    plane(0x00ffff,cx+dx*(d-.5f),cy-dy*(d+.5f),dx,-dy,0,2*dy);
}

// The v14 importer prefilters each wordmark to a 320-wide canvas.
// Resolve 5:4 coverage once per screen and keep straight alpha for TEV.
static void splashImage(Canvas c,Art art,int top) {
    const auto& image=c.font.picture(art);
    constexpr int unit=4;
    for (int y=0;y<240;++y) {
        int y0=(y-top)*unit;
        if (y0+unit<=0 || y0>=image.h*5) continue;
        for (int x=0;x<400;++x) {
            int x0=(x-200)*unit+image.w*5/2;
            if (x0+unit<=0 || x0>=image.w*5) continue;
            unsigned sum=0,r=0,g=0,b=0;
            for (int sy=y0<0 ? 0 : y0/5;sy<image.h && sy*5<y0+unit;++sy) {
                int lo=sy*5,hi=lo+5;
                int h=(hi<y0+unit ? hi : y0+unit)-(lo>y0 ? lo : y0);
                for (int sx=x0<0 ? 0 : x0/5;sx<image.w && sx*5<x0+unit;++sx) {
                    int l=sx*5,u=l+5;
                    int w=(u<x0+unit ? u : x0+unit)-(l>x0 ? l : x0);
                    unsigned rgba=image.color(sx,sy);
                    unsigned weight=(rgba&255)*w*h;
                    if (!weight) continue;
                    sum+=weight;
                    r+=(rgba>>24)*weight;
                    g+=((rgba>>16)&255)*weight;
                    b+=((rgba>>8)&255)*weight;
                }
            }
            if (!sum) continue;
            auto mean=[&](unsigned n) { return (n+sum/2)/sum; };
            c.tile[Canvas::offset(x,y)]=(mean(r)<<24)|(mean(g)<<16)|(mean(b)<<8)|((sum+8)/16);
        }
    }
}
