// CPU-only lower LCD. A static HUD remains in the displayed page until
// its contents change. Neither text skips nor camera motion touch that page.
bool LowerScreen::update(const Game& g) {
    LowerScreen next{};
    if ((g.flow.screen==Screen::Play || g.flow.paused) && g.fez && g.dotDone && g.act!=Act::Restart) {
        next.page=Counters;
        const unsigned total=g.receivedBits();
        // Keep the eighth part on the HUD until the presentation finishes.
        next.cubes=g.awardedGold();
        next.parts=total%8 ? total%8 : total-8*next.cubes;
        next.anti=g.inventory.anti;
        next.keys=g.inventory.keys;
        if (g.overlay==Overlay::Map) next.page=Legend;
        else if ((g.effect==Reward::Map && g.rewardStep()>=1) ||
                 (g.overlay==Overlay::Inventory && g.nav.face==1 && g.cursor<g.inventory.maps) ||
                 g.overlay==Overlay::Treasure) {
            next.page=Paper;
            next.focus=g.overlay==Overlay::Treasure ? g.mapSide^1 : 0;
        } else if (g.progress.hints&(1u<<WorldMap)) {
            for (unsigned i=0;i<g.story.nodeCount;++i) if (g.story.nodes[i].level==g.location && g.nodeVisited(i)) {
                next.page=Region;
                next.focus=i;
                next.revision=g.revision;
                break;
            }
        }
    }
    if (page==next.page && focus==next.focus && parts==next.parts && cubes==next.cubes &&
        anti==next.anti && keys==next.keys && revision==next.revision) return false;
    *this=next;
    return true;
}

static void regionalMap(Canvas& c,const Game& g,const uint16_t* atlas,unsigned focus) {
    const auto& tree=g.story;
    // MapTree links only. Show the frame of a neighbouring unvisited node
    // but keep its picture hidden, exactly as on the rotating map.
    auto node=[&](unsigned i,int x,int y,int size) {
        bool seen=g.nodeVisited(i);
        const auto& n=tree.nodes[i];
        x-=size/2;
        y-=size/2;
        c.rect(x,y,size,size,0);
        if (seen) for (int j=0;j<size;++j) for (int k=0;k<size;++k) {
            unsigned u=n.x+((2*k+1)*n.w)/(2*size);
            unsigned v=n.y+((2*j+1)*n.h)/(2*size);
            // Canvas uses a 512-wide Morton layout. Map tiles live in a
            // 1024-wide RGBA5551 atlas, so add the extra half of each row.
            unsigned color=atlas[Canvas::offset(u,v)+(v/8)*4096];
            if (!(color&1)) continue;
            unsigned rgb=((color&0xf800)<<8)|((color&0x7c0)<<5)|((color&0x3e)<<2);
            c.pixel(x+k,y+j,rgb|((rgb>>5)&0x070707));
        }
        unsigned line=g.complete(i) ? 0xffd840 : seen ? White : 0x777777;
        border(c,x-1,y-1,size+2,size+2,line);
        if (i==focus) border(c,x-2,y-2,size+4,size+4,line);
    };
    unsigned neighbors[160],count=0;
    for (unsigned i=0;i<tree.nodeCount;++i)
        if (i!=focus && ((i && tree.nodes[i].parent==focus) || (focus && tree.nodes[focus].parent==i)))
            neighbors[count++]=i;
    constexpr int cx=207,cy=120;
    // Distribute neighbours along the four sides. The highest-degree
    // village uses smaller thumbnails to preserve all of its connections.
    int n=int((count+3)/4),size=n<=2 ? 40 : n<=4 ? 32 : 24;
    for (unsigned j=0;j<count;++j) {
        int side=j%4;
        int onSide=(count+3-side)/4;
        int shift=(2*int(j/4)-onSide+1)*(size+6)/2;
        int d=size==40 ? 78 : 85;
        int dx=side&1 ? (side==1 ? d : -d) : shift;
        int dy=side&1 ? shift : (side==0 ? -d : d);
        int x=cx+dx,y=cy+dy;
        unsigned tint=g.nodeVisited(neighbors[j]) ? 0xeeeeee : 0x777777;
        if (side&1) c.rect(x<cx?x:cx,y,abs(dx)+1,1,tint);
        else c.rect(x,y<cy?y:cy,1,abs(dy)+1,tint);
        node(neighbors[j],x,y,size);
    }
    node(focus,cx,cy,96);
}

static void mapGuide(Canvas& c) {
    const Label help[]={L::MapPan,L::MapZoom,L::MapSpin,L::MapLook,L::MapBack};
    const char16_t* buttons[]={u"\ue008",u"ZL ZR",u"L R",u"\ue009",u"\ue001"};
    const Label legend[]={L::MapLegendWarpGate,L::MapLegendSmallGate,L::MapLegendTreasure,
                          L::MapLegendLockedDoor,L::MapLegendCube,L::MapLegendBits,L::MapLegendSecret};
    int width=0;
    for (auto k:help) width=int(fmaxf(width,c.width(c.font.text(k))));
    for (auto k:legend) width=int(fmaxf(width,c.width(c.font.text(k))));
    int column=160-width/2+27;
    for (int i=0;i<5;++i) {
        int y=9+i*19;
        if (i==1 || i==2) c.centered(column-34,y,buttons[i]);
        else c.label(column-42,y,buttons[i],White);
        c.label(column,y,c.font.text(help[i]),White);
    }
    c.image(Art::MapLegend,column-46,107,24,192);
    for (int i=0;i<7;++i) c.label(column,111+18*i,c.font.text(legend[i]),White);
}

void LowerScreen::draw(uint8_t* pixels,const Panel& font,const Game& g,const uint16_t* atlas) const {
    // A separate CPU canvas avoids ownership races with GPU speech textures.
    static uint32_t tiled[512*256];
    Canvas c{font,tiled};
    if (page==Blank) { memset(pixels,0,320*240*3); return; }
    c.clear(256);
    c.image(Art::Stars,0,0);
    if (page==Legend) mapGuide(c);
    else {
        // Leave the map's area free from the start. Unlocking it must
        // never move the inventory or its counts on the lower LCD.
        constexpr int x=4;
        int y=120-32-(1+int(parts!=0)+int(anti!=0))*51/2;
        auto row=[&](Art picture,unsigned count) {
            c.image(picture,x,y);
            char16_t value[160]{};
            number(value,count);
            c.label(x+61,y+28,value,0);
            c.label(x+60,y+27,value,White);
            y+=51;
        };
        if (parts) row(Art(unsigned(Art::Parts1)+parts-1),parts);
        row(Art::Cube,cubes);
        if (anti) row(Art::Anti,anti);
        row(Art::Key,keys);
        if (page==Region && atlas) regionalMap(c,g,atlas,focus);
        if (page==Paper) c.image(focus ? Art::MapBack : Art::MapFront,79,-8,256,256);
    }
    for (unsigned x=0;x<320;++x) for (unsigned y=0;y<240;++y) {
        unsigned rgba=tiled[Canvas::offset(x,y)];
        uint8_t* dst=pixels+3*(x*240+239-y);
        dst[0]=uint8_t(rgba>>8);
        dst[1]=uint8_t(rgba>>16);
        dst[2]=uint8_t(rgba>>24);
    }
}
