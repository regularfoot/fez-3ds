#pragma once
#include "panel.hpp"
#include "startup.hpp"

namespace fez::light {
// Each compiled vertical face begins with a horizontal edge from left
// to right. Its sign determines the FEZ directional key (+Z,+X,-Z,-X).
// This is computed once on room load, never once per view or frame.
struct Basis {
    uint8_t front=255,back=153,left=77;
    void constant(const Header& h) {
        auto level=[&](float key) {
            return uint8_t(255*bounded(h.diffuse*(h.ambient+(1-h.ambient)*key))+.5f);
        };
        front=level(1); back=level(.6f); left=level(.3f);
    }
};
// The runtime rotates a batch about its authored pivot in Y, X, Z
// matrix order. Applying that matrix to a direction omits translation.
inline Vec3 rotateFace(unsigned mask,Vec3 a) {
    Vec3 n{(mask&2) ? 1.f : (mask&8) ? -1.f : 0,0,(mask&1) ? 1.f : (mask&4) ? -1.f : 0};
    if (a.z) n={n.x*cosf(a.z),n.x*sinf(a.z),n.z};
    if (a.x) {
        float c=cosf(a.x),s=sinf(a.x);
        n={n.x,c*n.y-s*n.z,s*n.y+c*n.z};
    }
    if (a.y) {
        float c=cosf(a.y),s=sinf(a.y);
        n={c*n.x+s*n.z,n.y,c*n.z-s*n.x};
    }
    return n;
}
inline float faceKey(Vec3 n) {
    return bounded(bounded(n.x+n.y+n.z)-.6f*fminf(0,n.z)-.3f*fminf(0,n.x));
}
inline uint32_t lerpRgb(uint32_t from,uint32_t to,float key) {
    auto channel=[&](unsigned shift) {
        float x=(from>>shift)&255,y=(to>>shift)&255;
        return uint32_t(x+(y-x)*key+.5f)<<shift;
    };
    return channel(0)|channel(8)|channel(16)|0xff000000u;
}
inline void orient(Vertex* v,unsigned quads,Basis basis={}) {
    for (unsigned i=0;i<quads;++i,v+=4) {
        uint8_t shade=v[1].x<v[0].x ? basis.back : v[1].z>v[0].z ? basis.left : basis.front;
        for (unsigned j=0;j<4;++j) v[j].r=v[j].g=v[j].b=shade;
    }
}
inline Vec3 ambient(float base,Vec3 fog,float night,bool foliage) {
    Vec3 white{1,1,1},light{base,base,base};
    light=mix(light,foliage ? mix(fog,white,.5f) : white,.5f*night);
    return mix(light,fog,23.f/160);
}
// The cloud pass removes ambient, modulates the light that's left and
// adds ambient back. A dark face at midnight may receive no direct light.
inline float shadow(float ambient,float diffuse,float key) {
    float incident=diffuse*(ambient+(1-ambient)*key);
    return incident>ambient ? (incident-ambient)/incident : 0;
}
inline Vec3 shadow(Vec3 ambient,Vec3 diffuse,unsigned side) {
    float k=side==2 ? .6f : side==3 ? .3f : 1;
    return {shadow(ambient.x,diffuse.x,k),shadow(ambient.y,diffuse.y,k),
            shadow(ambient.z,diffuse.z,k)};
}
inline Vec3 snap(Vec3 p) {
    return {roundf(p.x*16)/16,roundf(p.y*16)/16,roundf(p.z*16)/16};
}

inline Vec3 anchor(const Game& g) {
    const auto& player=g.player;
    Vec3 p=player.pos;
    if (player.clip==PullCorner) {
        // The player position already includes the climb. Interpolate the
        // light between its endpoints instead of adding a second ascent.
        float t=bounded(player.timer/g.room().length(player.clip));
        p=mix(player.hoistFrom,player.hoistTo,t*(2-t));
    }
    p.y+=Player::Height*.5f;
    return snap(p);
}

// A 16-block square covers the player's eight-block light and the nearby
// companion. Only changes to their relative offset require a texture upload.
struct Stamp {
    int dx=0,dy=0,size=0;
    unsigned pitch=16;
    bool same(const Stamp& b) const { return dx==b.dx && dy==b.dy && size==b.size && pitch==b.pitch; }
    static unsigned offset(unsigned x,unsigned y) {
        return Canvas::offset(x,y)-(y/8)*2048;
    }
    void write(uint8_t* pixels,const startup::Lights& lights) const {
        memset(pixels,0,256*256);
        // Sample the original dither at LCD pixel centres. The AA resolve
        // must not filter away half of a bright dot at fractional zoom.
        unsigned width=8*(pitch>=16 && pitch<=32 ? pitch : 16);
        unsigned margin=(256-width)/2;
        uint8_t sample[256];
        for (unsigned x=0;x<width;++x) sample[x]=(2*x+1)*64/width;
        for (unsigned y=0;y<width;++y) for (unsigned x=0;x<width;++x)
            if (lights.lit(sample[x],sample[y])) pixels[offset(margin+x,margin+y)]=255;
        if (size<=0 || size>128) return;
        for (int j=0;j<size;++j) {
            unsigned y=128+dy-size/2+j;
            if (y>=256) continue;
            unsigned v=(2*j+1)*64/size;
            for (int i=0;i<size;++i) {
                unsigned x=128+dx-size/2+i;
                if (x<256 && lights.lit((2*i+1)*64/size,v)) pixels[offset(x,y)]=255;
            }
        }
    }
};

// Match GomezEffect's five source swatches for the current area. Source
// texels are RGBA packed most significant byte first. Select on the
// unfiltered channels and preserve alpha for ledges and hidden silhouettes.
enum class PlayerPalette : uint8_t { Normal, Sewer, Lava, Cmy };
inline PlayerPalette playerPalette(const Room& room) {
    if (room.info.liquid==Sewer) return PlayerPalette::Sewer;
    if (room.info.liquid==Lava) return PlayerPalette::Lava;
    return room.cmy() ? PlayerPalette::Cmy : PlayerPalette::Normal;
}

inline uint32_t playerColor(uint32_t color,PlayerPalette palette) {
    if (palette==PlayerPalette::Normal) return color;
    // Black, red, yellow, gray, white. Order matches PlayerPalette above.
    static constexpr uint32_t swaps[][5]={
        {0x204631,0x527f39,0xaec440,0x527f39,0xd7e894},
        {0x000000,0x9e0005,0xd00100,0x650100,0xfe0100},
        {0x000000,0xee008d,0xffff00,0xffffff,0xffffff},
    };
    unsigned r=color>>24, g=(color>>16)&255, b=(color>>8)&255;
    unsigned swatch=r<128 ? 0 : g<128 ? 1 : b<128 ? 2 : r<192 ? 3 : 4;
    return (swaps[unsigned(palette)-1][swatch]<<8)|(color&255);
}
} // namespace fez::light
