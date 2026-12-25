void texturedOpacity(float amount,u32 rgb=0xffffff) {
    textured((rgb&0xffffff)|(unsigned(255*bounded(amount))<<24));
    auto* env=C3D_GetTexEnv(0);
    C3D_TexEnvSrc(env,C3D_Alpha,GPU_TEXTURE0,GPU_CONSTANT);
    C3D_TexEnvFunc(env,C3D_Alpha,GPU_MODULATE);
    C3D_AlphaTest(true,GPU_GREATER,0);
}

void strip(const View& v,Vec3 a,Vec3 b,float width) {
    float x=v.right(b)-v.right(a),y=b.y-a.y;
    float w=width*.5f/fmaxf(.0001f,sqrtf(x*x+y*y));
    for (unsigned k:quad) {
        Vec3 p=k&1 ? b : a;
        float r=k&2 ? w : -w;
        vertex({p.x-v.nz*r*y,p.y+r*x,p.z+v.nx*r*y});
    }
}

void warp(const View& v,const Game& g) {
    // All three representations coincide at the handoff. A unit cube
    // viewed down its body diagonal has a regular six-edge silhouette.
    float t=g.actTime;
    Vec3 c=g.gem();
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    auto point=[&](float x,float y,float z=0.f) {
        return Vec3{c.x+x*v.nz+z*v.nx,c.y+y,c.z-x*v.nx+z*v.nz};
    };
    auto ring=[&](float scale,float opacity) {
        if (opacity<=.001f || scale<=0) return;
        float x=scale*2.828427125f,y=scale*1.154700538f;
        Vec3 edges[]={point(0,3*y),point(x,y),point(x,-y),point(0,-3*y),point(-x,-y),point(-x,y)};
        solid(0xffffffu|(unsigned(255*bounded(opacity))<<24));
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (int k=0;k<6;++k) strip(v,edges[k],edges[(k+1)%6],1/v.pixels);
        C3D_ImmDrawEnd();
    };
    float appear=bounded(t/3);
    appear=appear*(1.75f-.75f*appear);
    float wire=bounded((t-3)/5);
    wire=wire*wire*wire;
    float fill=bounded((t-8)/4);
    if (t<8) ring(4-3*appear,appear*(1-wire));
    if (t<14.75f) for (float scale:g.ritual.waves) if (scale>1) {
        float a=(scale-1)*.25f;
        ring(scale,1-a*a);
    }
    if (wire<=0) return;
    auto q=CubePose::receiver(g.ritual.phi);
    Vec3 corners[8];
    for (unsigned i=0;i<8;++i) {
        auto p=q.rotate({i&1 ? 2.f:-2.f,i&2 ? 2.f:-2.f,i&4 ? 2.f:-2.f});
        corners[i]=point(p.x,p.y,p.z);
    }
    if (fill<1) {
        solid(0xffffffu|(unsigned(255*wire*(1-fill))<<24));
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (unsigned i=0;i<8;++i)
            for (unsigned k=1;k<=4;k*=2)
                if (!(i&k)) strip(v,corners[i],corners[i|k],1/v.pixels);
        C3D_ImmDrawEnd();
    }
    float light=bounded((t-22.25f)/1.75f);
    if (light>0) {
        const auto& f=g.room().frame(g.room().sprites[1].idle,0);
        const float span=light*light*light*light*512;
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE,GPU_ONE,GPU_ZERO);
        unsigned previous=0;
        for (unsigned i=0;i<128;++i) {
            float k=i ? span/i : 10;
            if (k<.015625f) break;
            unsigned alpha=unsigned(64*bounded(k));
            if (alpha!=previous) {
                if (previous) C3D_ImmDrawEnd();
                previous=alpha;
                texturedOpacity(alpha/255.f);
                C3D_ImmDrawBegin(GPU_TRIANGLES);
            }
            float a=noise01(i+1101)*float(M_PI*2),s=sinf(a),b=cosf(a);
            float length=.75f*fminf(k*k,50),half=.00375f*fminf(k*k,100);
            for (unsigned j:quad) {
                float dx=j&1 ? length : 0,dy=(j&2 ? half:-half)*(j&1 ? 1:.1f);
                vertex(point(b*dx+s*dy,s*dx-b*dy),
                       (f.x+(j&1 ? f.w:0))/float(g.room().info.atlas),
                       (f.y+(j&2 ? f.h:0))/float(g.room().info.atlas));
            }
        }
        if (previous) C3D_ImmDrawEnd();
        normalBlend();
    }
    if (fill<=0) return;
    float emissive=.5f*(fill+light*light*light);
    Vec3 axes[]={{1,0,0},{0,1,0},{0,0,1}};
    for (unsigned axis=0;axis<3;++axis) {
        auto n=q.rotate(axes[axis]);
        unsigned start=n.z>=0 ? (1u<<axis) : 0;
        float lighting=.44f+.22f*fabsf(n.z)+(n.z<0 ? -1:1)*(.22f*n.y-.13f*n.x);
        unsigned shade=unsigned(255*bounded(lighting+emissive));
        solid((unsigned(fill*255)<<24)|shade*0x10101u);
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (unsigned k:quad)
            vertex(corners[start | ((k&1)<<((axis+1)%3)) | ((k>>1)<<((axis+2)%3))]);
        C3D_ImmDrawEnd();
    }
    const auto& flare=g.room().frame(g.room().sprites[0].idle,0);
    float size=16*fill+20*light*light*light;
    texturedOpacity(t<22.25f ? fill*.5f : .75f+.25f*light*light*light);
    Vec3 base=c;
    base.y-=size*.5f;
    billboard(v,g.room().info.atlas,flare,base,size*.5f,false,size,size);
}

// EldersHexahedron.DrawBeamWithMask. The beam is five units behind
// Gomez. Its narrow, unlit notch follows the feet during levitation.
// Both gradients are sampled with the edge padding from the source XNB.
void hexaBeam(const View& v,const Game& g) {
    if (g.act<Act::Beam || g.act>Act::Burst || (g.act==Act::Burst && g.actTime>.25f)) return;
    const auto& r=g.room();
    const auto& h=g.ritual;
    const float t=g.actTime;
    bool masked=g.act<Act::BeamGrow;
    float width=Ceremony::beamWidth,height=h.beamHeight,alpha=h.beamOpacity,mid=h.beamOrigin;
    if (g.act==Act::Disappear) alpha*=g.hexOpacity();
    if (!masked) {
        mid=g.gem().y;
        // BeamGrow leaves the mesh at the wide camera radius. The
        // close-up follows the falling hat without resizing that mesh.
        height=Ceremony::wideRadius;
        width=2;
        alpha=.5f;
        if (g.act==Act::BeamGrow && t<3.5f) {
            float tiny=powf(bounded(t),5), expand=powf(bounded(2*(t-3)),5);
            width=.0625f*tiny+height*expand;
            if (t<=3) height*=1.5f;
            alpha=.6f*tiny+.4f*expand;
        }
    }
    if (!width || alpha<=0) return;
    // The hat, the beam and Gomez share the same world projection.
    auto point=[&](float x,float y,float depth=0) {
        return Vec3{g.story.origin.x+x*v.nz+(depth-5)*v.nx,y,g.story.origin.z-x*v.nx+(depth-5)*v.nz};
    };
    float feet=g.hero().y+Player::Height*.5f+.1875f;
    float notchHeight=feet-Ceremony::beamFloor;
    constexpr float inset=1.f/32;
    constexpr float notchWidth=2*Player::Radius+.21875f;
    bool mask=masked && stencilAvailable();
    constexpr u8 shadow=8;
    if (mask) {
        solid(0);
        C3D_StencilTest(true,GPU_ALWAYS,shadow,shadow,shadow);
        C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_REPLACE);
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITEMASK(0));
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        rect(v,point(inset,feet-.5f*notchHeight),notchWidth,notchHeight);
        C3D_ImmDrawEnd();
        C3D_StencilTest(true,GPU_NOTEQUAL,shadow,shadow,0);
        C3D_StencilOp(GPU_STENCIL_KEEP,GPU_STENCIL_KEEP,GPU_STENCIL_KEEP);
    }
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
    auto& atlas=meshes[1].texture(r);
    C3D_TexSetFilter(&atlas,GPU_LINEAR,GPU_LINEAR);
    C3D_TexBind(0,&atlas);
    for (unsigned i=0;i<(masked ? 1u : 2u);++i) {
        const auto& f=r.frame(r.sprites[10+i].idle,0);
        float w=width*(1+i);
        texturedOpacity(i ? .4f : alpha,0xffb2dd);
        billboard(v,r.info.atlas,f,point(0,mid-height*.5f),w*.5f,false,w,height);
    }
    C3D_TexSetFilter(&atlas,GPU_NEAREST,GPU_NEAREST);
    C3D_TexBind(0,&atlas);
    if (g.act==Act::Matrix && t<13 && h.wordCount) {
        float fade=1-bounded((t-10)/3);
        float center=feet-notchHeight*.5f,ceiling=center+height*.5f;
        // MatrixEffect's preshader maps Material.Diffuse to 0.5 + 0.75*d.
        // With Multiply2X a half-intensity word leaves the beam unchanged.
        float gain=bounded(.5f+.75f*fade*fade);
        textured(0xff000000u+0x10101u*unsigned(255*gain+.5f));
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_DST_COLOR,GPU_SRC_COLOR,GPU_ONE,GPU_ZERO);
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (unsigned i=0;i<h.wordCount;++i) {
            const auto& word=h.words[i];
            const auto& f=r.frame(r.sprites[word.glyph].idle,0);
            float top=center+word.y+f.h/32.f, bottom=top-f.h/16.f;
            float y1=fminf(ceiling,top),y0=fmaxf(Ceremony::beamFloor,bottom);
            if (y1<=y0) continue;
            for (unsigned k:quad) {
                float y=k&2 ? y1 : y0,x=inset-word.x+(k&1 ? f.w : -f.w)/32.f;
                // Each group's local X and Z carry the same displacement.
                // Turning the right-facing mesh -90 degrees maps it to
                // -screen X and +depth, including in the second eye.
                vertex(point(x,y,word.x),(f.x+(k&1 ? f.w : 0))/float(r.info.atlas),
                       (f.y+(top-y)*16)/r.info.atlas);
            }
        }
        C3D_ImmDrawEnd();
        normalBlend();
    }
    if (mask) C3D_StencilTest(false,GPU_ALWAYS,0,255,255);
}

void hatRays(const View& v,const Game& g) {
    if (g.actTime<=.25f || !g.ritual.rayCount) return;
    Vec3 origin=g.hat();
    origin.y-=.0625f;
    origin.x-=v.nx*10;
    origin.z-=v.nz*10;
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
    auto* env=C3D_GetTexEnv(0);
    C3D_TexEnvSrc(env,C3D_Both,GPU_PRIMARY_COLOR);
    C3D_TexEnvFunc(env,C3D_Both,GPU_REPLACE);
    UnlitPass unlit;
    C3D_AlphaTest(false,GPU_ALWAYS,0);
    C3D_ImmDrawBegin(GPU_TRIANGLES);
    for (unsigned i=0;i<g.ritual.rayCount;++i) {
        const auto& beam=g.ritual.rays[i];
        for (int j=0;j<3;++j) {
            float a=beam.angle+(j==1 ? -beam.half : beam.half);
            float x=j ? -cosf(a)*beam.length : 0;
            float y=j ? sinf(a)*beam.length : 0;
            C3D_ImmSendAttrib((origin.x+x*v.nz)*64,(origin.y+y)*64,(origin.z-x*v.nx)*64,64);
            C3D_ImmSendAttrib(0,0,0,1);
            C3D_ImmSendAttrib(j ? 37:241,j ? 22:23,j ? 53:101,beam.opacity*255);
        }
    }
    C3D_ImmDrawEnd();
    textured();
}

void spinRays(const View& v,const Game& g) {
    bool fading=g.act==Act::Shatter && g.actTime<1;
    if ((!fading && g.act!=Act::FirstTurn) || !g.ritual.streakCount) return;
    // The rays retain the last rotation of the solid hexahedron as the
    // explosion camera leaves that view. Do not swivel them with the eye.
    float turn=g.room().side*float(M_PI/2);
    float nx=fading ? sinf(turn) : v.nx,nz=fading ? cosf(turn) : v.nz;
    Vec3 center=g.gem();
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
    C3D_AlphaTest(false,GPU_ALWAYS,0);
    C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ONE,GPU_ONE,GPU_ZERO);
    auto* env=C3D_GetTexEnv(0);
    C3D_TexEnvSrc(env,C3D_Both,GPU_PRIMARY_COLOR);
    C3D_TexEnvFunc(env,C3D_Both,GPU_REPLACE);
    UnlitPass unlit;
    constexpr unsigned indices[]={0,1,2,0,2,5,5,2,3,5,3,4};
    constexpr float height[]={.5f,1,.5f,-.5f,-1,-.5f};
    C3D_ImmDrawBegin(GPU_TRIANGLES);
    for (unsigned i=0;i<g.ritual.streakCount;++i) {
        const auto& ray=g.ritual.streaks[i];
        float cy=cosf(ray.yaw),sy=sinf(ray.yaw);
        float cr=cosf(ray.roll),sr=sinf(ray.roll);
        float brightness=(fading ? 1-g.actTime : bounded(8*ray.age))*255;
        for (auto k:indices) {
            float u=(k==0 || k==5) ? 0 : ray.length;
            float w=height[k]*ray.half;
            float dx=cr*u+sr*w;
            float x=cy*dx,y=cr*w-sr*u,z=-sy*dx;
            Vec3 p={center.x+x*nz+z*nx,center.y+y,center.z-x*nx+z*nz};
            C3D_ImmSendAttrib(p.x*64,p.y*64,p.z*64,64);
            C3D_ImmSendAttrib(0,0,0,1);
            C3D_ImmSendAttrib(brightness,brightness,brightness,255);
        }
    }
    C3D_ImmDrawEnd();
    normalBlend();
    textured();
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
}

void radiance(const View& v,const Game& g) {
    if (g.act==Act::Burst) hatRays(v,g);
    hexaBeam(v,g);
    textured();
}

// Rotate three axes per instance. The two opposite faces use opposite
// normals, and the vertex shader selects a color without splitting draws.
void shardLights(const View& v,const Header& h,CubePose spin,float yaw) {
    auto* palette=C3D_FVUnifWritePtr(GPU_VERTEX_SHADER,faceLightLoc,6);
    float c=cosf(yaw),s=sinf(yaw);
    auto put=[&](unsigned face,Vec3 n) {
        // Base color is lit as on the two large props. CubeShard stores
        // emission in source alpha (zero on its six sides); GoldenCube
        // uses the ordinary non-emissive material. Both have a specular
        // term about the view direction, offset a quarter unit vertically.
        float value=h.diffuse*bounded(h.ambient+(1-h.ambient)*PropFaces::key(n));
        float dot=v.nx*n.x+v.nz*n.z+.25f*n.y;
        float shine=bounded(dot*dot);
        shine*=shine;
        shine*=shine;
        palette[face]=FVec4_New(value,value,value,.5f*shine);
    };
    for (unsigned i=0;i<3;++i) {
        Vec3 n=PropFaces::normal(i);
        n=spin.rotate({n.x*c+n.z*s,n.y,n.z*c-n.x*s});
        n=CubePose::aligned().rotate(n);
        put(i,n);
        put(i+3,{-n.x,-n.y,-n.z});
    }
}

void fragments(const View& v,const Game& game,Mesh& mesh) {
    const auto& r=game.room();
    if (game.act==Act::Shatter) {
        Vec3 p=game.gem();
        C3D_Mtx base=v.matrix;
        Mtx_Translate(&base,p.x,p.y,p.z,true);
        orient(base,CubePose::aligned());
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
        C3D_TexBind(0,&mesh.texture(r));
        textured();
        // Apply the highlight after modulating the texture. Keep texture
        // alpha for the cutout; primary alpha carries only the highlight.
        UnlitPass unlit;
        C3D_TexEnvSrc(C3D_GetTexEnv(0),C3D_RGB,GPU_TEXTURE0,GPU_PRIMARY_COLOR);
        auto* glint=C3D_GetTexEnv(1);
        C3D_TexEnvSrc(glint,C3D_RGB,GPU_PREVIOUS,GPU_PRIMARY_COLOR);
        C3D_TexEnvOpRgb(glint,GPU_TEVOP_RGB_SRC_COLOR,GPU_TEVOP_RGB_SRC_ALPHA);
        C3D_TexEnvFunc(glint,C3D_RGB,GPU_ADD);
        C3D_BoolUnifSet(GPU_VERTEX_SHADER,vertexEffectLoc,true);
        C3D_BoolUnifSet(GPU_VERTEX_SHADER,shardModeLoc,true);
        // Two independent 4 x 4 x 4 groups, one of full cube shards and
        // one of the level's small bits. Spin and spread advance in update.
        for (unsigned index=r.info.batches;index>0;--index) {
            const auto& part=r.batches[index-1];
            if (part.object<GoldMesh) break;
            if (part.object!=CubeMesh && part.object!=GoldMesh) continue;
            bool small=part.object==GoldMesh;
            const u16* list=mesh.at(part.start);
            C3D_SetBufInfo(&mesh.buffers[part.page]);
            for (unsigned i=0;i<64;++i) {
                const auto& shard=game.ritual.shards[i+(small ? 64 : 0)];
                // BakeTransformWithNormal folds the initial translation
                // into each group. Its spin rotates that offset as well.
                float t=shard.speed*game.ritual.faults.steps*.5f;
                float s=sinf(t),d=game.ritual.faults.spread;
                C3D_Mtx m=base;
                Mtx_Translate(&m,d*shard.direction.x,d*shard.direction.y,d*shard.direction.z,true);
                CubePose spin{shard.axis.x*s,shard.axis.y*s,shard.axis.z*s,cosf(t)};
                orient(m,spin);
                shardLights(v,r.info,spin,shard.yaw);
                Mtx_Translate(&m,shard.origin.x,shard.origin.y,shard.origin.z,true);
                Mtx_RotateY(&m,shard.yaw,true);
                C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,matrixLoc,&m);
                C3D_DrawElements(GPU_TRIANGLES,part.count,C3D_UNSIGNED_SHORT,list);
            }
        }
        C3D_BoolUnifSet(GPU_VERTEX_SHADER,shardModeLoc,false);
        C3D_BoolUnifSet(GPU_VERTEX_SHADER,vertexEffectLoc,false);
        textured();
        v.apply();
    } else if (game.ritual.sparkCount) {
        UnlitPass unlit;
        float fade=game.act==Act::Burst ? bounded(1-10*game.actTime) : 1;
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_COLOR);
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ONE,GPU_ONE,GPU_ZERO);
        C3D_TexBind(0,&dustTex);
        solid(0xffffffff);
        C3D_TexEnvSrc(C3D_GetTexEnv(0),C3D_RGB,GPU_TEXTURE0,GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(C3D_GetTexEnv(0),C3D_RGB,GPU_MODULATE);
        C3D_ImmDrawBegin(GPU_TRIANGLES);
        for (unsigned i=0;i<game.ritual.sparkCount;++i) {
            const auto& p=game.ritual.sparks[i];
            if (fabsf(p.pos.y-v.center.y)>v.halfHeight+.125f) continue;
            float gain=255*fade*p.brightness();
            for (unsigned k:quad) {
                float x=(k&1 ? .0625f : -.0625f),y=(k&2 ? .0625f : -.0625f);
                C3D_ImmSendAttrib((p.pos.x+x*v.nz)*64,(p.pos.y+y)*64,(p.pos.z-x*v.nx)*64,64);
                C3D_ImmSendAttrib(k&1 ? 8192 : 0,k&2 ? 0 : 8192,0,1);
                C3D_ImmSendAttrib(p.color.x*gain,p.color.y*gain,p.color.z*gain,255);
            }
        }
        C3D_ImmDrawEnd();
        C3D_TexBind(0,&mesh.texture(r));
        normalBlend();
    }
    textured();
}

void faults(const View& v,const Game& g) {
    float f=g.glitch();
    if (f<=0) return;
    const auto& noise=g.ritual.faults;
    bool finale=g.ending.rebuild();
    // Scale the number of glitch tiles to the LCD coverage of the
    // reconstruction shot. The intro uses its own authored tile list.
    unsigned count=finale ? unsigned(f*75) : noise.active;
    unsigned seed=unsigned(g.clock*24)*1901;
    v.stereo(false);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    C3D_TexBind(0,&glitchTex);
    textured();
    C3D_ImmDrawBegin(GPU_TRIANGLES);
    for (unsigned i=0;i<count;++i) {
        float x,y,w,h,u,z;
        if (finale) {
            x=noise01(i+seed)*416-216; y=noise01(i+seed+991)*256-136;
            w=8+floorf(noise01(i+seed+449)*7)*8; h=8+floorf(noise01(i+seed+781)*3)*8;
            u=floorf(noise01(i+seed+1099)*32)*16; z=floorf(noise01(i+seed+2081)*32)*16;
        } else {
            const auto& b=noise.blocks[i];
            if (b.hidden) continue;
            x=(b.x-27)*8; y=(15-b.y-b.height)*8;
            w=b.width*8; h=b.height*8;
            u=b.u*16; z=b.v*16;
        }
        for (unsigned j:quad) {
            float dx=j&1 ? w : 0,dy=j&2 ? h : 0;
            float texel=finale ? 1.f : 2.f;
            vertex(v.point((x+dx)/v.pixels,(y+dy)/v.pixels,0),
                   (u+dx*texel)/512,(z+(h-dy)*texel)/512);
        }
    }
    C3D_ImmDrawEnd();
}
