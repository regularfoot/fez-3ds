"""Build the playable graph and its interactive objects from the installed levels."""
from support import schema
import math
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
HEART = 96
MAPS = ("MAP_CRYPT_D", "MAP_CRYPT_A", "MAP_CRYPT_B", "MAP_CRYPT_C",
        "MAP_TREE_SKY", "MAP_ARCH", "MAP_PIVOT", "MAP_RITUAL", "MAP_MYSTERY")
ARTIFACTS = ("NUMBER_CUBEAO", "LETTER_CUBEAO", "TRI_SKULLAO", "TOMEAO")
BY_CODE, BY_FORK, BY_BELL, BY_BLOCKS, BY_CLOCK, BY_QR, BY_RITUAL = range(1,8)
# The three block-puzzle hosts use fixed world-space reward anchors.
BLOCK_REWARDS = {"ZU_TETRIS": (59,(14.5,20.5,13.5)), "ZU_UNFOLD": (59,(9,59.5,12)),
                 "ZU_ZUISH": (84,(13.5,59.5,15.5))}


def files():
    yield from ("audio.bin","panel.bin","story.bin","stars.bin","glitch.bin","navigation.bin",
                "gomez.bin","shadows.bin","noise.bin","portals.bin","hole-stars.bin","hole-rips.bin")
    for i, name in enumerate(SCENES):
        yield name + ".bin"
        yield name+"-atlas.bin" if i else "atlas.bin"
    yield "perspective.bin"
    yield "boot.bin"
    yield "vistas.bin"
    yield "languages.bin"


def midpoint(a, b):
    return tuple((x+y)/2 for x, y in zip(a, b))


# Levels entered by scripts or present as standalone resources in the game.
NO_EXITS = {"ELDERS", "DRUM", "HEX_REBUILD", "OCTOHEAHEDRON", "ZU_HOUSE_RUIN_GATE"}


def exposed(level, tileset, pos, movable=()):
    """Only allow collecting a projected bit from a face where it is visible."""
    mask=15
    for tile in blocks(level):
        model=tileset.tiles[tile.id]
        if not model.mesh.indices or model.actor in (4,15) or model.thin or tile.position in movable:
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
            if action.operation == "ChangeLevel":
                # LAVA_FORK uses the implicit return volume of LAVA's
                # ChangeLevelToVolume script instead of an explicit pair.
                name, = action.args[:1]
                check((level.name,name)==("LAVA_FORK","LAVA"), "unknown implicit link")
                volume = 3
            elif action.operation in ("ChangeLevelToVolume","ChangeToFarAwayLevel"):
                name, volume = action.args[:2]
            else:
                continue
            if name not in NAMES:
                continue
            source = next(t.entity[1] for t in script.triggers
                          if t.entity[0] == "Volume" and t.event == "Enter")
            if source not in level.volumes:
                continue
            # The shipped ruins refer to deleted volume 1. Volume 2
            # contains the reciprocal script to volume 27 of the ruins.
            if (level.name,source,name,int(volume)) == ("ZU_CITY_RUINS",27,"PURPLE_LODGE_RUIN",1):
                volume = 2
            v = level.volumes[source]
            check(len(v.faces) == 1, f"ambiguous door {level.name} {source}")
            view = SIDES.index(v.faces[0])
            x, y, z = project(view, v.start)
            r, t, d = project(view, v.end)
            paths.append(Record(script=sid, source=source, name=name, target=int(volume),
                                side=view, left=min(x,r), right=max(x,r), bottom=min(y,t),
                                top=max(y,t), depth=max(z,d), lock=0,
                                far=action.operation=="ChangeToFarAwayLevel",tiles=0,
                                hidden=getattr(v,"flags",(0,0,0))[2],
                                disabled=getattr(v,"flags",(0,0,0))[1],
                                submerged=getattr(v,"water_lock",False)))
    paths.sort(key=lambda door: NAMES.index(door.name))
    check((paths or level.name in NO_EXITS) and len(paths)<=16, level.name + ": invalid number of entrances")
    return paths, gates


def start_rotation(args):
    # SetRotation replaces the authored quaternion. Its parameters are
    # pitch, yaw and roll in degrees, in the engine's Y-X-Z order.
    pitch,yaw,roll=(math.radians(float(deg))*.5 for deg in args)
    cp,cy,cr=map(math.cos,(pitch,yaw,roll))
    sp,sy,sr=map(math.sin,(pitch,yaw,roll))
    return (cy*sp*cr + sy*cp*sr, sy*cp*cr - cy*sp*sr,
            cy*cp*sr - sy*sp*cr, cy*cp*cr + sy*sp*sr)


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
        self.flags = int(self.outside) | (int(level.flat)<<1) | (int(level.flags[2])<<14) | (int(level.weather[1])<<15)
        self.flyover = None
        self.warp = None
        for script in level.scripts.values():
            if not any(t.entity[0]=='Level' and t.event=='Start' for t in script.triggers):
                continue
            for a in script.actions:
                if a.operation=='SetHour':
                    hour=int(a.args[0])
                    check(a.entity==('Time',None) and a.args[1:]==['True'] and 0<=hour<24
                          and not script.conditions and not script.flags[4] and not self.flags>>24,
                          level.name+": unsupported opening hour")
                    self.flags |= (hour+1)<<24 | int(script.flags[0])<<29
                if a.operation=='SetRotation':
                    check(a.entity[0]=='ArtObject' and not script.conditions and not script.flags[4]
                          and not script.flags[0] and len(a.args)==3,level.name+": opening rotation")
                    level.arts[a.entity[1]].rotation=start_rotation(a.args)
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
        # Animated paths store absolute displacements, including pauses
        # at either end of each segment. Keep group IDs for script actions.
        for gid, g in level.groups.items():
            path = g.movement
            if not path:
                continue
            steps = path.segments
            check(1<=len(steps)<=3 and path.end in (0,1,2) and
                  all(s.destination[0]==s.destination[2]==0 and s.seconds>0 and
                      s.rotation==(0,0,0,1) for s in steps), level.name+": platform path")
            values = [v for s in steps for v in
                      (s.destination[1],s.seconds,s.before,s.after,*s.easing)]
            flags = int(path.triggered) | (int(path.save)<<1) | (int(bool(path.sound))<<2)
            if g.actor == 86:  # Piston
                flags |= 8
            self.motion.append((gid,len(steps),path.end,flags,path.offset,
                                *values,*([0]*(21-len(values)))))
            check(len(self.motion)<=8, level.name+": too many moving groups")
            self.group_motion[gid] = len(self.motion)
            for tile in g.tiles:
                self.moving[tile.position] = len(self.motion)
            # Some ordinary door volumes sit inside a solid, scripted wall.
            # Require both rows of blocks at the threshold on the door face.
            # Secret passages have separate authored opening/return paths.
            if path.triggered and path.save and path.end==2 and abs(steps[-1].destination[1])>=2:
                for door in self.links:
                    if door.hidden:
                        continue
                    center=(door.left+door.right)*.5
                    rows=set()
                    for tile in g.tiles:
                        x,y,z=project(door.side,tuple(q+.5 for q in tile.position))
                        if abs(x-center)<=.51 and abs(z-door.depth)<=.51:
                            rows.add(round(y-door.bottom-.5,2))
                    if {0,1}<=rows:
                        check(not getattr(door,'motion',0),level.name+": ambiguous door wall")
                        door.motion=len(self.motion)
        movable = {t.position for g in level.groups.values() for t in g.tiles}
        treasures=[t for t in level.triles.values() if t.id>=0 and tileset.tiles[t.id].actor in (4,23,25,59)]
        loose_cubes, loose_extra = [], []
        for t in sorted(blocks(level), key=lambda b: b.position):
            model = tileset.tiles[t.id]
            pos = tuple(v+.5 for v in t.position)
            if t.position in self.moving:
                self.tile[id(t)] = MOVING+self.moving[t.position]-1
            if model.actor in (10,41):
                # The trigger may be on either side of the panel. Several
                # houses in Zu use fractional depths, while the waterfall
                # door is a whole block in front of its trigger. Match the
                # nearest column, then preserve its own rotation pivot.
                matches=[]
                for i, door in enumerate(self.links, 1):
                    x,y,z = project(door.side, pos)
                    if (door.left<=x<door.right and door.bottom<=y<door.top and
                            abs(z-door.depth)<=1.5):
                        matches.append((abs(z-door.depth),i,z))
                if matches:
                    _,i,z=min(matches)
                    door=self.links[i-1]
                    offset=round((z-door.depth)*32)
                    check(getattr(door,"offset",offset)==offset and not door.hidden and
                          door.lock in (0,255),level.name+": door panel depth")
                    door.offset=offset
                    self.tile[id(t)] = i
                    door.tiles+=1
                    if model.actor == 10:
                        door.lock = 255
            if model.actor in (25,59):
                self.template(tileset, model.actor, ANTI if model.actor==59 else KEY)
                order=next((i for i,b in enumerate(treasures) if b is t),0)
                loose_extra.append((model.actor | (order*4+t.phi)<<24,0,
                                    self.moving.get(t.position,0), *pos))
                self.tile[id(t)] = -1
            if model.actor in (4,23):
                self.template(tileset, model.actor, GOLD if model.actor==4 else CUBE)
                # Keep the authored Phi for the rest pose between the
                # trile shader's quarter turns, and the original bob order.
                order=next((i for i,b in enumerate(treasures) if b is t),0)
                items = loose_cubes if model.actor==23 else self.items
                items.append((model.actor | (order*4+t.phi)<<24,exposed(level,tileset,pos,movable),
                              self.moving.get(t.position,0), *pos))
                self.tile[id(t)] = -1
        for path in self.links:
            if not path.hidden:
                continue
            candidates=[obj for obj in level.arts.values()
                        if obj.name.upper().startswith("SECRET_") and self.motion_tag(obj)]
            check(len(candidates)==1,level.name+": secret passage group")
            obj=candidates[0]
            x,y,z=project(path.side,obj.position)
            check(x==(path.left+path.right)/2 and y==path.bottom+1,level.name+": passage position")
            path.motion=self.group_motion[obj.group]
            path.offset=round((z-path.depth)*32)
        for obj in level.arts.values():
            # This door has two invisible collision tiles. Its visible
            # panel belongs to their group, not to the static wall.
            if obj.name=="LIGHTHOUSE_INT_DOORAO":
                panels={self.tile.get(id(level.triles[t.position])) for t in level.groups[obj.group].tiles}
                check(len(panels)==1 and None not in panels,level.name+": unbound lighthouse door")
                panel=panels.pop()
                check(1<=panel<=len(self.links) and self.links[panel-1].tiles==2,
                      level.name+": lighthouse door group")
                self.art[id(obj)]=panel
                continue
            # AttachedGroup binds the model independently of the triles.
            # BIG_TOWER's heads, for example, are below their grass tiles.
            tag = self.motion_tag(obj)
            if tag:
                self.art[id(obj)] = tag
                continue
            if obj.scale!=(1,1,1) and self.outside:
                # The cardinal sweep rounds to trixels. Preserve scaled roots
                # and rails in the full mesh at the GPU's sub-trixel precision.
                self.art[id(obj)]=-1
                self.full_mesh.append((0,obj))
                continue
            if level.name=="ELDERS" and obj.name=="NEW_HEXAO":
                self.art[id(obj)] = -1
                continue
            lesser = "LESSER_GATE" in obj.name and "BASE" not in obj.name
            if lesser or obj.name in ("GATEAO","GATE_GRAVEAO","GATE_INDUSTRIALAO",
                                       "GATE_SEWERAO","ZU_GATEAO"):
                check(self.warp is None, level.name + ": multiple gate anchors")
                target = level.name
                if lesser:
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
            elif obj.name.lower() in ("treasuretopao","sewer_treasure_topao") and obj.contained:
                check(obj.contained in (23,25,55,56,57,58,59,66),level.name+": chest contents")
                # The lid turns about X, exposing its original up/down faces.
                # Do not let the cardinal surface pass cull those faces or
                # merge the lids of different chests into a common batch.
                self.art[id(obj)] = -1
                self.full_mesh.append((LID+len(self.items),obj))
                facing = rotate(obj.rotation,(0,0,1))
                side = next(i for i in range(4) if project(i,facing)[2]>.99)
                variant=MAPS.index(obj.map) if obj.contained==66 else 0
                self.items.append((22 | obj.contained<<16 | variant<<24,side,0,*obj.position))
                if obj.contained in (23,25,59):
                    self.template(tileset,obj.contained,{25:KEY,23:CUBE,59:ANTI}[obj.contained])
            elif obj.name.lower()=="treasure_mapao":
                # The folded two-sided paper is animated by OpenTreasure.
                self.art[id(obj)] = -1
                self.items.append((66 | MAPS.index(obj.map)<<24,0,0,*obj.position))
        for s in level.scripts.values():
            pipe=next((a for a in s.actions if a.entity[0]=='Level' and
                       a.operation=='AllowPipeChangeLevel'),None)
            if pipe or any(a.entity[0]=='Gomez' and a.operation=='AllowEnterTunnel' for a in s.actions):
                for tr in s.triggers:
                    check(tr.entity[0]=='Volume' and tr.event=='Enter',level.name+": tunnel trigger")
                    if tr.entity[1] not in level.volumes:
                        continue
                    v=level.volumes[tr.entity[1]]
                    mask=sum(1<<SIDES.index(face) for face in set(v.faces) if face in SIDES)
                    check(mask,level.name+": tunnel orientations")
                    if pipe:
                        check(len(pipe.args)==1 and pipe.args[0] in NAMES and pipe.args[0]!=level.name,
                              level.name+": pipe destination")
                        mask|=(NAMES.index(pipe.args[0])+1)<<4
                    self.tunnels.append((*v.start,*v.end,mask))
            for tr in s.triggers:
                if tr.entity[0]!="Volume" or tr.event!="CodeAccepted":
                    continue
                region = level.volumes[tr.entity[1]]
                # Some sequences change the environment instead of spawning
                # a collectible. Keep their volume IDs for the script runner.
                target_index = 16+len(self.secrets)
                for a in s.actions:
                    if a.operation!="SpawnTrileAt":
                        continue
                    kind={"SecretCube":59,"PieceOfHeart":84}[a.args[0]]
                    target=level.volumes[a.entity[1]]
                    target_index=self.reward(tileset,kind,BY_CODE,midpoint(target.start,target.end))
                if level.name=="RITUAL" and tr.entity[1]==2:
                    target=level.volumes[3]
                    target_index=self.reward(tileset,84,BY_RITUAL,midpoint(target.start,target.end))
                sides=sum(1<<SIDES.index(face) for face in set(region.faces) if face in SIDES)
                self.pattern(region.start,region.end,target_index,tr.entity[1],region.code,sides)
        # Progress.collected is a bit mask. Preserve all existing indices
        # for saves created before freestanding CubeShard was supported.
        self.items.extend(loose_cubes)
        self.items.extend(loose_extra)
        for aid,obj in level.arts.items():
            if obj.vibration:
                what=BY_QR if obj.name=="SEWER_QR_CUBEAO" else BY_FORK
                item=self.reward(tileset,59,what,obj.position,aid)
                if what==BY_FORK:
                    # All four forks alternate a signal and one pause, ending
                    # with a signal. Reject other timings instead of losing them.
                    check(len(obj.vibration)%2==1 and all(bool(v)==(i%2==0)
                          for i,v in enumerate(obj.vibration)), level.name+": fork rhythm")
                # Null motors are timing gaps in the audible signal. Only
                # the left/right turns are part of the player's answer.
                self.pattern((0,0,0),level.size,item,aid,[v*16 for v in obj.vibration if v])
            elif obj.name.upper()=="BELLAO":
                self.reward(tileset,59,BY_BELL,obj.position,aid)
        if level.name in BLOCK_REWARDS:
            kind,position=BLOCK_REWARDS[level.name]
            self.reward(tileset,kind,BY_BLOCKS,position)
        if level.name=="CLOCK":
            for j,gid in enumerate((23,24,25,26)):
                x,y,z=next(t.position for t in level.groups[gid].tiles if t.position[1]==58)
                self.reward(tileset,59,BY_CLOCK,(x+.5,y+2,z+.5),j,self.group_motion[gid])

    def reward(self,tileset,kind,source,position,variant=0,motion=0):
        index=len(self.items)
        self.items.append((kind | source<<16 | variant<<24,0,motion,*position))
        if kind==59:
            self.template(tileset,59,ANTI)
        return index

    def pattern(self,start,end,index,source,code,sides=15):
        check(0<sides<=15 and 0<len(code)<=16 and 0<=source<65536, self.level.name+": invalid sequence")
        # Keep full-circle patterns byte compatible with existing packs.
        length=len(code)|((sides if sides!=15 else 0)<<8)
        self.secrets.append((*start,*end,index,length,source,*code,*([0]*(16-len(code)))))

    def template(self, tileset, actor, tag):
        if tag not in self.templates:
            self.templates[tag] = next(i for i,m in tileset.tiles.items() if m.actor==actor and m.mesh.indices)

    def crypt_doors(self):
        # The crypt builds its intermediate scripts at runtime. Export the
        # actual door volumes, leaving 0 (return) and 1 (camera) alone.
        if self.level.name!="CRYPT":
            return []
        rows=[]
        for i,v in sorted(self.level.volumes.items()):
            if i<2:
                continue
            check(i==len(rows)+2 and len(v.faces)==1,"crypt volume order")
            side=SIDES.index(v.faces[0])
            x,y,z=project(side,v.start)
            r,t,d=project(side,v.end)
            rows.append((i,side,self.id,0,0,0,min(x,r),max(x,r),min(y,t),max(y,t),max(z,d)))
        check(len(rows)==47,"crypt volume count")
        return rows

    def portals(self):
        return [(p.source,p.side,NAMES.index(p.name),p.target,p.lock,
                 ((getattr(p,"offset",0)&65535)<<16) | 2*p.tiles | int(p.far) |
                 int(p.hidden)<<9 | int(p.disabled)<<10 | int(p.submerged)<<11 |\
                 getattr(p,"motion",0)<<12,
                 p.left,p.right,p.bottom,p.top,p.depth) for p in self.links]

    def anchor(self):
        for script in self.level.scripts.values():
            for action in script.actions:
                if action.operation in ("FocusCamera","FocusWithPan"):
                    v = self.level.volumes[action.entity[1]]
                    return midpoint(v.start,v.end)
        return None
