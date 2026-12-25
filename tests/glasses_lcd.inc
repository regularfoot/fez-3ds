// The same camera pose must respond to either depth slider. Compare actual
// submitted LCD pages after a warmup frame, with adaptive sampling disabled.
static constexpr struct GlassesCase {
    unsigned front,back;
    float yaw,pitch;
} glassesCases[]={{5,5,0,0},{10,5,0,0},{5,10,0,0},{10,10,0,0},
                  {5,5,.65f,-.5f},{5,5,-.65f,-.5f}};
static StillView glassesFrames[sizeof(glassesCases)/sizeof(*glassesCases)];
static unsigned millTicks;
static bool checkGlasses() {
    game.newGame();
    game.location=World;
    game.fez=game.metElder=game.mailRead=true;
    game.dotDone=false;
    game.entry=0;
    game.reset();
    game.enter(Act::DotSpiral);
    auto& r=game.room();
    int mill=-1;
    for (unsigned i=0;i<r.bodyCount;++i)
        if (r.bodies[i].actor==RotatingArt && r.bodies[i].params[2]<0) mill=int(i);
    if (mill<0) return false;
    for (unsigned i=0;i<120;++i) {
        float z=game.machines.poses[mill].angle.z;
        game.tick({});
        if (game.act==Act::DotSpiral && game.machines.poses[mill].angle.z<z) ++millTicks;
    }
    game.newGame();
    game.location=World;
    game.entry=0;
    game.fez=game.dotDone=game.metElder=game.mailRead=true;
    game.history.global|=WorldHistory::FirstPerson;
    game.reset();
    game.sun.hour=0;
    game.fade=0;
    game.flow.store.stereo=true;
    game.flow.store.anaglyph=false;
    game.sight.active=true;
    game.sight.blend=1;
    game.sight.origin=game.camera;
    unsigned index=0;
    bool ok=millTicks==120;
    for (auto c:glassesCases) {
        game.flow.store.frontDepth=c.front;
        game.flow.store.backDepth=c.back;
        game.sight.yaw=c.yaw;
        game.sight.pitch=c.pitch;
        auto& sample=glassesFrames[index++];
        u8* pages[2]{};
        for (unsigned i=0;i<4;++i) {
            if (!aptMainLoop() || !C3D_FrameBegin(C3D_FRAME_SYNCDRAW)) return false;
            if (i>=2) for (unsigned eye=0;eye<2;++eye) sample.sample(pages[eye],eye);
            bool rendered=render(game,panel,0,1.f,false,false);
            pages[0]=gfxGetFramebuffer(GFX_TOP,GFX_LEFT,nullptr,nullptr);
            pages[1]=gfxGetFramebuffer(GFX_TOP,GFX_RIGHT,nullptr,nullptr);
            submitFrame(game);
            if (!rendered || !gfxIs3D() || !pages[0] || !pages[1]) return false;
        }
        if (sample.first[0]==sample.first[1] || sample.changes) ok=false;
        if (index>1 && sample.first[0]==glassesFrames[0].first[0]) ok=false;
    }
    return ok;
}
static void reportGlasses(FILE* f) {
    fprintf(f,"millTicks=%u/120\n",millTicks);
    unsigned i=0;
    for (auto c:glassesCases) {
        auto& sample=glassesFrames[i++];
        fprintf(f,"glasses=%u/%u yaw=%.2f pitch=%.2f reads=%u changed=%u left=%08lx right=%08lx\n",
            c.front,c.back,c.yaw,c.pitch,sample.reads,sample.changes,
            (unsigned long)sample.first[0],(unsigned long)sample.first[1]);
    }
}
