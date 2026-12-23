// The menu cube, ending and title never share a frame. Reuse their linear
// stream and 16-bit quad table, including for the stereo right eye.
struct TitleRenderer : TitleMesh {
    unsigned frames=0,pulses=0,peak=0,overflow=0;

    void prepare(float seconds,const TitleAnimation* pulse=nullptr,float travel=-1) {
        TitleMesh::prepare(navResources.lines,seconds,pulse,travel);
        navResources.uploadLines(count*4);
        ++frames;
        if (layers==3) ++pulses;
        if (count>peak) peak=count;
        overflow+=dropped;
    }
    void quads(unsigned start,unsigned end) const {
        if (end<=start) return;
        bench::geometry((end-start)*2,1);
        C3D_DrawElements(GPU_TRIANGLES,(end-start)*6,C3D_UNSIGNED_SHORT,
                         navResources.starIndices+start*6);
    }
    void draw(const fez::View& v,float opacity=1) const {
        UnlitPass unlit;
        v.stereo(false);
        C3D_SetBufInfo(&navResources.mapBuffers);
        C3D_AlphaTest(false,GPU_ALWAYS,0);
        auto colors=[opacity](){
            auto* env=C3D_GetTexEnv(0);
            // The PC opacity setter fades the starfield and wire mesh
            // along with the black fill. Stars use additive RGB, wire uses alpha.
            C3D_TexEnvSrc(env,C3D_Both,GPU_PRIMARY_COLOR,GPU_CONSTANT);
            C3D_TexEnvColor(env,unsigned(255*opacity+.5f)*0x01010101u);
            C3D_TexEnvFunc(env,C3D_Both,GPU_MODULATE);
        };
        // One constant Z per colour pair. GREATER unions the projected
        // boxes, so their shared edges never double the opacity. EQUAL
        // restricts stars to that pass, including on a D16 framebuffer.
        C3D_Mtx lcd;
        for (unsigned i=0;i<(flight ? 1u : layers);++i) {
            unsigned mask=GPU_WRITE_COLOR;
            Mtx_OrthoTilt(&lcd,-200,200,-120,120,0,8,false);
            Mtx_Translate(&lcd,0,0,-6.f+i*2.f,true);
            if (!flight) {
                if (layers==3) {
                    constexpr unsigned channels[]={GPU_WRITE_RED|GPU_WRITE_GREEN,
                        GPU_WRITE_GREEN|GPU_WRITE_BLUE,GPU_WRITE_RED|GPU_WRITE_BLUE};
                    mask=channels[i];
                }
                const auto& a=views[i];
                C3D_Mtx transform{},projection;
                transform.r[0]=FVec4_New(a.right.x,0,a.right.z,0);
                transform.r[1]=FVec4_New(a.up.x,a.up.y,a.up.z,a.offset);
                transform.r[3]=FVec4_New(0,0,0,1);
                Mtx_Multiply(&projection,&lcd,&transform);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&projection);
                solid(unsigned(255*opacity*a.opacity+.5f)<<24);
                C3D_DepthTest(true,GPU_GREATER,GPU_WRITEMASK(mask|GPU_WRITE_DEPTH));
                quads(0,fill);
            }
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&lcd);
            C3D_DepthTest(!flight,GPU_EQUAL,GPU_WRITEMASK(mask));
            colors();
            C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ONE,GPU_ONE,GPU_ZERO);
            quads(wireEnd,count);
            normalBlend();
        }
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        quads(fill,wireEnd);
        v.apply();
        textured();
    }
} titleRenderer;

void drawTitle(const View& v,const Flow& f) {
    bool wait=f.screen==Screen::Fez;
    float alpha=wait ? sineEase(f.time/.75f) : 1;
    titleRenderer.draw(v,alpha);
    float prompt=wait ? 1-cosf(bounded((f.time-.25f)*2)*float(M_PI/2)) :
                            1-sinf(bounded(f.time)*float(M_PI/2));
    if (f.screen!=Screen::Flight && prompt>0) {
        C3D_TexBind(0,&speechTex);
        textured();
        auto* env=C3D_GetTexEnv(0);
        C3D_TexEnvSrc(env,C3D_Alpha,GPU_TEXTURE0,GPU_CONSTANT);
        C3D_TexEnvFunc(env,C3D_Alpha,GPU_MODULATE);
        C3D_TexEnvColor(env,0xffffff|(unsigned(255*prompt+.5f)<<24));
        C3D_AlphaTest(true,GPU_GREATER,0);
        uiStrip(v,0,0,400,240,0,0,400,240);
    }
}
