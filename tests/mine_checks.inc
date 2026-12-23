static int checks(Game& g,FILE* log){
    int failed=0,passed=0,masked=0,targets=0;
    g.newGame();
    auto beginRoom=[&](unsigned l){
        g.location=l;g.entry=0;g.fez=g.dotDone=g.metElder=g.mailRead=true;
        g.flow.screen=Screen::Play;g.page=-1;g.pending=0;g.reset();
        g.player.pose(Idle);g.lockDoor=false;
    };
    for(unsigned l=0;l<LocationCount;l++){
        auto&r=g.levels[l];
        for(unsigned i=0;i<r.info.items;i++){
            auto&it=r.items[i];
            if(it.kind!=GoldBit&&it.kind!=WholeCube&&it.kind!=AntiCube)continue;
            ++targets;
            g.newGame();
            g.progress.solved[l]|=1u<<i;
            beginRoom(l);
            g.puzzle.clocks|=1u<<i;
            auto p=g.floatingItem(i);
            bool ok=false;
            for(unsigned s=0;s<4;s++){
                r.side=s;
                if(it.looseGold()&&!(it.side&(1u<<s)))continue;
                g.player.pos=p;g.player.pos.y-=.46875f;g.player.background=false;
                bool wall=r.sealed(s,r.across(p),p.y,r.depth(p));
                if(wall){++masked;fprintf(log,"MASK %s %u %u\n",sceneFiles[l],i,s);}
                g.checkItems();
                ok=g.taken(i)||(g.presenting()&&g.acquired==i);
                if(ok&&wall){++failed;fprintf(log,"LEAK %s %u\n",sceneFiles[l],i);}
                if(!ok && wall) {
                    for(unsigned j=0;j<r.bodyCount;++j){
                        unsigned a=r.bodies[j].actor;
                        if(a==Breakable||a==PermanentWall||a==TntWall)g.clearWall(j);
                    }
                    g.syncBodies();
                    g.checkItems();ok=g.taken(i)||(g.presenting()&&g.acquired==i);
                    if(!ok){++failed;fprintf(log,"STILL BLOCKED %s %u\n",sceneFiles[l],i);}
                }
                if(ok)break;
            }
            if(!ok&&!it.looseGold()){
                g.player.background=true;g.checkItems();ok=g.presenting()&&g.acquired==i;
            }
            if(ok)++passed;else fprintf(log,"MISS %s %u k%u avail%d\n",sceneFiles[l],i,it.kind,g.available(i));
        }
    }
    fprintf(log,"Collected %d/%d, sealed rays %d, leaks %d\n",passed,targets,masked,failed);
    g.newGame();beginRoom(AreaMineA);
    auto& mine=g.room();
    mine.side=0;
    auto& a=g.machines;
    auto verify=[&](bool ok,const char* name){if(!ok)++failed;fprintf(log,"%s %s\n",ok?"PASS":"FAIL",name);};

    auto plane=mine.supports();
    verify(plane.floorAt(22.5f,47.99f,30.5f,48.f),"Floor");
    verify(!plane.floorAt(22.5f,49.99f,26.5f,50.f),"Wall seam");
    auto falling=g.player;
    falling.pos=mine.point(22.5f,50.2f,27.5f);
    falling.grounded=false;
    falling.vertical=-2;
    falling.departure=falling.pos.y;
    falling.pose(Jump);
    for (unsigned frame=0;frame<60 && !falling.grounded;++frame) falling.tick(mine,{},Tick);
    verify(falling.grounded && fabsf(falling.pos.y-48.f)<.001f,"Landing");
    unsigned mineBomb=0;while(mineBomb<mine.bodyCount&&mine.bodies[mineBomb].actor!=Bomb)++mineBomb; if(mineBomb==mine.bodyCount)return 1;
    auto& lit=a.poses[mineBomb];
    const auto& body=mine.bodies[mineBomb];
    lit.place(body,mine.point(22.5f,49.5f,19.5f));
    lit.fuse=1;
    lit.velocity=mine.point(4,0,0);
    g.moveBlock(mineBomb,Tick,-1);
    auto flight=lit.center(body);
    verify(mine.depth(flight)>=27.5f && mine.across(flight)>22.5f && !lit.grounded,"Bomb depth");
    int pairs=0,leaks=0,spawns=0;
    for(unsigned l=0;l<LocationCount;++l){
        auto& r=g.levels[l];
        for(unsigned j=0;j<r.bodyCount;++j){
            auto& b=r.bodies[j];if(b.actor!=Bomb&&b.actor!=BigBomb)continue;
            for(unsigned s=0;s<4;++s){
                g.newGame();beginRoom(l);r.side=s;
                for(int k=0;k<60;++k){g.moveBlock(j,Tick,-1);g.syncBodies();}
                auto delta=g.machines.poses[j].displacement;
                if(fabsf(delta.x)+fabsf(delta.y)+fabsf(delta.z)>.01f)++failed;
                ++spawns;
            }
        }
    }
    fprintf(log,"Bomb spawn checks %d\n",spawns);
    const unsigned areas[]={AreaMineA,AreaMineWrap,AreaMineBombPillar}; for(unsigned area:areas)for(unsigned side=0;side<4;side++){
        g.newGame();beginRoom(area);auto&r=g.room();r.side=side;
        struct Lip{float x,y,z;bool grabbed;};
        Lip lips[64];unsigned n=0;
        auto grab=[&](float x,float y,float z){
            auto player=g.player;
            player.background=false;player.pos=r.point(x,y-.45f,z);
            player.grounded=false;player.vertical=-1;player.departure=y-2;
            player.pose(Jump);Input in{};in.climb=1;player.tick(r,in,Tick);
            return player.hanging>=0&&fabsf(r.depth(player.hoistTo)-z)<.01f&&fabsf(player.hoistTo.y-y)<.01f;
        };
        for(auto&p:r.supports()){
            if(n>=64||p.kind!=1||!p.active())continue;
            float x=(p.lo+p.hi)*.5f;
            if(r.sealed(side,x,p.y+.001f,p.depth))lips[n++]={x,p.y,p.depth,grab(x,p.y,p.depth)};
        }
        for(unsigned j=0;j<r.bodyCount;j++){
            unsigned a=r.bodies[j].actor;
            if(a==Breakable||a==PermanentWall||a==TntWall)g.clearWall(j);
        }
        g.syncBodies();
        for(unsigned i=0;i<n;++i){
            auto&l=lips[i];if(!grab(l.x,l.y,l.z))continue;
            ++pairs;if(l.grabbed)++leaks;
        }
    }
    fprintf(log,"Grips after removal %d, leaks %d\n",pairs,leaks);
    failed+=leaks+(pairs==0)+(masked==0);

    struct CoveredDoor { unsigned level,index; int group; };
    const CoveredDoor doors[]={{AreaMineA,1,14},{AreaMineWrap,1,22},
        {Waterfall,3,3},{Waterfall,5,2},{AreaWaterfallAlt,3,3},{AreaWaterfallAlt,5,2}};
    for(auto test:doors){
        g.newGame();beginRoom(test.level);
        auto& r=g.room();auto& d=r.doors[test.index];r.side=d.side;
        g.player.pos=r.point(d.center(),d.bottom,d.depth);
        g.player.grounded=true;
        bool closed=!g.useDoor(test.index);
        for(unsigned j=0;j<r.bodyCount;++j){
            auto& b=r.bodies[j];
            if(b.group==test.group&&(b.actor==Breakable||b.actor==PermanentWall||b.actor==TntWall))
                g.clearWall(j);
        }
        g.syncBodies();
        bool opened=g.useDoor(test.index);
        if(!closed||!opened){
            ++failed;fprintf(log,"Door %s %u closed%d opened%d\n",sceneFiles[test.level],test.index,closed,opened);
        }
    }
    for(int dir=-1;dir<=1;dir+=2){
        g.newGame();beginRoom(AreaMineBombPillar);
        auto& r=g.room();auto& p=g.player;
        r.side=0;p.grounded=false;p.climbing=0;p.gripSide=0;
        p.pos=r.point(14.5f,63.8f,9.5f);p.rotateGrip(r);
        g.turn(dir,.46f);
        Input up{};up.climb=1;
        for(int k=0;k<360&&p.climbing>=0&&p.climbing!=1;++k)p.tick(r,up,Tick);
        verify(p.climbing==1,"Ladder up");
        up.climb=-1;
        for(int k=0;k<360&&p.climbing>=0&&p.climbing!=0;++k)p.tick(r,up,Tick);
        verify(p.climbing==0,"Ladder down");
    }
    g.newGame();
    beginRoom(AreaMineWrap);
    auto& shaft=g.room();
    shaft.side=1;
    Player inset{};
    inset.pos=shaft.point(-15.5f,62.12f,21.5f);
    inset.grounded=false;
    inset.background=true;
    inset.departure=inset.pos.y;
    inset.vertical=-2;
    inset.pose(Jump);
    for(int k=0;k<12&&!inset.grounded;++k) inset.tick(shaft,{},Tick);
    verify(inset.pos.y<61.99f,"Inset below cube");
    verify(shaft.supports().floorAt(-15.5f,63.99f,21.5f,64.f),"Upper floor");
    shaft.side=3;
    int landed=0;
    for(int dx=-1;dx<=1;++dx) for(int hold=1;hold<=21;hold+=10){
        Player p{};
        p.pos=shaft.point(14.5f+.125f*dx,53,-33.5f);
        p.grounded=true;
        p.pose(Idle);
        p.determineBackground(shaft);
        p.tick(shaft,{},Tick);
        bool rose=false;
        for(int frame=0;frame<95;++frame){
            Input in{};
            in.jump=frame==0;
            in.jumpHeld=frame<hold;
            p.tick(shaft,in,Tick);
            rose|=p.pos.y>53.1f;
        }
        if(rose && p.grounded && fabsf(p.pos.y-53)<.001f &&
           fabsf(shaft.depth(p.pos)+33.5f)<.001f) ++landed;
    }
    fprintf(log,"Shaft jumps %d/9\n",landed);
    failed+=9-landed;
    return failed+targets-passed;
}
