#include "world_fixture.hpp"

// Start just past an actual roof. Check the LCD framing as well as the
// animation state: playing all nine cels below the screen is still a failure.
static void roof(unsigned scene,Vec3 from,unsigned scale) {
    begin(scene);
    auto& p=g.player;
    g.flow.store.worldScale=scale;
    p=Player{};
    p.pos=from;
    p.grounded=false;
    p.pose(Jump);
    p.departure=from.y;
    p.vertical=-.05f;
    g.camera=from;
    g.camera.y+=1.2f;
    g.safe=from;
    g.safe.x-=.92f;
    g.safeSide=g.room().side;
    unsigned deaths=g.falls;
    unsigned seen=0;
    int impact=0;
    bool panic=false;
    for (int i=0;i<240;++i) {
        g.tick({});
        if (g.falls!=deaths) break;
        if (p.clip==AirPanic) panic=true;
        float bottom=120+(g.camera.y-g.hero().y)*g.pixelsPerUnit();
        assert(bottom>=0 && bottom<=239);
        if (p.clip!=Die) continue;
        float top=bottom-g.room().frame(Die,p.frameIndex).h*g.pixelsPerUnit()/16;
        assert(top>=0 && p.grounded && p.pos.y==from.y-9);
        seen|=1u<<p.frameIndex;
        ++impact;
    }
    assert(panic && g.falls==deaths+1 && seen==(1u<<g.room().count(Die))-1);
    assert(fabsf(impact*Tick-g.room().length(Die))<=Tick);
}

static void movement() {
    begin(Village);
    auto& r=g.room();
    r.side=0;
    for (bool held:{false,true}) {
        Player p{};
        p.pos={29.5f,20,27.5f};
        p.pose(Idle);
        float peak=0;
        int launch=0,land=0;
        for (int j=1;j<=90;++j) {
            Input input{};
            input.jump=j==1;
            input.jumpHeld=held;
            p.tick(r,input,Tick);
            if (!launch && !p.grounded) launch=j;
            peak=fmaxf(peak,p.pos.y-20);
            if (launch && p.grounded) { land=j; break; }
        }
        assert(launch==4 && land-launch+1==(held ? 56 : 40));
        assert(fabsf(peak-(held ? 2.77103f : 1.54883f))<.001f);
    }

    // Open water away from level geometry. Values from the desktop
    // Fall, Swim and PhysicsManager steps at 17 ms.
    auto liquid=r.info.liquid;
    float water=r.water;
    r.info.liquid=Water;
    r.water=10;
    float line=r.waterline()-Player::Height*.5f;
    struct Drop { float height,depth,rise; int ticks; };
    const Drop drops[]={{.25f,.364f,.054f,39},{1,.780f,.155f,39},
                         {4,1.617f,.379f,38},{10,2.534f,.872f,39},{20,2.534f,.872f,39}};
    for (auto d:drops) {
        Player p{};
        p.pos={-100,line+d.height,0};
        p.departure=p.pos.y;
        p.grounded=false;
        p.pose(Jump);
        float depth=0,rise=0;
        int entry=-1,surface=-1;
        for (int j=0;j<360;++j) {
            p.tick(r,{},Tick);
            if (entry<0 && p.swimming()) entry=j;
            if (entry<0) continue;
            depth=fmaxf(depth,line-p.pos.y);
            rise=fmaxf(rise,p.pos.y-line);
            if (surface<0 && p.pos.y>=line) surface=j;
        }
        assert(surface-entry==d.ticks && p.swimming() && fabsf(p.pos.y-line)<.025f);
        assert(fabsf(depth-d.depth)<.002f && fabsf(rise-d.rise)<.002f);
    }
    Player p{};
    p.pos={-100,line,0};
    p.grounded=false;
    p.pose(Tread);
    float start=0;
    for (int j=0;j<390;++j) {
        if (j==90) start=p.pos.x;
        p.tick(r,{1.f},Tick);
    }
    assert(fabsf((p.pos.x-start)/(300*Tick)-2.197f)<.002f);
    for (int j=0;j<120;++j) p.tick(r,{},Tick);
    assert(p.clip==Tread && fabsf(p.speed)<.001f);
    for (int j=0;j<4;++j) {
        Input input{};
        input.jump=j==0;
        p.tick(r,input,Tick);
    }
    assert(p.clip==Jump && p.vertical>0);
    r.info.liquid=liquid;
    r.water=water;
    std::puts("OK: jump impulse, five water entries, swimming, rest and jump out");
}

int main(int argc,char** argv) {
    assert(argc==2);
    load(argv[1]);
    movement();
    begin(World);
    auto& p=g.player;
    for(int i=0;i<30;i++) g.tick({});
    auto checkpoint=g.safe;
    auto deaths=g.falls;
    p.grounded=false;
    p.pos.y+=.4f;
    p.departure=p.pos.y+9;
    p.vertical=-3;
    g.tick({});
    assert(p.clip==AirPanic);
    for(int i=0;i<60 && !p.grounded;i++) g.tick({});
    assert(p.clip==Die && p.frameIndex==0 && g.falls==deaths);
    Input press{};
    press.move=1;press.jump=press.map=press.interact=true;press.turn=1;
    auto hit=p.pos;
    unsigned last=0;
    int frames=0;
    float duration=g.room().length(Die);
    while (p.clip==Die && frames++<180) {
        assert(p.pos.x==hit.x && p.pos.y==hit.y && p.frameIndex>=last);
        assert(g.falls==deaths && g.safe.y==checkpoint.y);
        last=p.frameIndex;
        g.tick(press);
    }
    printf("Die %.3fs, %d ticks, last cel %u\n",duration,frames,last);
    assert(last>0 && fabsf(frames*Tick-duration)<=Tick && g.falls==deaths+1);
    assert(p.pos.y==checkpoint.y && p.clip==Idle);
    begin(World);
    deaths=g.falls;
    p.pos.x=-30;p.grounded=false;p.vertical=-3;p.departure=p.pos.y+14;
    g.tick({});
    assert(p.clip==AirPanic && g.falls==deaths);
    p.departure=p.pos.y+37;
    g.tick({});
    assert(g.falls==deaths+1 && p.clip!=Die);
    for(unsigned scale=Store::OriginalScale;scale<=Store::MaxScale;++scale) {
        roof(Village,{38.42f,40,36.5f},scale);
        roof(World,{28.42f,47,39.5f},scale);
        roof(IndustrialHub,{19.42f,66,15.5f},scale);
        begin(World);
        g.flow.store.worldScale=scale;
        g.tour.visible=true;g.tour.scale=0;g.tour.travel=0;
        float start=g.zoom(),target=g.room().fieldZoom(scale);
        g.tick({});
        assert(!g.tour.visible && fabsf(g.zoom()-start)<.001f);
        float prev=start;
        for(int i=0;i<45;i++) {
            g.tick({});
            assert(fabsf(g.zoom()-target)<=fabsf(prev-target)+.0001f);
            assert(fabsf(g.zoom()-prev)<=fabsf(start-target)*.05f+.0001f);
            prev=g.zoom();
        }
        assert(fabsf(prev-target)<.001f);
    }
    std::puts("OK: 18 roof drops with every impact cel inside the 240-line LCD");
}
