#include "packed.hpp"
#include "atlas_cache.hpp"
#include "vistas.hpp"
#include "startup.hpp"
#include "look_mesh.hpp"
#include "support_shadow.hpp"
#include "prop_faces.hpp"
#include <algorithm>
#include "visibility.hpp"
#include "quantum.hpp"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

using namespace fez;
static uint32_t referenceCrc32(const void* ptr,size_t n,uint32_t previous=0) {
    auto* p=static_cast<const uint8_t*>(ptr);
    uint32_t crc=~previous;
    static uint32_t table[256]{};
    if (!table[1]) for (unsigned i=0;i<256;++i) {
        uint32_t x=i;
        for (int j=0;j<8;++j) x=(x>>1)^(0xedb88320u*(x&1));
        table[i]=x;
    }
    for (size_t i=0;i<n;++i) crc=(crc>>8)^table[(crc^p[i])&255];
    return ~crc;
}

static unsigned checkView(FILE* file,const Room& r,unsigned pos) {
    namespace h=horizontal;
    h::Entry e{};
    assert(h::locate(file,r.info.location,e));
    if (!e.offset) return pos;
    assert(e.offset==pos && r.outside() && r.info.atlas==1024);
    static h::Data data;
    static std::vector<Vertex> vertices(4*h::MaxQuads);
    static std::vector<uint8_t> pixels(512*512*4);
    h::Header info{};
    assert(h::read(file,e,info,data,vertices.data(),pixels.data(),r.bodyCount));
    unsigned crc=referenceCrc32(data.models,info.models*sizeof(h::Model));
    crc=referenceCrc32(data.placements,info.placements*sizeof(h::Placement),crc);
    crc=referenceCrc32(vertices.data(),info.quads*4*sizeof(Vertex),crc);
    crc=referenceCrc32(pixels.data(),pixels.size(),crc);
    assert(crc==e.checksum);
    if (r.info.location==World) {
        // The grass cover and the nine supporting tops are coplanar at
        // the summit. They must never be merged into one depth layer.
        unsigned cover=0, tiles=0;
        for (unsigned i=0;i<info.models;++i) {
            const auto& m=data.models[i];
            if (!m.up) continue;
            for (unsigned j=m.first;j<m.first+m.count;++j) {
                const auto& p=data.placements[j];
                if (p.owner) continue;
                for (unsigned q=0;q<m.quads;++q) {
                    const auto* v=&vertices[(m.start+q)*4];
                    if (p.y+v[0].y!=52*64) continue;
                    int x=p.x+std::min(v[0].x,v[2].x), z=p.z+std::min(v[0].z,v[2].z);
                    int w=abs(v[0].x-v[2].x), d=abs(v[0].z-v[2].z);
                    if (x==31*64 && z==30*64 && w==5*64 && d==5*64) {
                        assert(m.staticTag()==h::Scenery && h::SurfaceBias>0);
                        ++cover;
                    }
                    if (x>=32*64 && x<35*64 && z>=31*64 && z<34*64 && w==64 && d==64) {
                        assert(m.staticTag()==Static);
                        ++tiles;
                    }
                }
            }
        }
        assert(cover==1 && tiles==9);
    }
    // Rendering reuses the four on-disk color bytes as a palette slot
    // and a visibility list. Check the two uses do not overlap.
    std::vector<uint32_t> rgb;
    for (unsigned i=0;i<info.placements;++i) {
        const auto* c=data.placements[i].color;
        rgb.push_back(c[0]|(c[1]<<8)|(c[2]<<16));
    }
    h::Palette palette{};
    assert(palette.build(info,data));
    for (unsigned i=0;i<info.placements;++i) {
        auto& p=data.placements[i];
        p.select(uint16_t(info.placements-1-i));
        assert(p.selected()==info.placements-1-i && p.color[0]<palette.size);
        assert(palette.colors[p.color[0]]==rgb[i]);
    }
    for (unsigned i=0;i<info.models;++i) {
        const auto& m=data.models[i];
        for (unsigned j=m.first+1;j<m.first+m.count;++j)
            assert(data.placements[j-1].owner<=data.placements[j].owner);
    }
    // Exercise progressive expansion, page crossings and the no-space
    // fallback against the real placements and both extremes of the eye.
    static std::vector<Vertex> buffer(PageCount*PageSize+1);
    static uint16_t pattern[packed::IndexPage];
    for (unsigned i=0;i<packed::IndexPage;++i)
        pattern[i]=uint16_t(4*(i/6)+(i%6<3 ? i%6 : i%6==3 ? 0 : i%6-2));
    h::LookMesh view;
    auto capacity=unsigned(buffer.size()-1);
    unsigned occupied=r.info.vertices;
    assert(occupied && occupied<=capacity);
    buffer[occupied-1].w=313;
    buffer[capacity].w=314;
    view.plan(info,data,buffer.data(),occupied,occupied,0);
    assert(!view.indices && !view.begin(0));
    for (float height:{r.info.height*.5f,22.76875f}) {
        view.plan(info,data,buffer.data(),occupied,capacity,height);
        if (!view.indices) {
            assert(r.info.location!=World);
            continue;
        }
        unsigned steps=0;
        while (!view.complete && view.indices) {
            assert(!view.begin(height));
            view.advance(info,data,palette,vertices.data(),buffer.data(),1024);
            assert(++steps<=info.placements+1);
        }
        assert(!view.begin(height+1) && view.begin(height));
        for (unsigned i=0;i<info.models;++i) {
            const auto& m=data.models[i];
            for (unsigned k=m.first;k<m.first+m.count;++k) {
                unsigned base=view.locations[k];
                auto& q=data.placements[k];
                if (base==~0u) {
                    assert(!q.owner && (m.up ? q.y+m.lo[1]>height*64+17 :
                                               q.y+m.hi[1]<height*64-17));
                    continue;
                }
                assert((base%view.Page)+m.quads<=view.Page);
                for (unsigned j=0;j<m.quads*4u;++j) {
                    const auto& a=vertices[m.start*4+j];
                    const auto& b=buffer[base*4+j];
                    assert(a.x+q.x==b.x && a.y+q.y==b.y && a.z+q.z==b.z && b.w==64);
                    assert(a.u==b.u && a.v==b.v && b.a==255);
                    assert((b.r|(b.g<<8u)|(unsigned(b.b)<<16u))==rgb[k]);
                }
                unsigned tag=q.owner ? q.owner : m.staticTag();
                if (view.append(k,tag,m.quads,pattern)) {
                    const auto& group=view.spans[view.groups-1];
                    assert(group.owner==tag && group.page==base/view.Page);
                    assert(group.first+group.count==view.used);
                    assert(!memcmp(view.indices+(view.used-m.quads)*6,
                                   pattern+base%view.Page*6,12u*m.quads));
                } else assert(view.groups==view.MaxSpans);
            }
        }
        assert(view.groups==view.MaxSpans || view.used==view.limit);
        assert(buffer[occupied-1].w==313 && buffer[capacity].w==314);
    }
    return pos+e.length;
}

static void checkShadows(const Room& r) {
    for (unsigned side=0;side<4;++side) {
        auto plane=r.supports(side);
        ContactBands index;
        index.select(plane.data,plane.size);
        auto fast=plane;
        fast.bands=&index;
        unsigned step=1+plane.size/17;
        for (unsigned i=0;i<plane.size;i+=step) {
            const auto& p=plane.data[i];
            for (float x:{p.lo-.06f,p.lo,(p.lo+p.hi)*.5f,p.hi,p.hi+.06f}) {
                for (float y:{p.y-.01f,p.y,p.y+1.0625f,p.y+4}) {
                    for (int rear=0;rear<2;++rear) {
                        plane.rear=fast.rear=rear;
                        float z=p.depth+(i%2 ? 0 : p.halfDepth()+1);
                        assert(fast.nearest(x,y)==plane.nearest(x,y));
                        assert(fast.floorAt(x,y,z,y+.4f)==plane.floorAt(x,y,z,y+.4f));
                        auto a=fast.walls(x,y,z),b=plane.walls(x,y,z);
                        assert(a.any==b.any && a.behind==b.behind && a.depth==b.depth);
                        assert(shadow::floor(fast,x,y,z)==shadow::brute(plane,x,y,z));
                        assert(shadow::floor(plane,x,y,z)==shadow::brute(plane,x,y,z));
                    }
                }
            }
        }
    }
}

static void checkCopies() {
    // Two literal runs separated by matches. Vary their alignment,
    // including lengths 4..8 where the two 4-byte destinations overlap.
    for (unsigned distance=1;distance<=14;++distance) {
        for (unsigned length=4;length<=18;++length) {
            for (unsigned tail=0;tail<=14;++tail) {
                std::vector<uint8_t> data,expected;
                data.push_back(uint8_t((distance<<4)|(length-4)));
                for (unsigned i=0;i<distance;++i) {
                    data.push_back(uint8_t(i+33));
                    expected.push_back(data.back());
                }
                data.push_back(uint8_t(distance));
                data.push_back(0);
                for (unsigned i=0;i<length;++i) expected.push_back(uint8_t(33+i%distance));
                data.push_back(uint8_t(tail<<4));
                for (unsigned i=0;i<tail;++i) {
                    data.push_back(uint8_t(220-i));
                    expected.push_back(data.back());
                }
                std::vector<uint8_t> decoded(expected.size()+2,77);
                assert(packed::decode(data.data(),data.size(),decoded.data()+1,expected.size()));
                assert(decoded.front()==77 && decoded.back()==77);
                assert(!memcmp(expected.data(),decoded.data()+1,expected.size()));
                assert(!packed::decode(data.data(),data.size(),decoded.data()+1,expected.size()-1));
            }
        }
    }
}

// Compare cached, indexed draws to a contiguous rebuild. Move the
// frustum and the eye independently so pages both grow and expire.
static void verifyGlassesCache(quantum::Field& q) {
    using namespace quantum;
    q.reset(13456);
    ViewKey view{0,q.count,15,0,0,0,0,0,0,{}};
    q.select(view,[](Point) { return true; });
    q.update({42,18,53},3,false);
    constexpr unsigned capacity=9*PageSize;
    std::vector<StreamVertex> expected(capacity),cached(capacity);
    auto* list=reinterpret_cast<uint16_t*>(cached.data()+q.pageCount(capacity)*PageSize);
    bool reused=false,evicted=false;
    for (unsigned step=0;step<64;++step) {
        view.x=step;
        Vec3 eye={42+.097f*step,17+(step%28)*.0625f,52+.0785f*step};
        q.select(view,[&](Point p) {
            return fabsf(p.x*.5f-eye.x)<10 && p.z<180 && abs(int(p.y)-int(step+20))<90;
        },true);
        q.generated=0;
        q.clipped=false;
        for (unsigned j=0;j<q.visibleCount;++j) {
            unsigned i=q.surfaces.visible[j];
            auto p=q.cells[q.cells[i].drawing].at;
            q.emit(i,Field::facing(p,eye),expected.data(),capacity);
            q.emitHorizontal(i,eye.y,expected.data(),capacity);
        }
        unsigned n=q.generated;
        assert(!q.clipped && q.cacheView(cached.data(),capacity,eye));
        assert(!q.clipped && q.generated==n);
        unsigned cursor=0,k=0;
        for (unsigned pg=0;pg<q.surfaces.draws;++pg) {
            auto* indices=list+pg*packed::IndexPage;
            q.writePage(pg,indices,cursor);
            const auto& page=q.surfaces.pages[pg];
            assert(page.first<=page.used && page.drawn<=page.used && page.used<=PageSize);
            reused|=page.first!=0;
            evicted|=page.epoch!=0;
            for (unsigned j=0;j<page.drawn/4;++j,k+=4) {
                auto* ix=indices+j*6;
                unsigned off=ix[0];
                assert(off+4<=page.used && k+4<=n);
                assert(ix[1]==off+1 && ix[2]==off+2 && ix[3]==off && ix[4]==off+2 && ix[5]==off+3);
                assert(!memcmp(&cached[pg*PageSize+off],&expected[k],4*sizeof(StreamVertex)));
            }
        }
        assert(k==n && cursor==q.visibleCount);
    }
    assert(reused && evicted);
    q.update({42,18,53},3,false);
    assert(!q.surfaces.draws);
    assert(!q.cacheView(cached.data(),PageSize,{42,18,53}));
}

static void verifyQuantumClip(quantum::Field& q) {
    auto& clip=q.surfaces.clip;
    const float planes[][4]={{1,0,0,-12},{-1,0,0,72},{.8f,1,.6f,-35},
                            {-.5f,-1,.3f,56},{.65f,.2f,1,-95},{-.5f,0,-1,120}};
    for (unsigned k=0;k<6;++k) {
        auto& e=planes[k];
        clip.plane(k,e[0],e[1],e[2],e[3]);
    }
    clip.prepare();
    for (unsigned i=0;i<q.count;++i) {
        auto p=q.cells[i].at;
        bool inside=true;
        for (auto& e:planes) {
            auto term=[](float n,int x) { return n*((x+1)*.5f+(n>0 ? .72f : -.72f)); };
            if (e[3]+term(e[0],p.x)+term(e[1],p.y)+term(e[2],p.z)<-.01f) inside=false;
        }
        assert(clip.visible(p)==inside);
    }
}

static void verifyQuantum(quantum::Field& q) {
    using namespace quantum;
    std::vector<StreamVertex> vertices(6*PageSize);
    unsigned restored=0,changed=0,peak=0;
    for (unsigned seed=1;seed<=12;++seed) {
        q.reset(seed);
        assert(!q.selected && !q.streamValid);
        bool inPool[1024]{};
        for (auto k:q.pool) {
            assert(k<q.modelCount && !inPool[k]);
            inPool[k]=true;
        }
        assert(q.count<=MaxCells && q.row[Height]==q.count);
        for (unsigned y=0;y<Height;++y) {
            bool x[Width]{},z[Depth]{};
            for (unsigned i=q.row[y];i<q.row[y+1];++i) {
                const auto& c=q.cells[i];
                assert(c.at.y/2==y && c.drawing==i && inPool[c.model]);
                x[c.at.x/2]=true;
                z[c.at.z/2]=true;
            }
            for (bool b:x) assert(b);
            for (bool b:z) assert(b);
        }
        for (unsigned side=0;side<4;++side) {
            Vec3 pos={42.5f,17.46875f,52.5f};
            unsigned lo=q.row[8],hi=q.row[27];
            auto visible=[&](Point p) {
                return fabsf((side&1 ? p.z*.5f-pos.z : p.x*.5f-pos.x)) < 14;
            };
            for (unsigned t=0;t<24;++t) {
                bool turning=t>=20;
                quantum::ViewKey view{lo,hi,15,pos.x,pos.y,pos.z,float(side&1),float(!(side&1)),14,{}};
                q.select(view,visible);
                assert(q.streamValid==(t!=0));
                q.update(pos,side,turning);
                assert(!q.changed || !q.streamValid);
                unsigned selected=0;
                q.generated=0;
                for (unsigned i=lo;i<hi;++i) {
                    const auto& c=q.cells[i];
                    if (!visible(c.at)) continue;
                    assert(selected<q.visibleCount && q.surfaces.visible[selected++]==i);
                    bool x=(c.at.x*.5f-pos.x)*(c.at.x*.5f-pos.x)+
                           (c.at.y*.5f-pos.y)*(c.at.y*.5f-pos.y)<=30;
                    bool z=(c.at.z*.5f-pos.z)*(c.at.z*.5f-pos.z)+
                           (c.at.y*.5f-pos.y)*(c.at.y*.5f-pos.y)<=30;
                    if ((side&1 ? z : x) || (turning && (x || z))) {
                        assert(c.drawing==i && c.model==q.original(c));
                        restored+=c.real!=Missing;
                    } else if (c.drawing!=i) ++changed;
                    assert(c.drawing<q.count && (c.model==Missing || c.model<q.modelCount));
                    q.emit(i,15,vertices.data(),vertices.size());
                }
                assert(selected==q.visibleCount);
                q.streamValid=true;
                assert(!q.clipped && q.generated && !(q.generated%4));
                for (unsigned j=0;j<q.generated;++j) {
                    const auto& v=vertices[j];
                    assert(v.w==64);
                }
                if (q.generated>peak) peak=q.generated;
            }
        }
    }
    // An unchanged camera can reuse the pages while the field is frozen.
    // Turning the head in first person or changing the stereo mask cannot.
    auto view=q.projection;
    auto all=[](Point) { return true; };
    view.matrix[3]=.25f;
    q.select(view,all);
    assert(!q.streamValid && q.visibleCount==view.end-view.begin);
    q.streamValid=true;
    q.select(view,[](Point) { assert(false); return false; });
    assert(q.streamValid);
    view.mask^=1;
    q.select(view,all);
    assert(!q.streamValid);

    // Check the packed three-word vertex stores against scalar coordinates,
    // including signed offsets and a capacity that ends inside a quad.
    for (unsigned turn=0;turn<4;++turn) {
        auto& cell=q.cells[0];
        cell.drawing=0;
        cell.at.q=turn;
        cell.model=q.pool[turn];
        const auto* span=q.models[cell.model].begin;
        q.generated=0;
        q.clipped=false;
        q.emit(0,15,vertices.data(),vertices.size());
        unsigned n=0;
        for (unsigned s=0;s<4;++s) {
            unsigned side=(s+turn)&3;
            constexpr int dx[]={4,0,-4,0},dz[]={0,-4,0,4};
            for (unsigned j=span[s];j<span[s+1];++j) {
                const auto& f=q.faces[j];
                for (unsigned corner=0;corner<4;++corner) {
                    const auto& v=vertices[n++];
                    bool right=corner==1 || corner==2,top=corner>=2;
                    int a=right ? f.c : f.a;
                    assert(v.x==(cell.at.x+1)*32+dx[side]*a-dz[side]*f.z);
                    assert(v.y==(cell.at.y+1)*32+4*(top ? f.d : f.b));
                    assert(v.z==(cell.at.z+1)*32+dz[side]*a+dx[side]*f.z && v.w==64);
                    assert(v.u==(right ? f.u1 : f.u0) && v.v==(top ? f.v0 : f.v1));
                }
            }
        }
        assert(!q.clipped && q.generated==n && n>=4);
        q.generated=0;
        vertices[n-4].w=0;
        q.emit(0,15,vertices.data(),n-1);
        assert(q.clipped && q.generated==n-4 && vertices[n-4].w==0);
    }
    // Looking down on the arrival platform must always have a floor.
    // Visit every model under all four turns at a shuffled destination,
    // from above and below. Verify winding, coordinates and UV corners.
    bool entry=false;
    for (unsigned i=0;i<q.originals;++i) {
        const auto& p=q.placed[i];
        if (p.at.x!=84 || p.at.y!=32 || p.at.z!=104) continue;
        auto* span=q.surfaces.spans[p.model].begin;
        for (unsigned j=span[0];j<span[1];++j) {
            const auto& f=q.surfaces.faces[j];
            if (f.z==8 && f.a<=0 && f.c>0 && f.b<=0 && f.d>0) entry=true;
        }
    }
    assert(entry);
    q.cells[0].at={0,0,0,0};
    q.cells[0].drawing=1;
    q.cells[1].at={84,32,104,0};
    view.begin=0; view.end=1;
    auto destination=[](Point p) { return p.x==84 && p.z==104; };
    q.select(view,destination);
    assert(!q.visibleCount);
    q.select(view,destination,true);
    assert(q.visibleCount==1 && q.surfaces.visible[0]==0);
    for (unsigned model=0;model<q.modelCount;++model) {
        q.cells[0].model=model;
        auto* span=q.surfaces.spans[model].begin;
        for (unsigned turn=0;turn<4;++turn) for (int side=0;side<2;++side) {
            q.cells[1].at.q=turn;
            float eye=side ? 0.f : 100.f;
            q.generated=0;
            q.clipped=false;
            q.emitHorizontal(0,eye,vertices.data(),vertices.size());
            unsigned n=0;
            for (unsigned j=span[side];j<span[side+1];++j) {
                const auto& f=q.surfaces.faces[j];
                for (int k=0;k<4;++k) {
                    bool right=k==1 || k==2,top=k>=2;
                    int x=right ? f.c : f.a,z=(side ? 1 : -1)*(top ? f.d : f.b);
                    for (unsigned t=0;t<turn;++t) { int tmp=x; x=z; z=-tmp; }
                    const auto& v=vertices[n++];
                    assert(v.x==42*64+32+4*x && v.z==52*64+32+4*z);
                    assert(v.y==16*64+32+(side ? -4 : 4)*f.z && v.w==64);
                    assert(v.u==(right ? f.u1 : f.u0) && v.v==(top ? f.v0 : f.v1));
                }
            }
            assert(n==q.generated && !q.clipped);
            if (n) {
                q.generated=0;
                q.emitHorizontal(0,eye,vertices.data(),n-1);
                assert(q.generated==n-4 && q.clipped);
            }
        }
    }
    q.cells[0].model=Missing;
    q.generated=0;
    q.emitHorizontal(0,30,vertices.data(),vertices.size());
    assert(!q.generated);
    assert(restored>100 && changed>100 && peak);
    verifyGlassesCache(q);
    verifyQuantumClip(q);
    std::fprintf(stderr,"OK: QUANTUM %u models, %u authored cells, 12 pools, %u real contacts, %u shuffled positions, peak %u vertices\n",
                 q.modelCount,q.originals,restored,changed,peak);
}

static void checkVistas(const std::string& root) {
    auto* f=std::fopen((root+"vistas.bin").c_str(),"rb");
    distant::Index index;
    assert(index.read(f) && !index.has(LocationCount));
    unsigned levels=0,images=0,seas=0;
    std::vector<uint8_t> pixels(distant::Page::Bytes+1,19);
    std::vector<Vertex> vertices(distant::Page::Capacity);
    for (unsigned i=0;i<LocationCount;++i) {
        if (!index.has(i)) continue;
        ++levels;
        distant::Page page;
        assert(index.load(f,i,page,vertices.data(),pixels.data()));
        assert(pixels.back()==19);
        unsigned begin=0;
        images+=page.count;
        for (unsigned j=0;j<page.count;++j) {
            const auto& face=page.faces[j];
            if (face.ocean()) ++seas;
            auto origin=face.center({},3,0,30);
            auto motion=face.center(Room::unproject(face.side,4,2,0),3,0,30);
            auto expected=Room::unproject(face.side,2,face.waterLocked() ? 0 : 1,0);
            assert(fabsf(motion.x-origin.x-expected.x)<.001f);
            assert(fabsf(motion.y-origin.y-expected.y)<.001f);
            assert(fabsf(motion.z-origin.z-expected.z)<.001f);
            auto tide=face.center({},3,2,30);
            assert(fabsf(tide.y-origin.y-(face.waterLocked() ? 1.5f : 0))<.001f);
            for (unsigned k=begin;k<face.end;k+=6) {
                auto p=vertices.data()+k;
                assert(p[0].u>=0 && p[0].u<p[5].u && p[5].u<=16384);
                assert(p[0].v>=0 && p[0].v<p[5].v && p[5].v<=16384);
                unsigned last=((p[5].v/256-1)*64+p[5].u/256)*128;
                assert(last<=page.bytes);
                assert(p[0].r==32 && p[0].g==32 && p[0].b==32 && p[0].a==255);
                assert(p[0].y-p[5].y==(p[5].v-p[0].v)/16);
                assert(abs(p[0].x-p[5].x)+abs(p[0].z-p[5].z)==(p[5].u-p[0].u)/16);
            }
            begin=face.end;
        }
    }
    std::fclose(f);
    assert(levels==36 && images==63 && seas==2);
}

static void checkAtlasCache() {
    static_assert(AtlasCache::capacity(29*AtlasCache::MiB)==0);
    static_assert(AtlasCache::capacity(84*AtlasCache::MiB)==8);
    AtlasCache cache;
    cache.reserve(43*AtlasCache::MiB);
    assert(cache.limit==2);
    std::vector<uint8_t> pixels(AtlasCache::Size);
    for (unsigned id=0;id<3;++id) {
        std::fill(pixels.begin(),pixels.end(),id);
        cache.store(id,pixels.data());
    }
    assert(!cache.restore(0,pixels.data()));
    assert(cache.restore(1,pixels.data()) && cache.hits==1);
    assert(std::all_of(pixels.begin(),pixels.end(),[](uint8_t value){ return value==1; }));
    assert(!cache.stage(1)); // A return flight is already cached.
    auto* staging=cache.stage(3);
    assert(staging && !cache.restore(1,pixels.data()) && !cache.restore(3,pixels.data()));
    assert(cache.restore(2,pixels.data())); // The other slot is still usable.
    assert(staging==cache.stage(4)); // An interrupted transfer can be replaced.
    std::memset(staging,4,AtlasCache::Size);
    cache.publish(4);
    assert(!cache.restore(3,pixels.data()) && cache.restore(4,pixels.data()));
    assert(std::all_of(pixels.begin(),pixels.end(),[](uint8_t value){ return value==4; }));
    cache.release();
    assert(!cache.restore(1,pixels.data()) && !cache.stage(0));
}

int main(int argc,char** argv) {
    assert(argc==2);
    checkAtlasCache();
    checkCopies();
    static packed::SceneReader reader;
    static quantum::Field quantumField;
    const uint8_t repeat[]={0x23,'A','B',2,0,0x10,'!'};
    uint8_t dst[10]{};
    assert(packed::decode(repeat,sizeof(repeat),dst,10));
    assert(!memcmp(dst,"ABABABABA!",10));
    for (unsigned n=0;n<sizeof(repeat);++n) assert(!packed::decode(repeat,n,dst,10));
    assert(!packed::decode(repeat,sizeof(repeat),dst,9));
    const uint8_t bad[]={0x1f,'A',0,0,255};
    assert(!packed::decode(bad,sizeof(bad),dst,10));
    auto root=std::string(argv[1])+"/";
    checkVistas(root);
    startup::Bundle data;
    startup::Lights lamps{};
    assert(data.open(std::fopen((root+"boot.bin").c_str(),"rb"),lamps));
    assert(!lamps.lit(0,0) && lamps.lit(64,64));
    auto* bundle=std::fopen((root+"perspective.bin").c_str(),"rb");
    assert(bundle);
    unsigned offset=8+LocationCount*sizeof(horizontal::Entry),exteriors=0;
    for (unsigned i=0;i<LocationCount;++i) {
        Room r;
        auto name=std::string(sceneFiles[i]);
        auto* f=std::fopen((root+name+".bin").c_str(),"rb");
        if (!f || !r.read(f)) {
            std::fprintf(stderr,"Unreadable scene %s\n",name.c_str());
            return 1;
        }
        auto& h=r.info;
        assert(h.location==i);
        Room fast{};
        assert(data.read(i,fast) && fast.meshOffset==r.meshOffset);
        assert(!std::memcmp(&fast.info,&h,sizeof(h)));
        assert(lamps.enabled[i]==(r.cmy() || h.liquid==Sewer));
        checkShadows(r);
        unsigned next=checkView(bundle,r,offset);
        exteriors+=next!=offset;
        offset=next;
        if (i==Tower) {
            assert(h.motions==4);
            for (unsigned j=0;j<h.motions;++j) {
                const auto& m=r.motions[j];
                assert(m.steps[0].lift==2 && m.steps[0].seconds==4);
                r.movePlatforms(0);
                assert(r.offsets[j+1]==0);
                r.movePlatforms(m.offset);
                assert(r.offsets[j+1]==0);
                r.movePlatforms(m.offset+m.steps[0].seconds);
                assert(r.offsets[j+1]==m.steps[0].lift);
                float foot=-1000, low=1000, high=-1000;
                for (unsigned k=0;k<h.platforms;++k) {
                    const auto& p=r.platforms[k];
                    if (p.motion==j+1) {
                        assert(p.y==p.base+m.steps[0].lift);
                        foot=fmaxf(foot,p.base);
                    }
                }
                for (unsigned k=0;k<h.batches;++k) {
                    const auto& b=r.batches[k];
                    if (b.object==Moving+j) {
                        low=fminf(low,b.low.y);
                        high=fmaxf(high,b.high.y);
                    }
                }
                // Grassy triles alone reach the top but not the carved
                // stone two units below it. Catch a lost AttachedGroup.
                assert(foot>0 && low<=foot-1.95f && high>=foot);
                r.movePlatforms(m.offset+2*m.steps[0].seconds);
                assert(r.offsets[j+1]==0);
            }
        }
        std::vector<Vertex> vertices(h.vertices);
        std::vector<uint16_t> indices(h.indices+h.walls*6);
        assert(packed::mesh(f,r,vertices.data(),indices.data()));
        std::fclose(f);
        if (i==AreaLighthouseHouseA) {
            assert(h.portals==2 && r.doors[0].target==Lighthouse && r.doors[0].side==0);
            assert(r.doors[1].target==AreaLighthouseSpin && r.doors[1].side==2 && r.doors[1].hinged());
            unsigned panel=0;
            for (unsigned j=0;j<h.batches;++j) {
                const auto& b=r.batches[j];
                for (unsigned k=b.start;k<b.start+b.count;k+=3) {
                    bool inside=true;
                    for (unsigned n=0;n<3;++n) {
                        const auto& v=vertices.at(b.page*PageSize+indices.at(k+n));
                        inside &= v.x>=7*64 && v.x<=8*64 && v.y>=64 && v.y<=3*64 &&
                                  v.z>=12*64-8 && v.z<=12*64;
                    }
                    assert(inside==(b.object==2));
                    panel+=inside;
                }
            }
            assert(panel==60);
        }
        {
            f=reader.open((root+name+".bin").c_str());
            std::vector<Vertex> another(vertices.size());
            std::vector<uint16_t> checks(packed::indexCount(r));
            // Exercise the same bounded reads used between flight frames,
            // then compare every vertex and index with a synchronous load.
            assert(f && !std::fseek(f,r.meshOffset,SEEK_SET));
            packed::Stream stream;
            assert(stream.begin(f,another.data(),another.size()*sizeof(Vertex)));
            while (stream.left) {
                size_t pending=stream.left;
                assert(stream.advance(f,2));
                assert(stream.left<pending && pending-stream.left<=2*65536);
            }
            assert(packed::readIndices(f,r,checks.data(),true));
            std::fclose(f);
            if (!vertices.empty())
                assert(!memcmp(vertices.data(),another.data(),vertices.size()*sizeof(Vertex)));
            for (unsigned k=0;k<indices.size();++k) {
                unsigned j=packed::offset(r.quadIndices,k);
                assert(j<checks.size() && indices[k]==checks[j]);
            }
            if (h.location==Elders) {
                unsigned props=0,shards=0;
                for (unsigned j=0;j<h.batches;++j) {
                    const auto& b=r.batches[j];
                    if (b.object==GoldMesh || b.object==CubeMesh) {
                        auto first=packed::offset(r.quadIndices,b.start);
                        assert(b.start>=r.quadIndices && first+b.count<=checks.size());
                        assert(b.count>0 && b.count%3==0);
                        auto* v=another.data()+b.page*PageSize;
                        auto* list=checks.data()+first;
                        PropFaces::shardSlots(v,list,b.count);
                        // Adjacent faces must have distinct vertices. A
                        // shared seam would overwrite the preceding slot.
                        unsigned seen=0;
                        for (unsigned k=0;k<b.count;k+=3) {
                            unsigned face=PropFaces::direction(v,list+k);
                            for (unsigned l=0;l<3;++l) assert(v[list[k+l]].r==face);
                            seen|=1u<<face;
                        }
                        assert(seen==63);
                        shards|=b.object==GoldMesh ? 1 : 2;
                        continue;
                    }
                    if (b.object!=HatMesh && b.object!=Hexahedron) continue;
                    assert(b.start>=r.quadIndices);
                    auto* list=checks.data()+packed::offset(r.quadIndices,b.start);
                    const auto* v=vertices.data()+b.page*PageSize;
                    PropFaces faces;
                    faces.group(v,list,b.count);
                    for (unsigned side=0;side<6;++side) {
                        assert(faces.start[side]<faces.start[side+1]);
                        for (unsigned k=faces.start[side];k<faces.start[side+1];k+=3)
                            assert(PropFaces::direction(v,list+k)==side);
                    }
                    std::vector<uint16_t> flat(indices.begin()+b.start,indices.begin()+b.start+b.count);
                    std::sort(flat.begin(),flat.end());
                    std::sort(list,list+b.count);
                    assert(std::equal(flat.begin(),flat.end(),list));
                    ++props;
                }
                assert(props==2 && shards==3);
            }
        }
        bool endOfSurfaces=false;
        for (unsigned j=0;j<h.batches;++j) {
            const auto& b=r.batches[j];
            // The directional TEV state ends before the first prop.
            if (b.object>=Dynamic || b.start>=r.quadIndices) endOfSurfaces=true;
            else assert(!endOfSurfaces);
            if (b.object==Static && b.start<r.quadIndices) {
                // The runtime clipper relies on corners 0 and 2 enclosing
                // the whole rectangle, including planes with a depth bias.
                for (unsigned k=0;k<b.count;k+=6) {
                    auto p=vertices.data()+(b.start+k)/6*4;
                    assert(p[0].x==p[3].x && p[0].z==p[3].z && p[0].y==p[1].y);
                    assert(p[2].x==p[1].x && p[2].z==p[1].z && p[2].y==p[3].y);
                    assert(p[0].z==p[2].z || p[0].x==p[2].x);
                }
            }
            if (j && b.start!=r.quadIndices && visibility::contiguous(r.batches[j-1],b)) {
                const auto& prev=r.batches[j-1];
                assert(packed::offset(r.quadIndices,prev.start)+prev.count==packed::offset(r.quadIndices,b.start));
            }
            for (unsigned k=b.start;k<b.start+b.count;++k) {
                unsigned v=b.page*PageSize+indices[k];
                assert(indices[k]<PageSize && v<h.vertices && vertices[v].w==64);
                if ((b.object==Static && b.start<r.quadIndices) || b.object>=Dynamic ||
                    (b.object>=Moving && b.object<GoldMesh) ||
                    (b.object && b.object<=h.portals && r.doors[b.object-1].gate())) {
                    // CPU rejection is safe only when the box contains the
                    // quantized geometry that the GPU actually consumes.
                    auto p=vertices[v];
                    assert(p.x>=b.low.x*64-1 && p.x<=b.high.x*64+1);
                    assert(p.y>=b.low.y*64-1 && p.y<=b.high.y*64+1);
                    assert(p.z>=b.low.z*64-1 && p.z<=b.high.z*64+1);
                }
            }
        }
        unsigned chests=0;
        for (unsigned j=0;j<h.items;++j) if (r.items[j].kind==Chest) {
            ++chests;
            unsigned lids=0,horizontal=0;
            for (unsigned k=0;k<h.batches;++k) {
                const auto& b=r.batches[k];
                if (b.object!=Lid+j) continue;
                ++lids;
                assert(b.mask==255);
                for (unsigned q=b.start;q<b.start+b.count;q+=3) {
                    unsigned base=b.page*PageSize;
                    auto y=vertices[base+indices[q]].y;
                    if (y==vertices[base+indices[q+1]].y && y==vertices[base+indices[q+2]].y)
                        ++horizontal;
                }
            }
            assert(lids==1 && horizontal>0);
        }
        if (name=="arch") assert(chests==2);
        if (name=="world" || name=="parlor") assert(chests==1);
        f=std::fopen((root+(i?name+"-":"")+"atlas.bin").c_str(),"rb");
        std::vector<uint8_t> pixels(h.atlas*h.atlas*4);
        assert(f && packed::read(f,pixels.data(),pixels.size()));
        std::vector<uint8_t> sky;
        if (h.flags&32) {
            sky.resize(512*512*4);
            assert(packed::read(f,sky.data(),sky.size()));
        }
        if (i==AreaQuantum) {
            assert(quantumField.read(f));
            verifyQuantum(quantumField);
        }
        assert(fgetc(f)==EOF && !ferror(f));
        std::fclose(f);
        {
            f=reader.open((root+(i?name+"-":"")+"atlas.bin").c_str());
            std::vector<uint8_t> check(pixels.size());
            assert(f && packed::read(f,check.data(),check.size()) && check==pixels);
            if (!sky.empty()) {
                check.resize(sky.size());
                assert(packed::read(f,check.data(),check.size()) && check==sky);
            }
            if (i==AreaQuantum) assert(quantumField.read(f));
            assert(fgetc(f)==EOF && !ferror(f));
            std::fclose(f);
        }
        std::printf("%s %u %u %u %u\n",name.c_str(),unsigned(referenceCrc32(vertices.data(),vertices.size()*16)),
                    unsigned(referenceCrc32(indices.data(),indices.size()*2)),unsigned(referenceCrc32(pixels.data(),pixels.size())),
                    unsigned(referenceCrc32(sky.data(),sky.size())));
    }
    horizontal::Entry missing{};
    assert(!horizontal::locate(bundle,LocationCount,missing));
    assert(exteriors==109 && std::fseek(bundle,0,SEEK_END)==0 && std::ftell(bundle)==long(offset));
    std::fclose(bundle);
}
