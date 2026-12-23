#pragma once
#include "collectible.hpp"

namespace fez {
// Both rotating AO models have six local normals. Group their triangles at
// load time so the PICA only needs one constant per normal, even in stereo.
// The packed vertex positions are in 1/64 units. Winding is clockwise.
struct PropFaces {
    unsigned start[7]{};

    static unsigned direction(const Vertex* v,const uint16_t* tri) {
        const Vertex& a=v[tri[0]];
        const Vertex& b=v[tri[1]];
        const Vertex& c=v[tri[2]];
        int x=b.x-a.x,y=b.y-a.y,z=b.z-a.z;
        int u=c.x-a.x,w=c.y-a.y,t=c.z-a.z;
        if (!x && !u) return int64_t(w)*z>int64_t(t)*y ? 3 : 0;
        if (!y && !w) return int64_t(t)*x>int64_t(u)*z ? 4 : 1;
        return int64_t(u)*y>int64_t(w)*x ? 5 : 2;
    }
    // The two cube templates in Elders have separate vertices at seams.
    // Reuse R as a palette slot only there, after validating all indices.
    static void shardSlots(Vertex* v,const uint16_t* list,unsigned count) {
        for (unsigned j=0;j<count;j+=3) {
            uint8_t face=uint8_t(direction(v,list+j));
            for (unsigned k=0;k<3;++k) v[list[j+k]].r=face;
        }
    }
    void group(const Vertex* v,uint16_t* list,unsigned count) {
        unsigned head=0;
        for (unsigned face=0;face<5;++face) {
            for (unsigned j=head;j<count;j+=3) {
                if (direction(v,list+j)!=face) continue;
                if (head!=j) for (unsigned i=0;i<3;++i) {
                    uint16_t tmp=list[head+i];
                    list[head+i]=list[j+i];
                    list[j+i]=tmp;
                }
                head+=3;
            }
            start[face+1]=head;
        }
        start[6]=count;
    }
    static Vec3 normal(unsigned face) {
        float sign=face<3 ? -1.f : 1.f;
        switch (face%3) {
            case 0: return {sign,0,0};
            case 1: return {0,sign,0};
            default: return {0,0,sign};
        }
    }
    static float key(Vec3 n) {
        float k=bounded(n.x+n.y+n.z);
        if (n.z<-.01f) k-=.6f*n.z;
        if (n.x<-.01f) k-=.3f*n.x;
        return k;
    }
    static unsigned light(const Header& h,Vec3 n) {
        return unsigned(255*bounded(h.diffuse*bounded(h.ambient+(1-h.ambient)*key(n)))+.5f);
    }
};
}
