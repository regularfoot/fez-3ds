// The menu and the floating prizes share the same source models. Keep
// their meshes available even if the last shard arrived in another room.
void prizeModel(const View& v,Vec3 center,unsigned part,float yaw,float opacity=1,
                const CubePose* pose=nullptr,const Game::Appearance* effect=nullptr) {
    C3D_Mtx spin=v.matrix;
    Mtx_Translate(&spin,center.x,center.y,center.z,true);
    if (pose) orient(spin,*pose);
    else {
        Mtx_RotateY(&spin,yaw,true);
        if (part==1 || part==2 || part==5) {
            Mtx_RotateX(&spin,-.9553166181f,true);
            Mtx_RotateY(&spin,-.7853981634f,true);
        }
    }
    C3D_SetBufInfo(&navResources.buffers);
    C3D_TexBind(0,&navResources.atlas);
    texturedOpacity(opacity);
    if (effect)
        drawAppearance(v,effect->age,!effect->incoming(),part,navResources.atlas,
                       [&]() { navResources.model(spin,part); });
    else navResources.model(spin,part);
    v.apply();
}

// Three folds, each with a separate front and back image. Rotate the
// whole sheet around Y after orienting it along the isometric diagonal.
void foldedMap(const View& v,Vec3 center,float yaw,unsigned map) {
    const float c=cosf(yaw),s=sinf(yaw);
    auto transform=[&](float x,float y,float z) {
        float a=(x-z)*.70710678f,b=(2*y-x-z)*.40824829f,d=(x+y+z)*.57735027f;
        return Vec3{center.x+c*a+s*d,center.y+b,center.z-s*a+c*d};
    };
    constexpr float u[]={0,.375f,.625f,1};
    constexpr float z[]={.7071822f,.1875f,-.1875f,-.7071822f};
    constexpr float x[]={.2152594f,0,0,-.2152594f};
    C3D_TexBind(0,&navResources.atlas);
    for (unsigned j=0;j<3;++j) {
        Vec3 a=transform(x[j],.75f,z[j]), b=transform(x[j+1],.75f,z[j+1]);
        Vec3 d=transform(x[j],-.75f,z[j]);
        const float signedArea=(v.right(b)-v.right(a))*(d.y-a.y)-(b.y-a.y)*(v.right(d)-v.right(a));
        const bool front=signedArea<0;
        auto image=navResources.page(map,front);
        textured(j==1 ? 0xffffffffu : 0xffe6e6e6u);
        C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
        for (unsigned i=0;i<4;++i) {
            unsigned k=j+(i&1);
            vertex(transform(x[k],i&2 ? -.75f : .75f,z[k]),
                   (image.x+image.w*(front ? u[k] : 1-u[k]))/1024.f,
                   (image.y+(i&2 ? image.h : 0))/1024.f);
        }
        C3D_ImmDrawEnd();
    }
}

void prizeStar(const View& v,Vec3 center,float time,float intensity,bool rays) {
    if (intensity<=0) return;
    float radius=v.halfWidth*(.55f-.05f*sinf(time*5))*intensity;
    center.x-=.5f*v.nx;
    center.z-=.5f*v.nz;
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
    // The source star has unit-length points. The flare is a unit-wide
    // quad, so its radius under the same scale is half the ray length.
    if (rays) {
        UnlitPass unlit;
        normalBlend();
        solid(0xffffffff);
        auto* env=C3D_GetTexEnv(0);
        C3D_TexEnvSrc(env,C3D_Both,GPU_PRIMARY_COLOR);
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (int i=0;i<8;++i) {
            for (int j=0;j<3;++j) {
                float angle=(i+.5f*(j-1))*float(M_PI/4)-time;
                Vec3 p=center;
                if (j) {
                    p.x+=v.nz*2*radius*sinf(angle);
                    p.z-=v.nx*2*radius*sinf(angle);
                    p.y+=2*radius*cosf(angle);
                }
                C3D_ImmSendAttrib(p.x*64,p.y*64,p.z*64,64);
                C3D_ImmSendAttrib(0,0,0,1);
                C3D_ImmSendAttrib(255,255,j ? 77 : 255,j ? 0 : intensity*178);
            }
        }
        C3D_ImmDrawEnd();
    }
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE,GPU_ONE,GPU_ZERO);
    C3D_TexBind(0,&navResources.atlas);
    const auto& f=navResources.tiles[4];
    Vec3 base=center;
    base.y-=radius;
    texturedOpacity(intensity/3);
    billboard(v,1024,Frame{f.x,f.y,f.w,f.h,0},base,radius,false,2*radius,2*radius);
    normalBlend();
}

// SplitCollectorEffect offsets the lattice along the six world axes.
// A seventh copy draws the unshifted edges. Each copy contains the
// outer box and the eight half-size boxes with different opacity.
// The map and ELDERS are disjoint from this pass, so all three can
// share one linear vertex stream. Submit the same stream for both eyes.
struct ShardStream {
    static constexpr unsigned MaxWire=7*9*12*4;
    static constexpr unsigned MaxTrail=(ShardFlight::Capacity-1)*6*4;
    static_assert(MaxWire+8*MaxTrail<=NavResources::riftStart);
    static_assert(MaxWire+8*MaxTrail<=StarField::MaxQuads*4);
    unsigned used=0,first[9]{};
    Vec3 origin{};
    void add(Vec3 p,u32 color) {
        navResources.lines[used++]={shardCoordinate(p.x-origin.x),shardCoordinate(p.y-origin.y),shardCoordinate(p.z-origin.z),
            256,0,0,u8(color),u8(color>>8),u8(color>>16),u8(color>>24)};
    }
    void edge(const View& v,Vec3 a,Vec3 b,u32 color) {
        float x=v.right(b)-v.right(a),y=b.y-a.y;
        float k=.25f/(v.pixels*fmaxf(.0001f,sqrtf(x*x+y*y)));
        for (unsigned q=0;q<4;++q) {
            Vec3 p=q&1 ? b : a;
            float w=q&2 ? k : -k;
            add({p.x-v.nz*w*y,p.y+w*x,p.z+v.nx*w*y},color);
        }
    }
    void box(const View& v,const CubePose& pose,Vec3 p,float half,u32 color) {
        Vec3 corners[8];
        for (int i=0;i<8;++i) {
            corners[i]=pose.point(p,{i&1 ? half : -half,i&2 ? half : -half,i&4 ? half : -half});
            for (int d=1;d<=4;d*=2) if (i&d) edge(v,corners[i^d],corners[i],color);
        }
    }
    void receiver(const View& v,const Game& g,const CubePose& pose,float opacity) {
        const auto& c=g.collector;
        Vec3 p=g.collectorPos();
        float s=.5f*fabsf(sinf(c.angle))/g.zoom();
        float varying=.05f+.2f*fabsf(cosf(3*c.angle));
        const Vec3 axes[]={{s,0,0},{-s,0,0},{0,s,0},{0,-s,0},{0,0,s},{0,0,-s},{}};
        auto water=g.room().info.liquid;
        u32 rgb=water==Lava ? 0x0000ffu : water==Sewer ? 0x94e8d7u : 0xffffffu;
        for (int i=0;i<7;++i) {
            Vec3 offset=axes[i],center={p.x+offset.x,p.y+offset.y,p.z+offset.z};
            float fade=opacity*(i==6 ? 1 : varying);
            box(v,pose,center,.5f,(u32(255*fade+.5f)<<24)|rgb);
            for (unsigned j=0;j<8;++j)
                box(v,pose,pose.slot(center,j),.25f,(u32(255*fade*.125f+.5f)<<24)|rgb);
        }
    }
    void trail(const ShardFlight& b,unsigned water,float opacity) {
        const Vec3 color=water==Lava ? Vec3{254,1,0} :
                         water==Sewer ? Vec3{215,232,148} : Vec3{255,230,96};
        // Six vertices per cross-section. The head follows the spline
        // itself, before the final rotating slot offset is applied.
        constexpr float sn[]={0,.8660254f,.8660254f,0,-.8660254f,-.8660254f};
        constexpr float cs[]={1,.5f,-.5f,-1,-.5f,.5f};
        Vec3 curve[2][6];
        u32 tint[2];
        for (unsigned i=0;i<b.rings;++i) {
            const auto& r=b.trail[i];
            unsigned a=i&1,prev=a^1;
            float scale=opacity*b.intensity(i);
            tint[a]=0xff000000|u32(color.x*scale)|(u32(color.y*scale)<<8)|(u32(color.z*scale)<<16);
            for (int j=0;j<6;++j) {
                curve[a][j]={r.at.x+sn[j]*r.x.x+cs[j]*r.y.x,
                             r.at.y+sn[j]*r.x.y+cs[j]*r.y.y,
                             r.at.z+sn[j]*r.x.z+cs[j]*r.y.z};
            }
            if (!i) continue;
            for (int j=0;j<6;++j) {
                int k=(j+1)%6;
                add(curve[prev][j],tint[prev]);
                add(curve[a][j],tint[a]);
                add(curve[prev][k],tint[prev]);
                add(curve[a][k],tint[a]);
            }
        }
    }
    void prepare(const View& v,const Game& g,const CubePose& pose,float opacity) {
        origin=v.center;
        used=0;
        if (opacity>.001f) receiver(v,g,pose,opacity);
        first[0]=used;
        for (unsigned i=0;i<g.collector.flying;++i) {
            trail(g.collector.flight[i],g.room().info.liquid,1-g.fade);
            first[i+1]=used;
        }
        navResources.uploadLines(used);
    }
    void draw(const View& v,unsigned flying) const {
        if (!used) return;
        UnlitPass unlit;
        C3D_Mtx m=v.matrix;
        Mtx_Translate(&m,origin.x,origin.y,origin.z,true);
        for (auto& row:m.r) row=FVec4_Scale(row,.25f);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&m);
        C3D_SetBufInfo(&navResources.mapBuffers);
        solid(0xffffffff);
        C3D_TexEnvSrc(C3D_GetTexEnv(0),C3D_Both,GPU_PRIMARY_COLOR);
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
        // The shared index buffer expands every four corners to 012,213.
        // Keep the triangle order for the blended wire and stencil pass.
        auto drawQuads=[](unsigned start,unsigned count) {
            C3D_DrawElements(GPU_TRIANGLES,count/4*6,C3D_UNSIGNED_SHORT,
                             navResources.starIndices+start/4*6);
        };
        if (first[0]) drawQuads(0,first[0]);
        if (!flying) return;
        constexpr u8 mark=16;
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ONE,GPU_ONE,GPU_ZERO);
        for (unsigned i=0;i<flying;++i) {
            unsigned count=first[i+1]-first[i];
            if (!count) continue;
            // Each covered pixel receives one contribution per trail,
            // even where the front and back faces of the tube overlap.
            C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
            if (stencilAvailable()) {
                C3D_StencilTest(true,GPU_NOTEQUAL,mark,mark,mark);
                C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_REPLACE);
            }
            drawQuads(first[i],count);
            if (stencilAvailable() && i+1<flying) {
                C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITEMASK(0));
                C3D_StencilTest(true,GPU_ALWAYS,0,mark,mark);
                drawQuads(first[i],count);
            }
        }
        if (stencilAvailable()) {
            C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
            C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_KEEP);
        }
        normalBlend();
    }
};
ShardStream shards;

void flyingBits(const View& v,const Game& g,unsigned eye) {
    const auto& c=g.collector;
    if (!c.flying && (c.hiddenFor>=2 || !(g.receivedBits()%8))) return;
    float opacity=c.opacity()*(1-g.fade);
    Vec3 center=g.collectorPos();
    CubePose pose=CubePose::receiver(c.angle);
    if (!eye) shards.prepare(v,g,pose,opacity);
    // Give the pieces their own depth range in front of the scenery.
    // Apply it after the shader calculated the normal stereo disparity.
    C3D_DepthMap(true,-.0625f,.9375f);
    unsigned placed=g.receivedBits()%8;
    CubePose moving[8];
    Vec3 to[8];
    for (unsigned i=0;i<c.flying;++i) {
        const auto& flight=c.flight[i];
        Vec3 p=flight.rings ? flight.trail[flight.rings-1].at : flight.origin;
        moving[i]=pose.approach(flight.step());
        to[i]=mix(p,pose.slot(p,flight.slot),flight.step());
    }
    // Resolve front faces before blending the translucent, filled cells.
    for (int pass=0;pass<2;++pass) {
        C3D_DepthTest(true,GPU_GEQUAL,pass ? GPU_WRITE_COLOR : GPU_WRITE_DEPTH);
        if (opacity>.001f) for (unsigned i=0;i<placed;++i)
            prizeModel(v,pose.slot(center,i),4,0,opacity,&pose);
        for (unsigned i=0;i<c.flying;++i) prizeModel(v,to[i],4,0,1-g.fade,&moving[i]);
    }
    shards.draw(v,c.flying);
    C3D_DepthMap(true,-1,0);
    v.apply();
}

// The four trails expand together, with successively faster decay of
// their local scale. Their origin follows the bobbing trile in both eyes.
void bitChime(const View& v,const Game& g) {
    const auto& c=g.collector;
    if (c.shining<0 || unsigned(c.shining)>=g.room().info.items) return;
    auto p=g.floatingItem(unsigned(c.shining));
    float r=c.radius(),fade=bounded(1-r/40);
    if (r<.001f || r>=40 || fabsf(v.right(p))>v.halfWidth+r || fabsf(p.y-v.center.y)>v.halfHeight+r) return;
    float alpha=fade*fade*(1-.65f*g.sun.night())*(1-.7f*g.sun.dawn())*(1-.7f*g.sun.dusk());
    float ticks=1+(7-c.untilChime)/Tick;
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE,GPU_ONE,GPU_ZERO);
    constexpr float drags[]={1.002f,1.006f,1.012f,1.018f};
    for (float drag:drags) {
        float s=.70710678f*r*powf(drag,-ticks);
        Vec3 points[]={{p.x,p.y+s,p.z}, {p.x+v.nz*s,p.y,p.z-v.nx*s},
                       {p.x,p.y-s,p.z}, {p.x-v.nz*s,p.y,p.z+v.nx*s}};
        solid((unsigned(alpha*255+.5f)<<24)|0x00ffffu);
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (int j=0;j<4;++j) strip(v,points[j],points[(j+1)&3],1/v.pixels);
        C3D_ImmDrawEnd();
        alpha/=3;
    }
    normalBlend();
}

void drawPrizes(const View& v,const Game& g,unsigned eye) {
    const auto& room=g.room();
    if (g.fade>=1) return;
    for (unsigned i=0;i<room.info.items;++i) {
        const auto& item=room.items[i];
        const auto& show=g.puzzle.exhibits[i];
        if ((!g.available(i) && !show.incoming()) || (item.kind!=TreasureMap && item.kind!=HeartPiece)) continue;
        auto p=show.incoming() ? g.puzzle.positions[i] : g.floatingItem(i);
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
        if (item.kind==TreasureMap) foldedMap(v,p,-2*g.collector.time,item.variant);
        else prizeModel(v,p,5,show.incoming()?0:2*g.collector.time,1,nullptr,
                         show.incoming() ? &show : nullptr);
    }
    if (g.puzzle.bonus && !(g.presenting() && g.acquired==room.info.items)) {
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
        const auto& show=g.puzzle.exhibits[16];
        prizeModel(v,g.puzzle.bonusPos,2,show.incoming()?0:2*g.collector.time,1,nullptr,
                   show.incoming() ? &show : nullptr);
    }
    if (g.effect==Reward::Chest && g.lidStep()>.5f) {
        const auto& item=room.items[g.acquired];
        Vec3 p=g.effectPos;
        p.y+=4*(g.lidStep()-.5f)-.125f;
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
        float yaw=-2*(g.effectTime-1);
        if (item.actor()==TreasureMap) foldedMap(v,p,yaw,item.variant);
        if (item.artifact()) artifactModel(v,p,item.actor()-NumberCube,yaw);
    }
    bitChime(v,g);
    flyingBits(v,g,eye);
    if (g.presenting()) {
        auto p=g.effectPos;
        float t=2.4f+g.effectTime,s=g.lidStep();
        v.stereo(false);
        if (g.effect==Reward::Map) { p.x+=.5f*v.nx; p.z+=.5f*v.nz; }
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
        if (g.effect==Reward::Map) foldedMap(v,p,g.rewardSpin,room.items[g.acquired].variant);
        else {
            // SpinningTreasuresHost still owns the bob. OpenTreasure
            // replaces the yaw only after the release point of the lid.
            if (g.assembling)
                p.y+=.1f*sinf(g.collector.time*float(M_PI));
            else p=g.floatingItem(g.acquired);
            float u=(1-s)*2;
            float speed=1+4*u*u;
            float yaw=s>.5f ? -t*speed : 2*(g.assembling ? g.effectTime : g.collector.time);
            prizeModel(v,p,g.effect==Reward::Cube ? 1 : g.effect==Reward::Anti ? 2 : g.effect==Reward::Heart ? 5 : 3,yaw);
        }
        prizeStar(v,p,t,bounded((s-.95f)*20),g.effect!=Reward::Key);
        v.stereo(true);
    }
    v.apply();
}

// BitDoorState updates the original fullbright planes independently from
// terrain lighting. Normal cubes fill the first slots, then anti-cubes.
void drawGateLights(const View& v,const Game& g,Mesh& mesh) {
    const auto& room=g.room();
    if (g.passage.glow>0 && g.passage.door>=0) {
        const auto& d=room.doors[g.passage.door];
        const auto& tex=navResources.tiles[13];
        Vec3 front=Room::unproject(d.side,0,0,1);
        if (v.nx*front.x+v.nz*front.z>0) {
            C3D_TexBind(0,&navResources.atlas);
            C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
            texturedOpacity(g.passage.glow*(1-g.fade));
            C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
            for (unsigned k=0;k<4;++k) {
                unsigned u=k&1 ? tex.w : 0,t=k&2 ? tex.h : 0;
                float x=d.center()+(float(u)-.5f*tex.w)/16;
                float y=d.bottom+1+room.offsets[d.motion()]+(.5f*tex.h-float(t))/16;
                Vec3 p=Room::unproject(d.side,x,y,d.gateDepth()+1.f/2.03125f);
                vertex(p,(tex.x+u)/1024.f,(tex.y+t)/1024.f);
            }
            C3D_ImmDrawEnd();
            C3D_TexBind(0,&mesh.texture(room));
        }
    }
    if (g.location==AreaCodeMachine) {
        Vec3 at=room.sprites[room.display].pos;
        const auto& tex=navResources.tiles[10];
        C3D_TexBind(0,&navResources.atlas);
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
        for (unsigned side=0;side<4;++side) {
            auto n=Room::unproject(side,0,0,1);
            if (!v.perspective && n.x*v.nx+n.z*v.nz<=0) continue;
            for (unsigned j=0;j<36;++j) {
                float light=g.panel.lamps[j].light*(1-g.fade);
                if (light<=0) continue;
                texturedOpacity(light);
                C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
                for (unsigned k=0;k<4;++k) {
                    unsigned u=k&1 ? tex.w : 0,t=k&2 ? tex.h : 0;
                    float x=(.5f*(j%6)-1.25f)+(float(u)-.5f*tex.w)/16;
                    float y=(35.f-8*(j/6)+.5f*tex.h-float(t))/16;
                    Vec3 p=Room::unproject(side,x,y,1.5f);
                    vertex({p.x+at.x,p.y+at.y,p.z+at.z},(tex.x+u)/1024.f,(tex.y+t)/1024.f);
                }
                C3D_ImmDrawEnd();
            }
        }
        C3D_TexBind(0,&mesh.texture(room));
    }
    if (!g.doorCubes()) return;
    for (unsigned i=0;i<room.info.portals;++i) {
        const auto& d=room.doors[i];
        if (!d.gate() || g.unlocked(i) || g.gates[i].close<=0) continue;
        Vec3 shift=g.gateOffset(i);
        Vec3 front=Room::unproject(d.side,0,0,1);
        if (v.nx*front.x+v.nz*front.z<=0) continue;
        C3D_TexBind(0,&navResources.atlas);
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
        unsigned first=d.lock==64 ? 10 : d.lock==32 ? 8 : 6;
        for (unsigned j=0;j<d.lock && j<g.doorCubes();++j) {
            float opacity=g.gates[i].light(j,d.lock)*(1-g.fade);
            if (opacity<=0) break;
            auto& tex=navResources.tiles[first+(j>=g.awardedGold())];
            Vec3 mark=GateState::marker(j,d.lock);
            texturedOpacity(opacity);
            C3D_ImmDrawBegin(GPU_TRIANGLE_STRIP);
            for (unsigned k=0;k<4;++k) {
                unsigned u=k&1 ? tex.w : 0,t=k&2 ? tex.h : 0;
                float x=d.center()+mark.x+(float(u)-.5f*tex.w)/16;
                float y=d.bottom+2+mark.y+(.5f*tex.h-float(t))/16;
                Vec3 p=Room::unproject(d.side,x,y,d.gateDepth()+mark.z);
                vertex({p.x+shift.x,p.y+shift.y,p.z+shift.z},(tex.x+u)/1024.f,(tex.y+t)/1024.f);
            }
            C3D_ImmDrawEnd();
        }
        C3D_TexBind(0,&mesh.texture(room));
    }
}
