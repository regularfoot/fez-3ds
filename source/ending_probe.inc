// Shared by the console diagnostic and the host replay clock.
// The caller advances one more tick after the 24 internal updates.
unsigned endBranch=0,endStart=0;
bool endDone=false;
void endingFixture(Game& g,unsigned frame) {
    if (!frame) { endBranch=endStart=0; endDone=false; }
    if (g.flow.screen==Screen::Credits) {
        if (endBranch) { endDone=true; return; }
        endBranch=1;
        endStart=frame;
    }
    unsigned age=frame-endStart;
    if (!age) {
        g.flow.screen=Screen::Play;
        g.flow.active=g.flow.loaded=g.flow.finalCredits=false;
        g.newGame();
        g.inventory.bits=256;
        g.inventory.anti=endBranch*32;
        g.fez=g.dotDone=true;
        g.location=AreaStargate;
        g.reset();
    }
    if (age==108) {
        g.location=AreaPyramid;
        g.reset();
        // The Mac capture moves Gomez to the summit one tick into the
        // level's hidden Dot spiral. Keep the entrance camera running.
        g.room().side=0;
        g.enter(Act::DotSpiral);
        g.actTime=Tick;
        g.player.pos={25,167,23};
        g.player.pose(Idle);
    }
    for (unsigned i=1;i<25 && g.flow.screen!=Screen::Credits;++i) {
        Input in{};
        if (g.flow.title()) in.jump=true;
        else if (g.endingHouse() && g.phase==Playing) {
            auto& r=g.room();
            float dx=r.doors[0].center()-r.across(g.player.pos);
            if (fabsf(dx)>.08f) in.move=dx>0 ? 1 : -1;
            if (g.player.atDoor(r)) in.climb=1;
        }
        g.tick(in);
    }
}
