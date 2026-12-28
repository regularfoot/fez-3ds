// Stress the real submitted LCD pages after the timed runs. A frozen
// frame must be identical while the visibility cache is being populated.
static constexpr unsigned stillScenes[]={
    AreaWell2,AreaSewerStart,AreaSewerHub,AreaSewerFork,AreaSewerGeyser,
    AreaSewerLesserGateB,AreaSewerPillars,AreaSewerPivot,AreaSewerQr,
    AreaSewerToLava,AreaSewerTreasureOne,AreaSewerTreasureTwo,
    AreaWaterWheel,AreaWaterWheelB,AreaMineA,AreaMineWrap,AreaMineBombPillar,
    AreaBigOwl,AreaPyramid,AreaLighthouseSpin,AreaWatertowerSecret
};
struct StillView {
    unsigned reads=0,changes=0,pixels=0;
    unsigned changed[2]{},missing[2]{};
    u32 first[2]{};
    void sample(u8* page,unsigned eye,unsigned eyes=2,bool statue=false) {
        constexpr unsigned bytes=400*240*3;
        GSPGPU_InvalidateDataCache(page,bytes);
        u32 value=2166136261u;
        for (unsigned i=0;i<bytes;i+=4) {
            u32 word;
            memcpy(&word,page+i,4);
            value=(value^word)*16777619u;
        }
        if (reads<eyes) first[eye]=value;
        else if (first[eye]!=value) { ++changes; ++changed[eye]; }
        if (statue) {
            // A stable blank page (even the first one) is not a pass.
            // Probe the light stone inside the head, clear of the player.
            unsigned bright=0;
            for (unsigned x=164;x<192;++x) for (unsigned y=99;y<117;++y) {
                const u8* p=page+3*(x*240+239-y);
                bright+=p[0]+p[1]+p[2]>320;
            }
            if (bright<200) ++missing[eye];
        }
        ++reads;
    }
};
static StillView stillViews[sizeof(stillScenes)/sizeof(*stillScenes)];
static constexpr unsigned stillFrames=16;
static bool checkStillViews() {
    unsigned index=0;
    for (unsigned id:stillScenes) {
        auto& view=stillViews[index++];
        // The spinning lighthouse lost entire masonry draws at rest, in
        // mono. Freeze the camera at the metal lip next to the doorway.
        const bool tower=id==AreaLighthouseSpin;
        const bool statue=id==AreaWatertowerSecret;
        const unsigned eyes=tower ? 1 : 2;
        const unsigned frames=tower || statue ? 192 : stillFrames;
        game.newGame();
        game.location=id;
        game.fez=game.dotDone=game.metElder=game.mailRead=true;
        game.entry=0;
        game.flow.store.stereo=true;
        game.flow.store.anaglyph=false;
        game.flow.store.worldScale=Store::DefaultScale;
        game.reset();
        if (tower) {
            auto& room=game.room();
            room.side=2;
            game.player.pos=room.point(-8.14f,38,-12.25f);
            game.camera=room.point(-8.14f,38.83f,-11.25f);
        }
        if (statue) {
            game.flow.show(Screen::Play);
            game.flow.store.frontDepth=Store::MaxDepth/2;
            game.flow.store.backDepth=Store::MaxDepth;
            game.room().side=0;
            game.player.pos={10.9f,14.f,10.502f};
            game.player.pose(Idle);
            game.player.grounded=true;
            game.camera={10.375f,15.833333f,10.502f};
        }
        view.pixels=unsigned(roundf(game.pixelsPerUnit()));
        game.fade=0;
        game.sun.hour=12;
        u8* pages[2]{};
        for (unsigned i=0;i<=frames;++i) {
            if (!aptMainLoop() || !C3D_FrameBegin(C3D_FRAME_SYNCDRAW)) return false;
            if (i) for (unsigned eye=0;eye<eyes;++eye) view.sample(pages[eye],eye,eyes,statue);
            bool ok=render(game,panel,0,tower ? 0.f : 1.f,false,false);
            pages[0]=gfxGetFramebuffer(GFX_TOP,GFX_LEFT,nullptr,nullptr);
            if (!tower) pages[1]=gfxGetFramebuffer(GFX_TOP,GFX_RIGHT,nullptr,nullptr);
            submitFrame(game);
            if (!ok || !pages[0] || (tower ? gfxIs3D() : (!gfxIs3D() || !pages[1]))) return false;
        }
        if (statue && (view.changes || view.missing[0] || view.missing[1] ||
                       view.first[0]==view.first[1])) return false;
    }
    return true;
}
static void reportStillViews(FILE* f) {
    unsigned index=0;
    for (unsigned id:stillScenes) {
        const auto& view=stillViews[index++];
        if (!view.reads) continue;
        fprintf(f,"still=%s reads=%u changed=%u pixels=%u left=%08lx right=%08lx",
            sceneFiles[id],view.reads,view.changes,view.pixels,(unsigned long)view.first[0],(unsigned long)view.first[1]);
        if (id==AreaWatertowerSecret)
            fprintf(f," changedLeft=%u changedRight=%u missingLeft=%u missingRight=%u",
                view.changed[0],view.changed[1],view.missing[0],view.missing[1]);
        fputc('\n',f);
    }
}
