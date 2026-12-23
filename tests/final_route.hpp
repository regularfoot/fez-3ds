// End-to-end replay, starting after a successful jump into the rotating
// cube. Every wait below is recorded as neutral input in the device tape.
void playEnding(unsigned count) {
    using F=Finale;
    const auto& e=g.ending;
    const auto& flow=g.flow;
    bool full=count==64;
    std::string prefix=full ? "end64-" : "end32-";
    expect((full || count==32) && count==g.doorCubes() && e.stage==F::Capture &&
           g.location==AreaPyramid && flow.active && flow.loaded,"summit capture");
    const auto held=g.inventory;
    unsigned stages=0,age=0;
    bool filled=false;
    for (unsigned j=0;j<4600 && flow.screen==Screen::Play;++j) {
        auto before=e.stage;
        tick();
        if (flow.screen!=Screen::Play) break;
        age=e.stage==before ? age+1 : 0;
        expect(!g.canRotate() && !g.falls && g.doorCubes()==count,"reconstruction controls");
        if (e.stage==F::Fill && e.time>=10.1f) {
            expect(e.count==count && e.lit==count,"incorrect rebuild count");
            for (unsigned k=0;k<64;++k)
                expect(e.colors[k]==(k<count ? 0xffffffffu : 0u),"incorrect rebuild cell");
            if (!filled) capture(prefix+"assembled");
            filled=true;
        }
        stages|=1u<<e.stage;
        if (age==30) capture(prefix+"stage-"+std::to_string(e.stage));
    }
    for (unsigned j=F::Capture;j<=F::Shine;++j) {
        bool expected=j<=F::Second || (full ? j>=F::Smooth : j<=F::Crash);
        expect(bool(stages&(1u<<j))==expected,"incorrect reconstruction sequence");
    }
    expect(filled && flow.screen==Screen::Polytron && flow.fake && flow.smoothBoot==full &&
           g.location==(full ? AreaGomezHouseEnd64 : AreaGomezHouseEnd32),"end reboot");
    wait(60);
    capture(prefix+"reboot");
    for (unsigned j=0;j<2200 && flow.screen!=Screen::Play;++j) {
        tick(flow.screen==Screen::Fez && flow.time>1 ? A : 0);
    }
    expect(flow.screen==Screen::Play && g.endingHouse(),"end house");
    wait(70);
    capture(prefix+"bed");
    for (int j=0;j<600 && g.phase==Playing;++j) {
        const auto& r=g.room();
        float dx=r.doors[0].center()-r.across(p.pos);
        unsigned buttons=std::fabs(dx)<.08f ? 0 : dx>0 ? Right : Left;
        if (p.atDoor(r)) buttons|=Up;
        tick(buttons);
    }
    expect(g.phase!=Playing,"exit end house");
    for (int j=0;j<460 && g.phase!=Playing;++j) tick();
    expect(g.endingVillage() && e.stage==F::LastVillage && e.full==full,"wrong final village");
    unsigned films=0;
    age=0;
    for (unsigned j=0;j<20000 && flow.screen==Screen::Play;++j) {
        auto before=e.film;
        films|=1u<<before;
        tick();
        if (flow.screen!=Screen::Play) break;
        age=e.film==before ? age+1 : 0;
        expect(g.zoom()>0 && std::isfinite(g.zoom()) && !g.falls,"cinematic projection");
        if (age==22) capture(prefix+"film-"+std::to_string(e.film));
    }
    for (unsigned j=F::Pixelizer;j<=F::SwitchOff;++j)
        expect(bool(films&(1u<<j))==(full==(j>=F::ZoomOut)),"wrong film");
    const auto& slot=flow.store.slots[0];
    unsigned flag=full ? WorldHistory::Finished64 : WorldHistory::Finished32;
    expect(flow.screen==Screen::Credits && flow.plus() && flow.finalCredits &&
           slot.location==House3D && (slot.history.global&flag) && slot.bits==held.bits &&
           slot.anti==held.anti && slot.keys==held.keys,"credits and restart slot");
    wait(80);
    capture(prefix+"credits");
}

