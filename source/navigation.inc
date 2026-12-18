// The menu cube and map use their own geometry and cameras. The scene
// remains resident and resumes without an SD read or a world turn.
struct NavTile { uint16_t x,y,w,h; };
struct NavResources {
    Vertex* vertices=nullptr;
    u16* indices=nullptr;
    u16* starIndices=nullptr;
    Sequence parts[5]{};
    NavTile tiles[13]{};
    Vertex* lines=nullptr;
    C3D_BufInfo buffers{},mapBuffers{};
    // At most six faces, twelve edges, three link segments and seven
    // billboards for each map node. Both eyes use the same positions.
    static constexpr unsigned capacity=160*(6+12+3+7)*6;
    static_assert(StarField::MaxQuads*4<=capacity);
    bool holdsStars=false;
    void uploadLines(unsigned count,bool stars=false) {
        if (count) GSPGPU_FlushDataCache(lines,count*sizeof(Vertex));
        holdsStars=stars;
    }
    C3D_Tex atlas{};
    bool load() {
        FILE* file=fopen(FEZ_DATA_DIRECTORY "/navigation.bin","rb");
        if (!file) return false;
        uint32_t h[3]{};
        bool valid=fread(h,sizeof(h),1,file)==1 && h[0]==0x354d4e46 &&
                   h[1]>0 && h[1]<65532 && h[2]>0 && h[2]<150000 &&
                   fread(parts,sizeof(parts),1,file)==1 && fread(tiles,sizeof(tiles),1,file)==1;
        for (auto tile:tiles) if (!tile.w || !tile.h || tile.x+tile.w>1024 || tile.y+tile.h>1024) valid=false;
        unsigned p=0;
        for (auto part:parts) {
            if (part.begin!=p || !part.count || part.count%3 || part.count>h[2]-p) valid=false;
            p+=part.count;
        }
        if (!valid || p!=h[2]) { fclose(file); return false; }
        vertices=(Vertex*)linearAlloc(h[1]*sizeof(Vertex));
        const unsigned indexBytes=(h[2]+6*StarField::MaxQuads)*sizeof(u16);
        indices=(u16*)linearAlloc(indexBytes);
        lines=(Vertex*)linearAlloc(capacity*sizeof(Vertex));
        valid=vertices && indices && lines && C3D_TexInit(&atlas,1024,1024,GPU_RGBA5551) &&
              fread(vertices,sizeof(Vertex),h[1],file)==h[1] && fread(indices,2,h[2],file)==h[2] &&
              fread(atlas.data,1,atlas.size,file)==atlas.size && fgetc(file)==EOF;
        fclose(file);
        if (!valid) return false;
        for (unsigned i=0;i<h[2];++i) if (indices[i]>=h[1]) return false;
        starIndices=indices+h[2];
        StarField::buildIndices(starIndices);
        C3D_TexSetFilter(&atlas,GPU_NEAREST,GPU_NEAREST);
        C3D_TexSetWrap(&atlas,GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);
        C3D_TexFlush(&atlas);
        GSPGPU_FlushDataCache(vertices,h[1]*sizeof(Vertex));
        GSPGPU_FlushDataCache(indices,indexBytes);
        BufInfo_Init(&buffers);
        BufInfo_Init(&mapBuffers);
        return BufInfo_Add(&buffers,vertices,sizeof(Vertex),3,0x210)>=0 &&
               BufInfo_Add(&mapBuffers,lines,sizeof(Vertex),3,0x210)>=0;
    }
    void release() {
        if (vertices) linearFree(vertices);
        if (lines) linearFree(lines);
        if (indices) linearFree(indices);
        if (atlas.data) C3D_TexDelete(&atlas);
    }
    void model(const C3D_Mtx& matrix,unsigned index) {
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&matrix);
        auto part=parts[index];
        C3D_DrawElements(GPU_TRIANGLES,part.count,C3D_UNSIGNED_SHORT,indices+part.begin);
    }
};
NavResources navResources;
Label inventoryTitle=Label::None;
Bubble inventoryScroll;

void cubeFace(unsigned face, float x,float y,float depth,float size,const NavTile* tile) {
    C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
    for (unsigned i=0;i<4;++i) {
        float s=i&1 ? 1:0,t=i&2 ? 1:0;
        vertex(Room::unproject(face,x+(s-.5f)*size,y+(.5f-t)*size,depth),
               tile ? (tile->x+s*tile->w)/1024.f : 0,tile ? (tile->y+t*tile->h)/1024.f : 0);
    }
    C3D_ImmDrawEnd();
}

View navView(const Navigation& n,bool map,float strength) {
    View v{};
    float radius=map ? n.zoom/(.5f+.5f*n.appear()) : 17.82f;
    float a=n.yaw()*float(M_PI/2);
    v.nx=sinf(a);
    v.nz=cosf(a);
    v.center=map ? n.center : Vec3{};
    v.pixels=400.f/radius;
    v.halfWidth=radius*.5f;
    v.halfHeight=radius*.3f;
    auto c=v.center;
    float elevation=n.tilt;
    float dy=sinf(elevation)*120,d=cosf(elevation)*120;
    C3D_Mtx proj,view;
    if (map) {
        Mtx_OrthoTilt(&proj,-v.halfWidth,v.halfWidth,-v.halfHeight,v.halfHeight,.1f,260,false);
        Mtx_LookAt(&view,FVec3_New(c.x+d*v.nx,c.y+dy,c.z+d*v.nz),FVec3_New(c.x,c.y,c.z),
                   FVec3_New(0,1,0),false);
    } else {
        float u=n.sheet();
        c=Room::unproject(1,-1.75f*(1-u)*u,1.75f*(1-u)*u,(3.8f+12*u)*u);
        // The FEZ perspective camera starts with a 26.25-unit frustum,
        // a 45 degree field of view and 17.82 units to the pivot.
        d=radius*(1-(6.f/7)*u*u*u)/fmaxf(.001f,n.appear());
        float shift=-strength*.115f*(1-u);
        Mtx_PerspTilt(&proj,float(M_PI/4),400.f/240,.1f,2048,false);
        Mtx_LookAt(&view,FVec3_New(c.x+d*v.nx+shift*v.nz,c.y,c.z+d*v.nz-shift*v.nx),
                   FVec3_New(c.x,c.y,c.z),FVec3_New(0,1,0),false);
        strength=0;
    }
    Mtx_Multiply(&v.matrix,&proj,&view);
    v.zero=Mtx_MultiplyFVecH(&v.matrix,FVec3_New(c.x,c.y,c.z)).z;
    v.depthUnit=proj.r[2].z;
    v.horizontal=proj.r[1].x/v.pixels;
    v.eye=strength*.26f;
    v.limit=2*fabsf(strength);
    return v;
}

void menuPaper(const View& v,const Game& g) {
    float t=g.nav.sheet();
    float angle=g.nav.flip*float(M_PI);
    float co=cosf(angle),si=sinf(angle);
    constexpr float u[]={0,.375f,.625f,1};
    constexpr float x[]={-.7071822f,-.1875f,.1875f,.7071822f};
    constexpr float z[]={.2152594f,0,0,-.2152594f};
    auto corner=[&](unsigned i,float h) {
        return Room::unproject(1,-1.75f*(1-t)+x[i]*co+z[i]*si,1.75f*(1-t)+h,
                               3.8f+12*t+z[i]*co-x[i]*si);
    };
    C3D_TexBind(0,&navResources.atlas);
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    v.apply();
    v.stereo(true);
    for (unsigned j=0;j<3;++j) {
        bool front=v.right(corner(j+1,0))>v.right(corner(j,0));
        auto& image=navResources.tiles[front ? 1 : 3];
        textured(j==1 ? 0xffffffffu : 0xffe6e6e6u);
        C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
        for (unsigned i=0;i<4;++i) {
            unsigned k=j+(i&1);
            vertex(corner(k,i&2 ? -.75f : .75f),
                   (image.x+image.w*(front ? u[k] : 1-u[k]))/1024.f,
                   (image.y+(i&2 ? image.h : 0))/1024.f);
        }
        C3D_ImmDrawEnd();
    }
}

void menuCube(const Game& g,float strength,const View& screen,unsigned eye) {
    if (!g.nav.time) return;
    auto v=navView(g.nav,false,strength);
    if (g.nav.sheet()>=2.f/3) {
        if (g.inventory.maps) menuPaper(v,g);
        return;
    }
    v.stereo(true);
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    C3D_SetBufInfo(&navResources.buffers);
    C3D_TexBind(0,&navResources.atlas);
    textured();
    navResources.model(v.matrix,0);
    for (unsigned face=0;face<2;++face) {
        unsigned count=face ? g.inventory.anti : g.inventory.bits/8;
        for (unsigned i=0;i<count && i<32;++i) {
            unsigned k=i;
            if (k>=14) k+=2;
            if (k>=20) k+=2;
            float x=-4+(34+12*(k%6))/16.f, y=4-(34+12*(k/6))/16.f;
            Vec3 pos=Room::unproject(face?3:0,x,y,3.5f);
            C3D_Mtx m=v.matrix;
            Mtx_Translate(&m,pos.x,pos.y,pos.z,true);
            Mtx_Scale(&m,.5f,.5f,.5f);
            navResources.model(m,face?2:1);
        }
    }
    v.apply();
    if (!g.inventory.anti) cubeFace(3,0,0,4.01f,8,&navResources.tiles[0]);
    if (g.nav.face==1 || g.nav.face==2) {
        const unsigned f=g.nav.face, k=g.nav.selection[f], dim=f==1 ? 3 : 2;
        float pitch=(f==1 ? 28 : 40)/16.f;
        float x=(k%dim-(dim-1)*.5f)*pitch,y=((dim-1)*.5f-k/dim)*pitch;
        float radius=(f==1 ? 12 : 16)/16.f, w=.055f;
        solid(0xffffffff);
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (unsigned i=0;i<4;++i) {
        radius=(f==1 ? 12 : 16)/16.f*(1+.1f*sinf(g.nav.time*5)/(i+1));
        for (int sign=-1;sign<=1;sign+=2) for (unsigned a:quad) {
            float s=(a&1)?radius:-radius,t=(a&2)?radius+w:radius;
            vertex(Room::unproject(f,x+s,y+t*sign,4.02f));
        }
        for (int sign=-1;sign<=1;sign+=2) for (unsigned a:quad) {
            float s=(a&1)?radius+w:-radius-w,t=(a&2)?radius+w:radius;
            vertex(Room::unproject(f,x+t*sign,y+s,4.02f));
        }
        }
        C3D_ImmDrawEnd();
    }
    if (g.nav.paper>0) {
        screen.apply();
        screen.stereo(false);
        C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
        sceneImage.blend(screen,eye,true,bounded(g.nav.sheet()*1.5f));
    }
    if (g.inventory.maps) menuPaper(v,g);
}

// Camera-facing ribbons retain a one-pixel width while turning the map.
// Pack relative to the focus so a close zoom does not snap to whole pixels.
struct MapDraw {
    Vec3 center,right,up;
    float scale;
    unsigned count=0,photos=0,outline=0;
    bool seen[160]{},visible[160]{};

    static Vec3 add(Vec3 a,Vec3 b,float f=1) { return {a.x+f*b.x,a.y+f*b.y,a.z+f*b.z}; }
    static float dot(Vec3 a,Vec3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
    int16_t coord(float f) const { return (int16_t)roundf(fmaxf(-32767,fminf(32767,f*scale))); }
    void put(Vec3 p,unsigned color,int x=0,int y=0) {
        if (count==NavResources::capacity) return;
        auto& dst=navResources.lines[count++];
        dst={coord(p.x-center.x),coord(p.y-center.y),coord(p.z-center.z),64,
             (int16_t)(x*16),(int16_t)(y*16),(uint8_t)color,(uint8_t)(color>>8),(uint8_t)(color>>16),255};
    }
    void line(Vec3 a,Vec3 b,float width,unsigned rgb) {
        Vec3 delta=add(b,a,-1);
        float dx=dot(delta,right),dy=dot(delta,up),len=sqrtf(dx*dx+dy*dy);
        if (len<.0001f) return;
        Vec3 ortho=add(add({},up,dx),right,-dy);
        for (auto k:quad) put(add(k&1 ? b : a,ortho,(k&2 ? 1 : -1)*width*.5f/len),rgb);
    }
    void frame(Vec3 p,float h,float w,unsigned rgb) {
        for (int i=-1;i<=1;i+=2) for (int j=-1;j<=1;j+=2) {
            line(add(p,{-h,i*h,j*h}),add(p,{h,i*h,j*h}),w,rgb);
            line(add(p,{i*h,-h,j*h}),add(p,{i*h,h,j*h}),w,rgb);
            line(add(p,{i*h,j*h,-h}),add(p,{i*h,j*h,h}),w,rgb);
        }
    }
    void link(Vec3 a,Vec3 b,float w,unsigned color) {
        // A straight trunk forks along the axis perpendicular to the shared exit.
        Vec3 d=add(b,a,-1), step{};
        if (fabsf(d.y)>=fmaxf(fabsf(d.x),fabsf(d.z))) step.y=d.y*.5f;
        else if (fabsf(d.x)>fabsf(d.z)) step.x=d.x*.5f;
        else step.z=d.z*.5f;
        auto m=add(a,step),n=add(b,step,-1);
        line(a,m,w,color);
        line(m,n,w,color);
        line(n,b,w,color);
    }
    void cube(const MapNode& n) {
        float h=n.size*.5f;
        for (unsigned face=0;face<6;++face) for (auto k:quad) {
            float x=k&1?h:-h,y=k&2?-h:h;
            Vec3 offset=face<4 ? Room::unproject(face,x,y,h) :
                                  Vec3{x,face==4?h:-h,face==4?-y:y};
            put(add(n.pos,offset),0xffffff,n.x+((k&1)?n.w:0),n.y+((k&2)?n.h:0));
        }
    }
    void icons(const Game& g,const MapNode& n) {
        auto tile=navResources.tiles[2];
        const auto& r=g.levels[n.level];
        unsigned chests=n.chests,locks=n.locks,bits=n.bits,secrets=n.secrets;
        for (unsigned j=0;j<r.info.items;++j) if (g.progress.collected[n.level]&(1u<<j)) {
            if (r.items[j].kind==Chest && chests) --chests;
            if (r.items[j].kind==GoldBit && bits) --bits;
        }
        unsigned solved=unsigned(__builtin_popcount(g.progress.solved[n.level]));
        for (unsigned j=0;j<r.info.portals;++j) {
            const auto& door=r.doors[j];
            if (!(g.progress.unlocked[n.level]&(1u<<j))) continue;
            if (door.key()) locks=locks>door.tiles()?locks-door.tiles():0;
            else if (door.lock) ++solved;
        }
        bool flags[]={n.warp!=0,n.lesser!=0,chests!=0,locks!=0,n.cubes!=0,bits!=0,secrets>solved};
        int y[]={0,16,30,42,60,78,100,120};
        float size=g.nav.zoom/400.f;
        Vec3 p=add(add(n.pos,right,n.size*.57f+size*10),up,n.size*.55f);
        for (unsigned i=0;i<7;++i) {
            if (!flags[i]) continue;
            float h=(y[i+1]-y[i])*.75f;
            for (auto k:quad) {
                Vec3 dest=add(add(p,right,k&1?size*7.5f:-size*7.5f),up,k&2?-h*size:0);
                put(dest,0xffffff,tile.x+((k&1)?20:0),tile.y+y[i+((k&2)?1:0)]);
            }
            p=add(p,up,-(h+1)*size);
        }
    }

    void update(const Game& g) {
        auto& nav=g.nav;
        auto* nodes=g.story.nodes;
        auto n=g.story.nodeCount;
        float angle=nav.yaw()*float(M_PI/2);
        right={cosf(angle),0,-sinf(angle)};
        up={-sinf(angle)*sinf(nav.tilt),cosf(nav.tilt),-cosf(angle)*sinf(nav.tilt)};
        scale=64*24.f/nav.zoom;
        center=nav.center;
        count=0;
        for (unsigned i=0;i<n;++i) visible[i]=seen[i]=g.nodeVisited(i);
        for (unsigned i=1;i<n;++i) {
            auto j=nodes[i].parent;
            if (seen[i] || seen[j]) visible[i]=visible[j]=true;
        }
        for (unsigned i=0;i<n;++i) if (seen[i]) cube(nodes[i]);
        photos=count;
        float width=nav.zoom/400.f;
        for (unsigned i=0;i<n;++i) if (visible[i]) {
            auto& node=nodes[i];
            unsigned j=node.parent;
            if (i && (seen[i] || seen[j])) link(node.pos,nodes[j].pos,width,
                                                  seen[i] && seen[j] ? 0xeeeeee : 0x777777);
            bool focus=i==g.cursor;
            float pulse=focus ? .5f+.5f*cosf(nav.time*4) : 0;
            float h=node.size*.5f+width*(.5f+2*pulse);
            frame(node.pos,h,width*(focus?2:1),g.complete(i) ? 0x40d8ff : seen[i] ? 0xffffff : 0x777777);
        }
        outline=count;
        if (g.cursor<n && seen[g.cursor]) icons(g,nodes[g.cursor]);
        navResources.uploadLines(count);
    }
};
MapDraw mapDraw;

void worldMap(const Game& g,float strength) {
    Navigation n=g.nav;
    n.center={};
    n.zoom=24;
    auto v=navView(n,true,strength);
    v.apply();
    v.stereo(true);
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    C3D_SetBufInfo(&navResources.mapBuffers);
    C3D_TexBind(0,&navResources.atlas);
    textured();
    if (mapDraw.photos) C3D_DrawArrays(GPU_TRIANGLES,0,mapDraw.photos);
    auto* env=C3D_GetTexEnv(0);
    C3D_TexEnvSrc(env,C3D_Both,GPU_PRIMARY_COLOR);
    C3D_TexEnvFunc(env,C3D_Both,GPU_REPLACE);
    if (mapDraw.outline>mapDraw.photos)
        C3D_DrawArrays(GPU_TRIANGLES,mapDraw.photos,mapDraw.outline-mapDraw.photos);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    if (mapDraw.count>mapDraw.outline) {
        textured();
        C3D_DrawArrays(GPU_TRIANGLES,mapDraw.outline,mapDraw.count-mapDraw.outline);
    }
}

void navigation(const View& view,const Game& g,float strength,unsigned eye) {
    view.stereo(false);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    if (g.overlay==Overlay::Map) {
        backdrop(view,g.nav.time,.7f);
        worldMap(g,strength);
    } else {
        sceneImage.blend(view,eye,true,1);
        menuCube(g,strength,view,eye);
    }
    view.apply();
    view.stereo(false);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    sceneImage.blend(view,eye,false,1-g.nav.appear());
    if (g.speech()) dialogue(view,g);
    else if (g.overlay!=Overlay::Map) {
        C3D_TexBind(0,&speechTex);
        textured();
        uiStrip(view,0,0,400,240,0,0,400,240);
        if (inventoryTitle!=Label::None) drawScroll(view,g.nav.caption,inventoryScroll,menuStars);
    }
}
