// Stress the real submitted LCD pages after the timed runs. A frozen
// frame must be identical while the visibility cache is being populated.
static constexpr unsigned stillScenes[]={
    AreaWell2,AreaSewerStart,AreaSewerHub,AreaSewerFork,AreaSewerGeyser,
    AreaSewerLesserGateB,AreaSewerPillars,AreaSewerPivot,AreaSewerQr,
    AreaSewerToLava,AreaSewerTreasureOne,AreaSewerTreasureTwo,
    AreaWaterWheel,AreaWaterWheelB,AreaMineA,AreaMineWrap,AreaMineBombPillar,
    AreaBigOwl,AreaPyramid
};
struct StillView {
    unsigned reads=0,changes=0,pixels=0;
    u32 first[2]{};
    void sample(u8* page,unsigned eye) {
        constexpr unsigned bytes=400*240*3;
        GSPGPU_InvalidateDataCache(page,bytes);
        u32 value=2166136261u;
        for (unsigned i=0;i<bytes;i+=4) {
            u32 word;
            memcpy(&word,page+i,4);
            value=(value^word)*16777619u;
        }
        if (reads<2) first[eye]=value;
        else if (first[eye]!=value) ++changes;
        ++reads;
    }
};
static StillView stillViews[sizeof(stillScenes)/sizeof(*stillScenes)];
static constexpr unsigned stillFrames=16;
static bool checkStillViews() {
    unsigned index=0;
    for (unsigned id:stillScenes) {
        auto& view=stillViews[index++];
        game.newGame();
        game.location=id;
        game.fez=game.dotDone=game.metElder=game.mailRead=true;
        game.entry=0;
        game.flow.store.stereo=true;
        game.flow.store.anaglyph=false;
        game.flow.store.worldScale=Store::DefaultScale;
        game.reset();
        view.pixels=unsigned(roundf(game.pixelsPerUnit()));
        game.fade=0;
        game.sun.hour=12;
        u8* pages[2]{};
        for (unsigned i=0;i<=stillFrames;++i) {
            if (!aptMainLoop() || !C3D_FrameBegin(C3D_FRAME_SYNCDRAW)) return false;
            if (i) for (unsigned eye=0;eye<2;++eye) view.sample(pages[eye],eye);
            bool ok=render(game,panel,0,1.f,false,false);
            pages[0]=gfxGetFramebuffer(GFX_TOP,GFX_LEFT,nullptr,nullptr);
            pages[1]=gfxGetFramebuffer(GFX_TOP,GFX_RIGHT,nullptr,nullptr);
            submitFrame(game);
            if (!ok || !gfxIs3D() || !pages[0] || !pages[1]) return false;
        }
    }
    return true;
}
static void reportStillViews(FILE* f) {
    unsigned index=0;
    for (unsigned id:stillScenes) {
        const auto& view=stillViews[index++];
        if (view.reads) fprintf(f,"still=%s reads=%u changed=%u pixels=%u left=%08lx right=%08lx\n",
            sceneFiles[id],view.reads,view.changes,view.pixels,(unsigned long)view.first[0],(unsigned long)view.first[1]);
    }
}
