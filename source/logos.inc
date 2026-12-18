// Orthographic title graphics. Union the samples of adjacent faces before
// resolving, so a projected cube never has a light crack along a shared edge.
struct LogoPoint { float x,y; };
struct LogoRaster {
    uint16_t grid[240][400]{};
    int left=400,right=0,top=240,bottom=0;
    void span(int sy,float x1,float x2,bool erase) {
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
            if (erase) row[ix]&=~mask;
            else row[ix]|=mask;
        }
    }
    void quad(LogoPoint a,LogoPoint b,LogoPoint c,LogoPoint d,bool erase=false) {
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
            span(j,x1,x2,erase);
        }
    }
    void wire(LogoPoint a,LogoPoint b) {
        float dx=b.x-a.x,dy=b.y-a.y;
        float w=(1.f/6)/fmaxf(.001f,sqrtf(dx*dx+dy*dy));
        float x=dy*w,y=-dx*w;
        quad({a.x+x,a.y+y},{b.x+x,b.y+y},{b.x-x,b.y-y},{a.x-x,a.y-y},true);
    }
    void resolve(Canvas c,unsigned color=0,bool stencil=false) {
        for (int y=top;y<bottom;++y) for (int x=left;x<right;++x) {
            unsigned bits=grid[y][x];
            if (!bits) continue;
            grid[y][x]=0;
            unsigned n=bits==0xffff ? 16 : __builtin_popcount(bits);
            auto& dst=c.tile[Canvas::offset(x,y)];
            if (stencil) {
                dst=0xffffff00u|(255-((255*n+8)/16));
            } else {
                // Vector logos have disjoint colour regions on white.
                unsigned prior=dst ? dst : 0xffffffffu;
                dst=255;
                for (unsigned shift=0;shift<24;shift+=8) {
                    int old=(prior>>(shift+8))&255;
                    int loss=((255-((color>>shift)&255))*n+8)/16;
                    if (old>loss) dst|=unsigned(old-loss)<<(shift+8);
                }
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
                next[edge]={151+x*100,139-y*100};
            }
            if (j && (j!=2 || a>.2f))
                logo.quad(last[0],last[1],next[1],next[0]);
            last[0]=next[0]; last[1]=next[1];
        }
        logo.resolve(c,inks[i]);
    }
}

static void trixel(Canvas c,float seconds) {
    float a=bounded(1-seconds);
    float d=(6*a*a+4*smooth((seconds-2)*2))*32;
    auto face=[&](unsigned color,float x,float y,float ax,float ay,float bx,float by) {
        logo.quad({x,y},{x+ax,y+ay},{x+ax+bx,y+ay+by},{x+bx,y+by});
        logo.resolve(c,color);
    };
    face(0xffff00,200,94-d,-32,-18,32,-18);
    face(0x00ffff,200-d,94+d*.5f,-32,-18,0,37);
    face(0xff00ff,200+d,94+d*.5f,32,-18,0,37);
}

static void wordmark(Canvas c,const Flow& f) {
    // The title uses a ten-unit-high orthographic frustum. The camera
    // starts at (-10,10,10), moves to the Z axis, then enters the E.
    float t=f.screen==Screen::Stars ? bounded(f.time/5) : 0;
    float tilt=.5f+.5f*cosf(float(M_PI)*t);
    float zoom=fminf(.999f,1-cosf(float(M_PI/2)*t));
    float size=24/(1-zoom);
    float r=sqrtf(1+tilt*tilt), d=sqrtf(1+2*tilt*tilt);
    auto project=[&](float x,float y,float z) {
        x-=5.5f; y-=2+zoom; z-=.5f;
        return LogoPoint{200+size*(x+tilt*z)/r,
                         120-size*(x*tilt*tilt+y*r*r-z*tilt)/(r*d)};
    };
    // Merge consecutive cubes without changing the solid silhouette.
    constexpr int blocks[][4]={{0,0,1,4},{1,2,2,4},{2,3,3,4},
        {4,0,5,4},{5,0,7,1},{5,2,6,3},{5,3,7,4},
        {8,0,11,1},{8,1,10,2},{10,2,11,3},{8,3,11,4}};
    for (auto& b:blocks) {
        auto a=project(b[0],b[1],1), h=project(b[0],b[3],1), j=project(b[2],b[3],1);
        auto k=project(b[0],b[3],0);
        logo.quad(a,project(b[2],b[1],1),j,h);
        logo.quad(a,h,k,project(b[0],b[1],0));
        logo.quad(h,j,project(b[2],b[3],0),k);
    }
    constexpr int edges[][2]={{0,0},{1,0},{1,2},{2,2},{2,3},{3,3},{3,4},{0,4},
        {4,0},{7,0},{7,1},{5,1},{5,2},{6,2},{6,3},{7,3},{7,4},{4,4},
        {8,0},{11,0},{11,1},{10,1},{10,2},{11,2},{11,4},{8,4},{8,3},{10,3},{8,2}};
    auto pt=[&](int i,int z){ return project(edges[i][0],edges[i][1],z); };
    for (int i=0;i<29;++i) {
        int next=i==7 ? 0 : i==17 ? 8 : i==27 ? 22 : i==28 ? 18 : i+1;
        for (int z=0;z<2;++z) logo.wire(pt(i,z),pt(next,z));
        logo.wire(pt(i,0),pt(i,1));
    }
    for (int z=0;z<2;++z) logo.wire(pt(22,z),pt(28,z));
    // Continue the FEZ centre line in model space. Project all three
    // faces through the same camera, including the flight into the E.
    if (project(12.6f,2,-.25f).x<400) {
        constexpr float side=1.5f, left=12.6f, low=2-side/2, back=.5f-side/2;
        for (int face=0;face<3;++face) {
            auto point=[&](float u,float v) {
                if (!face) return project(left+side*(1-v),low+side,back+side*u);
                if (face==1) return project(left,low+side*(1-v),back+side*u);
                return project(left+side*u,low+side*(1-v),back+side);
            };
            auto a=point(0,0),b=point(1,0),h=point(0,1),k=point(1,1);
            logo.quad(a,b,k,h);
            logo.wire(a,b);
            logo.wire(a,h);
            logo.wire(h,k);
            logo.wire(b,k);
            // Trace only exposed edges of each symbol. Shared cell edges
            // stay solid black, including during the title zoom.
            auto mark=[&](int i,int j) {
                return unsigned(i)<5 && unsigned(j)<7 && (brand::marks[face+3][j] & (16>>i));
            };
            auto glyph=[&](int i,int j) { return point(i/5.f,j/7.f); };
            for (int j=0;j<7;++j) for (int i=0;i<5;++i) {
                if (!mark(i,j)) continue;
                auto p=glyph(i,j),q=glyph(i+1,j),s=glyph(i,j+1),e=glyph(i+1,j+1);
                if (j>0 && !mark(i,j-1)) logo.wire(p,q);
                if (j<6 && !mark(i,j+1)) logo.wire(s,e);
                if (i>0 && !mark(i-1,j)) logo.wire(p,s);
                if (i<4 && !mark(i+1,j)) logo.wire(q,e);
            }
        }
    }
    c.rect(0,0,400,240,White);
    logo.resolve(c,0,true);
}
