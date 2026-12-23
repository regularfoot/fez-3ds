"""Directional mesh compilation for FEZ's fixed front-view prologue."""
from collections import defaultdict
from dataclasses import dataclass
from functools import lru_cache
import re
from support import schema

from fez_content import Record, check

# Indexed trixel faces in XNB consist of two triangles with a shared normal.
NORMALS = ((-1, 0, 0), (0, -1, 0), (0, 0, -1), (1, 0, 0), (0, 1, 0), (0, 0, 1))
GRID = 16


@dataclass(frozen=True)
class Surface:
    material: str
    x0: int
    y0: int
    x1: int
    y1: int
    z: int
    uv0: tuple
    uv1: tuple
    door: int


def neon(plane):
    return 'NEON' in plane.name and plane.name.endswith('_GLOW')


def front_faces(mesh, rotation, rotate):
    """Select exactly the +Z surfaces of a mesh rotated by a multiple of 90 degrees."""
    front = next(i for i, n in enumerate(NORMALS) if rotate(rotation, n)[2] > .99)
    check(len(mesh.indices) % 6 == 0, "expected rectangular faces")
    for start in range(0, len(mesh.indices), 6):
        indices = mesh.indices[start:start+6]
        if mesh.vertices[indices[0]][3] != front:
            continue
        coords = {}
        for index in set(indices):
            x, y, z, normal, u, v = mesh.vertices[index]
            a, b, d = (round(q*GRID) for q in rotate(rotation, (x, y, z)))
            check(normal == front, "split mesh quad")
            coords[a, b] = (u, v)
        x0, y0 = min(coords)
        x1, y1 = max(coords)
        check(len(coords) == 4 and x1 > x0 and y1 > y0, "degenerate mesh quad")
        uv0, uv1 = coords[x0, y1], coords[x1, y0]
        check(coords[x0, y0] == (uv0[0], uv1[1]) and coords[x1, y1] == (uv1[0], uv0[1]),
              "non-axial UVs")
        yield x0, y0, x1, y1, d, uv0, uv1


def add_materials(atlas, visible, materials):
    # Crop the atlas to just those texture coordinates that survived culling.
    points = defaultdict(list)
    for q in visible:
        points[q.material].extend(((0, 0, 0, 5, *q.uv0), (0, 0, 0, 5, *q.uv1)))
    for key, vertices in points.items():
        atlas.add(key, materials[key], "mesh", Record(vertices=vertices))


# Local action numbers are FezEngine's NpcAction values. The level may
# omit Turn or an alternate idle; the original host resolves those by path.
ACTIONS = ("None", "Idle", "Idle2", "Idle3", "Walk", "Turn", "Talk",
           "Burrow", "Hide", "ComeOut", "TakeOff", "Fly", "Land")


@lru_cache(maxsize=1)
def wildlife_sounds():
    paths=re.findall(r'^SFX\(\w+, "([^"]+)"',schema("sounds.inc"),re.M)
    return {path:i for i,path in enumerate(paths) if path.startswith("wildlife/")}


# Same order as the contiguous talk loops in sounds.inc. Owls use the
# landing and departure host. A ghost's voice is driven by the lightning actor.
VOICES = ("","ZuMan","ZuWoman","ZuGirl","ZuBoy","ZuElder","Geezer",
          "Boy","Girl","Glasses","FuManchu","Blondette","Brunette")


def npc_profile(content, npc, anims):
    base="character animations/"+npc.name.lower()+"/"
    path=base+"metadata"
    if npc.actor==76:
        return 0,npc.speed,0
    meta=content.open(path)
    meta.tag("NpcMetadata")
    speed=meta.real()
    flee=meta.boolean()
    sound=meta.text()
    triggers=meta.array(meta.integer,"List")
    meta.done()
    check(0<speed<10 and len(triggers)<=1 and len(anims.profiles)<48,
          "invalid NPC metadata "+npc.name)
    voice=0
    if not flee and npc.actor!=38:
        check(triggers==[6] and sound.startswith("Npc/TalkLoop"),"NPC voice "+npc.name)
        voice=VOICES.index(sound[len("Npc/TalkLoop"):])
    clips=[0]*len(ACTIONS)
    for num,name in enumerate(ACTIONS):
        if num in npc.actions:
            animation=npc.actions[num].animation
        elif num not in (0,1,4,6) and base+name.lower() in content.index:
            animation=name
        else:
            continue
        clips[num]=anims.add(base+animation)
    check((clips[1] or clips[4]) and bool(clips[8])==bool(clips[9])
          and bool(clips[10])==bool(clips[11]), "incomplete NPC clips "+npc.name)
    check((clips[1] and clips[4] and not npc.speech) if flee else clips[6],
          "NPC actions "+npc.name)
    trigger=triggers[0] if flee and triggers else 0
    effect=wildlife_sounds()[sound.lower()] if trigger else 0
    check(not trigger or (0<trigger<len(clips) and clips[trigger]), "wildlife sound trigger")
    anims.profiles.append((*clips,trigger,effect,npc.offset[1]))
    return len(anims.profiles),speed,voice


def decorations(content, level, anims, outside, group_motion):
    # Type, idle/walk/speech clips, source ID, position, patrol X/Z displacement, speed.
    sprites = []
    if level.name in ("ELDERS","VILLAGEVILLE_2D"):
        keys=["flare_alpha","smooth_ray"]
        if level.name=="ELDERS":
            keys.extend("zuish_matrix/"+str(i) for i in range(1,9))
            keys.extend(("verticalgradient","horizontalgradient","deal_with_it","deal_with_3d"))
        for i,k in enumerate(keys):
            seq=anims.still("fx/"+k,content.open("other textures/"+k).texture(),"sprite")
            sprites.append((6,seq,seq,seq,i,0,0,0,0,0,0))
    if outside:
        sky = content.open("skies/" + level.sky).sky()
        path = "skies/" + level.sky + "/"
        background = content.open(path + sky.background).texture()
        dawn = anims.still("daylight", background, "sky")
        tint=dawn
        if sky.tint:
            tint=anims.still("cloud-tint",content.open(path+sky.tint).texture(),"sky")
        sprites.append((3, dawn, tint, dawn, int(not level.skip_post), 0, 0, -6, 0, 0, 0))
        if sky.layers:
            flags=int(sky.tiling) | (int(sky.fixed)<<1)
            anims.horizon=(len(sky.layers),flags,sky.offset,
                           sky.wind if sky.scrolling else 0.,*sky.spacing[:8])
        if sky.stars:
            floor=(1. if level.sky in ("PYRAMID_SKY","ABOVE") else .25 if level.sky=="OBS_SKY" else 0.)
            sprites.append((4,0,0,0,0,0,0,-36,floor,0,0))
        for i,layer in enumerate(sky.layers):
            tex=content.open(path+layer.name).texture()
            # Parallax uses the original extent even on a smaller atlas page.
            width,height=tex.w/16.,tex.h/16.
            if sky.tiling and tex.w==tex.h and tex.w<128 and 128%tex.w==0:
                # Tiny star tiles repeat hundreds of times per frame. Pack a
                # larger identical repeat, keeping one original UV period.
                factor=128//tex.w
                rows=b"".join(tex.pixels[j:j+4*tex.w]*factor
                              for j in range(0,len(tex.pixels),4*tex.w))
                tex=Record(w=128,h=128,pixels=rows*factor)
            if tex.w==tex.h==512:
                # The distant layers scroll behind the foreground planes.
                # Preserve the foreground trixels at full resolution.
                tex=Record(w=256,h=256,pixels=b"".join(tex.pixels[p:p+4]
                           for y in range(0,512,2) for p in range(y*2048,(y+1)*2048,8)))
            # Keep even thin grid lines at the LCD's scale. Each map cell
            # spans four source pixels in both axes.
            if tex.w==tex.h==1024:
                weights=bytearray()
                for y in range(0,tex.h,4):
                    for x in range(0,tex.w,4):
                        p=(y*tex.w+x)*4
                        row=[tex.pixels[j:j+4] for r in range(p,p+16*tex.w,4*tex.w)
                             for j in range(r,r+16,4)]
                        weights.extend(max(row,key=lambda v:v[3])[:3])
                        weights.append(min(255,sum(v[3] for v in row)//8))
                tex=Record(w=256,h=256,pixels=weights)
            frame=anims.still("layer:"+layer.name,tex,"sky")
            sprites.append((5,frame,frame,frame,i,width,height,-30+i,layer.opacity,layer.fog,0))
        if sky.clouds:
            check(sky.density==1 and 0<=sky.spacing[8]<=1 and len(sky.clouds)<=8,
                  f"unexpected cloud distribution in {level.sky}")
        for i, name in enumerate(sky.clouds):
            frame = anims.still(name, content.open(path + name).texture(), "cloud")
            sprites.append((2, frame, frame, frame, i, 0, 0, -5, sky.density, sky.spacing[8], sky.wind))
    for i, plane in level.planes.items():
        moria=plane.name.upper()=="MORIA_GLOW"
        if not plane.animated and not moria and not neon(plane):
            continue
        check(not plane.lightmap and not plane.repeat_x and plane.opacity==1 and
              plane.color==(255,255,255,255), f"unexpected animated material {i}")
        path="background planes/"+plane.name
        # BackgroundPlane.Initialize rebuilds the plane using FrameWidth
        # and FrameHeight. The serialized size can still include padding.
        width,height=plane.size[:2]
        if plane.actor==79:
            anims.giant=True
            clip=0
            flow=content.open(path).animation()
            width,height=flow.fw/16.,flow.fh/16.
        elif moria or neon(plane):
            clip=anims.still(path,content.open(path).texture(),"sprite")
        else:
            clip=anims.add(path)
            width,height=anims.dimensions[clip]
        splash=clip
        if plane.actor in (46,47):
            family="sewer/sewer" if level.liquid==4 else "waterpink/water" if level.liquid==5 else "water/water"
            size="small" if plane.actor==47 else "large"
            splash=anims.add("background planes/"+family+"_"+size+"_splash")
        flags=(int(plane.double) | int(plane.cross)<<1 | int(plane.billboard)<<2 |
               int(plane.repeat_y)<<3 | int(plane.fullbright)<<4 | int(plane.sync)<<5 |
               int(moria)<<6 | int(neon(plane))<<7 | plane.actor<<8)
        check(0<=i<65536 and len(anims.planes)<128, "plane index")
        binding=i | group_motion.get(plane.group,0)<<16 | len(anims.planes)<<24
        anims.planes.append((flags,*plane.rotation))
        sprites.append((0,clip,splash,clip,binding,*plane.position,
                        width*plane.scale[0],height*plane.scale[1],height))
    owl_animations=False
    for i, npc in level.npcs.items():
        def clip(action):
            name = npc.actions[action].animation
            return anims.add("character animations/" + npc.name + "/" + name)

        walk = clip(4) if 4 in npc.actions else clip(1)
        idle = clip(1) if 1 in npc.actions else walk
        talk = clip(6) if 6 in npc.actions else idle
        check(i<256 and npc.actor in (0,38,76),level.name+": NPC type")
        if npc.actor==76 and not owl_animations:
            sprites.append((6,clip(11),clip(10),clip(12),17,0,0,0,0,0,0))
            sprites.append((6,clip(2),idle,idle,18,0,0,0,0,0,0))
            owl_animations=True
        behavior,speed,voice=npc_profile(content,npc,anims)
        tag=i | behavior<<8 | npc.actor<<16 | voice<<24
        sprites.append((1,idle,walk,talk,tag,*npc.position,npc.offset[0],npc.offset[2],speed))
    return sprites
