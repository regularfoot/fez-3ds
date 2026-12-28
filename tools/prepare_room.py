"""Compile the player's own FEZ house and village into indexed 3DS levels."""
import math
import struct
import mechanisms
import quantum

from fez_content import Record, check
import village
import world
import glasses_rows
import dialogue
import levels
import packed
import vistas
from lighting import Lighting, ShadowMasks

import gomez
# Stable trace labels are shared with the host framebuffer checks.
CLIPS=tuple(asset+("_nohat" if name in ("Wakeup","EnterDoor","ExitDoor","Hoist","Corner",
    "PullCorner","RunTurn","AirPanic","OverLadder","Lower","LowerCorner","Die") else "")
    for name,asset in gomez.CLIPS)
LEVEL = "levels/gomez_house_2d"
SCENES = levels.SCENES

def rotate(q, v):
    """XNA quaternion, with exact right angles for a pixel-aligned model."""
    x, y, z, w = q
    a, b, c = v
    dx, dy, dz = 2*(y*c-z*b), 2*(z*a-x*c), 2*(x*b-y*a)
    result = a+w*dx+y*dz-z*dy, b+w*dy+z*dx-x*dz, c+w*dz+x*dy-y*dx
    return tuple(round(t*16)/16 if abs(t*16-round(t*16)) < .001 else t for t in result)


def trile_rotation(phi):
    angle = (phi - 2) * math.pi / 4
    return 0, math.sin(angle), 0, math.cos(angle)


class Atlas:
    """Pack only rectangles referenced by the room, including a one-texel gutter."""
    def __init__(self, size=512):
        self.size = size
        self.items = {}
        self.origins = {}
        self.pixels = bytearray(size * size * 4)

    def add(self, key, texture, kind, mesh=None, rect=None):
        if key in self.items:
            return
        x, y, w, h = rect or (0, 0, texture.w, texture.h)
        if mesh:
            us = [round(v[4] * w) for v in mesh.vertices]
            vs = [round(v[5] * h) for v in mesh.vertices]
            x, y = min(us), min(vs)
            w, h = max(us) - x, max(vs) - y
        check(x >= 0 and y >= 0 and x+w <= texture.w and y+h <= texture.h and w and h, key)
        self.items[key] = (texture, kind, x, y, w, h)

    def pack(self, priority=()):
        # A skyline leaves room for small sprites alongside the large boot
        # image and the cloud masks without allocating another 1024² texture.
        height = [0]*self.size
        # Place QUANTUM's gutterless top/bottom islands last so the
        # padded rectangles still form complete rows in a 1024² page.
        def order(key):
            _,kind,_,_,w,h = self.items[key]
            return key not in priority, kind == "cap", -h, -w, key
        for key in sorted(self.items, key=order):
            tex, kind, x, y, w, h = self.items[key]
            pad = 0 if kind == "cap" else 1
            width, height_px = w+2*pad, h+2*pad
            if width>self.size and self.size==512:
                return self.grow(priority)
            check(width <= self.size, f"oversized texture {key}")
            top, left = min((max(height[i:i+width]), i) for i in range(self.size-width+1)
                            if not i or height[i] != height[i-1])
            if top+height_px>self.size and self.size==512:
                return self.grow(priority)
            check(top+height_px <= self.size, f"atlas full at {key} ({top}+{height_px})")
            height[left:left+width] = [top+height_px]*width
            self.origins[key] = left+pad-x, top+pad-y
            for j in range(-pad, h+pad):
                sy = y+min(h-1, max(j, 0))
                for i in range(-pad, w+pad):
                    sx = x+min(w-1, max(i, 0))
                    p = (sy*tex.w+sx)*4
                    r, g, b, a = tex.pixels[p:p+4]
                    if kind in ("mesh","cap"):
                        # Mesh alpha stores emission. It is not coverage.
                        a = 255
                    elif kind == "nohat" and r > g+40:
                        # The opening level's SetFezVisible(false) hides the red hat and tassel.
                        a = 0
                    elif kind == "cloud":
                        # CloudsEffect uses coverage. The per-layer opacity and
                        # ambient factor change at runtime, once per frame.
                        r, g, b = 255, 255, 255
                    dst = ((top+j+pad)*self.size + left+i+pad)*4
                    self.pixels[dst:dst+4] = bytes((a, b, g, r))

    def grow(self, priority=()):
        self.size=1024
        self.origins.clear()
        self.pixels=bytearray(self.size*self.size*4)
        self.pack(priority)

    def uv(self, key, u, v):
        ox, oy = self.origins[key]
        tex = self.items[key][0]
        return (ox+u*tex.w)/self.size, (oy+v*tex.h)/self.size

    def tiled(self):
        # GPU_RGBA8 in 8x8 Morton tiles. Both the data and the UVs start at row zero.
        offsets = [((i & 1) | ((i & 4) >> 1) | ((i & 16) >> 2)) for i in range(64)]
        tile = [(offsets[i] + offsets[i >> 1]*self.size)*4 for i in range(64)]
        data = bytearray()
        for y in range(0, self.size, 8):
            for x in range(0, self.size, 8):
                start = (y*self.size+x)*4
                for pos in tile:
                    p = start + pos
                    data.extend(self.pixels[p:p+4])
        return data


class Scene:
    def __init__(self, atlas, lighting):
        self.atlas = atlas
        self.lighting = lighting
        self.vertices = []
        self.indices = []

    def vertex(self, pos, u, v, normal, lit=True):
        light = self.lighting.sample(pos,normal) if lit else (255,)*4
        self.vertices.append((*pos, u, v, *light))

    def add(self, key, mesh, position, rotation, scale=(1, 1, 1), lit=True):
        start = len(self.vertices)
        for x, y, z, normal, u, v in mesh.vertices:
            p = rotate(rotation, (x*scale[0], y*scale[1], z*scale[2]))
            xyz = tuple(a+b for a, b in zip(position, p))
            self.vertex(xyz, *self.atlas.uv(key, u, v), rotate(rotation,village.NORMALS[normal]),lit)
        self.indices.extend(start+i for i in mesh.indices)

    def batch(self, start, begin, tag, mask=255):
        check(begin//world.PAGE==(len(self.vertices)-1)//world.PAGE,"object spans two GPU pages")
        page = begin//world.PAGE
        if page:
            for i in range(start,len(self.indices)):
                self.indices[i] -= page*world.PAGE
        coords = list(zip(*self.vertices[begin:]))[:3]
        return (*map(min,coords), *map(max,coords),start,len(self.indices)-start,page,mask,tag)

    def standalone(self, tag, key, mesh, obj=None):
        remain = world.PAGE-len(self.vertices)%world.PAGE
        if remain<len(mesh.vertices):
            self.vertices.extend([self.vertices[-1]]*remain)
        start,begin = len(self.indices),len(self.vertices)
        if obj:
            self.add(key,mesh,obj.position,obj.rotation,obj.scale)
        else:
            self.add(key,mesh,(0,0,0),(0,0,0,1),lit=False)
            if levels.HEART<=tag<levels.HEART+8:
                # The temple shader needs normals after each fragment
                # tumbles. Keep the texture's original emission channel.
                for i,v in enumerate(mesh.vertices,begin):
                    normal=village.NORMALS[v[3]]
                    self.vertices[i]=(*self.vertices[i][:5],*(128+127*c for c in normal),255)
            if tag == levels.GOLD:
                # The Unstable trile shader lights the positive diagonal.
                # Its spatial term is constant per vertex, so PICA only
                # needs to multiply by the animated sine and add the atlas.
                for i in range(begin,len(self.vertices)):
                    p = self.vertices[i][:5]
                    weight = round(255 * min(1, max(0, sum(p[:3]) * .5)))
                    self.vertices[i] = (*p, weight, weight, weight, 255)
        return self.batch(start,begin,tag,255 if obj else 0)

    def plane(self, item):
        x, y = (t / 2 for t in item.size[:2])
        vertices = [(-x, y, 0, 5, 0, 0), (x, y, 0, 5, 1, 0),
                    (-x, -y, 0, 5, 0, 1), (x, -y, 0, 5, 1, 1)]
        quad = Record(vertices=vertices, indices=(0, 1, 2, 1, 2, 3))
        self.add(item.name, quad, item.position, item.rotation, item.scale)
        nx, _, nz = rotate(item.rotation, (0, 0, 1))
        return nx, nz


class Animations:
    def __init__(self, content, atlas, opening=False):
        self.content, self.atlas = content, atlas
        self.indices = {}
        self.sky_atlas = None
        self.planes = []
        self.profiles = []
        self.giant = False
        self.horizon = None
        self.entries = []
        self.dimensions = {}
        self.images = {}
        self.add("other textures/thought_glyphs/up")
        if opening:
            for name in ("reboot/hat", "capsule", "reboot/boot"):
                self.still(name, self.content.open("other textures/" + name).texture(), "sprite")

    def add(self, path, kind="sprite"):
        key = path.lower()
        if kind == "nohat":
            key += ":nohat"
        if key not in self.indices:
            anim = self.content.open(path).animation()
            # XNB sheets are power-of-two and often repeat frames. Pack the
            # exact rectangles once; keep the durations of every repeated cel.
            tex = anim.texture
            for f in anim.frames:
                x, y, w, h = f.rect
                bits = b"".join(tex.pixels[(j*tex.w+x)*4:(j*tex.w+x+w)*4] for j in range(y,y+h))
                token = kind, w, h, bits
                if token not in self.images:
                    image = "cel-" + str(len(self.images))
                    self.images[token] = image
                    self.atlas.add(image, Record(w=w, h=h, pixels=bits), kind)
                f.image = self.images[token]
                f.rect = (0, 0, w, h)
            self.indices[key] = len(self.entries)
            self.dimensions[self.indices[key]] = (anim.fw/16., anim.fh/16.)
            self.entries.append((key, anim.frames))
        return self.indices[key]

    def still(self, key, texture, kind, rect=None):
        self.atlas.add(key, texture, kind, rect=rect)
        frame = Record(rect=rect or (0, 0, texture.w, texture.h), seconds=1)
        self.entries.append((key, [frame]))
        return len(self.entries)-1

    def tables(self):
        frames, clips = [], []
        for key, sequence in self.entries:
            clips.append((len(frames), len(sequence)))
            for frame in sequence:
                where = self.sky_atlas if self.sky_atlas and key in self.sky_atlas.origins else self.atlas
                ax, ay = where.origins[getattr(frame, "image", key)]
                x, y, w, h = frame.rect
                # AnimationTiming substitutes a tenth of a second for a
                # zero authored duration (notably the sewer flows).
                frames.append((ax+x, ay+y, w, h, frame.seconds or .1))
        return clips, frames

    def split_sky(self):
        # A dense foreground can coexist with four 256-square sky layers.
        # The sky draws in its own pass and never needs a texture change
        # between layers. The extra page is present only for these scenes.
        page=self.sky_atlas=Atlas(512)
        keys=[k for k in self.atlas.items if k.startswith("layer:")]
        check(0<len(keys)<=4,"sky layer count")
        for i,k in enumerate(keys):
            tex,kind,x,y,w,h=self.atlas.items.pop(k)
            check(w<=256 and h<=256 and not x and not y,"sky layer extent")
            x,y=i%2*256,i//2*256
            page.origins[k]=(x,y)
            for j in range(h):
                p=((j+y)*512+x)*4
                line=tex.pixels[j*w*4:(j+1)*w*4]
                for c in range(4):
                    page.pixels[p+c:p+4*w:4]=line[3-c::4]


def write_waterfall(content,file):
    # The six authored sequences have the same three RGBA colours and
    # 3072 texels per frame. Two bits per texel preserve them losslessly.
    # Only the current pair needs to be expanded into linear memory.
    palette={}
    pixels=bytearray()
    ofs=[(i&1)|((i&4)>>1)|((i&16)>>2) for i in range(64)]
    for splash in (False,True):
        prefix="background planes/water_giant"+("_splash" if splash else "")
        w,h,period=(128,24,.11) if splash else (96,32,.05)
        for suffix,count in (("",16),("_opening",64),("_open",16)):
            key=prefix+suffix if splash or suffix else prefix+"_flow"
            anim=content.open(key).animation()
            check(len(anim.frames)==count*(1 if splash else 2),key+": frame count")
            tex=anim.texture
            positions=[(ofs[i]+ofs[i>>1]*tex.w)*4 for i in range(64)]
            for frame in anim.frames:
                x,y,fw,fh=frame.rect
                check((fw,fh)==(w,h) and abs(frame.seconds-period)<.00001,key+": frame timing")
                for ty in range(y,y+h,8):
                    for tx in range(x,x+w,8):
                        start=(ty*tex.w+tx)*4
                        byte=0
                        for i,j in enumerate(positions):
                            rgba=tex.pixels[start+j:start+j+4]
                            index=palette.setdefault(rgba,len(palette))
                            check(index<4,key+": number of colours")
                            byte|=index<<((i&3)*2)
                            if i%4==3:
                                pixels.append(byte)
                                byte=0
    check(len(pixels)==288*768,"waterfall data")
    file.write(b"".join(k[::-1] for k in palette).ljust(16,b"\0"))
    file.write(pixels)


def save(output, data, scene, animations, projection, focus, spawn,
         walls=(), parts=(), sprites=()):
    atlas = scene.atlas
    level,location = data.level,data.id
    link = data.links[0] if data.links else Record(source=0,name=level.name,target=0,
                                                  left=0,right=0,bottom=0,top=0,depth=0)
    clips, frames = animations.tables()
    if animations.horizon:
        data.flags |= 8192
    platforms, climbs, ranges = projection
    index_count = len(scene.indices) - 6*len(walls)
    check(len(scene.vertices) <= world.PAGE*16 and len(platforms) <= 98304,
          f"{level.name}: mesh {len(scene.vertices)}, supports {len(platforms)}")
    check(len(clips)<=128 and len(frames)<=2048 and len(parts)<=3072 and
          len(sprites)<=128 and len(climbs)<=256 and len(walls)<=64 and
          len(data.items)<=16 and len(data.secrets)<=4 and len(data.motion)<=8 and len(data.tunnels)<=16,
          f"{level.name}: runtime limit ({len(parts)} batches, {len(clips)} clips, {len(frames)} frames)")
    name = SCENES[location]
    texture = name+"-atlas.bin" if location else "atlas.bin"
    with (output / (name + ".bin")).open("wb") as f:
        f.write(struct.pack("<4s14I12f6I2f2I5f", b"F3DD", atlas.size, len(scene.vertices), index_count,
                            len(platforms), len(clips), len(frames), len(walls), len(parts),
                            len(climbs), len(sprites), location, link.source, levels.NAMES.index(link.name),
                            link.target,*focus,*spawn,link.left,link.right,link.bottom,link.top,link.depth,
                            level.size[1],data.flags | len(animations.profiles)<<16,data.front,len(data.links),len(data.items),
                            len(data.motion),len(data.secrets),level.ambient,level.diffuse,len(data.tunnels),
                            level.liquid,level.height,level.size[0],level.size[2],*data.pan))
        for fmt, records in (("4I", ranges), ("2f", walls), ("4f4Bf2H", platforms), ("2I", clips),
                             ("4Hf", frames), ("6f5I", parts), ("5fI", climbs), ("5I6f", sprites),
                             ("6I5f",data.portals()),("3I3f",data.items),("4I22f",data.motion),
                             ("6fIHH16B",data.secrets),("6fI",data.tunnels)):
            pack = struct.Struct("<"+fmt).pack
            for record in records:
                f.write(pack(*record))
        for crypt in data.crypt_doors():
            f.write(struct.pack("<6I5f",*crypt))
        if data.flyover:
            f.write(struct.pack("<3f",*data.flyover))
        if data.warp:
            f.write(struct.pack("<3fI",*data.warp))
        if animations.horizon:
            f.write(struct.pack("<2I10f",*animations.horizon))
        if level.weather[1]:
            f.write(struct.pack("<I",len(data.roofs)))
            for roof in data.roofs:
                f.write(struct.pack("<3h2B",*roof))
        quads = getattr(scene,"quad_indices",0)
        f.write(struct.pack("<II",quads,len(data.beams)))
        for beam in data.beams:
            f.write(struct.pack("<I9f",*beam))
        f.write(struct.pack("<II",len(animations.planes),int(animations.giant)))
        for plane in animations.planes:
            f.write(struct.pack("<I4f",*plane))
        if animations.giant:
            write_waterfall(animations.content,f)
        for profile in animations.profiles:
            f.write(struct.pack("<14BHf",*profile))
        f.write(struct.pack("<III",len(data.bodies),len(data.shapes),len(data.actions)))
        for fmt,records in ((mechanisms.BODY,data.bodies),(mechanisms.SHAPE,data.shapes),
                            (mechanisms.EVENT,data.actions),(mechanisms.REGION,data.regions)):
            pack=struct.Struct("<"+fmt).pack
            for record in records:
                f.write(pack(*record))
        metadata=f.tell()
        vcrc,icrc=packed.mesh(f,scene,quads)
    with (output/texture).open("wb") as file:
        tcrc=packed.write(file,atlas.tiled())
        scrc=packed.write(file,animations.sky_atlas.tiled()) if animations.sky_atlas else 0
        if level.quantum:
            scene.quantum.write(file)
    return dict(level=level.name, trile_set=level.tileset, triles=len(level.triles), props=len(level.arts),
                planes=len(level.planes), focus=focus, spawn=spawn, platforms=len(platforms),zoom=data.zoom,
                vertices=len(scene.vertices), triangles=len(scene.indices)//3, frames=len(frames),
                metadata=metadata,crc=[vcrc,icrc,tcrc,scrc],
                atlas=atlas.size, batches=len(parts), climbs=len(climbs), npcs=len(level.npcs),
                projections=ranges, doors=[vars(d) for d in data.links], items=data.items,
                moves=data.motion, bodies=data.bodies, shapes=len(data.shapes), actions=data.actions, tunnels=data.tunnels, clips=[k for k, _ in animations.entries],
                scripts=[dict(id=i, actions=[a.operation for a in s.actions])
                         for i, s in level.scripts.items()])


def spawn(level):
    if level.name=="OCTOHEAHEDRON":
        return level.arts[0].position
    if level.name=="HEX_REBUILD":
        return (0.,0.,0.)
    if level.start not in level.triles:
        # Some interiors are only entered via a volume and have an unused
        # starting trile. Fall back to the actual return door for a reset.
        return midpoint_for_door(level)
    x, y, z = level.triles[level.start].position
    return x+.5, y+1, z+.5


def midpoint_for_door(level):
    doors = levels.links(level)[0]
    if not doors:
        return tuple(v*.5 for v in level.size)
    door = doors[0]
    return world.project(-door.side,((door.left+door.right)*.5,door.bottom,door.depth))


def rain_roofs(level, tileset):
    """Exposed trile tops, in 1/32 units. Preserve partial tiles and offsets."""
    for (x,y,z), tile in level.triles.items():
        model=tileset.tiles[tile.id]
        if (model.immaterial or model.actor in (1,15) or
                (model.mesh and not model.mesh.indices and model.faces[5]==2)):
            continue
        above=level.triles.get((x,y+1,z))
        if above and not tileset.tiles[above.id].immaterial:
            continue
        rotation=trile_rotation(tile.phi)
        sx,sy,sz=map(abs,rotate(rotation,model.size))
        ox,oy,oz=rotate(rotation,model.offset)
        tx,ty,tz=tile.position
        yield (round((tx+.5+ox*.5)*32),round((ty+.5+(oy+sy)*.5)*32),
               round((tz+.5+oz*.5)*32),round(sx*16),round(sz*16))


def make_level(content, output, level, tileset, views=None):
    data = levels.Layout(level, tileset, rotate, trile_rotation)
    mechanisms.extract(content,data,tileset,rotate,trile_rotation)
    if views is not None:
        views.level(content,level,tileset,data)
    if level.weather[1]:
        data.roofs=list(rain_roofs(level,tileset))
        check(0<len(data.roofs)<=8192,"rain contact surfaces")
    start = spawn(level)
    atlas = Atlas(1024 if data.outside else 512)
    opening = level.name == "VILLAGEVILLE_2D"
    ceremony = level.name=="ELDERS"
    animations = Animations(content, atlas, opening or ceremony)
    sprites = village.decorations(content,level,animations,data.outside,data.group_motion)
    # Effect sprites belong to the same texture page and timing table as
    # the room, including the repeated cels of the explosion and geyser.
    actors={row[0] for row in data.bodies}
    if actors.intersection({6,16,17,18}):
        seq=animations.add("background planes/bombexplosion")
        flare=animations.still("bomb/flare",content.open("background planes/flare").texture(),"sprite")
        sprites.append((6,seq,flare,seq,15,0,0,0,0,0,0))
    if 49 in actors:
        top=animations.add("background planes/sewer/sewer_geyser_top")
        tile=animations.add("background planes/sewer/sewer_geyser_tile")
        sprites.append((6,top,tile,top,16,0,0,0,0,0,0))
    if level.name=="CODE_MACHINE":
        a=next(a for a in level.arts.values() if a.name=="CODE_MACHINE_AAO")
        size=content.open("art objects/"+a.name).art().size
        sprites.append((6,0,0,0,24,*a.position,*size))
    if level.name=="TELESCOPE":
        scope=next(a for a in level.arts.values() if a.name=="TELESCOPEAO")
        pivot=next(i for i,row in enumerate(data.bodies) if row[0]==35 and row[2]==scope.group)
        def field(name):
            key="other textures/telescope/telescope_"+name
            tex=content.open(key).texture()
            check((tex.w,tex.h)==(256,256),key)
            if name.startswith("stars_"):
                # The two binary frames differ by one white texel. At a
                # 160-pixel field of view, nearest can skip both points.
                # Preserve the brightest source star in each LCD pixel.
                pixels=bytearray(160*160*4)
                for y in range(256):
                    target=(2*y+1)*160//512*160
                    for x in range(256):
                        src=4*(y*256+x)
                        dst=4*(target+(2*x+1)*160//512)
                        if tex.pixels[src]>pixels[dst] or not pixels[dst+3]:
                            pixels[dst:dst+4]=tex.pixels[src:src+4]
                tex=Record(w=160,h=160,pixels=pixels)
            return animations.still(key,tex,"sprite")
        # In the source the stencil rejects just the one-texel border.
        # Check that fact at import, so the GPU can clip by rectangle.
        mask=content.open("other textures/telescope/telescope_mask").texture()
        check((mask.w,mask.h)==(256,256) and all(
            a==(255 if i%256 in (0,255) or i//256 in (0,255) else 0)
            for i,a in enumerate(mask.pixels[3::4])),"telescope aperture")
        a,b,c=(field("stars_"+name) for name in "abc")
        zero,one,pause=(field("stars_d_"+name) for name in ("0","1","pause"))
        vignette=field("vignette")
        sprites.extend(((6,a,b,c,21,*scope.position,pivot,0,0),
                        (6,zero,one,pause,22,0,0,0,0,0,0),
                        (6,vignette,vignette,vignette,23,0,0,0,0,0,0)))
    if level.name=="DRUM":
        halo=animations.still("drum/flare",content.open("background planes/flare").texture(),"sprite")
        sprites.append((6,halo,halo,halo,20,0,0,0,0,0,0))
    if level.name in ("STARGATE","PYRAMID","HEX_REBUILD","TEMPLE_OF_LOVE"):
        flare=animations.still("fx/whiteflare",content.open("other textures/flare_alpha").texture(),"sprite")
        ray=animations.still("fx/endray",content.open("other textures/smooth_ray").texture(),"sprite")
        portal=flare
        if level.name=="STARGATE":
            portal=animations.still("fx/pyramid",content.open("other textures/warp/pyramid").texture(),"sprite")
        sprites.append((6,flare,ray,portal,19,0,0,0,0,0,0))
    data.beams = []
    for plane in level.planes.values():
        if plane.lightmap:
            check(plane.billboard and plane.overbright and not plane.animated and
                  plane.opacity==1 and plane.color==(255,255,255,255), level.name+": lightmap")
            texture=content.open("background planes/"+plane.name).texture()
            clip=animations.still("light/"+plane.name,texture,"sprite")
            data.beams.append((clip,*plane.position,*plane.rotation,
                               *(s*d for s,d in zip(plane.scale,plane.size[:2]))))
    templates = []
    articulated = []
    if data.warp:
        for i,k in enumerate(("black_hole/stars","rgb_gradient"),12):
            seq=animations.still("warp/"+k,content.open("other textures/"+k).texture(),"sprite")
            sprites.append((6,seq,seq,seq,i,0,0,0,0,0,0))
        dust=content.open("background planes/dust_particle").texture()
        seq=animations.still("warp/dust",dust,"sprite")
        sprites.append((6,seq,seq,seq,14,0,0,0,0,0,0))
    if any(levels.LID<=tag<64 for tag,_ in data.full_mesh):
        for i,k in enumerate(("gradient_down","flare"),10):
            seq=animations.still("chest/"+k,content.open("background planes/"+k).texture(),"sprite")
            sprites.append((6,seq,seq,seq,i,0,0,0,0,0,0))
    for tag,obj in data.full_mesh:
        model = content.open("art objects/"+obj.name).art()
        if obj.name not in atlas.items:
            atlas.add(obj.name,model.texture,"mesh",model.mesh)
        articulated.append((tag,obj.name,model.mesh,obj))
    if ceremony:
        data.template(tileset,4,levels.GOLD)
        data.template(tileset,23,levels.CUBE)
        hexa = next(obj for obj in level.arts.values() if obj.name == "NEW_HEXAO")
        start = (hexa.position[0],start[1],hexa.position[2])
        for tag,name in ((levels.HEX,hexa.name),(levels.HAT,"TINY_CHAPEAUAO")):
            model = content.open("art objects/" + name).art()
            atlas.add(name, model.texture, "mesh",model.mesh)
            templates.append((tag, name, model.mesh))
    if level.name=="HEX_REBUILD":
        name="NEW_HEXAO"
        model=content.open("art objects/"+name).art()
        atlas.add(name,model.texture,"mesh",model.mesh)
        templates.append((levels.HEX,name,model.mesh))
    if level.name=="TEMPLE_OF_LOVE":
        # TempleOfLoveHost uses eight independent models per heart piece.
        # Their vertex averages are the axes of the animated fragments.
        for j,i in enumerate((244,245,251,246,247,248,249,250)):
            mesh=tileset.tiles[i].mesh
            check(len(mesh.vertices)==24 and len(mesh.indices)==36,"heart trile")
            key="love-"+str(i)
            atlas.add(key,tileset.texture,"heart",mesh)
            templates.append((levels.HEART+j,key,mesh))
        # After the secret reboot the fountain, water and all attached
        # planes disappear. The level contains no unrelated scenery planes.
        check(all(p.actor in (46,47) or "water" in p.name or "fountain" in p.name or
                  p.attached is not None for p in level.planes.values()),"temple planes")
    for tag,i in sorted(data.templates.items()):
        mesh = tileset.tiles[i].mesh
        key = "dynamic-"+str(i)
        atlas.add(key,tileset.texture,"mesh",mesh)
        templates.append((tag,key,mesh))
    scene = Scene(atlas,Lighting(data,tileset))
    walls,stats = [],{}
    if data.outside:
        if level.quantum:
            scene.quantum = quantum.Palette(data,tileset,atlas)
        visible, stats = world.compile_mesh(content, level, tileset, rotate, trile_rotation, data, atlas)
        if sum((w+2)*(h+2) for *_,w,h in atlas.items.values())>atlas.size**2:
            animations.split_sky()
            data.flags|=32
        atlas.pack()
        parts = world.batches(scene, visible, level.name in glasses_rows.ROWS)
        scene.quad_indices=len(scene.indices)
        focus = level.paths[0].segments[-1].destination if opening else data.anchor() or (start[0],start[1]+1.5,start[2])
    else:
        focus = data.anchor() or start
        props, queue = {}, []
        for tile in world.blocks(level):
            mesh = tileset.tiles[tile.id].mesh
            if mesh.indices and data.tile.get(id(tile),0)>=0:
                atlas.add(str(tile.id),tileset.texture,"mesh",mesh)
                queue.append((data.tile.get(id(tile),0),str(tile.id),mesh,tuple(v+.5 for v in tile.position),
                              trile_rotation(tile.phi),(1,1,1)))
        for obj in level.arts.values():
            if data.art.get(id(obj),0)<0:
                continue
            if obj.name not in props:
                art = content.open("art objects/" + obj.name).art()
                props[obj.name] = art
                atlas.add(obj.name,art.texture,"mesh",art.mesh)
            queue.append((data.art.get(id(obj),0),obj.name,props[obj.name].mesh,
                          obj.position,obj.rotation,obj.scale))
        for wall in level.planes.values():
            check(not wall.animated and not wall.lightmap, "unsupported wall")
            atlas.add(wall.name,content.open("background planes/"+wall.name).texture(),"wall")
        atlas.pack()
        parts = []
        for tag in sorted({q[0] for q in queue}):
            index,begin = len(scene.indices),len(scene.vertices)
            for t,*args in queue:
                if tag!=t:
                    continue
                count=len(args[1].vertices)
                check(count<=world.PAGE,"oversized model")
                if len(scene.vertices)+count>(begin//world.PAGE+1)*world.PAGE:
                    if len(scene.indices)>index:
                        parts.append(scene.batch(index,begin,tag))
                    padding=(-len(scene.vertices))%world.PAGE
                    scene.vertices.extend([scene.vertices[-1]]*padding)
                    index,begin = len(scene.indices),len(scene.vertices)
                scene.add(*args)
            if len(scene.indices)>index:
                parts.append(scene.batch(index,begin,tag))
    for entry in articulated+templates:
        parts.append(scene.standalone(*entry))
    if not data.outside:
        walls = [scene.plane(item) for item in level.planes.values()]
        check(not walls or len(scene.vertices)<=world.PAGE,level.name+": walls exceed first page")
    proj = world.projections(level,tileset,rotate,trile_rotation,data)
    if level.name=="OCTOHEAHEDRON":
        focus=start
    result = save(output,data,scene,animations,proj,focus,start,walls,parts,sprites)
    return {**result, **stats}


def make_scene(content, output, progress=lambda message: None, extra_language=None):
    import languages
    progress("Reading language tables...")
    prepared = languages.prepare(content, extra_language)
    scenes = {"format":"F3DD","gomez":gomez.build(content,output)}
    masks=ShadowMasks()
    distant=vistas.Vistas()
    import perspective
    sets, villages = {}, []
    startup=[]
    with perspective.Bundle(output/perspective.FILE) as views:
        for i,name in enumerate(levels.NAMES):
            progress(f"Scene {i+1:2}/{len(levels.NAMES)}   {name}")
            level = content.open("levels/"+name).level()
            masks.add(content,level)
            distant.add(level)
            if level.tileset not in sets:
                sets[level.tileset] = content.open("trile sets/"+level.tileset).trile_set()
            scenes[SCENES[i] if i else "house"] = make_level(content,output,level,sets[level.tileset],views)
            startup.append((SCENES[i],scenes[SCENES[i] if i else "house"]["metadata"],level.halo,level.flags[0]))
            if name in ("VILLAGEVILLE_2D","VILLAGEVILLE_3D"):
                villages.append(level)

    progress("Converting fonts, dialogue, maps and interface...")
    masks.write(output)
    distant.write(content,output)
    packed.startup(output,content,startup)
    primary, _, fonts = prepared
    font = fonts[primary]
    zu = content.open("fonts/zuish").font()
    events = []
    scenes["story"] = dialogue.compile_story(content, font, zu, *villages, output, events)
    import presentation
    presentation.build(content,font,zu,output)
    progress("Preparing language choices...")
    languages.build(content, prepared, zu, events, output, progress)

    return scenes
