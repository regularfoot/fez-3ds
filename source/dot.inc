// HSV colour of one face, before the .35 factor in DotEffect.
Vec3 hueRgb(float hue) {
    auto channel=[&](float shift) {
        return bounded(fabsf(fmodf(hue+shift,6.f)-3)-1);
    };
    return {channel(0),channel(4),channel(2)};
}

void dotGlow(const View& v,const DotLight& light,Vec3 center,float scale,float opacity) {
    // The light map, rainbow flare and rays share a centre but have
    // different scale curves. Restore nearest filtering for the menu.
    C3D_TexSetFilter(&navResources.atlas,GPU_LINEAR,GPU_LINEAR);
    C3D_TexBind(0,&navResources.atlas);
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE,GPU_ONE,GPU_ZERO);
    auto flare=[&](unsigned index,float size,float intensity) {
        const auto& f=navResources.tiles[index];
        Vec3 base=center;
        base.y-=size*.5f;
        texturedOpacity(intensity);
        billboard(v,1024,Frame{f.x,f.y,f.w,f.h,0},base,size*.5f,false,size,size);
    };
    float base=scale+(1-scale)*.325f;
    float size=base+(powf(2*base,1.5f)-base)*opacity;
    float strength=.25f*(scale*.25f+.75f*.75f)*bounded(opacity*2);
    // HaloFiltering is enabled in the imported levels. The original
    // 64-pixel halo plane is 4 triles wide and follows twice the scale.
    if (opacity==1) flare(4,8*scale,.425f);
    flare(5,size,strength);
    if (opacity==1 && light.count) {
        UnlitPass unlit;
        const auto& f=navResources.tiles[12];
        constexpr int indices[]={0,1,2,0,2,5,5,2,3,5,3,4};
        constexpr float across[]={0,1,1,1,1,0};
        constexpr float up[]={.1f,1,.1f,-.1f,-1,-.1f};
        constexpr float vertical[]={0,0,.45f,.55f,1,1};
        solid(0xffffffff);
        auto* env=C3D_GetTexEnv(0);
        C3D_TexEnvSrc(env,C3D_Both,GPU_TEXTURE0,GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env,C3D_Both,GPU_MODULATE);
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (unsigned i=0;i<light.count;++i) {
            const auto& ray=light.rays[i];
            float t=.5f-.5f*cosf(ray.age*float(2*M_PI));
            t=1-(1-t)*(1-t);
            Vec3 tint=hueRgb(ray.hue);
            float strength=t*255*.075f;
            float w=ray.length*(.75f*t+.25f)*.5f*scale;
            float h=ray.width*(.5f*t+.5f)*.25f*scale;
            float co=cosf(ray.angle),si=sinf(ray.angle);
            for (int k:indices) {
                float x=w*across[k],y=h*up[k],d=x*co+y*si;
                Vec3 p={center.x+d*v.nz,center.y+y*co-x*si,center.z-d*v.nx};
                C3D_ImmSendAttrib(p.x*64,p.y*64,p.z*64,64);
                C3D_ImmSendAttrib(16*(f.x+across[k]*f.w),16*(f.y+vertical[k]*f.h),0,1);
                C3D_ImmSendAttrib((.5f+tint.x)*strength,(.5f+tint.y)*strength,(.5f+tint.z)*strength,255);
            }
        }
        C3D_ImmDrawEnd();
    }
    normalBlend();
    C3D_TexSetFilter(&navResources.atlas,GPU_NEAREST,GPU_NEAREST);
    C3D_TexBind(0,&navResources.atlas);
}

// Orthographic view of Dot's rotating tesseract. Use the same projection
// for the ordinary coloured faces and the silhouette of a destination.
void drawDot(const View& v,const Game& g,Vec3 center,float time,float scale,const MapNode* image,
             const Room* keyDoor=nullptr,float opacity=1,float turn=0) {
    v.apply();
    v.stereo(false);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    dotGlow(v,g.dotLight,center,scale,opacity);
    Vec3 base=center;

    DotShape shape(time,turn,scale);
    Vec3 points[16];
    for (unsigned i=0;i<16;++i) {
        Vec3 p=shape.corner(i);
        points[i]={center.x+p.x*v.nz,center.y+p.y,center.z-p.x*v.nx};
    }
    bool stencil=image && screen[0]->frameBuf.depthFmt==GPU_RB_DEPTH24_STENCIL8;
    if (stencil) {
        C3D_StencilTest(true,GPU_ALWAYS,1,1,1);
        C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_REPLACE);
    }
    solid(image || keyDoor ? 0xff000000 : unsigned(64*opacity)<<24);
    // Each of the six coordinate planes has four parallel square faces.
    auto faces=[&](unsigned a,unsigned b,bool sample) {
        for (unsigned i=0;i<16;++i) if (!(i&(a|b))) {
            for (unsigned k:quad) {
                Vec3 p=points[i|(k&1 ? a : 0)|(k&2 ? b : 0)];
                if (sample) {
                    // Depth16 has no stencil buffer. Interpolate the very
                    // same camera-plane UVs across the projected mask.
                    float u=.5f+(v.right(p)-v.right(center))/2.65f;
                    float t=.5f-(p.y-center.y)/2.65f;
                    vertex(p,(image->x+.5f+bounded(u)*(image->w-1))/1024.f,
                             (image->y+.5f+bounded(t)*(image->h-1))/1024.f);
                } else vertex(p);
            }
        }
    };
    auto shell=[&](bool sample) {
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (unsigned a=1;a<8;a*=2)
            for (unsigned b=2*a;b<=8;b*=2) faces(a,b,sample);
        C3D_ImmDrawEnd();
    };
    shell(false);
    if (keyDoor) {
        textured();
        C3D_TexBind(0,&meshes[keyDoor->info.atlas==1024].texture(*keyDoor));
        float side=.75f*bounded(scale);
        base=center;
        base.y-=side*.5f;
        billboard(v,keyDoor->info.atlas,keyDoor->frame(DoorHint,0),base,side*.5f,false,side,side);
    } else if (image) {
        textured();
        if (stencil) {
            C3D_StencilTest(true,GPU_EQUAL,1,1,0);
            C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_KEEP);
            base=center;
            base.y-=1.325f;
            billboard(v,1024,Frame{image->x,image->y,image->w,image->h,0},base,1.325f,false,2.65f,2.65f);
            C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
        } else shell(true);
    } else {
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE,GPU_ONE,GPU_ZERO);
        float pulse=.5f+.5f*sinf(g.clock*2);
        auto color=[&](float hue,float gain) {
            return rgb(mix({0,0,0},hueRgb(hue),.35f*opacity*gain));
        };
        solid(color(g.dotLight.hue,.5f*pulse*pulse*pulse));
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (unsigned a=1;a<=8;a*=2) for (unsigned i=0;i<16;++i)
            if (!(i&a)) strip(v,points[i],points[i|a],1/v.pixels);
        C3D_ImmDrawEnd();
        // FaceVertexIndices orders the six hues separately for each
        // cube and then for the twelve faces between the cubes.
        constexpr unsigned facesByHue[][4]={
            {0x1320,0x9ba8,0x8910,0xce64}, {0x5731,0xdfb9,0x8a20,0xdf75},
            {0x4675,0xcefd,0xab32,0xc804}, {0x0264,0x8aec,0xb913,0xea26},
            {0x1540,0x9dc8,0xcd54,0xbf73}, {0x3762,0xbfea,0xef76,0x9d51}
        };
        constexpr unsigned winding[]={0,2,1,0,3,2};
        for (unsigned hue=0;hue<6;++hue) {
            solid(color(g.dotLight.hue+hue,.75f));
            C3D_ImmDrawBegin(GPU_TRIANGLES);
            for (unsigned face:facesByHue[hue])
                for (unsigned index:winding)
                    vertex(points[(face>>(4*index))&15]);
            C3D_ImmDrawEnd();
        }
        normalBlend();
    }
    v.stereo(true);
}
