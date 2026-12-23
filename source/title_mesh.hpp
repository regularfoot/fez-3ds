#pragma once
#include "branding.hpp"
#include "starfield.hpp"

namespace fez {
// Orthographic title, matching the ten-unit-high FEZ camera. The PICA
// projects the solid model. Only the thin lines need CPU screen positions,
// because their stroke stays a third of an LCD pixel at every magnification.
struct TitleMesh {
    struct Point { float x,y; };
    struct View {
        Vec3 right,up;
        float offset,opacity;
        void set(const TitleAnimation::Layer& a,float zoom) {
            float t=a.tilt,r=sqrtf(1+t*t),d=sqrtf(1+2*t*t);
            float s=24/(1-zoom);
            right={s/r*a.x,0,s*t/r*a.z};
            up={s*t*t/(r*d)*a.x,s*r/d*a.y,-s*t/(r*d)*a.z};
            offset=-zoom*s*r/d;
            opacity=a.opacity;
        }
        Point project(Vec3 p) const {
            return {right.x*p.x+right.z*p.z,up.x*p.x+up.y*p.y+up.z*p.z+offset};
        }
    } views[3],outline;
    Vertex* vertices=nullptr;
    unsigned count=0,fill=0,wireEnd=0,layers=0,dropped=0;
    bool flight=false;

    static int16_t fixed(float x) { return int16_t(lroundf(x*64)); }
    static Vertex pixel(float x,float y,uint8_t a) {
        return {fixed(x),fixed(y),0,64,0,0,255,255,255,a};
    }
    void quad(Vertex a,Vertex b,Vertex c,Vertex d) {
        if (count>=StarField::MaxQuads) { ++dropped;return; }
        auto* p=vertices+4*count++;
        p[0]=a;
        p[1]=b;
        p[2]=d;
        p[3]=c;
    }
    static Vec3 local(float x,float y,float z) { return {x-5.5f,y-2,z-.5f}; }
    static Vertex model(Vec3 p) {
        return {fixed(p.x),fixed(p.y),fixed(p.z),64,0,0,0,0,0,255};
    }
    void face(Vec3 a,Vec3 b,Vec3 c,Vec3 d) {
        quad(model(a),model(b),model(c),model(d));
    }
    void wire(Vec3 a,Vec3 b) {
        Point p=outline.project(a),q=outline.project(b);
        float dx=q.x-p.x,dy=q.y-p.y;
        // The last few frames magnify the E by 1000. Clip *before*
        // converting endpoints to signed 10.6 coordinates.
        float lo=0,hi=1;
        auto trim=[&](float x,float v,float bound) {
            if (fabsf(v)<.00001f) return fabsf(x)<bound;
            float a=(-bound-x)/v,b=(bound-x)/v;
            lo=fmaxf(lo,fminf(a,b));
            hi=fminf(hi,fmaxf(a,b));
            return hi>lo;
        };
        if (!trim(p.x,dx,201) || !trim(p.y,dy,121)) return;
        float distance=sqrtf(dx*dx+dy*dy);
        if (distance<.0001f) return;
        q={p.x+hi*dx,p.y+hi*dy};
        p={p.x+lo*dx,p.y+lo*dy};
        // Triangular coverage kernel. Integral = 1/3 pixel. Alpha is
        // interpolated on the GPU at each supersample, including obliques.
        float x=dy*(2.f/3)/distance,y=-dx*(2.f/3)/distance;
        Vertex left=pixel(p.x,p.y,128),right=pixel(q.x,q.y,128);
        quad(left,right,pixel(q.x+x,q.y+y,0),pixel(p.x+x,p.y+y,0));
        quad(left,right,pixel(q.x-x,q.y-y,0),pixel(p.x-x,p.y-y,0));
    }
    static Vec3 cube(unsigned face,float u,float v) {
        constexpr float side=1.5f,left=12.6f,low=2-side/2,back=.5f-side/2;
        if (!face) return local(left+side*(1-v),low+side,back+side*u);
        if (face==1) return local(left,low+side*(1-v),back+side*u);
        return local(left+side*u,low+side*(1-v),back+side);
    }
    void lettering() {
        // Merge consecutive cubes without changing the solid silhouette.
        constexpr int blocks[][4]={{0,0,1,4},{1,2,2,4},{2,3,3,4},
            {4,0,5,4},{5,0,7,1},{5,2,6,3},{5,3,7,4},
            {8,0,11,1},{8,1,10,2},{10,2,11,3},{8,3,11,4}};
        for (auto& b:blocks) {
            auto a=local(b[0],b[1],1), h=local(b[0],b[3],1), j=local(b[2],b[3],1);
            auto k=local(b[0],b[3],0);
            face(a,local(b[2],b[1],1),j,h);
            face(a,h,k,local(b[0],b[1],0));
            face(h,j,local(b[2],b[3],0),k);
        }
        for (unsigned side=0;side<3;++side)
            face(cube(side,0,0),cube(side,1,0),cube(side,1,1),cube(side,0,1));
        fill=count;
        constexpr int edges[][2]={{0,0},{1,0},{1,2},{2,2},{2,3},{3,3},{3,4},{0,4},
            {4,0},{7,0},{7,1},{5,1},{5,2},{6,2},{6,3},{7,3},{7,4},{4,4},
            {8,0},{11,0},{11,1},{10,1},{10,2},{11,2},{11,4},{8,4},{8,3},{10,3},{8,2}};
        auto pt=[&](int i,int z){ return local(edges[i][0],edges[i][1],z); };
        for (int i=0;i<29;++i) {
            int next=i==7 ? 0 : i==17 ? 8 : i==27 ? 22 : i==28 ? 18 : i+1;
            for (int z=0;z<2;++z) wire(pt(i,z),pt(next,z));
            wire(pt(i,0),pt(i,1));
        }
        for (int z=0;z<2;++z) wire(pt(22,z),pt(28,z));
        for (int face=0;face<3;++face) {
            auto point=[&](float u,float v) { return cube(face,u,v); };
            auto a=point(0,0),b=point(1,0),h=point(0,1),k=point(1,1);
            wire(a,b);
            wire(a,h);
            wire(h,k);
            wire(b,k);
            // Trace only exposed edges of each symbol. Shared cell edges
            // stay solid black, including during the title zoom.
            auto mark=[&](int i,int j) {
                return unsigned(i)<5 && unsigned(j)<7 && (brand::marks[face+3][j] & (16>>i));
            };
            auto glyph=[&](int i,int j) { return point(i/5.f,j/7.f); };
            for (int j=0;j<7;++j) for (int i=0;i<5;++i) {
                if (!mark(i,j)) continue;
                auto p=glyph(i,j),q=glyph(i+1,j),s=glyph(i,j+1),e=glyph(i+1,j+1);
                if (j>0 && !mark(i,j-1)) wire(p,q);
                if (j<6 && !mark(i,j+1)) wire(s,e);
                if (i>0 && !mark(i-1,j)) wire(p,s);
                if (i<4 && !mark(i+1,j)) wire(q,e);
            }
        }
        wireEnd=count;
    }
    void stars(float zoom,float travel) {
        constexpr unsigned palette[]={
            0x14011c,0x6c1b2c,0xe17d35,0xf6e76c,0x9be2b1,0x43f6ff,
            0x649ae0,0xd685b4,0xbd3f75,0x621558,0xffffff
        };
        float focal=120.f/tanf(37.5f*float(M_PI)/180);
        float scale=1+travel/6;
        for (int plane=0;plane<49;++plane) {
            float z=2400-125*(zoom+travel/3)+(plane-24.5f)*100;
            if (z<=.1f || z>=1000) continue;
            float stride=100*scale*focal/z;
            int firstX=int(ceilf(24.5f-201/stride)),lastX=49-firstX;
            int firstY=int(ceilf(24.5f-121/stride)),lastY=49-firstY;
            float fog=.00175f*z,light=expf(-fog*fog*fog);
            constexpr float radius=2.f/3;
            for (int j=firstY;j<=lastY;++j) {
                float y=stride*(24.5f-j);
                for (int i=firstX;i<=lastX;++i) {
                    float x=stride*(i-24.5f);
                    unsigned seed=(i*49+j)*49+plane;
                    unsigned color=palette[unsigned(noise01(seed)*10.999f)];
                    auto channel=[&](unsigned c){return uint8_t(float(c&255)*light+.5f);};
                    Vertex a{fixed(x-radius),fixed(y-radius),0,64,0,0,
                             channel(color>>16),channel(color>>8),channel(color),255};
                    Vertex b=a,d=a;
                    b.x=fixed(x+radius);d.y=fixed(y+radius);
                    Vertex c=b;c.y=d.y;
                    quad(a,b,c,d);
                }
            }
        }
    }

    void prepare(Vertex* buffer,float seconds,const TitleAnimation* pulse,float travel=-1) {
        vertices=buffer;
        count=fill=wireEnd=layers=dropped=0;
        flight=travel>=0;
        if (flight) { stars(1,travel);return; }
        float z=TitleAnimation::zoom(seconds);
        float tilt=.5f+.5f*cosf(float(M_PI)*fminf(1,seconds/5));
        if (pulse && pulse->frames) {
            layers=3;
            for (unsigned i=0;i<layers;++i) views[i].set(pulse->layers[i],z);
            tilt=pulse->layers[2].tilt;
        } else {
            layers=1;
            views[0].set({tilt},z);
        }
        outline.set({tilt},z);
        lettering();
        stars(z<.5f ? 2*z*z : 1-2*(1-z)*(1-z),0);
    }
};
}
