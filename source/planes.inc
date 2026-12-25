// Animated background planes retain their world-space rotation. Only an
// authored billboard follows the camera. Tiling is done per strip because
// a repeated UV on the main atlas would sample neighbouring animations.
void planeQuad(const View&,unsigned,const Frame&,Vec3,Vec3,Vec3,float,float,float crop=1);

C3D_Tex cascadeTexture;
unsigned cascadeFrames[2]={~0u,~0u};
const Cascade* activeCascade=nullptr;

void bindCascade(const Game& g) {
    const auto* seq=g.room().cascade.data;
    bool changed=seq!=activeCascade;
    if (changed) {
        activeCascade=seq;
        cascadeFrames[0]=cascadeFrames[1]=~0u;
    }
    for (unsigned j=0;j<2;++j) {
        unsigned frame=Cascade::frame(j!=0,g.elapsed,g.waterfall);
        if (cascadeFrames[j]==frame) continue;
        seq->decode(static_cast<uint32_t*>(cascadeTexture.data),frame);
        cascadeFrames[j]=frame;
        changed=true;
    }
    if (changed) C3D_TexFlush(&cascadeTexture);
    C3D_TexBind(0,&cascadeTexture);
}

// The closed waterfall stands four blocks in front of the rock face.
// When viewed obliquely its curtain no longer hides the black portal
// painted on that face. Extend the adjacent rock inside the doorframe,
// on the same depth plane and with the same lighting as the wall.
void sealCascade(const Room& room,const Mesh& mesh,const Batch& b,const Batch& last) {
    int index=room.entrance(7);
    if (index<0) return;
    const auto& d=room.doors[index];
    const float x=-d.center(),y=d.bottom;
    for (unsigned j=b.start;j<last.start+last.count;j+=6) {
        const Vertex* q=mesh.vertices+j/6*4;
        const auto& a=q[0];
        const auto& c=q[2];
        if (d.side!=2 || a.z!=c.z || a.z!=(-d.depth+1)*64 ||
            a.x<(x+4)*64 || c.x>(x-1)*64 || a.y>y*64 || c.y<(y+4)*64) continue;
        C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
        for (unsigned i=0;i<4;++i) {
            float px=(x+(i&1 ? -1 : 1))*64,py=(y+(i&2 ? 4 : 0))*64;
            float u=a.u+(px+3*64-a.x)*(c.u-a.u)/(c.x-a.x);
            float v=a.v+(py-a.y)*(c.v-a.v)/(c.y-a.y);
            C3D_ImmSendAttrib(px,py,a.z-1,64);
            C3D_ImmSendAttrib(u,v,0,1);
            C3D_ImmSendAttrib(a.r,a.g,a.b,a.a);
        }
        C3D_ImmDrawEnd();
        return;
    }
}

void drawPlane(const View& v,const Game& g,const Sprite& s,float time,Mesh& mesh,u32 color,SurfaceTint tint) {
    const auto& r=g.room();
    if (g.heart.phase==Game::Heart::Absent) return;
    const auto& p=r.planes[s.id>>24];
    if (p.neon() && g.air.signs[s.id>>24].off) return;
    auto center=s.pos;
    center.y+=r.offsets[(s.id>>16)&255];
    float height=s.dz,top=center.y+height*.5f;
    if (fabsf(v.right(center))>v.halfWidth+s.dx*.5f+1 ||
        top<v.center.y-v.halfHeight-1 || top-height>v.center.y+v.halfHeight+1) return;
    float x=p.rotation[0],y=p.rotation[1],z=p.rotation[2],w=p.rotation[3];
    Vec3 right={1-2*(y*y+z*z),2*(x*y+z*w),2*(x*z-y*w)};
    Vec3 up={2*(x*y-z*w),1-2*(x*x+z*z),2*(y*z+x*w)};
    Vec3 normal={2*(x*z+y*w),2*(y*z-x*w),1-2*(x*x+y*y)};
    if (p.billboard()) {
        right={v.nz,0,-v.nx};
        normal={v.nx,0,v.nz};
        up={0,1,0};
    }
    float facing=normal.x*v.nx+normal.z*v.nz;
    bool stream=p.cross() || p.doubleSided() || facing>0;
    bool giant=p.actor()==79;
    bool flow=giant || p.actor()==46 || p.actor()==47;
    // A trickle viewed edge-on still displaces water in both directions.
    if (!stream && (!flow || giant)) return;
    bool spray=false;
    float waterline=r.water-(giant ? .6875f : .5f);
    if (flow && top-height<=waterline) {
        height=top-waterline;
        if (height<=0) return;
        center.y=top-height*.5f;
        spray=true;
    }
    if (!stream && !spray) return;
    if (p.inscription()) {
        float a=g.inscription<0 ? g.sun.night() : 1-bounded(g.inscription*.25f);
        if (a<=0) return;
        center.x-=.001f;
        texturedOpacity(a*(1-g.fade),0xffffff);
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
    } else if (p.luminous()) textured(rgb(mix({0,0,0},{1,1,1},1-g.fade)));
    if (p.sync()) time=g.elapsed;
    unsigned size=giant ? 128 : r.info.atlas;
    if (giant) bindCascade(g);
    const auto frame=giant ? Frame{0,0,96,32,.05f} : r.frame(s.idle,r.atTime(s.idle,time));
    if (spray) {
        auto splash=giant ? Frame{0,32,128,24,.11f} : r.frame(s.walk,r.atTime(s.walk,time));
        Vec3 at={center.x+normal.x/16,waterline+splash.h/32.f,center.z+normal.z/16};
        // The normal falls create a separate two-sided cross in world
        // space, independent of the rotation and culling of the stream.
        // BigWaterfallHost creates its own double-sided splash plane
        // with identity rotation, even where the stream faces backwards.
        if (giant) planeQuad(v,size,splash,at,{1,0,0},{0,1,0},splash.w/16.f,splash.h/16.f);
        else {
            if (fabsf(v.nz)>.001f || v.perspective)
                planeQuad(v,size,splash,at,{1,0,0},{0,1,0},splash.w/16.f,splash.h/16.f);
            if (fabsf(v.nx)>.001f || v.perspective)
                planeQuad(v,size,splash,at,{0,0,1},{0,1,0},splash.w/16.f,splash.h/16.f);
        }
    }
    if (giant) center=Cascade::streamOrigin(center,normal);
    auto strip=[&](Vec3 axis) {
        float span=p.repeat() ? s.speed : height;
        unsigned count=unsigned(ceilf(height/span));
        float first=0,last=float(count);
        if (count>1 && fabsf(up.y-1)<.0001f) {
            first=fmaxf(0,floorf((top-v.center.y-v.halfHeight)/span));
            last=fminf(last,ceilf((top-v.center.y+v.halfHeight)/span));
        }
        if (first>=last) return;
        if (!flow || !p.repeat()) {
            for (int j=int(first);j<int(last);++j) {
                float h=fminf(span,height-j*span);
                if (h<=0) break;
                float offset=(height-h)*.5f-j*span;
                Vec3 at={center.x+offset*up.x,center.y+offset*up.y,center.z+offset*up.z};
                planeQuad(v,size,frame,at,axis,up,s.dx,h,h/span);
            }
            return;
        }
        // Share the exact edge between repeats, including the clipped
        // final strip. Keep the sampler inside this cel at raster ties:
        // the next row in the giant cascade atlas belongs to the splash.
        float inv=1.f/size;
        auto edge=[&](float down,float row) {
            float y=height*.5f-down;
            for (int k=0;k<2;++k) {
                float x=(k-.5f)*s.dx;
                vertex({center.x+axis.x*x+up.x*y,center.y+axis.y*x+up.y*y,center.z+axis.z*x+up.z*y},
                       (frame.x+k*frame.w)*inv,(frame.y+row)*inv);
            }
        };
        for (int j=int(first);j<int(last);++j) {
            float begin=j*span,end=fminf(height,(j+1)*span);
            if (end<=begin) break;
            float rows=frame.h*((end-begin)/span);
            float inset=fminf(.125f,rows*.25f);
            C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
            edge(begin,inset);
            edge(end,rows-inset);
            C3D_ImmDrawEnd();
        }
    };
    u32 current=color;
    auto illuminate=[&](Vec3 n) {
        if (p.luminous() || p.inscription() || !tint.ambient) return;
        u32 shade=tint.shade(color,n);
        if (shade!=current) {
            C3D_TexEnvColor(C3D_GetTexEnv(0),shade);
            current=shade;
        }
    };
    if (stream && fabsf(facing)>.001f) {
        illuminate(normal);
        strip(right);
    }
    if (p.cross() && fabsf(right.x*v.nx+right.z*v.nz)>.001f) {
        illuminate({-right.x,-right.y,-right.z});
        strip(normal);
    }
    if (current!=color) C3D_TexEnvColor(C3D_GetTexEnv(0),color);
    if (giant) C3D_TexBind(0,&mesh.texture(r));
    if (p.inscription()) C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    if (p.luminous() || p.inscription()) textured(color);
}
