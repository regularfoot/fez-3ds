// The cloud texture is shared across skies and projected onto the sides
// of the level's expanded bounding box. Screen-space stencil keeps it off
// the sky, including between the leaves and behind transparent trixels.
struct SkyShadows {
    struct Layer {
        uint32_t page,foliage;
        float wind,opacity,ambient,diffuse;
    };
    static_assert(sizeof(Layer)==24,"FZM2 layer");
    Layer layers[LocationCount]{};
    C3D_Tex texture{};
    unsigned resident=0;
    bool enabled=false;

    bool open() {
        FILE* file=fopen(FEZ_DATA_DIRECTORY "/shadows.bin","rb");
        if (!file) return false;
        uint32_t head[3]{};
        bool valid=fread(head,sizeof(head),1,file)==1 && head[0]==0x324d5a46 &&
                   head[1]==LocationCount && head[2]<=LocationCount &&
                   fread(layers,sizeof(layers),1,file)==1 &&
                   fseek(file,0,SEEK_END)==0 &&
                   ftell(file)==long(sizeof(head)+sizeof(layers)+head[2]*512*512);
        fclose(file);
        if (!valid) return false;
        for (auto& s:layers)
            if (s.page>head[2] || s.foliage>1 || !isfinite(s.wind+s.ambient+s.opacity+s.diffuse))
                return false;
        if (!head[2]) return true;
        if (!C3D_TexInit(&texture,512,512,GPU_A8)) return false;
        C3D_TexSetFilter(&texture,GPU_LINEAR,GPU_LINEAR);
        C3D_TexSetWrap(&texture,GPU_REPEAT,GPU_REPEAT);
        return true;
    }

    bool prepare(const Game& game,bool fullBright) {
        unsigned page=layers[game.location].page;
        enabled=!fullBright && game.room().outside() && page;
        if (!enabled || page==resident) return true;
        FILE* file=fopen(FEZ_DATA_DIRECTORY "/shadows.bin","rb");
        if (!file) return false;
        bool ok=fseek(file,12+sizeof(layers)+(page-1)*512*512,SEEK_SET)==0 &&
                fread(texture.data,1,texture.size,file)==texture.size;
        fclose(file);
        if (!ok) return false;
        C3D_TexFlush(&texture);
        resident=page;
        return true;
    }

    void draw(const View& v,const Game& g,const Daylight& sun) {
        if (!enabled || !sun.apply || g.fade>=1) return;
        const auto& layer=layers[g.location];
        const auto& r=g.room().info;
        float diffuse=layer.diffuse+(sun.fog.y-layer.diffuse)*(.4f*sun.night);
        float ambient=layer.ambient+(1-layer.ambient)*(.5f*sun.night);
        ambient+=(sun.fog.y-ambient)*.14375f;
        float opacity=bounded((1-ambient)*layer.opacity*(layer.foliage ? 1:diffuse));
        if (opacity<.004f) return;
        bool stencil=stencilAvailable();
        if (stencil) C3D_StencilTest(true,GPU_EQUAL,WorldSurface,WorldSurface,0);
        // Fallback depth format has no stencil. Use the far side of the
        // orthographic frustum, just in front of the zero clear value.
        C3D_DepthTest(!stencil,GPU_LESS,GPU_WRITE_COLOR);
        C3D_TexBind(0,&texture);
        v.stereo(false);
        for (unsigned side=0;side<4;++side) {
            Vec3 n=Room::unproject(side,0,0,1);
            float facing=n.x*v.nx+n.z*v.nz;
            if (facing<=0) continue;
            float alpha=opacity*(1-fabsf(n.x*v.nz-n.z*v.nx));
            if (alpha<.004f) continue;
            float width=(side&1) ? r.depth : r.width;
            float depth=(side&1) ? r.width : r.depth;
            float low=-32.5f-((side==1 || side==2) ? width : 0);
            float front=32.5f+(side<2 ? depth : 0);
            float left=v.right(Room::unproject(side,low,0,front));
            float right=left+(width+65)*facing;
            float x0=fmaxf(-v.halfWidth,left),x1=fminf(v.halfWidth,right);
            if (x1<=x0) continue;
            float drift=side*.5f-fmodf(g.clock*layer.wind*(.01f*260/360),1);
            const int count=layer.foliage ? 2 : 1;
            texturedOpacity(alpha/count,0);
            for (int i=0;i<count;++i) {
                float du=drift,dv=0;
                if (layer.foliage) {
                    du=.1f*i+(i?-1:1)*.01f*sinf(.5f*g.clock);
                    dv=(i?-1:1)*.01f*cosf(.5f*g.clock);
                }
                C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
                for (int k=0;k<4;++k) {
                    float x=(k&1) ? x1 : x0,y=(k&2) ? -v.halfHeight:v.halfHeight;
                    vertex(v.point(x,y,-82),du+(x-left)/(32*facing),
                           dv+(r.height+32.5f-v.center.y-y)/32);
                }
                C3D_ImmDrawEnd();
            }
        }
        if (stencil) C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        C3D_TexBind(0,&meshes[1].texture(g.room()));
        textured();
        v.stereo(true);
    }
} skyShadows;
