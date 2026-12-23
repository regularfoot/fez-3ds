// The same 6 x 6 pattern appears on all four faces. Each of the nine
// cells is a 2 x 2 group of lamps, staggered diagonally by lamp.
void Game::codeDisplayStep(unsigned key,float dt) {
    const auto& r=room();
    const auto& screen=r.sprites[r.display];
    float width=(r.side&1) ? screen.speed : screen.dx;
    float height=player.pos.y+Player::Height*.5f-screen.pos.y;
    if (key && !turning() && fabsf(r.across(screen.pos)-r.across(player.pos))<=width &&
        height>=-screen.dz-2 && height<=screen.dz) {
        unsigned mask=0;
        // Octal digits encode the three rows, starting at the bottom.
        switch (key) {
            case 1: mask=0720; break; // up
            case 2: mask=0027; break; // down
            case 4: mask=0464; break;
            case 8: mask=0131; break;
            case 16:mask=0630; break;
            case 32:mask=0360; break;
            case 64:mask=0660; break;
            default:break;
        }
        if (mask) {
            playAt(Fx::CodeMachineInput,screen.pos);
            for (unsigned i=0;i<36;++i) {
                auto& lamp=panel.lamps[i];
                lamp.on=(mask>>(i/12*3+i%6/2))&1;
                if (lamp.on) lamp.idle=0;
            }
        }
    }
    for (unsigned i=0;i<36;++i) {
        auto& lamp=panel.lamps[i];
        float offset=.033f*(i%6+i/6);
        if (lamp.on) {
            if (lamp.up<.2f) {
                lamp.up+=dt;
                lamp.light=bounded(5*lamp.up);
                lamp.down=.1f*(1-lamp.light)-offset;
            } else if (lamp.idle<2) lamp.idle+=dt;
            else lamp.on=false;
        } else if (lamp.down<.1f) {
            lamp.down+=dt;
            lamp.light=bounded(1-10*lamp.down);
            lamp.up=.2f*lamp.light-offset;
        }
    }
}
