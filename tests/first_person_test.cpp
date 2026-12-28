#include "world_fixture.hpp"
#include "packed.hpp"
#include "glasses_view.hpp"
#include <vector>

namespace {
void near(float a,float b,float tolerance=.001f) {
    if (fabsf(a-b)>=tolerance)
        std::fprintf(stderr,"%s: %.6f != %.6f, player %.4f, %.4f, %.4f\n",
                     sceneFiles[g.location],a,b,g.player.pos.x,g.player.pos.y,g.player.pos.z);
    assert(fabsf(a-b)<tolerance);
}

void optics() {
    using namespace glasses_view;
    for (float sign:{-1.f,1.f}) {
        auto middle=Disparity::make(sign,1,.5f,.5f);
        near(middle.nearPixels,sign*4);
        near(middle.farPixels,sign*3);
        auto front=Disparity::make(sign,1,1,0);
        auto back=Disparity::make(sign,1,0,1);
        near(front.farPixels,0); near(front.nearPixels,sign*8);
        near(back.nearPixels,0); near(back.farPixels,sign*6);
    }
    near(Disparity::make(0,1,1,1).nearPixels,0);
    near(Disparity::make(1,0,1,1).farPixels,0);
    const float f=120.f/tanf(float(36*M_PI/180));
    near(focalPixels(),f);
    const float zoom=f/(120.f/tanf(float(37.5*M_PI/180)));
    assert(zoom>1.055f && zoom<1.057f);
    // The same direction in the sky must sample the same texel when
    // viewed from the centre or off axis. Check both axes together.
    for (float yaw:{-.6f,.6f}) for (float pitch:{-.4f,.4f}) {
        auto sky=glasses_view::Sky(yaw,pitch,1);
        auto centre=sky.sample(0,0);
        assert(fabsf(centre.u)>90 && fabsf(centre.v)>60);
        auto fixed=sky.sample(f*tanf(yaw)/cosf(pitch),-f*tanf(pitch));
        near(fixed.u,0); near(fixed.v,0);
        auto wrap=glasses_view::Sky(yaw+float(2*M_PI),pitch,1).sample(0,0);
        near(wrap.u+1024,centre.u); near(wrap.v,centre.v);
    }
}

void enter(unsigned level) {
    g.newGame();
    begin(level);
    g.history.global|=WorldHistory::FirstPerson;
    g.progress.hints|=1u<<MapHelp;
}

void look(unsigned side,bool behind,float height,float doorOffset=0) {
    const auto& p=g.player;
    Vec3 before=p.pos;
    const auto& r=g.room();
    assert(p.grounded && p.background==behind && r.side==side);
    for (unsigned i=0;i<206;++i) {
        Input in{};
        in.view=i==0 || i==175;
        if (i>=36 && i<164) in.move=1;
        if (i>=50 && i<80) in.climb=-1;
        if (i>=90 && i<133) in.climb=1;
        g.tick(in);
        near(p.pos.x,before.x);
        near(p.pos.y,before.y);
        near(p.pos.z,before.z);
        assert(p.background==behind && r.side==side && p.grounded);
        if (i>=30 && i<175) {
            assert(g.sight.active && g.sight.blend==1);
            Vec3 head=g.sightPoint();
            near(r.across(head),r.across(p.pos));
            near(r.depth(head),r.depth(p.pos)+doorOffset);
            near(head.y,height);
        }
    }
    assert(!g.sight.active);
    g.markGround();
    Save s{};
    s.capture(g);
    s.restore(g);
    assert(g.location==s.location && r.side==side && p.background==behind);
    near(p.pos.x,before.x);
    near(p.pos.y,before.y);
    near(p.pos.z,before.z);
}

void walk(unsigned firstIdle) {
    for (unsigned k=0;k<155;++k) {
        Input in{};
        if (k>=15 && k<firstIdle) in.move=1;
        g.tick(in);
        if (g.location==Parlor) {
            // Trace from the desktop game. The right corner touches
            // the invisible fireplace volume one step before the push.
            if (k==34) near(g.player.pos.z,7.932755f);
            if (k==35) near(g.player.pos.z,7.853441f);
            near(g.player.pos.x,k<35 ? 14.5f : 15.502f);
            near(g.player.pos.y,1);
        }
    }
}

void touchView() {
    enter(World);
    Input button{};
    button.back=true;
    TouchControls control;
    auto touch=[&](bool held,int x=0,int y=0) {
        Input input{};
        control.sample(input,TouchControls::Look,held,x,y);
        assert(!input.view && !input.back);
        g.tick(input);
    };
    touch(true,90,90);
    touch(true,93,94);
    assert(!g.sight.active && !g.looking);
    touch(false);
    assert(!g.sight.active);
    touch(true,90,90);
    for (int i=0;i<15;++i) touch(true,150,90);
    touch(false);
    assert(!g.sight.active && g.looking && g.player.glancing());
    g.tick(button);
    for (int i=0;i<32;++i) g.tick({});
    assert(g.sight.active && g.sight.blend==1);
    touch(true,120,115);
    for (int i=0;i<12;++i) touch(true,170,75);
    touch(false);
    float yaw=g.sight.yaw,pitch=g.sight.pitch;
    assert(g.sight.active && !g.sight.returning && fabsf(yaw)>.1f && fabsf(pitch)>.1f);
    for (int i=0;i<35;++i) g.tick({});
    near(g.sight.yaw,yaw);
    near(g.sight.pitch,pitch);
    touch(true,80,40);
    touch(false);
    assert(g.sight.active && !g.sight.returning);
    g.tick(button);
    for (int i=0;i<32;++i) g.tick({});
    assert(!g.sight.active);
    enter(World);
    g.history.global&=~WorldHistory::FirstPerson;
    g.tick(button);
    assert(!g.sight.active);
    enter(Village);
    g.player.pos=g.story.sign;
    g.player.pos.x+=.5f;
    assert(g.interaction()==Sign);
    g.tick(button);
    assert(!g.sight.active && g.speech() && g.speech()->group==Sign);
    g.tick(button);
    assert(!g.sight.active);
    std::puts("OK: B toggles unlocked glasses, signs keep priority, taps and swipes never toggle");
}

void rooms() {
    enter(AreaQuantum);
    for (unsigned i=0;i<30;++i) g.tick({});
    near(g.player.pos.y,17.f);
    look(3,false,17.89625f,1.f);

    enter(Parlor);
    walk(38);
    look(1,false,1.82125f);

    enter(AreaLighthouseHouseA);
    walk(77);
    near(g.player.pos.z,10.502f);
    look(0,false,1.82125f);

    enter(Boiler);
    walk(47);
    near(g.player.pos.x,9.002f);
    Input turn{};
    turn.turn=1;
    g.tick(turn);
    for (unsigned i=0;i<60;++i) g.tick({});
    look(2,true,7.80625f);
    std::puts("OK: QUANTUM door, fireplace contact, lighthouse depth and boiler rear layer through pan, exit and reload");
}

void walls(const char* root) {
    unsigned levels=0,count=0;
    for (unsigned l=0;l<LocationCount;++l) {
        auto& r=g.levels[l];
        auto& h=r.info;
        if (!h.walls) continue;
        assert(!r.outside());
        ++levels;
        std::vector<Vertex> vertices(h.vertices);
        std::vector<uint16_t> indices(h.indices+h.walls*6);
        FILE* file=std::fopen((std::string(root)+"/"+sceneFiles[l]+".bin").c_str(),"rb");
        assert(file && packed::mesh(file,r,vertices.data(),indices.data()));
        std::fclose(file);
        for (unsigned j=0;j<h.walls;++j) {
            Wall w=r.walls[j];
            const auto* index=indices.data()+h.indices+6*j;
            for (int k=0;k<6;++k) assert(index[k]<h.vertices);
            const auto& v=vertices[*index];
            Vec3 a{v.x/64.f,v.y/64.f,v.z/64.f};
            // The one horizontal interior plane is DRAPES_GROUND.
            float ny=w.nx==0 && w.nz==0 ? 1.f : 0.f;
            assert(!ny || l==AreaPurpleLodge);
            for (int k=0;k<6;++k) {
                const auto& point=vertices[index[k]];
                near((point.x/64.f-a.x)*w.nx+(point.z/64.f-a.z)*w.nz+(point.y/64.f-a.y)*ny,0,.02f);
            }
            assert(w.faces(vertices.data(),index,{a.x+w.nx,a.y+ny,a.z+w.nz}));
            assert(!w.faces(vertices.data(),index,{a.x-w.nx,a.y-ny,a.z-w.nz}));
            ++count;
        }
    }
    assert(levels>=35 && count>100);
    std::printf("OK: both sides of %u wall planes in %u interiors\n",count,levels);
}
}

int main(int argc,char** argv) {
    assert(argc==2);
    load(argv[1]);
    optics();
    touchView();
    rooms();
    walls(argv[1]);
}

