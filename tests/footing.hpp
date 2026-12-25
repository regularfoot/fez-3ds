#pragma once

// Drop from just above the surface so the normal collision path selects
// the support. Do not seed grounded, grace or the launch depth by hand.
static bool landOn(const Room& room,Player& p,float x,float y,float depth) {
    p.pos=room.point(x,y+.01f,depth);
    p.pose(Jump);
    p.vertical=-1;
    p.grounded=false;
    p.departure=p.pos.y;
    p.tick(room,{},Tick);
    return p.grounded && fabsf(p.pos.y-y)<.001f;
}

static bool jumpInPlace(const Room& room,Player& p) {
    bool airborne=false;
    for (int frame=0;frame<240;++frame) {
        Input in{};
        in.jump=frame==0;
        in.jumpHeld=frame<8;
        p.tick(room,in,Tick);
        airborne|=!p.grounded;
        if (airborne && p.grounded) {
            // Include the first idle frame after landing.
            p.tick(room,{},Tick);
            break;
        }
    }
    return airborne;
}
