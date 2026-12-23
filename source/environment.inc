// Room-local particle sheets and lightmaps. Draw positions are in world
// coordinates so the depth test, stereo shift and pixel snapping agree.
void planeQuad(const View& v,unsigned size,const Frame& f,Vec3 center,Vec3 right,Vec3 up,
               float width,float height,float crop) {
    if (fabsf(v.right(center))>v.halfWidth+width ||
        fabsf(center.y-v.center.y)>v.halfHeight+height) return;
    float inv=1.f/size;
    C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
    for (unsigned j=0;j<4;++j) {
        float s=(j&1) ? 1 : 0,t=(j&2) ? 1 : 0;
        float x=(s-.5f)*width,y=(.5f-t)*height;
        vertex({center.x+right.x*x+up.x*y,center.y+right.y*x+up.y*y,center.z+right.z*x+up.z*y},
               (f.x+s*f.w)*inv,(f.y+t*crop*f.h)*inv);
    }
    C3D_ImmDrawEnd();
}

void drawBeams(const View& v,const Game& g,Mesh& mesh) {
    const auto& r=g.room();
    if (!r.beamCount || g.fade>=1) return;
    UnlitPass unlit;
    C3D_TexBind(0,&mesh.texture(r));
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE,GPU_ONE,GPU_ZERO);
    texturedOpacity(1-g.fade);
    for (unsigned i=0;i<r.beamCount;++i) {
        const auto& b=r.beams[i];
        const float x=b.rotation[0],y=b.rotation[1],z=b.rotation[2],w=b.rotation[3];
        // Retain inclination from the authored rotation. The plane's
        // horizontal axis always follows the camera (billboard mode).
        Vec3 up={2*(x*y-z*w),1-2*(x*x+z*z),2*(y*z+x*w)};
        planeQuad(v,r.info.atlas,r.frame(b.clip,0),b.pos,{v.nz,0,-v.nx},up,b.width,b.height);
    }
    normalBlend();
    textured();
}

void drawEnvironment(const View& v,const Game& g,Mesh& mesh) {
    const auto& r=g.room();
    if (!r.bodyCount || g.fade>=1) return;
    const Sprite *bomb=nullptr,*water=nullptr;
    for (unsigned i=0;i<r.info.sprites;++i) {
        const auto& s=r.sprites[i];
        if (s.type!=EffectSprite) continue;
        if (s.id==15) bomb=&s;
        if (s.id==16) water=&s;
    }
    UnlitPass unlit;
    C3D_TexBind(0,&mesh.texture(r));
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
    Vec3 right={v.nz,0,-v.nx},up={0,1,0};
    for (unsigned i=0;i<r.bodyCount;++i) {
        const auto& b=r.bodies[i];
        const auto& m=g.machines.poses[i];
        if (b.actor!=Geyser && b.actor!=Watcher && m.fuse<=4 && m.blast<0) continue;
        auto p=m.center(b);
        if (fabsf(v.right(p))>v.halfWidth+6 || fabsf(p.y-v.center.y)>v.halfHeight+10) continue;
        if (b.actor==Geyser && water) {
            float end=p.y-1.f,start=r.water-.5f;
            float span=end-start;
            if (span<=0 || !m.time) continue;
            const auto& f=r.frame(water->walk,r.atTime(water->walk,g.elapsed));
            const auto& head=r.frame(water->idle,r.atTime(water->idle,g.elapsed));
            float height=f.h/16.f;
            textured();
            for (float t=0;t<span;t+=height) {
                float h=fminf(height,span-t);
                planeQuad(v,r.info.atlas,f,{p.x,end-t-.5f*h,p.z},right,up,f.w/16.f,h,h/height);
            }
            Vec3 pos={p.x,end,p.z};
            planeQuad(v,r.info.atlas,head,pos,{1,0,0},up,head.w/16.f,head.h/16.f);
            planeQuad(v,r.info.atlas,head,pos,{0,0,1},up,head.w/16.f,head.h/16.f);
        }
        if (b.actor==Watcher) {
            Vec3 eye={p.x+m.eyeOffset.x+v.nx*17.f/32,p.y+m.eyeOffset.y-3.f/32,
                      p.z+m.eyeOffset.z+v.nz*17.f/32};
            solid(0xff007fff);
            C3D_ImmDrawBegin(GPU_TRIANGLES);
            for (int j=-1;j<=1;j+=2) {
                float x=j*9.f/32;
                rect(v,{eye.x+v.nz*x,eye.y,eye.z-v.nx*x},1.f/16,1.f/16);
            }
            C3D_ImmDrawEnd();
        }
        if (m.fuse>4 && fmodf(m.fuse*(m.fuse>5 ? 2 : 1),1.f)<.5f) {
            solid(0x800000ffu);
            C3D_ImmDrawBegin(GPU_TRIANGLES);
            rect(v,{p.x+v.nx*.506f,p.y,p.z+v.nz*.506f},1,1);
            C3D_ImmDrawEnd();
        }
        if (bomb && m.blast>=0 && m.blast<r.length(bomb->idle)) {
            p.x+=v.nx*.5f;
            p.z+=v.nz*.5f;
            const auto& f=r.frame(bomb->idle,r.atTime(bomb->idle,m.blast));
            Vec3 axis=right,top=up;
            if (i&1) { axis=up; top={-right.x,0,-right.z}; }
            if (i&2) { axis={-axis.x,-axis.y,-axis.z}; top={-top.x,-top.y,-top.z}; }
            texturedOpacity(1);
            planeQuad(v,r.info.atlas,f,p,axis,top,f.w/16.f,f.h/16.f);
            const auto& flare=r.frame(bomb->walk,0);
            C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE,GPU_ONE,GPU_ZERO);
            texturedOpacity(1-m.blast/r.length(bomb->idle),0x4080ff);
            planeQuad(v,r.info.atlas,flare,p,right,up,flare.w*1.5f/16,flare.h*1.5f/16);
            normalBlend();
        }
    }
    textured();
}
