// The two sequences belong to the inspected artifacts. A partial input
// ends when the artifact closes. The completed half survives until the
// inventory cube itself closes.
bool Game::heartCode(uint8_t input) {
    if (location!=AreaTempleOfLove || inventory.hearts<3 || heart.phase!=Heart::Waiting ||
        overlay!=Overlay::Treasure || nav.face!=2 || nav.selection[2]>=inventory.artifacts ||
        !input || (history.global&WorldHistory::HeartReboot)) return false;
    unsigned artifact=NumberCube+inventory.artifactOrder[nav.selection[2]];
    if (artifact!=LetterCube && artifact!=NumberCube) return false;
    if (input!=16 && input!=32) {
        nav.artifactInputs=nav.artifactSequence=0;
        return false;
    }
    nav.artifactSequence=uint8_t((nav.artifactSequence<<1)|(input==32));
    if (nav.artifactInputs<8) ++nav.artifactInputs;
    if (nav.artifactInputs!=8) return false;
    // Left = 0, right = 1, oldest key in the high bit.
    if (artifact==LetterCube && nav.artifactSequence==0b01101000) nav.heartCodes|=1;
    if (artifact==NumberCube && nav.artifactSequence==0b11101100) nav.heartCodes|=2;
    if (nav.heartCodes!=3) return false;
    history.global|=WorldHistory::HeartReboot;
    progress.solved[location]|=1u<<30;
    change();
    playAt(Fx::Secret,player.pos,.83f);
    overlay=Overlay::Inventory;
    nav.flipTarget=roundf(nav.flipTarget/2)*2;
    mapSide=nav.face;
    heart.phase=Heart::Closing;
    return true;
}

bool Game::heartStep(float dt) {
    auto& h=heart;
    if (h.phase==Heart::Absent) return false;
    h.age+=dt;
    if (h.phase==Heart::Closing && !nav.closing) h.phase=Heart::Crumble;
    if (h.phase==Heart::Crumble) {
        h.time+=dt;
        float t=bounded(h.time/7);
        float on=machines.chance()>=t ? 1.f : 0.f;
        h.wire+=(on-h.wire)*(.125f+.2f*t);
        if (h.time>7) {
            h.time=h.wire=0;
            h.phase=Heart::Shine;
            ending.origin=Heart::origin;
            playAt(Fx::HexWhite,player.pos);
        }
    } else if (h.phase==Heart::Shine) {
        h.time+=dt;
        finalRays(h.time,dt);
        if (h.time>4) {
            flow.reboot(*this);
            return true;
        }
    }
    return false;
}

