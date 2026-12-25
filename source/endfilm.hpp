#pragma once
#include "room.hpp"
#include "collectible.hpp"
#include "dot.hpp"

namespace fez {
// End movies use the map's linear vertex allocation. Screen positions here
// are native pixels relative to the centre, with positive Y pointing up.
// Clip on the CPU before conversion to PICA's signed 10.6 coordinates.
struct FilmMesh {
    using F=Finale;
    struct Point { float x,y,z; };
    static constexpr uint32_t violet=0xff1b010f,blue=0xfffff945;
    static constexpr float pi=float(M_PI);
    Vertex* vertices=nullptr;
    unsigned capacity=0,count=0,dropped=0;
    uint32_t clear=violet;
    float noise=0,scatter=0,aspect=400.f/240;
    bool additive=false,opaque=false;
    static float in(float t) { return 1-cosf(bounded(t)*pi*.5f); }
    static float sq(float t) { return t*t; }
    static float quad(float t) { t=bounded(t); return t<.5f ? 2*t*t : 1-2*(1-t)*(1-t); }
    static float fifth(float t) { return t*sq(sq(t)); }
    static float ch(float f) { return 255*bounded(f)+.5f; }
    static unsigned random(unsigned n) {
        n=(n^(n>>16))*0x7feb352du;
        n=(n^(n>>15))*0x846ca68bu;
        return n^(n>>16);
    }
    static float unit(unsigned n) { return (random(n)&65535)/65535.f; }
    static uint32_t color(float r,float g,float b,float a=1) {
        return unsigned(ch(r))|unsigned(ch(g))<<8|unsigned(ch(b))<<16|unsigned(ch(a))<<24;
    }
    static uint32_t fade(uint32_t c,float brightness,float alpha=1) {
        return color((c&255)*brightness/255,((c>>8)&255)*brightness/255,
                     ((c>>16)&255)*brightness/255,(c>>24)*alpha/255);
    }
    static uint32_t hsv(float h,float s,float v,float a=1) {
        h=(h-floorf(h))*6;
        return color(v*(1-s*bounded(2-fabsf(h-3))),v*(1-s*bounded(fabsf(h-2)-1)),
                     v*(1-s*bounded(fabsf(h-4)-1)),a);
    }
    static Point cross(Point a,Point b) {
        return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
    }
    static float dot(Point a,Point b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
    static Point scale(Point a,float t) { return {a.x*t,a.y*t,a.z*t}; }
    static Point add(Point a,Point b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
    static Point unitVector(Point a) { return scale(a,1/sqrtf(fmaxf(.0000001f,dot(a,a)))); }
    static Point rotate(Point p,float a) {
        return {p.x*cosf(a)-p.y*sinf(a),p.x*sinf(a)+p.y*cosf(a),p.z};
    }
    static int16_t fixed(float v) { return int16_t(lroundf(fminf(511,fmaxf(-511,v))*64)); }
    void put(Point p,uint32_t c) {
        vertices[count++]={fixed(p.x),fixed(p.y),fixed(p.z),64,0,0,
                          uint8_t(c),uint8_t(c>>8),uint8_t(c>>16),uint8_t(c>>24)};
    }
    void triangle(Point a,Point b,Point c,uint32_t ca,uint32_t cb,uint32_t cc) {
        if ((a.x<-201 && b.x<-201 && c.x<-201) || (a.x>201 && b.x>201 && c.x>201) ||
            (a.y<-121 && b.y<-121 && c.y<-121) || (a.y>121 && b.y>121 && c.y>121)) return;
        // Beyond the short coordinate range use Sutherland-Hodgman on
        // a guard band. This matters when zooming inside a single square.
        if (fabsf(a.x)>510 || fabsf(b.x)>510 || fabsf(c.x)>510 ||
            fabsf(a.y)>510 || fabsf(b.y)>510 || fabsf(c.y)>510) {
            Point tmp[2][10]={{a,b,c},{}};
            unsigned n=3;
            for (unsigned j=0;j<4 && n>=3;++j) {
                unsigned k=0;
                Point* from=tmp[j&1], *to=tmp[1-(j&1)];
                auto side=[j](Point p){ return (j<2 ? 204 : 124)+(j&1 ? -1 : 1)*(j<2 ? p.x : p.y); };
                Point prev=from[n-1];
                for (unsigned i=0;i<n;++i) {
                    Point cur=from[i];
                    float d=side(prev),s=side(cur);
                    if ((d>=0)!=(s>=0)) to[k++]=add(prev,scale(add(cur,scale(prev,-1)),d/(d-s)));
                    if (s>=0) to[k++]=cur;
                    prev=cur;
                }
                n=k;
            }
            for (unsigned j=2;j<n;++j) triangle(tmp[0][0],tmp[0][j-1],tmp[0][j],ca,cb,cc);
            return;
        }
        if (count+3>capacity) { ++dropped; return; }
        put(a,ca); put(b,cb); put(c,cc);
    }
    void face(Point a,Point b,Point c,Point d,uint32_t tint) {
        triangle(a,b,c,tint,tint,tint);
        triangle(c,b,d,tint,tint,tint);
    }
    void line(Point a,Point b,float width,uint32_t tint) {
        if ((a.x<-202 && b.x<-202) || (a.x>202 && b.x>202) ||
            (a.y<-122 && b.y<-122) || (a.y>122 && b.y>122)) return;
        float dx=b.x-a.x,dy=b.y-a.y;
        float factor=.5f*width/sqrtf(fmaxf(.00001f,dx*dx+dy*dy));
        Point s{-dy*factor,dx*factor,0},opp=scale(s,-1);
        face(add(a,s),add(a,opp),add(b,s),add(b,opp),tint);
    }
    void rect(Point p,float w,float h,float angle,uint32_t tint) {
        Point d=rotate({w*.5f,0,0},angle),u=rotate({0,h*.5f,0},angle);
        Point x=add(d,u),y=add(d,scale(u,-1));
        face(add(p,x),add(p,y),add(p,scale(y,-1)),add(p,scale(x,-1)),tint);
    }
    static Point iso(Point p,float yaw,float twist) {
        Point v={.70710678f*(p.x-p.z),.40824829f*(2*p.y-p.x-p.z),.57735027f*(p.x+p.y+p.z)};
        return rotate({v.x*cosf(yaw)+v.z*sinf(yaw),v.y,v.z*cosf(yaw)-v.x*sinf(yaw)},twist);
    }
    void box(Point center,float size,float yaw,float spin,uint32_t tint,bool open=false) {
        Point q[8];
        for (unsigned i=0;i<8;++i) {
            Point b=iso({(i&1 ? .5f : -.5f)*size,(i&2 ? .5f : -.5f)*size,
                         (i&4 ? .5f : -.5f)*size},yaw,spin);
            q[i]=add(center,b);
        }
        constexpr unsigned sides[3][4]={{0,2,4,6},{0,1,4,5},{0,1,2,3}};
        for (unsigned i=0;i<3;++i) {
            auto* s=sides[i];
            unsigned offset=(open || q[1u<<i].z>=q[0].z) ? 1u<<i : 0;
            uint32_t f=fade(tint,i==0 ? .8f : i==1 ? 1.f : .55f);
            face(q[s[0]+offset],q[s[1]+offset],q[s[2]+offset],q[s[3]+offset],f);
        }
    }
    void gridGomez(float u) {
        float s=40*(1+39*sq(sq(u)));
        Point cap{(-.25f-.5f*u)*s,.75f*s,0};
        Point eye=scale(cap,-u);
        eye.y-=s*.36f*4*u*(1-u);
        rect(add({.25f*u*s,-.5f*u*s,0},eye),s,s,pi*.25f*u,0xffffffff);
        rect(add(cap,eye),s*.5f,s*.5f,pi*.5f*u,0xff0000ff);
    }
    struct Lens {
        Point pos,forward,right,up;
        float focal;
        Lens(Point p,Point look,Point top,float angle):pos(p) {
            forward=unitVector(look);
            right=unitVector(cross(forward,top));
            up=cross(right,forward);
            focal=120/tanf(angle*.5f);
        }
        Point local(Point p) const {
            auto delta=add(p,scale(pos,-1));
            return {dot(right,delta),dot(up,delta),dot(forward,delta)};
        }
        Point project(Point p) const {
            return {p.x*focal/p.z,p.y*focal/p.z,-fminf(p.z*.15f,80)};
        }
        void segment(FilmMesh& out,Point a,Point b,float width,uint32_t tint) const {
            a=local(a); b=local(b);
            if (a.z<.1f && b.z<.1f) return;
            if (a.z<.1f) a=add(a,scale(add(b,scale(a,-1)),(.1f-a.z)/(b.z-a.z)));
            else if (b.z<.1f) b=add(b,scale(add(a,scale(b,-1)),(.1f-b.z)/(a.z-b.z)));
            out.line(project(a),project(b),width,tint);
        }
    };
    void grid(const F& e) {
        bool rise=e.film==F::GridRise;
        float t=bounded(e.time/12);
        float u=rise ? 1 : t;
        float spin=pi*.7f*u,tilt=sineEase((u-.4f)/.6f)*pi*.5f;
        float height=2+358*fifth(1-u);
        Point up={sinf(spin)*cosf(tilt),sinf(tilt),cosf(spin)*cosf(tilt)};
        Point forward=rise ? Point{1,-1+4*t*t,0} : Point{sineEase((u-.5f)*2),-1,0};
        Lens lens({t*100,height,0},forward,up,pi*(.5f+.25f*bounded((u-.3f)/.6f)));
        // A 1280 by 1280 red grid. The two line families meet at Z=0.
        for (int i=-640;i<640;++i) {
            float x=float(i);
            lens.segment(*this,{-640,0,x},{640,0,x},.66f,0xff0000ff);
            lens.segment(*this,{x,0,-640},{x,0,640},.66f,0xff0000ff);
        }
        if (rise) {
            // Clip the rising cube at the projected horizon of the plane.
            float horizon=-forward.y*lens.focal;
            unsigned first=count;
            box({},40*(1+sq(bounded((t-.6f)/.4f))),0,0,0xffffffff);
            for (unsigned i=first;i<count;++i)
                vertices[i].y=fmaxf(vertices[i].y,fixed(horizon));
        }
    }
    void fractal(const F& e) {
        float t=e.time;
        bool start=e.film==F::FractalReveal,axis=e.film==F::AxisPush;
        float yaw=start ? -pi*quad(t/5) : -pi;
        float spin=e.angle;
        if (!axis) {
            // The camera turns around the screen Y axis. Each shell
            // occupies the missing octant of its parent. Draw inward
            // faces first so the nearer rims mask them during the turn.
            const Point basis[]={iso({1,0,0},yaw,spin),iso({0,1,0},yaw,spin),
                                 iso({0,0,1},yaw,spin)};
            const Point diagonal=add(basis[0],add(basis[1],basis[2]));
            auto shell=[&](Point center,float size,int sign,uint32_t tint,bool outer) {
                for (int i=0;i<3;++i) {
                    bool front=basis[i].z>0;
                    if (front && !outer) continue;
                    float half=size*.5f*(front ? 1 : sign);
                    Point corner=add(center,scale(diagonal,half));
                    Point u=scale(basis[(i+1)%3],-half),v=scale(basis[(i+2)%3],-half);
                    float light=.76f+.34f*basis[i].y+.19f*basis[i].x;
                    uint32_t c=fade(tint,bounded(light));
                    if (outer) {
                        // The cool reflected light stays on the cube's faces
                        // as the camera moves from the outside to the cavity.
                        constexpr uint32_t lit[]={0xffededea,0xffffffff,0xff8e8e7a};
                        constexpr uint32_t inside[]={0xffffffff,0xff706f56,0xffb6b6a9};
                        c=front ? lit[i] : inside[i];
                    }
                    auto panel=[&](Point a,Point w,Point h) {
                        face(a,add(a,w),add(a,h),add(add(a,w),h),c);
                    };
                    if (front) panel(corner,scale(u,2),scale(v,2));
                    else {
                        panel(add(corner,u),u,scale(v,2));
                        panel(add(corner,v),u,v);
                    }
                }
            };
            bool reveal=e.film==F::AxisAppear;
            // Correct the accumulated scale drift in octaves. Keep the
            // palette and alternating octants in sync at shell boundaries.
            const float u=start ? 0.f : reveal ? 1.f : bounded(t/18);
            const float drift=4.5f*u*u*u;
            unsigned rewind=unsigned(drift+.5f);
            if (rewind>e.recycledShells) rewind=e.recycledShells;
            const unsigned first=e.recycledShells-rewind;
            float size=40*e.radius*exp2f(rewind-drift);
            Point centers[15]{};
            float sizes[15]{};
            Point center{};
            float child=reveal ? size : size*.5f;
            int n=0;
            for (;n<15 && child>.15f;++n,child*=.5f) {
                int sign=((first+n)%15)%2 ? -1 : 1;
                if (start) center=add(center,scale(diagonal,-sign*child*.5f));
                centers[n]=center;
                sizes[n]=child;
            }
            while (n>0) {
                --n;
                if (sizes[n]>800) continue;
                unsigned index=first+n;
                float hue=.5f+index/24.f-(index/15)*.0042f;
                shell(centers[n],sizes[n],(index%15)%2 ? -1 : 1,hsv(hue,1,1),false);
            }
            if (start || (!reveal && e.radius<=20))
                shell({},size,-1,0xffffffff,true);
        }
        if (axis || e.film==F::AxisAppear) {
            float t=axis ? bounded(e.time/6) : 0;
            Point center=iso({0,0,-400*t*t*t},yaw,spin);
            constexpr uint32_t colors[]={0xff0000ff,0xff008000,0xffff0000};
            Point axes[]={{2000,0,0},{0,2000,0},{0,0,2000}};
            for (unsigned i=0;i<3;++i)
                line(center,add(center,iso(axes[i],yaw,spin)),.65f,colors[i]);
        }
    }
    void strand(const F& e) {
        constexpr CubePose basis{-.7408407f,-.4897192f,.4504161f,.09191696f};
        bool close=e.film==F::Strand;
        float mix=close ? 1 : bounded(e.time/10);
        float z=close ? bounded(e.time/7.42f) : 0;
        float size=e.radius*40;
        auto rotateGroup=[&](Point p){
            Vec3 v=basis.rotate({p.x,p.y,p.z});
            return Point{v.x,v.y,v.z};
        };
        Point tip=rotateGroup({0,0,1});
        Point look=unitVector(add({0,0,1-mix*.5f},scale(tip,-mix*.5f)));
        Point x=unitVector(cross({0,1,0},look)),y=cross(look,x);
        auto view=[&](Point p) {
            auto d=rotateGroup(scale(p,size));
            d.y-=size*(.001f-.000090909f*z);
            d.x+=size*z/90000;
            return Point{dot(x,d),dot(y,d),dot(look,d)};
        };
        if (!close && mix<.5f) line(view({0,0,0}),view({0,0,50}),fmaxf(.4f,.005f*size),
                                              color(0,0,1,1-sq(mix*2)));
        // The original gradient and shimmer are clipped to the helix.
        // Shade its vertices directly instead of adding full-screen snow.
        unsigned first=count;
        for (int i=0;i<750;++i) {
            float angle=i+e.angle;
            Point a=rotate({0,.0035f,(i-375)/3000.f},angle);
            Point b=rotate({0,-.0035f,(i-375)/3000.f},angle);
            float width=.00002f*(1-sq((i-375)/375.f))*size;
            line(view(a),view(b),fmaxf(width,.5f),fade(violet,1,bounded(width+.04f)));
        }
        float shimmer=mix*mix*mix;
        for (unsigned i=first;i<count;++i) {
            auto& v=vertices[i];
            float h=bounded(.5f+v.y/(240.f*64));
            float light=(1-z)*(.35f+.65f*shimmer);
            float grain=shimmer*unit(i+unsigned(e.time/Tick))*.06f;
            v.r=uint8_t(ch(.059f+.49f*h*light+grain));
            v.g=uint8_t(ch(.004f+grain));
            v.b=uint8_t(ch(.106f+.80f*light+grain));
        }
    }
    void polyominoes(const F& e) {
        // Four cells per piece. The source distributes two thousand
        // pieces radially and recycles them as the camera passes them.
        constexpr int mask[][8]={{0,0,1,0,2,0,3,0},{0,0,1,0,0,1,1,1},
                                 {0,0,1,0,1,1,2,1},{0,0,1,0,2,0,1,1},{0,0,0,1,1,0,2,0}};
        float progress=bounded(e.time/14);
        float opacity=bounded(progress*4);
        float s=400/e.radius,cycle=3.0f;
        for (unsigned i=0;i<2000;++i) {
            unsigned seed=16384+i*23;
            float b=unit(seed),x=2*unit(seed+1)-1,y=2*unit(seed+2)-1;
            float l=sqrtf(x*x+y*y+1);
            float amount=powf(cycle,-fmaxf(0,ceilf(logf(fmaxf(.001f,fmaxf(fabsf(x),fabsf(y))*s*l/91))/logf(cycle))));
            float px=x*l*2.857143f*s*amount,py=y*l*2.857143f*s*amount/aspect;
            float side=(.0045f-.0042f*b)*s*amount;
            if (side<.06f || fabsf(px)>202+side*2 || fabsf(py)>122+side*2) continue;
            uint32_t c=fade(0xffffffff,1-b,bounded(side)*opacity);
            float a=unit(seed+3)*2*pi;
            if (side<.68f) rect({px,py,0},fmaxf(.66f,side*2),fmaxf(.66f,side*2),a,c);
            else for (unsigned j=0;j<4;++j) {
                const auto& m=mask[random(seed+4)%5];
                Point delta=rotate({(m[j*2]-1)*side,(m[j*2+1]-.5f)*side,0},a);
                rect(add({px,py,0},delta),side,side,a,c);
            }
        }
        scatter=1-bounded(progress*1.5f);
    }

    void membrane(const F& e) {
        float t=e.time;
        bool align=e.film==F::Align,pan=e.film==F::Pan,rotate=e.film==F::Rotate;
        bool zoom=e.film==F::CubeZoom,inside=rotate || e.film==F::CubeReveal;
        float u=bounded(t/(align ? 12 : 6));
        float distance=inside && !rotate ? 1+9*u*u : 1;
        float intensity=align ? .5f*bounded((u-.25f)/.75f) : pan ? .5f+.5f*u :
                        rotate ? 1 : 1+4*u*u;
        float drift=align ? 100*u : pan ? 50*u : rotate ? 50+50*u : 100+50*u;
        float field=align ? bounded((u-.3f)/.6f) : 1;
        float tilt=align ? sineEase((u-.4f)/.6f)*pi*.5f : pi*.5f;
        Point top={sinf(pi*.7f*u)*cosf(tilt),sinf(tilt),cosf(pi*.7f*u)*cosf(tilt)};
        if (inside) {
            float angle=(rotate ? sineEase(u) : 1)*pi*.5f;
            top={0,cosf(angle),-sinf(angle)};
        }
        float blend=sineEase((u-.5f)*2);
        Point look=align ? Point{blend,-1-2*blend,0} : Point{1,pan ? -3+3*quad(u) : 0,0};
        float height=1.5f*distance+(align ? 358.5f*fifth(1-u) : 0);
        Lens lens({drift,height,0},look,top,pi*(.5f+.25f*field));
        if (!zoom) {
            float clock=t+(align ? 0 : pan ? 12 : rotate ? 18 : 24);
            float alpha=align ? in(u*2.5f) : e.film==F::CubeReveal ? 1-sineEase(u) : 1.f;
            // Each grid vertex is displaced once and shared by the U
            // and V strands. The second grid is its inverted reflection.
            for (unsigned j=0;j<(inside ? 2u : 1u);++j) {
                if (align && u<.48f) {
                    for (int k=-250;k<250;++k) {
                        float v=k;
                        unsigned c=color(1,1,1,alpha);
                        lens.segment(*this,{v,0,-250},{v,0,250},.55f,c);
                        lens.segment(*this,{-250,0,v},{250,0,v},.55f,c);
                    }
                    break;
                }
                constexpr int span=16;
                Point previous[span*2+1]{};
                for (int k=-span;k<=span;++k) {
                    Point prev{};
                    for (int l=-span;l<=span;++l) {
                        int ix=int(drift)+k;
                        float x=ix,z=l;
                        float amp=.17f*intensity;
                        float dy=amp*(sinf(2.7f*clock+x*1.1f+z*.75f)+cosf(3.75f*clock+z*2.15f-x*.85f));
                        float y=j ? distance*3-dy : dy;
                        Point p{x,y,z};
                        float weight=alpha*bounded(1.3f-sqrtf(float(k*k+l*l))*.073f);
                        auto c=color(1,1,1,weight);
                        if (l!=-span) lens.segment(*this,prev,p,.55f,c);
                        if (k!=-span) lens.segment(*this,previous[l+span],p,.55f,c);
                        previous[l+span]=prev=p;
                    }
                }
            }
        }
        if (e.film==F::CubeReveal || zoom) {
            float s=e.radius*40;
            if (zoom) clear=fade(violet,1-t/12);
            // The camera passes through a particle volume. Opaque faces
            // belong only to the reveal and would hide the inner points.
            if (!zoom && s<360) box({},s,0,e.angle,0xffffffff);
            const float dot=zoom ? 1.25f : .68f;
            for (unsigned i=0;i<2000;++i) {
                Point p=iso({unit(i*3)-.5f,unit(i*3+1)-.5f,unit(i*3+2)-.5f},0,e.angle);
                p=scale(p,s);
                rect(p,dot,dot,0,zoom ? 0x9fffffff : 0xffffffff);
            }
        }
    }

    static uint32_t palette(unsigned seed) {
        constexpr uint32_t colors[]={0xff1c0114,0xff2c1b6c,0xff357de1,0xff6ce7f6,0xffb1e29b,
                                     0xfffff643,0xffe09a64,0xffb485d6,0xff753fbd,0xff581562};
        return colors[random(seed)%10];
    }
    void isometric(Point p,float size,uint32_t c,float diffuse) {
        float x=.707106781f*size,y=.40824829f*size;
        Point a{p.x-x,p.y+y,0},b{p.x+x,p.y+y,0},d{p.x,p.y+y*2,0};
        Point v{p.x-x,p.y-y,0},w{p.x+x,p.y-y,0},z{p.x,p.y-2*y,0};
        face(d,a,b,p,c);
        face(a,v,p,z,fade(c,1-.42f*diffuse));
        face(b,w,p,z,fade(c,1-.2f*diffuse));
    }

    // Large fields are tiled in screen space. A projected instance
    // smaller than a sample is resolved into the same native-pixel
    // texture as the star field, avoiding millions of off-screen quads.
    uint32_t* bitmap=nullptr;
    unsigned pixels=0;
    bool repeated=false;
    void sample(float x,float y,uint32_t c) {
        int col=repeated ? int(floorf(256+x*1.28f)) : int(floorf(200+x));
        int row=repeated ? int(floorf(128-y*(128.f/120))) : int(floorf(120-y));
        if (unsigned(col)>=(repeated ? 512u : 400u) || unsigned(row)>=(repeated ? 256u : 240u)) return;
        ++pixels;
        if (!bitmap) return;
        unsigned index=((row/8)*64+col/8)*64+(col&1)+2*(row&1)+2*(col&2)+4*(row&2)+
                       4*(col&4)+8*(row&4);
        bitmap[index]=(c>>24)|((c>>8)&0xff00)|((c<<8)&0xff0000u)|(c<<24);
    }
    void space(const F& e) {
        float t=e.stepTime,s=400/e.radius,diffuse=quad(bounded((t-4.5f)/5)),alpha=1-in((t-23)/3);
        float points=.25f*(1-in((t-5)/10));
        if (points>0) {
            float pitch=s*.125f*powf(1.00125f,t/Tick);
            for (int i=-120;i<120;++i) {
                if (fabsf(i*pitch)>200) continue;
                for (int j=-68;j<68;++j) {
                    float y=(j+((i&1) ? .5f : 0.f))*pitch;
                    if (fabsf(y)>120) continue;
                    sample(i*pitch,y,fade(palette(unsigned(10+i*541+j)),1,points));
                }
            }
        }
        for (int i=-225;i<225;++i) {
            float x=i*6*s;
            if (fabsf(x)>200+s) continue;
            for (int j=-125;j<125;++j) {
                float y=(j*6+((i&1) ? 3 : 0))*s;
                if (fabsf(y)>120+s) continue;
                uint32_t c=fade(i==0 && j==0 ? blue : palette(unsigned(i*509+j)),1,alpha);
                if (s>=1.35f) isometric({x,y,0},s,c,diffuse);
                else {
                    int low=int(floorf(x-s)),high=int(ceilf(x+s));
                    int bottom=int(floorf(y-s)),top=int(ceilf(y+s));
                    for (int u=low;u<high;++u) for (int v=bottom;v<top;++v) {
                        float dx=u+.5f-x,dy=v+.5f-y;
                        if (fabsf(dx)>.707107f*s || fabsf(dy)>.816497f*s-fabsf(dx)*.57735027f) continue;
                        sample(u+.5f,v+.5f,fade(c,dy>fabsf(dx)*.57735f ? 1 : dx<0 ? .58f : .8f));
                    }
                }
            }
        }
    }
    // Each face is addressed by one corner and the two axes it spans.
    // The six hues repeat on the rear cube, front cube and their links.
    template<class Emit>
    static void hyper(Point at,float size,float spin,float hue,Emit emit) {
        DotShape shape(spin,0,size);
        Point q[16];
        for (unsigned k=0;k<16;++k) {
            Vec3 v=shape.corner(k);
            q[k]=add(at,{v.x,v.y,v.z});
        }
        constexpr unsigned char planes[][3]={
            {0,2,1},{1,2,4},{5,2,1},{4,2,4},{0,4,1},{2,4,1},
            {8,2,1},{9,2,4},{13,2,1},{12,2,4},{8,4,1},{10,4,1},
            {0,1,8},{0,2,8},{2,1,8},{3,2,8},{4,1,8},{6,1,8},
            {4,2,8},{5,2,8},{4,4,8},{6,4,8},{3,4,8},{1,4,8}
        };
        uint32_t colors[6];
        for (unsigned i=0;i<6;++i) colors[i]=hsv(hue+float(i*255/6)/255,1,.35f*191/255);
        unsigned j=0;
        for (const auto& face:planes) {
            unsigned k=face[0],x=face[1],y=face[2];
            emit(q[k^x],q[k],q[k^x^y],q[k^y],colors[j++%6]);
        }
    }

    // Below four pixels per world unit the full 54-row lattice no
    // longer fits the vertex buffer. Resolve the same projected faces
    // into phase samples there, then stamp them into the star texture.
    static constexpr int Phases=64, Side=14;
    void resolveDot(unsigned index,float spin,float hue) {
        Vertex* tile=vertices+index*Side*Side;
        for (unsigned k=0;k<Side*Side;++k) tile[k]={};
        auto raster=[tile](Point a,Point b,Point c,uint32_t color) {
            float abx=b.x-a.x,aby=b.y-a.y,acx=c.x-a.x,acy=c.y-a.y;
            float area=abx*acy-aby*acx;
            if (fabsf(area)<.00001f) return;
            float sign=area>0 ? 1.f : -1.f;
            int left=int(ceilf(fminf(a.x,fminf(b.x,c.x)))),right=int(floorf(fmaxf(a.x,fmaxf(b.x,c.x))));
            int low=int(ceilf(fminf(a.y,fminf(b.y,c.y)))),high=int(floorf(fmaxf(a.y,fmaxf(b.y,c.y))));
            for (int v=low;v<=high;++v) for (int u=left;u<=right;++u) {
                if (unsigned(u)>=Side || unsigned(v)>=Side) continue;
                float s=(u-a.x)*acy-(v-a.y)*acx;
                float t=abx*(v-a.y)-aby*(u-a.x);
                if (s*sign<0 || t*sign<0 || (s+t-area)*sign>=0) continue;
                Vertex& p=tile[v*Side+u];
                p.x+=uint8_t(color);
                p.y+=uint8_t(color>>8);
                p.z+=uint8_t(color>>16);
                p.w=p.w ? (p.w*3+2)/5 : 153;
            }
        };
        constexpr float center=(Side-1)*.5f;
        hyper({center,center,0},Side*.5f,spin,hue,[&](Point a,Point b,Point c,Point d,uint32_t color) {
            raster(a,b,c,color);
            raster(d,c,b,color);
        });
    }

    void dots(const F& e) {
        clear=0xffffffff;
        repeated=e.radius>=500;
        float t=e.time,s=400/(repeated ? 600.f : e.radius);
        noise=in((t-27)/6);
        if (t>=33) return;
        float spread=sqrtf(fmaxf((e.radius-50)/200,1));
        float shift=in((t-5)/10);
        float extent=s*(1+shift*(spread*1.2f-1));
        bool dense=s<=4.1f;
        additive=!dense;
        if (dense && (!vertices || capacity<Phases*Side*Side)) { ++dropped;return; }
        bool ready[Phases]{};
        // The layout is constant. The central instance has zero offset
        // in phase so its colours and angle connect to the previous shot.
        int rx=int(ceilf((201+extent+s)/(6*s))),ry=int(ceilf((121+extent+s)/(6*s)));
        for (int i=-rx;i<=rx;++i) for (int j=-ry;j<=ry;++j) {
            if (i<-45 || i>=45 || j<-27 || j>=27) continue;
            unsigned seed=unsigned(i*97+j);
            float phase=seed ? unit(seed)*(2*pi) : 0;
            float x=(i*6+shift*cosf(e.stepTime+phase))*s;
            float y=(j*6+((i&1)?3:0)+shift*sinf(e.stepTime+phase))*s;
            if (fabsf(x)>201+extent || fabsf(y)>121+extent) continue;
            float size=s*(1+shift*(spread*(1+.2f*sinf(e.stepTime*(4.f/3)+phase))-1));
            if (!dense) {
                hyper({x,y,0},size,e.angle+phase,.1f*e.angle+phase,
                    [this](Point a,Point b,Point c,Point d,uint32_t color){face(a,b,c,d,color);});
                continue;
            }
            unsigned k=unsigned(phase*(Phases/(2*pi))+.5f)%Phases;
            if (!ready[k]) {
                float angle=k*(2*pi/Phases);
                resolveDot(k,e.angle+angle,.1f*e.angle+angle);
                ready[k]=true;
            }
            float pixelScale=Side*.5f/size;
            int x0=int(ceilf(x-size-.5f)),x1=int(floorf(x+size-.5f));
            int y0=int(ceilf(y-size-.5f)),y1=int(floorf(y+size-.5f));
            for (int v=y0;v<=y1;++v) for (int u=x0;u<=x1;++u) {
                int col=int((u+.5f-x)*pixelScale+Side*.5f);
                int row=int((v+.5f-y)*pixelScale+Side*.5f);
                if (unsigned(col)>=Side || unsigned(row)>=Side) continue;
                const auto& cell=vertices[(k*Side+row)*Side+col];
                if (!cell.w) continue;
                auto channel=[&](int n){ return unsigned(n+cell.w>255 ? 255 : n+cell.w); };
                sample(u+.5f,v+.5f,0xff000000|channel(cell.x)|(channel(cell.y)<<8)|(channel(cell.z)<<16));
            }
        }
    }
    void drum(const F& e) {
        bool solo=e.film==F::Solo;
        float u=bounded(e.time/(solo ? 15 : 4.5f));
        float alpha=solo ? 1-powf(1-bounded(u*25),3) : 1-powf(bounded(u*25),3);
        float size=(solo ? 280-40*sinf(e.time*5) : 200-40*sinf(e.time*5))*alpha;
        if (size<=0) return;
        for (unsigned i=0;i<8;++i) {
            float a=e.angle*(solo ? .025f*(1+u) : .05f)+i*pi*.25f;
            Point p={0,-7,0};
            Point x=add(p,rotate({0,size,0},a)),y=add(p,rotate({0,size,0},a+pi*.125f));
            auto c=color(1,1,.3f,0);
            triangle(p,x,y,color(1,1,.5f,.7f*alpha),c,c);
        }
    }
    void prepare(const F& e,Vertex* dest,unsigned max,uint32_t* texture) {
        repeated=false;
        vertices=dest; capacity=max; bitmap=texture;
        count=dropped=pixels=0;
        scatter=noise=0;
        additive=opaque=false;
        clear=violet;
        switch (e.film) {
            case F::Pixelizer: if (e.time>=54) gridGomez(0); break;
            case F::GridWait: gridGomez(0); break;
            case F::GridTurn: gridGomez(bounded(e.time/12)); break;
            case F::GridAlign: case F::GridRise: grid(e); break;
            case F::FractalReveal: case F::FractalSpin: case F::AxisAppear: case F::AxisPush:
                fractal(e); break;
            case F::Helix: case F::Strand: strand(e); break;
            case F::Tetra: polyominoes(e); break;
            case F::Align: case F::Pan: case F::Rotate: case F::CubeReveal: case F::CubeZoom:
                membrane(e); break;
            case F::Solo: case F::JumpUp: drum(e); break;
            case F::Space: space(e); break;
            case F::Dots: dots(e); break;
            case F::Noise: noise=1; break;
            case F::SwitchOff: noise=1; break;
            default: break;
        }
    }
};

// The TV effect uses two coordinates. Snow samples a moving noise map.
// The second coordinate follows the curved electron beam. Vary phase
// across the tube so 211 cycles at 240p cannot form coherent rings.
struct FilmScreen {
    static constexpr int cols=40,rows=36;
    static constexpr unsigned vertices=cols*rows*6;
    static constexpr float pi=float(M_PI);
    static float aperture(float t,float rate,float power) {
        float a=powf(fminf(t*rate,3),power);
        return fminf(1e6f,fmaxf(4,a));
    }
    static void wave(uint8_t* out) {
        // Integrate each subpixel. The 2x2 resolve combines two rows
        // again, so using the LCD pitch here would wash out the colour.
        constexpr float footprint=pi*150.f*720/(512*480);
        const float amplitude=.25f*sinf(footprint)/footprint;
        for (int y=0;y<64;++y) for (int i=0;i<128;++i) {
            float angle=(y*(150.f*720/(512*240))+FilmMesh::unit(y*128+i))*2*pi;
            uint8_t rgb[3];
            for (int c=0;c<3;++c) rgb[2-c]=uint8_t(255*(.4f+amplitude*sinf(angle+c))+.5f);
            unsigned n=(y/8*16+i/8)*64+(i&1)+2*(y&1)+2*(i&2)+4*(y&2)+4*(i&4)+8*(y&4);
            for (int c=0;c<3;++c) out[3*n+c]=rgb[c];
        }
    }
    // The mask multiplies the already composited image, including the
    // white flash. Concentrate vertices near the centre as the TV closes.
    static void grid(Vertex* dest,float phase,float k,float off) {
        const float ax=aperture(off,3,30),ay=aperture(off,10,15);
        float xx[cols+1],yy[rows+1],mx[cols+1],my[rows+1];
        auto axis=[](float* pos,float* lum,int n,float a) {
            for (int i=0;i<=n;++i) {
                float v=2.f*i/n-1;
                float r=a>16 ? .5f*v*v*v : .5f*v;
                pos[i]=r;
                float b=1-.6f*r*r;
                lum[i]=a==4 ? b*b*b*b : powf(b,a);
            }
        };
        axis(xx,mx,cols,ax);
        axis(yy,my,rows,ay);
        Vertex line[2][cols+1];
        for (int j=0;j<=rows;++j) {
            Vertex* row=line[j&1];
            for (int i=0;i<=cols;++i) {
                float x=xx[i],y=yy[j],d=x*x+y*y;
                float warped=y*(1+d*sqrtf(d));
                float scan=(warped*160+phase)/64;
                uint8_t c=uint8_t(255*(1+k*(mx[i]*my[j]-1))+.5f);
                row[i]={FilmMesh::fixed(400*x),FilmMesh::fixed(-240*y),0,64,
                        int16_t(lroundf(x*400*128)),int16_t(lroundf(scan*16384)),c,c,c,255};
            }
            if (!j) continue;
            const Vertex* last=line[1-(j&1)];
            for (int i=0;i<cols;++i) {
                *dest++=last[i]; *dest++=row[i]; *dest++=last[i+1];
                *dest++=last[i+1]; *dest++=row[i]; *dest++=row[i+1];
            }
        }
    }
};
}
