// ResizeLayers uses the original texture size in triles for both the
// view scale and camera parallax. Atlas coordinates can be a different size.
void skyLayer(const Game& g,const View& v,const Sprite& s,const Frame& f,
              unsigned size,Vec3 fog,Vec3 clouds) {
    const auto& r=g.room();
    const auto& sky=r.sky;
    float layer=sky.count>1 ? float(s.id)/(sky.count-1) : 0;
    float row=sky.tiled() ? layer : layer-.5f;
    float x=sky.continuous() ? ((g.camera.x-.5f*r.info.width)*v.nz-
                                (g.camera.z-.5f*r.info.depth)*v.nx) : g.skySide;
    float y=g.camera.y-.5f*r.info.height;
    float u=sky.baseX+(sky.continuous() ? 0 : g.angle()*.25f)+
            (sky.scrollX+sky.stepX*layer)*x/s.pos.x-
            (sky.windDistance+sky.windParallax*layer)*g.skyWind;
    float t=sky.baseHeight+sky.spacing*row-(sky.scrollY+sky.stepY*row)*y/s.pos.y;
    float w=fmaxf(s.pos.x,f.w/16.f), h=fmaxf(s.pos.y,f.h/16.f);
    u*=s.pos.x/w;
    t*=s.pos.y/h;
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
                   (f.x+f.w*((j&1) ? u1 : u0))*inv,(f.y+f.h*((j&2) ? t1 : t0))*inv);
        C3D_ImmDrawEnd();
    };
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
}
