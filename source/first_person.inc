static View throughGlasses(View v,const Game& g,float strength) {
    auto& s=g.sight;
    v.center=mix(s.origin,g.sightPoint(),s.blend);
    float angle=g.drawAngle()*float(M_PI/2)+s.yaw;
    v.nx=sinf(angle);
    v.nz=cosf(angle);
    v.mask=0xff;
    v.perspective=true;
    // The projected width stays continuous as the camera dollies from
    // the normal view to 0.1 units behind the player's eyes.
    float fov=glasses_view::VerticalFov*s.blend;
    float tangent=tanf(fov*.5f);
    float d=.1f+v.halfHeight*(1-s.blend)/tangent;
    float near=fmaxf(.25f,.25f+d-2*v.halfWidth);
    float far=fmaxf(499.75f,d+near);
    C3D_Mtx projection,view;
    // Rectilinear view into the actual eye target. Keep the two optical
    // axes parallel throughout the transition to the first-person view.
    Mtx_PerspTilt(&projection,fov,400.f/240,near,far,false);
    // Signed LCD pixels per eye at infinity and at the near plane.
    // Interpolate in inverse distance so each triangle stays projective.
    const auto offset=glasses_view::Disparity::make(strength,s.blend,v.frontGain,v.backGain);
    const float horizon=offset.farPixels*v.horizontal;
    const float foreground=offset.nearPixels*v.horizontal;
    projection.r[1].z-=horizon*projection.r[3].z;
    projection.r[1].w+=(foreground+horizon)*near;
    auto c=v.center;
    float radius=cosf(s.pitch)*d;
    auto& eye=v.eyePosition;
    eye={c.x+radius*v.nx,c.y+sinf(s.pitch)*d,c.z+radius*v.nz};
    Mtx_LookAt(&view,FVec3_New(eye.x,eye.y,eye.z),
               FVec3_New(c.x,c.y,c.z),FVec3_New(0,1,0),false);
    Mtx_Multiply(&v.matrix,&projection,&view);
    // Fade the platforming parallax out over the same camera move.
    v.zero=d;
    v.eye*=(1-s.blend)*d;
    v.limit*=1-s.blend;
    v.sharedWidth=offset.sharedWidth(v.horizontal,v.limit);
    v.depthUnit=1;
    return v;
}

