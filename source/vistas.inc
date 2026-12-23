// End-film noise and distant landscapes are never shown together. Borrow
// the same 512 KiB allocation, restoring the original noise before a film.
struct DistantViews {
    distant::Index index{};
    distant::Page page{};
    C3D_Tex atlas{};
    C3D_BufInfo buffers{};
    Vertex* vertices=nullptr;
    unsigned resident=LocationCount;
    unsigned loads=0,restores=0;

    bool start(const C3D_Tex& noise) {
        if (!storage::bundled()) return true;
        FILE* file=fopen(FEZ_DATA_DIRECTORY "/vistas.bin","rb");
        bool valid=index.read(file);
        if (file) fclose(file);
        if (!valid || noise.size!=distant::Page::Bytes) return false;
        atlas=noise;
        atlas.width=atlas.height=512;
        C3D_TexSetWrap(&atlas,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
        vertices=static_cast<Vertex*>(linearAlloc(sizeof(Vertex)*distant::Page::Capacity));
        if (!vertices) return false;
        BufInfo_Init(&buffers);
        return BufInfo_Add(&buffers,vertices,sizeof(Vertex),3,0x210)>=0;
    }

    bool prepare(const Game& g,C3D_Tex& noise) {
        unsigned location=g.displayRoom().info.location;
        if (g.ending.stage==Finale::LastVillage) {
            if (resident!=LocationCount) {
                if (!fileRead(FEZ_DATA_DIRECTORY "/noise.bin",noise.data,noise.size)) return false;
                C3D_TexFlush(&noise);
                resident=LocationCount;
                ++restores;
            }
            return true;
        }
        if (!index.has(location) || resident==location) return true;
        FILE* file=sceneReader.open(FEZ_DATA_DIRECTORY "/vistas.bin");
        bool ok=index.load(file,location,page,vertices,atlas.data);
        if (file) fclose(file);
        if (!ok) return false;
        atlas.fmt=page.alpha ? GPU_RGBA4 : GPU_RGBA5551;
        GSPGPU_FlushDataCache(atlas.data,page.bytes);
        GSPGPU_FlushDataCache(vertices,sizeof(Vertex)*page.vertices);
        resident=location;
        ++loads;
        return true;
    }

    static void water(const View& v,unsigned side,Vec3 center,Vec3 fog,Vec3 sun,float fade) {
        // A dry area may still look out over a wet destination. This
        // reflection belongs to the sky, never to the local player volume.
        auto band=[&](float h,unsigned color) {
            Vec3 ink{sun.x*(color&255)/255,sun.y*((color>>8)&255)/255,
                     sun.z*((color>>16)&255)/255};
            solid(rgb(mix({0,0,0},mix(ink,fog,.875f),fade)));
            C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
            for (int i=0;i<4;++i) {
                Vec3 p=Room::unproject(side,(i&1 ? 1.f : -1.f)*v.halfWidth,(i&2) ? -h : 0,0);
                vertex({p.x+center.x,p.y+center.y,p.z+center.z});
            }
            C3D_ImmDrawEnd();
        };
        band(2*v.halfWidth,liquids[Water].body);
        band(.0625f,liquids[Water].crest);
    }

    void draw(const View& v,const View& ui,const Game& g,const Daylight& sky,Mesh& mesh,u32 fade) {
        if (resident!=g.location || g.fade>=1) return;
        bool stencil=stencilAvailable() && (g.air.waterfront || g.machines.lightning>0);
        if (stencil) {
            C3D_StencilTest(true,GPU_ALWAYS,192,192,192);
            C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_REPLACE);
        }
        UnlitPass pass;
        auto* e=C3D_GetTexEnv(0);
        C3D_TexEnvSrc(e,C3D_RGB,GPU_TEXTURE0,GPU_CONSTANT,GPU_PRIMARY_COLOR);
        C3D_TexEnvColor(e,rgb(sky.fog));
        C3D_TexEnvFunc(e,C3D_RGB,GPU_INTERPOLATE);
        e=C3D_GetTexEnv(1);
        C3D_TexEnvColor(e,fade);
        C3D_TexEnvSrc(e,C3D_RGB,GPU_PREVIOUS,GPU_CONSTANT);
        C3D_TexEnvFunc(e,C3D_RGB,GPU_MODULATE);
        C3D_AlphaTest(true,GPU_GREATER,0);
        C3D_TexBind(0,&atlas);
        C3D_SetBufInfo(&buffers);
        v.stereo(true);
        // Only the two sky planes facing the camera can contribute. A
        // shared world position gives correct parallax in both stereo eyes.
        unsigned begin=0;
        float tide=g.history.waterOffset();
        float zoom=float(g.room().zoom());
        float distance=30.f;
        Vec3 center{};
        const distant::Face* sea=nullptr;
        for (unsigned i=0;i<page.count;++i) {
            const auto& plane=page.faces[i];
            unsigned first=begin;
            begin=plane.end;
            Vec3 n=Room::unproject(plane.side,0,0,1);
            float facing=n.x*v.nx+n.z*v.nz;
            if (facing<=.0001f) continue;
            Vec3 p=plane.center(ui.center,zoom,tide,distance);
            if (plane.ocean()) { sea=&plane; center=p; }
            if (!v.perspective && (fabsf(v.right(p))>v.halfWidth+plane.halfWidth*facing+1 ||
                                  fabsf(v.center.y-p.y)>v.halfHeight+plane.halfHeight+1)) continue;
            C3D_Mtx placed=v.matrix;
            Mtx_Translate(&placed,p.x,p.y,p.z,true);
            C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&placed);
            C3D_DrawArrays(GPU_TRIANGLES,first,plane.end-first);
        }
        v.apply();
        if (sea) {
            auto n=Room::unproject(sea->side,0,0,1);
            center.x=ui.center.x-distance*n.x;
            center.z=ui.center.z-distance*n.z;
            center.y+=(sea->water+tide)/4;
            C3D_TexEnvInit(C3D_GetTexEnv(1));
            Vec3 sun=mix({1,1,1},sky.fog,.4f*sky.night);
            water(v,sea->side,center,sky.fog,sun,1-g.fade);
        }
        if (stencil) {
            C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
            C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_KEEP);
        }
        C3D_SetBufInfo(&mesh.buffers[0]);
        C3D_TexBind(0,&mesh.texture(g.room()));
        textured(fade);
    }
} distantViews;
