"""Compile level-local motion, physical actors and their script bindings."""
from math import ceil, floor, atan2
import re
from support import schema
from fez_content import check
from world import blocks, normal, project

# 1..16 are doors, 17..79 reserved for the original mesh tags.
DYNAMIC = 128
STARGATE_RING, MOTHER_CUBE = 106,107
RAIL, RAIL_EDGE, ORRERY = 50,108,109
ROTATION, HAND, MONOLITH, SKULL, RAFT, OWL_HEAD = 100,101,102,103,104,105
# The first field of a Body is the on-disk ActorType unless noted above.
SHAPE = "6f4BI"
BODY = "IIiI10f2I"
EVENT = "4I4f"
REGION = "6fII"
ENTER, START_INSIDE = 9, 10
SOURCES = {("Switch","Push"):1, ("Valve","Screwed"):2, ("Valve","Unscrewed"):3,
           ("Timeswitch","ScrewedOut"):4, ("Timeswitch","HitBase"):5,
           ("Volume","CodeAccepted"):6, ("Owl","OwlLanded"):7, ("SuckBlock","Sucked"):8}
OPS = {"StartPath":1,"RunPathOnce":1,"Rotate":2,"RaiseWater":3,"GlitchyDespawn":4,
       "ResolvePuzzle":5,"SetEnabled":6,"RotateTo":7,"Shake":8,"Open":9,"FadeOut":10,
       "Checkpoint":11,"MoveNutToHeight":12,"MoveNutToEnd":13,"SetWaterHeight":14}


def script_actions(level, regions):
    result=[]
    for script in level.scripts.values():
        for trigger in script.triggers:
            event=trigger.entity[0],trigger.event
            source=SOURCES.get(event)
            origin=trigger.entity[1] or 0
            commands={a.operation for a in script.actions}
            if event==("Volume","Enter") and commands & {"Checkpoint","MoveNutToHeight"}:
                check(not script.conditions or all(c.entity==("Gomez",None) and c.prop=="Alive" and
                      c.operator==0 and c.value=="True" for c in script.conditions),level.name+": volume condition")
                v=level.volumes[origin]
                sides=sum(1<<((5,3,2,0).index(face)) for face in set(v.faces))
                regions.append((*v.start,*v.end,origin,sides))
                source=ENTER
            if event==("Level","Start") and commands & {"MoveNutToEnd","SetWaterHeight"}:
                cond,=script.conditions
                check(cond.prop=="GomezInside" and cond.entity[0]=="Volume" and cond.operator==0
                      and cond.value=="True",level.name+": entry requirement")
                origin=cond.entity[1]
                source=START_INSIDE
            if not source:
                continue
            delay=0.
            for a in script.actions:
                if a.operation=="Wait":
                    delay+=float(a.args[0])
                    continue
                op=OPS.get(a.operation)
                if not op:
                    continue
                x=y=z=0.
                if op==1:
                    x=int(a.args[0]=="True")
                elif op==2:
                    if a.entity[0]!="RotatingGroup":
                        continue
                    x=(1 if a.args[0]=="True" else -1)*int(a.args[1])
                elif op in (3,8):
                    x,y=map(float,a.args[:2])
                    if op==3:
                        z=script.timeout or 0.
                elif op==6:
                    if a.entity[0]!="Volume":
                        continue
                    x=int(a.args[0]=="True")
                elif op==7:
                    x=("Front","Right","Back","Left").index(a.args[0])
                elif op in (10,12,14):
                    x=float(a.args[0])
                result.append((source,origin,op,a.entity[1] or 0,delay,x,y,z))
    return result


def centroid(tiles):
    return tuple(sum(t.position[k]+.5 for t in tiles)/len(tiles) for k in range(3))


def tracks(data, art_types, rotate):
    """Compile the rail chain, including connections through the depth axis."""
    level=data.level
    groups={a.group for a in level.arts.values()
            if art_types[a.name][0]==RAIL and a.group is not None}
    for gid in sorted(groups):
        nodes={}
        rails=[]
        for i,a in level.arts.items():
            if a.group!=gid:
                continue
            kind,size=art_types[a.name]
            if kind==RAIL:
                nodes[i]=a
            elif not kind:
                extent=rotate(a.rotation,tuple(w*s/2 for w,s in zip(size,a.scale)))
                rails.append((a.position,tuple(map(abs,extent))))
        start=set(nodes)-{a.next_node for a in nodes.values()}
        tiles=level.groups[gid].tiles
        center=centroid(tiles)
        check(len(start)==1 and center==nodes[next(iter(start))].position,level.name+": rail origin")
        widths=[max(t.position[j] for t in tiles)-min(t.position[j] for t in tiles)+1 for j in range(3)]
        check(widths[1]==1 and widths[0]*widths[2]==len(tiles),level.name+": rail platform")
        ends=0
        for s in level.scripts.values():
            if not any(a.entity==("Group",gid) and a.operation=="MovePathToEnd" for a in s.actions):
                continue
            check(len(s.conditions)==1 and s.conditions[0].prop=="GomezInside" and
                  s.conditions[0].value=="True",level.name+": rail starting volume")
            trigger=s.conditions[0].entity[1]
            doors=[j for j,link in enumerate(data.links) if link.source==trigger]
            if doors:
                ends|=1<<doors[0]
            else:
                check(any(any(t.entity==("Volume",trigger) for t in script.triggers) and
                          any(a.operation=="AllowPipeChangeLevel" for a in script.actions)
                          for script in level.scripts.values()),level.name+": rail entry")
                ends|=1<<16
        edges=[]
        current=start.pop()
        while current is not None:
            check(current in nodes,level.name+": broken rail")
            a=nodes.pop(current)
            current=a.next_node
            if current is None:
                break
            b=nodes[current]
            mid=tuple((u+v)/2 for u,v in zip(a.position,b.position))
            wired=any(all(abs(u-v)<=w+.0001 for u,v,w in zip(mid,pos,radius))
                      for pos,radius in rails)
            dx,dy,dz=(abs(u-v) for u,v in zip(a.position,b.position))
            check(sum(bool(x) for x in (dx,dy,dz))==1 and (wired or not dy),level.name+": rail gap")
            mask=15 if wired else (10 if dx else 5)
            seg=b.segment
            check(seg and seg.seconds>0 and not (seg.before or seg.after or any(seg.easing)),
                  level.name+": rail timing")
            edges.append((a.position,b.position,mask,seg.seconds if wired else 0))
        check(edges and not nodes,level.name+": disconnected rails")
        yield gid,center,(widths[0]/2,widths[2]/2),ends,edges


def extract(content,data,tileset,rotate,trile_rotation):
    level=data.level
    data.regions=[]
    actors,shapes,actions=[],[],script_actions(level,data.regions)
    check(len(data.regions)<=3 and not data.flags>>30,level.name+": volume count")
    data.flags|=len(data.regions)<<30
    data.bodies,data.shapes,data.actions=actors,shapes,actions
    data.body_tiles,data.shaped={},{}
    art_types={}
    for a in level.arts.values():
        if a.name not in art_types:
            model=content.open("art objects/"+a.name).art()
            art_types[a.name]=model.actor,model.size
    group_owners={}
    all_tiles=list(blocks(level))
    by_position={}
    for t in all_tiles:
        by_position.setdefault(t.position,[]).append(t)

    def body(kind,key,pos,group=None,flags=0,pivot=None,params=(),extra=0,link=0):
        index=len(actors)
        check(index<256,level.name+": too many interactive objects")
        actors.append((kind,key,-1 if group is None else group,flags,*pos,
                       *(pivot if pivot is not None else pos),*params,
                       *([0]*(4-len(params))),extra,link))
        return index

    def bind(t,index):
        if data.tile.get(id(t),0) and data.tile[id(t)]<DYNAMIC:
            return
        old=data.body_tiles.get(id(t))
        if old is not None and old!=index:
            return
        data.body_tiles[id(t)]=index
        data.tile[id(t)]=DYNAMIC+index

    def attach(group,index):
        if group is None or group not in level.groups:
            return
        group_owners[group]=index
        for t in level.groups[group].tiles:
            candidates=by_position.get(t.position,())
            for real in candidates:
                if real.id==t.id:
                    bind(real,index)
                    break

    def art(a,index):
        if data.art.get(id(a),0)<0:
            data.full_mesh[:]=[p for p in data.full_mesh if p[1] is not a]
        data.art[id(a)]=-1
        data.full_mesh.append((DYNAMIC+index,a))

    # Group settings are independent of their rendering representation.
    for gid,g in level.groups.items():
        if not g.tiles:
            continue
        if not g.actor and len(g.tiles)>1 and all(t.id>=0 and tileset.tiles[t.id].actor==5 for t in g.tiles):
            index=body(RAFT,gid,centroid(g.tiles),gid)
            attach(gid,index)
            continue
        if g.actor not in (27,29,30,31,37,49,78):
            continue
        pos=centroid(g.tiles)
        center=g.center if any(g.center) else pos
        flags=int(g.clockwise) | sum(int(v)<<(i+1) for i,v in enumerate(g.flags))
        params=g.geyser if g.actor==49 else (g.frequency,g.delay)
        top=max(t.position[1] for t in g.tiles)+1
        if g.actor==31:
            host=level.volumes[g.tiles[0].settings.volume]
            check(len(g.tiles)==1 and len(host.faces)==1,level.name+": invalid socket")
            flags=(5,3,2,0).index(host.faces[0])
            params=tuple((a+b)*.5 for a,b in zip(host.start,host.end))
        index=body(g.actor,gid,pos,gid,flags,center,params,round(16*top))
        attach(gid,index)

    # Non-colliding parts of the planetarium. Distances, orientation and
    # arm heights come from the placed models. The two sets of gears are
    # distinguished by authored order. The moon inherits Earth's orbit.
    if level.name=="ORRERY":
        def components(name):
            return [(i,a) for i,a in level.arts.items() if a.name=="ORR_"+name+"AO"]
        def orbit(part,rate,parent=None,phase=0):
            aid,a=part
            origin=a.position if parent is None else actors[parent][4:7]
            index=body(ORRERY,aid,a.position,params=(rate,origin[0],origin[2],phase),
                       extra=0 if parent is None else parent+1)
            art(a,index)
            return index
        sun,=components("SUN")
        sun_id=orbit(sun,.5)
        earth=orbit(components("EARTH")[0],.375,sun_id)
        orbit(components("EARTH_BRANCH")[0],.375,sun_id)
        orbit(components("MOON")[0],.25,earth)
        orbit(components("MOON_BRANCH")[0],.25,earth)
        orbit(components("PLANET_W")[0],.125,sun_id)
        orbit(components("W_BRANCH")[0],.125,sun_id)
        for part in components("SUN_BRANCH"):
            direction=rotate(sun[1].rotation,(0,0,1))
            orbit(part,.5,phase=atan2(direction[0],direction[2]))
        for name,rates in (("S",(1.5,-1.5)),("M",(-.5,)),("L",(.25,-.25))):
            gears=components("COG_"+name)
            check(len(gears)==len(rates),"orrery gear count")
            for part,rate in zip(gears,rates):
                orbit(part,rate)

    speeds={a.entity[1]:tuple(map(float,a.args)) for s in level.scripts.values() for a in s.actions
            if a.operation=="Rotate" and a.entity[0]=="ArtObject"}
    for aid,a in level.arts.items():
        kind,size=art_types[a.name]
        pos=a.position
        flags=int(a.inactive)<<8
        if kind in (35,71):
            # Handle, attached triles, secondary art and any player on the
            # top layer turn about the handle (not about the group bounds).
            index=body(kind,aid,pos,a.group,flags)
            attach(a.group,index)
        elif kind==34:
            period,offset,other,*center=a.spin_params
            axis=tuple(center) if other else pos
            index=body(kind,aid,pos,a.group,flags|a.spin,axis,(period,offset))
            # SpinBlockHost discovers collision-only tiles spatially. Many
            # blocks (especially the large industrial shaft) have no group.
            lo=[floor(v-w*.5) for v,w in zip(axis,size)]
            hi=[floor(v+w*.5) for v,w in zip(axis,size)]
            for t in all_tiles:
                m=tileset.tiles[t.id]
                if m.mesh.indices or m.immaterial:
                    continue
                dims=rotate(trile_rotation(t.phi),m.size)
                if all(l<=v+.5+abs(w)*.5 and h>=v+.5-abs(w)*.5
                       for l,h,v,w in zip(lo,hi,t.position,dims)):
                    bind(t,index)
        elif kind==51:
            center=pos
            for volume in level.volumes.values():
                dims=tuple(abs(x-y) for x,y in zip(volume.start,volume.end))
                candidate=tuple((x+y)*.5 for x,y in zip(volume.start,volume.end))
                if dims==(3,1,3) and all(2*abs(p-c)+d<=s for p,c,d,s in zip(pos,candidate,dims,size)):
                    center=candidate
                    break
            limits={}
            to_end=None
            for stop in level.arts.values():
                cap,dims=art_types[stop.name]
                if cap not in (52,53) or any(abs(stop.position[k]-center[k])>2+dims[k]*.5 for k in (0,2)):
                    continue
                threshold=2+dims[1]*.5+1/32
                gap=stop.position[1]-center[1]
                if cap==53:
                    to_end=gap+.5
                limits[cap]=floor(gap+threshold) if cap==52 else ceil(gap+3.5-threshold)
            check(set(limits)=={52,53},level.name+": missing bolt stops")
            index=body(kind,aid,pos,a.group,flags,center,(limits[52],limits[53],to_end))
            attach(a.group,index)
        elif kind in (44,67,68):
            index=body(kind,aid,pos,a.group,flags,params=(a.wind_back,))
        elif level.name=="STARGATE" and aid in (5,6,7,8):
            check(a.name.startswith("STARGATE_RING_"),"ring model")
            index=body(STARGATE_RING,aid,pos,flags=aid-5)
        elif level.name=="PYRAMID" and aid==217:
            check(a.name=="MOTHERCUBEAO","mother cube")
            index=body(MOTHER_CUBE,aid,pos)
        elif a.name in ("OWL_STATUE_HEADAO","BIG_OWL_HEADAO","OWL_STATUE_DRAPES_BAO"):
            large=a.name=="BIG_OWL_HEADAO"
            reversed_head=a.name=="OWL_STATUE_DRAPES_BAO"
            # Translation is a rotation about the displaced neck.
            dx,dz=(.75,.25) if reversed_head else ((.5,-1.5) if large else (.25,-.75))
            center=(pos[0]-dx,pos[1],pos[2]-dz)
            index=body(OWL_HEAD,aid,pos,flags=int(reversed_head),pivot=center)
            if reversed_head:
                candle=level.arts[14]
                check(candle.name=="CANDLES_BAO","owl candles")
                candle_id=body(OWL_HEAD,14,candle.position,pivot=candle.position)
                art(candle,candle_id)
        elif a.name=="GIANT_SKULLAO":
            index=body(SKULL,aid,pos,a.group)
            attach(a.group,index)
        elif kind in (39,45,77,82):
            facing=rotate(a.rotation,(0,0,1))
            face=max(range(4),key=lambda j:project(j,facing)[2])
            index=body(kind,aid,pos,a.group,flags|face)
        elif a.name.upper().startswith("CLOCKHAND_"):
            index=body(HAND,aid,pos,flags="RBGW".index(a.name.upper()[-3]))
        elif aid in speeds:
            kind=MONOLITH if level.name=="RITUAL" else ROTATION
            index=body(kind,aid,pos,a.group,flags,params=speeds[aid],
                       link=data.group_motion.get(a.group,0))
        else:
            continue
        art(a,index)
    for a in level.arts.values():
        if a.group in group_owners and data.art.get(id(a),0)>=0:
            art(a,group_owners[a.group])

    # Rail meshes stay fixed. Only the group of triles follows the chain.
    for gid,center,radius,ends,edges in tracks(data,art_types,rotate):
        index=body(RAIL,gid,center,gid,ends,params=radius,extra=len(edges))
        attach(gid,index)
        for j,(start,end,mask,seconds) in enumerate(edges):
            body(RAIL_EDGE,j,start,gid,mask,end,(seconds,))

    # Each crystal keeps its authored bit pattern and sound position.
    # Silent tiles in the same pattern share one pose and mesh group.
    # The group still has a separate collider per trile.
    if level.samples and level.song and level.flags[1]:
        tempo=content.open("music/"+level.song).tracked_song().tempo
        sounds=re.findall(r'^SFX\(\w+, "([^"]+)",',schema("sounds.inc"),re.M)
        def effect(s):
            if not s:
                return 0
            key=(level.samples+"/"+s).lower()
            check(key in sounds,level.name+": missing sequencer sample "+key)
            return sounds.index(key)+1
        lanes={}
        for t in all_tiles:
            if tileset.tiles[t.id].actor!=13:
                continue
            q=getattr(t,"settings",None)
            if q is None or q.sequence is None:
                continue
            check(len(q.sequence)==16 and 0<tempo<=500,level.name+": crystal rhythm")
            mask=sum(int(bit)<<i for i,bit in enumerate(q.sequence))
            starts=[i for i,on in enumerate(q.sequence) if on and not q.sequence[i-1]]
            alt=sum(1<<i for i in starts[1::2]) if q.alternate else 0
            audio=effect(q.sample)|(effect(q.alternate)<<16)
            if audio or mask not in lanes:
                pos=tuple(v+.5 for v in t.position)
                index=body(13,t.id,pos,flags=mask|(alt<<16),params=(tempo,),extra=audio)
                if not audio:
                    lanes[mask]=index
            else:
                index=lanes[mask]
            bind(t,index)

    # The pickup, crumbling platform and hazard hosts own individual
    # triles. Destructible clusters share a group trigger but retain
    # individual geometry and their original collision types.
    groups={t.position:k for k,g in level.groups.items() for t in g.tiles}
    for t in all_tiles:
        m=tileset.tiles[t.id]
        if m.actor not in (2,5,6,7,8,9,12,16,17,18,37,61,81) or id(t) in data.body_tiles:
            continue
        pos=tuple(v+.5 for v in t.position)
        glyph=int(m.cubemap[-1]) if m.cubemap and m.cubemap.startswith("ZUISH_BLOCKS_") else 0
        index=body(m.actor,t.id,pos,groups.get(t.position),t.phi,extra=glyph)
        bind(t,index)
    for t in all_tiles:
        index=data.body_tiles.get(id(t))
        if index is None:
            continue
        m=tileset.tiles[t.id]
        if m.immaterial or not all(m.size):
            continue
        q=trile_rotation(t.phi)
        pos=tuple(x+.5+d*.5 for x,d in zip(t.position,rotate(q,m.offset)))
        dims=tuple(map(abs,rotate(q,m.size)))
        faces=[m.faces[normal(i,q,rotate)] for i in range(4)]
        check(all(k in (0,1,2,3,4) for k in faces),level.name+": collider face")
        shapes.append((*pos,*dims,*faces,index))
        data.shaped[id(t)]=len(shapes)
    check(len(shapes)<4096 and len(actions)<=256,level.name+": mechanism table size")
    return actors,shapes,actions
