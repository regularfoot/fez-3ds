"""Compile the player's own FEZ house and village into indexed 3DS levels."""
import math
import struct

from fez_content import Record, check
import village
import world
import dialogue
import levels
import packed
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
        for key in sorted(self.items, key=lambda k: (k not in priority, -self.items[k][5],
                                                      -self.items[k][4], k)):
            tex, kind, x, y, w, h = self.items[key]
            if w+2>self.size and self.size==512:
                return self.grow(priority)
            check(w+2 <= self.size, f"oversized texture {key}")
            top, left = min((max(height[i:i+w+2]), i) for i in range(self.size-w-1)
                            if not i or height[i] != height[i-1])
            if top+h+2>self.size and self.size==512:
                return self.grow(priority)
            check(top+h+2 <= self.size, f"atlas full at {key} ({top}+{h+2})")
            height[left:left+w+2] = [top+h+2]*(w+2)
            self.origins[key] = left+1-x, top+1-y
            for j in range(-1, h+1):
                sy = y+min(h-1, max(j, 0))
                for i in range(-1, w+1):
                    sx = x+min(w-1, max(i, 0))
                    p = (sy*tex.w+sx)*4
                    r, g, b, a = tex.pixels[p:p+4]
                    if kind == "mesh":
                        # Mesh alpha stores emission. It is not coverage.
                        a = 255
                    elif kind == "nohat" and r > g+40:
                        # The opening level's SetFezVisible(false) hides the red hat and tassel.
                        a = 0
                    elif kind == "cloud":
                        # The sky assets use an alpha mask with black RGB.
                        r, g, b, a = 255, 255, 255, a//3
                    dst = ((top+j+1)*self.size + left+i+1)*4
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
        self.horizon = None
        self.entries = []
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
                frames.append((ax+x, ay+y, w, h, frame.seconds))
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
    check(len(scene.vertices) <= world.PAGE*12 and len(platforms) <= 65536,
          f"{level.name}: mesh {len(scene.vertices)}, supports {len(platforms)}")
    check(len(clips)<=128 and len(frames)<=2048 and len(parts)<=3072 and
          len(sprites)<=128 and len(climbs)<=256 and len(walls)<=64 and
          len(data.items)<=8 and len(data.secrets)<=4 and len(data.motion)<=8 and len(data.tunnels)<=16,
          f"{level.name}: runtime limit ({len(parts)} batches, {len(clips)} clips, {len(frames)} frames)")
    name = SCENES[location]
    texture = name+"-atlas.bin" if location else "atlas.bin"
    with (output / (name + ".bin")).open("wb") as f:
        f.write(struct.pack("<4s14I12f6I2f2I5f", b"F3DA", atlas.size, len(scene.vertices), index_count,
                            len(platforms), len(clips), len(frames), len(walls), len(parts),
                            len(climbs), len(sprites), location, link.source, levels.NAMES.index(link.name),
                            link.target,*focus,*spawn,link.left,link.right,link.bottom,link.top,link.depth,
                            level.size[1],data.flags,data.front,len(data.links),len(data.items),
                            len(data.motion),len(data.secrets),level.ambient,level.diffuse,len(data.tunnels),
                            level.liquid,level.height,level.size[0],level.size[2],*data.pan))
        for fmt, records in (("4I", ranges), ("2f", walls), ("4f4Bf2H", platforms), ("2I", clips),
                             ("4Hf", frames), ("6f5I", parts), ("5fI", climbs), ("5I6f", sprites),
                             ("6I5f",data.portals()),("3I3f",data.items),("3f",data.motion),
                             ("6f2I16B",data.secrets),("6fI",data.tunnels)):
            pack = struct.Struct("<"+fmt).pack
            for record in records:
                f.write(pack(*record))
        if data.flyover:
            f.write(struct.pack("<3f",*data.flyover))
        if data.warp:
            f.write(struct.pack("<3fI",*data.warp))
        if animations.horizon:
            f.write(struct.pack("<2I10f",*animations.horizon))
        vcrc,icrc=packed.mesh(f,scene,getattr(scene,"quad_indices",0))
    with (output/texture).open("wb") as file:
        tcrc=packed.write(file,atlas.tiled())
        scrc=packed.write(file,animations.sky_atlas.tiled()) if animations.sky_atlas else 0
    return dict(level=level.name, trile_set=level.tileset, triles=len(level.triles), props=len(level.arts),
                planes=len(level.planes), focus=focus, spawn=spawn, platforms=len(platforms),zoom=data.zoom,
                vertices=len(scene.vertices), triangles=len(scene.indices)//3, frames=len(frames),
                crc=[vcrc,icrc,tcrc,scrc],
                atlas=atlas.size, batches=len(parts), climbs=len(climbs), npcs=len(level.npcs),
                projections=ranges, doors=[vars(d) for d in data.links], items=data.items,
                moves=data.motion, tunnels=data.tunnels, clips=[k for k, _ in animations.entries],
                scripts=[dict(id=i, actions=[a.operation for a in s.actions])
                         for i, s in level.scripts.items()])


def spawn(level):
    if level.start not in level.triles:
        # Some interiors are only entered via a volume and have an unused
        # starting trile. Fall back to the actual return door for a reset.
        return midpoint_for_door(level)
    x, y, z = level.triles[level.start].position
    return x+.5, y+1, z+.5


def midpoint_for_door(level):
    door=levels.links(level)[0][0]
    return world.project(-door.side,((door.left+door.right)*.5,door.bottom,door.depth))


def make_level(content, output, level, tileset):
    data = levels.Layout(level, tileset, rotate, trile_rotation)
    start = spawn(level)
    atlas = Atlas(1024 if data.outside else 512)
    opening = level.name == "VILLAGEVILLE_2D"
    ceremony = level.name=="ELDERS"
    animations = Animations(content, atlas, opening or ceremony)
    sprites = village.decorations(content,level,animations,data.outside,data.group_motion)
    templates = []
    articulated = []
    if data.warp and data.warp[-1]!=levels.NAMES.index(level.name):
        for i,k in enumerate(("black_hole/stars","rgb_gradient"),12):
            seq=animations.still("warp/"+k,content.open("other textures/"+k).texture(),"sprite")
            sprites.append((6,seq,seq,seq,i,0,0,0,0,0,0))
        dust=content.open("background planes/dust_particle").texture()
        seq=animations.still("warp/dust",dust,"sprite")
        sprites.append((6,seq,seq,seq,14,0,0,0,0,0,0))
    if any(tag>=levels.LID for tag,_ in data.full_mesh):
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
    for tag,i in sorted(data.templates.items()):
        mesh = tileset.tiles[i].mesh
        key = "dynamic-"+str(i)
        atlas.add(key,tileset.texture,"mesh",mesh)
        templates.append((tag,key,mesh))
    scene = Scene(atlas,Lighting(data,tileset))
    walls,stats = [],{}
    if data.outside:
        visible, stats = world.compile_mesh(content, level, tileset, rotate, trile_rotation, data, atlas)
        if sum((w+2)*(h+2) for *_,w,h in atlas.items.values())>atlas.size**2:
            animations.split_sky()
            data.flags|=32
        atlas.pack()
        parts = world.batches(scene, visible)
        scene.quad_indices=len(scene.indices)
        focus = level.paths[0].segments[-1].destination if opening else data.anchor() or (start[0],start[1]+1.5,start[2])
    else:
        focus = data.anchor()
        props, queue = {}, []
        for tile in world.blocks(level):
            mesh = tileset.tiles[tile.id].mesh
            if mesh.indices and data.tile.get(id(tile),0)>=0:
                atlas.add(str(tile.id),tileset.texture,"mesh",mesh)
                queue.append((0,str(tile.id),mesh,tuple(v+.5 for v in tile.position),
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
                if tag==t:
                    scene.add(*args)
            parts.append(scene.batch(index,begin,tag))
    for entry in articulated+templates:
        parts.append(scene.standalone(*entry))
    if not data.outside:
        walls = [scene.plane(item) for item in level.planes.values()]
        check(len(scene.vertices)<world.PAGE,level.name+": interior exceeds one page")
    proj = world.projections(level,tileset,rotate,trile_rotation,data)
    result = save(output,data,scene,animations,proj,focus,start,walls,parts,sprites)
    return {**result, **stats}


def make_scene(content, output, progress=lambda message: None):
    scenes = {"format":"F3DA","gomez":gomez.build(content,output)}
    masks=ShadowMasks()
    sets, villages = {}, []
    for i,name in enumerate(levels.NAMES):
        progress(f"Scene {i+1:2}/{len(levels.NAMES)}   {name}")
        level = content.open("levels/"+name).level()
        masks.add(content,level)
        if level.tileset not in sets:
            sets[level.tileset] = content.open("trile sets/"+level.tileset).trile_set()
        scenes[SCENES[i] if i else "house"] = make_level(content,output,level,sets[level.tileset])
        if name.startswith("VILLAGEVILLE_"):
            villages.append(level)

    progress("Converting fonts, dialogue, maps and interface...")
    masks.write(output)
    font = content.open("fonts/latin small").font()
    zu = content.open("fonts/zuish").font()
    scenes["story"] = dialogue.compile_story(content, font, zu, *villages, output)
    import presentation
    presentation.build(content,font,zu,output)

    return scenes
