"""Build the playable graph and its interactive objects from the installed levels."""
from support import schema
import re
from fez_content import Record, check
from world import blocks, project

ROWS = re.findall(r'LEVEL\((\w+), (\w+), (\w+), "([^"]+)"\)',
                  schema("levels.inc"))
NAMES = [r[2] for r in ROWS]
SCENES = [r[1] for r in ROWS]
SIDES = (5, 3, 2, 0)
WINDMILL, LESSER_GATE, HEX, MAP, MOVING = 17, 18, 19, 20, 21
GOLD, ANTI, KEY, HAT, CUBE, LID = 40, 41, 42, 43, 44, 45


def files():
    yield from ("audio.bin","panel.bin","story.bin","stars.bin","glitch.bin","navigation.bin",
                "gomez.bin","shadows.bin")
    for i, name in enumerate(SCENES):
        yield name + ".bin"
        yield name+"-atlas.bin" if i else "atlas.bin"


def midpoint(a, b):
    return tuple((x+y)/2 for x, y in zip(a, b))


def exposed(level, tileset, pos):
    """Only allow collecting a projected bit from a face where it is visible."""
    mask=15
    for tile in blocks(level):
        model=tileset.tiles[tile.id]
        if not model.mesh.indices or model.actor in (4,15) or model.thin:
            continue
        dx,dy,dz=(q+.5-v for q,v in zip(tile.position,pos))
        if abs(dy)>=.5:
            continue
        if abs(dx)<.5 and abs(dz)>.05:
            mask &= ~(1 if dz>0 else 4)
        if abs(dz)<.5 and abs(dx)>.05:
            mask &= ~(2 if dx>0 else 8)
    check(mask, f"{level.name}: hidden collectible {pos}")
    return mask


def links(level):
    gates, paths = {}, []
    for sid, script in level.scripts.items():
        for action in script.actions:
            if action.operation == "SetEnabled" and action.entity[0] == "Volume":
                for trigger in script.triggers:
                    if trigger.entity[0] == "BitDoor" and trigger.event == "Open":
                        obj = level.arts[trigger.entity[1]]
                        gates[action.entity[1]] = (int(re.match(r"\d+", obj.name)[0]), obj)
            if action.operation not in ("ChangeLevelToVolume","ChangeToFarAwayLevel"):
                continue
            name, volume = action.args[:2]
            if name not in NAMES:
                continue
            source = next(t.entity[1] for t in script.triggers
                          if t.entity[0] == "Volume" and t.event == "Enter")
            if source not in level.volumes:
                continue
            v = level.volumes[source]
            check(len(v.faces) == 1, f"ambiguous door {level.name} {source}")
            view = SIDES.index(v.faces[0])
            x, y, z = project(view, v.start)
            r, t, d = project(view, v.end)
            paths.append(Record(script=sid, source=source, name=name, target=int(volume),
                                side=view, left=min(x,r), right=max(x,r), bottom=min(y,t),
                                top=max(y,t), depth=max(z,d), lock=0,
                                far=action.operation=="ChangeToFarAwayLevel",tiles=0))
    paths.sort(key=lambda door: NAMES.index(door.name))
    check((paths or level.name=="ELDERS") and len(paths)<=16, level.name + ": invalid number of entrances")
    return paths, gates


class Layout:
    """Object numbers 1..16 are the local doors. Zero means static geometry."""
    def motion_tag(self, obj):
        motion = self.group_motion.get(getattr(obj, "group", None))
        return MOVING+motion-1 if motion else 0

    def __init__(self, level, tileset, rotate, trile_rotation):
        self.level = level
        self.id = NAMES.index(level.name)
        self.front = SIDES.index(level.face) if level.face in SIDES else 0
        self.outside = level.sky.upper() != "BLACK"
        self.links, gates = links(level)
        self.art, self.tile, self.full_mesh = {}, {}, []
        self.items, self.secrets, self.motion, self.tunnels = [], [], [], []
        self.moving, self.group_motion = {}, {}
        self.templates = {}
        self.flags = int(self.outside) | (int(level.flat)<<1)
        self.flyover = None
        self.warp = None
        for script in level.scripts.values():
            if not any(t.entity[0]=='Level' and t.event=='Start' for t in script.triggers):
                continue
            for a in script.actions:
                if a.operation!='SpiralAround':
                    continue
                self.flags |= 64
                if a.args[1]=='True':
                    self.flags |= 128
                height=level.size[1]+4
                if level.name=='SEWER_HUB':
                    height-=20
                elif level.name.endswith('BIG_TOWER'):
                    height-=13.5
                self.flyover=(sum(t.position[0] for t in level.triles.values())/len(level.triles),
                              height,sum(t.position[2] for t in level.triles.values())/len(level.triles))
        zooms=[int(a.args[0]) for s in level.scripts.values() for a in s.actions
               if a.operation in ("FocusWithPan","FocusCamera","SetPixelsPerTrixel")]
        # ELDERS is loaded by the script in the 2D village. Its camera is
        # controlled by EldersHexahedron rather than a SetPixels action.
        if level.name=="ELDERS":
            zooms=[3]
        zooms=[z for z in zooms if z]
        check(len(set(zooms))<=1 and all(1<=z<=8 for z in zooms),level.name+": camera scale")
        # Without a SetPixelsPerTrixel script the camera retains its
        # previous radius. The initial setting for a cold level load is 2.
        self.zoom=zooms[0] if zooms else 2
        if not zooms:
            self.flags |= 8
        self.flags |= self.zoom<<8
        self.pan=(0.,0.)
        for s in level.scripts.values():
            for a in s.actions:
                if a.operation=="FocusWithPan":
                    self.flags |= 4
                    self.pan=float(a.args[2]),float(a.args[1])
                if a.operation=="FocusCamera":
                    self.flags |= 16
        for i, path in enumerate(self.links, 1):
            if path.source in gates:
                path.lock, obj = gates[path.source]
                x,y,z = project(path.side,obj.position)
                check(x==(path.left+path.right)/2 and y==path.bottom+2, level.name+": gate position")
                path.offset=round((z-path.depth)*32)
                self.art[id(obj)] = i
        for gid, g in level.groups.items():
            path = g.movement
            if not path or path.triggered:
                continue
            step = path.segments[0]
            check(len(path.segments)==1 and step.destination[0]==step.destination[2]==0 and
                  step.seconds>0 and path.end==0, f"{level.name}: unsupported platform path")
            self.motion.append((step.destination[1], step.seconds, path.offset))
            check(len(self.motion)<=GOLD-MOVING, level.name+": too many moving groups")
            self.group_motion[gid] = len(self.motion)
            for tile in g.tiles:
                self.moving[tile.position] = len(self.motion)
        treasures=[t for t in level.triles.values() if t.id>=0 and tileset.tiles[t.id].actor in (4,23,25,59)]
        loose_cubes = []
        for t in sorted(blocks(level), key=lambda b: b.position):
            model = tileset.tiles[t.id]
            pos = tuple(v+.5 for v in t.position)
            if t.position in self.moving:
                self.tile[id(t)] = MOVING+self.moving[t.position]-1
            if model.actor in (10,41):
                for i, door in enumerate(self.links, 1):
                    x,y,z = project(door.side, pos)
                    if door.left<=x<door.right and door.bottom<=y<door.top and abs(z-door.depth)<=.6:
                        self.tile[id(t)] = i
                        door.tiles+=1
                        if model.actor == 10:
                            door.lock = 255
                        break
            if model.actor in (4,23):
                self.template(tileset, model.actor, GOLD if model.actor==4 else CUBE)
                # Keep the authored Phi for the rest pose between the
                # trile shader's quarter turns, and the original bob order.
                order=next((i for i,b in enumerate(treasures) if b is t),0)
                items = loose_cubes if model.actor==23 else self.items
                items.append((model.actor | (order*4+t.phi)<<24,exposed(level,tileset,pos),
                              self.moving.get(t.position,0), *pos))
                self.tile[id(t)] = -1
        for obj in level.arts.values():
            # AttachedGroup binds the model independently of the triles.
            # BIG_TOWER's heads, for example, are below their grass tiles.
            tag = self.motion_tag(obj)
            if tag:
                self.art[id(obj)] = tag
                continue
            if level.name=="ELDERS" and obj.name=="NEW_HEXAO":
                self.art[id(obj)] = -1
                continue
            if obj.name in ("LESSER_GATEAO", "GATEAO"):
                check(self.warp is None, level.name + ": multiple gate anchors")
                target = level.name
                if obj.name == "LESSER_GATEAO":
                    target = obj.destination
                    check(target in NAMES and target != level.name, level.name + ": warp destination")
                    # The socket stays in the scene. The arch itself rolls
                    # up about the right axis of the view at activation.
                    self.art[id(obj)] = -1
                    self.full_mesh.append((LESSER_GATE, obj))
                self.warp = (*obj.position, NAMES.index(target))
                self.flags |= 4096
            elif obj.name.lower()=="windmillao":
                # Rotation around Z exposes the +/-Y faces in side view.
                # The cardinal surface sweep assumes a stationary mesh.
                self.art[id(obj)] = -1
                self.full_mesh.append((WINDMILL,obj))
            elif obj.name.lower()=="treasuretopao" and obj.contained in (25,23,59) and not level.flat:
                # The lid turns about X, exposing its original up/down faces.
                # Do not let the cardinal surface pass cull those faces or
                # merge the lids of different chests into a common batch.
                self.art[id(obj)] = -1
                self.full_mesh.append((LID+len(self.items),obj))
                facing = rotate(obj.rotation,(0,0,1))
                side = next(i for i in range(4) if project(i,facing)[2]>.99)
                self.items.append((22 | obj.contained<<16,side,0,*obj.position))
                self.template(tileset,obj.contained,{25:KEY,23:CUBE,59:ANTI}[obj.contained])
            elif obj.name.lower()=="treasure_mapao":
                # The folded two-sided paper is animated by OpenTreasure.
                self.art[id(obj)] = -1
                self.items.append((66,0,0,*obj.position))
        for s in level.scripts.values():
            if any(a.entity[0]=='Gomez' and a.operation=='AllowEnterTunnel' for a in s.actions):
                for tr in s.triggers:
                    check(tr.entity[0]=='Volume' and tr.event=='Enter',level.name+": tunnel trigger")
                    if tr.entity[1] not in level.volumes:
                        continue
                    v=level.volumes[tr.entity[1]]
                    mask=sum(1<<SIDES.index(face) for face in set(v.faces) if face in SIDES)
                    check(mask,level.name+": tunnel orientations")
                    self.tunnels.append((*v.start,*v.end,mask))
            for tr in s.triggers:
                if tr.entity[0]!="Volume" or tr.event!="CodeAccepted":
                    continue
                region = level.volumes[tr.entity[1]]
                for a in s.actions:
                    if a.operation!="SpawnTrileAt" or a.args[0]!="SecretCube":
                        continue
                    target = level.volumes[a.entity[1]]
                    check(0<len(region.code)<=16, "invalid secret sequence")
                    self.secrets.append((*region.start,*region.end,len(self.items),len(region.code),
                                         *region.code,*([0]*(16-len(region.code)))))
                    self.items.append((59,0,0,*midpoint(target.start,target.end)))
                    self.template(tileset,59,ANTI)
        # Progress.collected is a bit mask. Preserve all existing indices
        # for saves created before freestanding CubeShard was supported.
        self.items.extend(loose_cubes)

    def template(self, tileset, actor, tag):
        if tag not in self.templates:
            self.templates[tag] = next(i for i,m in tileset.tiles.items() if m.actor==actor and m.mesh.indices)

    def portals(self):
        return [(p.source,p.side,NAMES.index(p.name),p.target,p.lock,
                 ((getattr(p,"offset",0)&65535)<<16) | 2*p.tiles | int(p.far),
                 p.left,p.right,p.bottom,p.top,p.depth) for p in self.links]

    def anchor(self):
        for script in self.level.scripts.values():
            for action in script.actions:
                if action.operation in ("FocusCamera","FocusWithPan"):
                    v = self.level.volumes[action.entity[1]]
                    return midpoint(v.start,v.end)
        return None
