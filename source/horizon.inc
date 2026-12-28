// Screen-blending the background over white cloud coverage is equivalent
// to blending that coverage over the gradient. Keep the two passes adjacent,
// behind the star field, wall cutouts and the scrolling sky layers.
void skyClouds(const Game& g,const View& v,u32 fade,Vec3 fog) {
    const auto& field=g.air.clouds;
    if (!field.masks) return;
    const auto& r=g.room();
    const float uv=16384.f/r.info.atlas;
    const float ambient=fmaxf(.1f,(fog.x+fog.y+fog.z)/3);
    const float peak=255*ambient*(field.legacy ? .75f : 1.f);
    // The sky draws in LCD space. Rotate world-space cloud centres into
    // the same yaw and pitch as the perspective camera before projecting.
    float yaw=g.drawAngle()*float(M_PI/2)+g.sight.yaw;
    float nx=sinf(yaw),nz=cosf(yaw),sp=sinf(g.sight.pitch),cp=cosf(g.sight.pitch);
    Vec3 origin=g.sight.active ? g.sightPoint() : v.center;
    float focal=glasses_view::focalPixels()/v.pixels;
    bool started=false;
    for (const auto& p:field.items) {
        if (!p.visibility) continue;
        const auto& f=r.frame(r.sprites[field.first+p.mask].idle,0);
        float dx=v.right({p.x,p.y,p.z}),dy=p.y-v.center.y;
        float w=f.w/32.f,h=f.h/32.f;
        if (g.sight.active) {
            float x=p.x-origin.x,z=p.z-origin.z,y=p.y-origin.y;
            float forward=-(x*nx+z*nz);
            float distance=forward*cp-y*sp;
            if (distance<=.25f) continue;
            float scale=focal/distance,blend=g.sight.blend;
            dx+=((x*nz-z*nx)*scale-dx)*blend;
            dy+=((y*cp+forward*sp)*scale-dy)*blend;
            float size=1+(scale-1)*blend;
            w*=size; h*=size;
        }
        if (fabsf(dx)>v.halfWidth+w+1 || fabsf(dy)>v.halfHeight+h) continue;
        float opacity=p.layer==0 ? 1.f : p.layer==1 ? .6f : .3f;
        float alpha=peak*opacity*p.visibility*p.visibility;
        if (alpha<.5f) continue;
        if (!started) {
            textured(fade);
            auto* env=C3D_GetTexEnv(0);
            C3D_TexEnvSrc(env,C3D_Alpha,GPU_TEXTURE0,GPU_PRIMARY_COLOR);
            C3D_TexEnvFunc(env,C3D_Alpha,GPU_MODULATE);
            // Older packs encoded a third of the original mask coverage.
            if (field.legacy) C3D_TexEnvScale(env,C3D_Alpha,GPU_TEVSCALE_4);
            C3D_AlphaTest(true,GPU_GREATER,0);
            C3D_ImmDrawBegin(GPU_TRIANGLES);
            started=true;
        }
        dx=v.snap(dx-w); dy=v.snap(dy-h);
        static constexpr unsigned order[]={0,1,2,2,1,3};
        for (unsigned j:order) {
            Vec3 a=v.point(dx+((j&1) ? 2*w : 0),dy+((j&2) ? 0 : 2*h),-38);
            C3D_ImmSendAttrib(a.x*64,a.y*64,a.z*64,64);
            C3D_ImmSendAttrib((f.x+((j&1) ? f.w : 0))*uv,(f.y+((j&2) ? f.h : 0))*uv,0,1);
            C3D_ImmSendAttrib(255,255,255,alpha);
        }
    }
    if (started) {
        C3D_ImmDrawEnd();
        if (field.legacy) C3D_TexEnvScale(C3D_GetTexEnv(0),C3D_Alpha,GPU_TEVSCALE_1);
        textured(fade);
    }
}

// Shared row samples avoid cracks and keep trigonometry out of the inner
// vertex submission loop. The texture sampler wraps unbounded coordinates.
void starPanorama(const View& v,float yaw,float pitch,float blend,float dx,float dy) {
    constexpr int cols=16,rows=10;
    // Yaw is a uniform longitude shift. Reuse the curved grid for
    // both eyes and throughout a horizontal pan.
    static glasses_view::Sky::Sample grid[rows+1][cols+1];
    static float cachedPitch=10,cachedBlend=-1;
    if (pitch!=cachedPitch || blend!=cachedBlend) {
        glasses_view::Sky sky(0,pitch,blend);
        for (int j=0;j<=rows;++j)
            for (int i=0;i<=cols;++i)
                grid[j][i]=sky.sample(406.f*i/cols-203,24.f*j-120);
        cachedPitch=pitch;
        cachedBlend=blend;
    }
    dx+=glasses_view::Sky::shift(yaw,blend);
    for (int j=1;j<=rows;++j) {
        float y=24.f*j-120;
        C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
        for (int i=0;i<=cols;++i) {
            float x=406.f*i/cols-203;
            for (int k=0;k<2;++k) {
                const auto& uv=grid[j-k][i];
                vertex(v.point(x/v.pixels,(24.f*k-y)/v.pixels,-36),
                       (uv.u+256+dx)/512,(uv.v+128-dy)/256);
            }
        }
        C3D_ImmDrawEnd();
    }
}

// ResizeLayers uses the original texture size in triles for both the
// view scale and camera parallax. Atlas coordinates can be a different size.
void skyLayer(const Game& g,const View& v,const Sprite& s,const Frame& f,
              unsigned size,Vec3 fog,Vec3 clouds,unsigned rows) {
    const auto& r=g.room();
    const auto& sky=r.sky;
    float layer=sky.count>1 ? float(s.id)/(sky.count-1) : 0;
    float row=sky.tiled() ? layer : layer-.5f;
    float x=sky.continuous() ? ((g.camera.x-.5f*r.info.width)*v.nz-
                                (g.camera.z-.5f*r.info.depth)*v.nx) : g.skySide;
    float y=g.camera.y-.5f*r.info.height;
    // The inside of the sky box uses Left, Back, Right, Front in
    // that order. Its point-sampled texture matrix negates U, including
    // the horizontal camera and wind offsets. Represent it in wrapping
    // coordinates first, then reverse both ends of each atlas strip.
    float skyTurn=-(g.drawAngle()+1)*.25f;
    if (g.location==AreaTelescope && s.id<4)
        skyTurn-=g.machines.poses[unsigned(r.sprites[r.eyepiece].dx)].angle.y/float(2*M_PI);
    float u=sky.baseX+(sky.continuous() ? 0 : skyTurn)+
            (sky.scrollX+sky.stepX*layer)*x/s.pos.x-
            (sky.windDistance+sky.windParallax*layer)*g.skyWind;
    float t=sky.baseHeight+sky.spacing*row-(sky.scrollY+sky.stepY*row)*y/s.pos.y;
    float w=fmaxf(s.pos.x,f.w/16.f), h=fmaxf(s.pos.y,f.h/16.f);
    // A full head turn must wrap an integral number of textures.
    if (g.sight.active) {
        float focal=glasses_view::focalPixels()/v.pixels;
        u-=g.sight.yaw*float(2/M_PI)*w/s.pos.x;
        t+=tanf(g.sight.pitch)*focal/s.pos.y;
    }
    u*=s.pos.x/w;
    t*=s.pos.y/h;
    // Snap the shared layer origin before cutting it into strips. Keep
    // the fractional parallax in the simulation for slow scrolling.
    if (!v.perspective && !g.filmCamera() && !g.turning() && v.pixels==roundf(v.pixels)) {
        u=v.snap(u*w)/w;
        t=v.snap(t*h)/h;
    }
    u-=floorf(u);
    if (sky.tiled()) t-=floorf(t);
    // Each sky layer has its own cloud tint / fog mix, independent of
    // layer opacity. Keep it separate from the scene's final fade.
    auto tint=mix(clouds,fog,s.dz);
    auto color=rgb(mix({0,0,0},tint,1-g.fade));
    textured((color&0xffffff)|(unsigned(255*s.dx+.5f)<<24));
    auto* env=C3D_GetTexEnv(0);
    C3D_TexEnvSrc(env,C3D_Alpha,GPU_TEXTURE0,GPU_CONSTANT);
    C3D_TexEnvFunc(env,C3D_Alpha,GPU_MODULATE);
    C3D_AlphaTest(true,GPU_GREATER,0);

    // Keep wrapping local to the layer, including the edge seen by just
    // one eye. A non-tiling sky extends the first and last texel vertically.
    const float left=-v.halfWidth-1,right=-left,top=v.halfHeight+.1f;
    const float inv=1.f/size;
    auto quad=[&](float x0,float x1,float y0,float y1,float u0,float u1,float t0,float t1) {
        if (y1<=y0 || x1<=x0) return;
        C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
        for (unsigned j=0;j<4;++j)
            vertex(v.point((j&1) ? x1 : x0,(j&2) ? -y1 : -y0,s.pos.z),
                   (f.x+f.w*(1-((j&1) ? u1 : u0)))*inv,(f.y+f.h*((j&2) ? t1 : t0))*inv);
        C3D_ImmDrawEnd();
    };
    // On the tilted LCD a vertical cut in world space maps to scissor X.
    bool cropped=false;
    const auto& m=v.matrix.r[0];
    if (rows && rows<f.h && !m.x && !m.z) {
        const auto& target=screen[0]->frameBuf;
        float bottom=v.center.y+h*(t-float(rows)/f.h);
        auto cut=SkyCrop::project(bottom,m.y,m.w,target.width);
        if (cut.left>=cut.right) return;
        cropped=cut.left>0 || cut.right<target.width;
        if (cropped) C3D_SetScissor(GPU_SCISSOR_NORMAL,cut.left,0,cut.right,target.height);
    }
    float py=-t*h;
    int a=int(floorf(left/w+u)),b=int(ceilf(right/w+u));
    int c=sky.tiled() ? int(floorf(-top/h+t)) : 0;
    int d=sky.tiled() ? int(ceilf(top/h+t)) : 1;
    for (int i=a;i<b;++i) {
        float px=(i-u)*w;
        float x0=fmaxf(px,left),x1=fminf(px+w,right);
        float u0=bounded((x0-px)/w),u1=bounded((x1-px)/w);
        for (int j=c;j<d;++j) {
            float base=py+j*h;
            float y0=fmaxf(-top,base),y1=fminf(top,base+h);
            quad(x0,x1,y0,y1,u0,u1,bounded((y0-base)/h),bounded((y1-base)/h));
        }
        if (!sky.tiled()) {
            float edge=.5f/f.h;
            if (py>-top) quad(x0,x1,-top,fminf(top,py),u0,u1,edge,edge);
            if (py+h<top) quad(x0,x1,fmaxf(-top,py+h),top,u0,u1,1-edge,1-edge);
        }
    }
    if (cropped) C3D_SetScissor(GPU_SCISSOR_DISABLE,0,0,0,0);
}

// The sky has three independently scrolling layers. Draw the four ray
// groups against their stencil values, or interleave them with those same
// layers on targets without stencil. Age and movement never advance here.
void sunbeams(const Game& g,const View& v,u32 fade,int layerOnly=-1) {
    if (!g.air.waterfront || g.sight.active || g.sun.hour>19.2) return;
    float dusk=g.sun.dusk(),dawn=g.sun.dawn();
    float power=(1-g.fade)*(1-bounded(fmaxf(g.sun.night()*2,dusk/.85f)));
    if (power<=0) return;
    float green=1-(dusk ? dusk : dawn*.5f);
    const auto& r=g.room();
    bool stencil=layerOnly<0;
    bool started=false;
    for (unsigned layer=0;layer<4;++layer) {
        if (!stencil && layer!=unsigned(layerOnly)) continue;
        bool batch=false;
        for (unsigned face=0;face<4;++face) {
            // Rays attach to a face of the sky box. During a turn both
            // faces slide through the view, with the old one foreshortened.
            float nx=face==1 ? 1 : face==3 ? -1 : 0;
            float nz=face==0 ? 1 : face==2 ? -1 : 0;
            float alignment=nx*v.nx+nz*v.nz;
            if (alignment<=.0001f) continue;
            const auto& group=g.air.faces[face];
            float depth=(r.info.width*.5f-v.center.x)*nx+(r.info.depth*.5f-v.center.z)*nz-2*v.halfWidth;
            float offset=depth*(nx*v.nz-nz*v.nx);
            for (unsigned j=0;j<group.count;++j) {
                const auto& a=group.rays[j];
                if (a.layer!=layer || offset+alignment*a.x < -v.halfWidth-1 ||
                    offset+alignment*(a.x-a.width-a.length)>v.halfWidth+1) continue;
                float light=255*power*a.opacity*sinf(a.age*float(M_PI/8));
                if (light<.5f) continue;
                if (!started) {
                    started=true;
                    solid(0xffffffff);
                    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ONE,GPU_ONE,GPU_ZERO);
                }
                if (!batch) {
                    if (stencil && layer!=3) C3D_StencilTest(true,GPU_GREATER,(3-layer)<<6,192,0);
                    else if (stencil) C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
                    C3D_ImmDrawBegin(GPU_TRIANGLES);
                    batch=true;
                }
                static constexpr unsigned corners[]={0,1,2,2,1,3};
                for (unsigned k:corners) {
                    float y=(k&2) ? a.length : 0;
                    float x=a.x-((k&1) ? a.width : 0)-y;
                    float brightness=(k&2) ? 0 : light;
                    Vec3 p={v.center.x+nx*depth+nz*x,v.center.y+v.halfHeight-y,v.center.z+nz*depth-nx*x};
                    C3D_ImmSendAttrib(p.x*64,p.y*64,p.z*64,64);
                    C3D_ImmSendAttrib(0,0,0,1);
                    C3D_ImmSendAttrib(brightness,brightness*green,0,255);
                }
            }
        }
        if (batch) C3D_ImmDrawEnd();
    }
    if (started) {
        if (stencil) C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
        normalBlend();
        textured(fade);
    }
}
