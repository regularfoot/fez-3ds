"""Convert TrackedSong, level ambience and Sound script events into the NDSP bank."""
import struct
from fez_content import check
from levels import NAMES

AMBIENT,FRACTIONAL,EXCLUSIVE,CUT,MUTE,BELOW,ABOVE=1,2,4,8,16,32,64
PITCHES="c csharp d dsharp e f fsharp g gsharp a asharp b".split()

def pickup_sounds(score,names):
    # ShardNotes starts at C2. In a silent room RefreshSounds uses a
    # C major scale and OpenTreasure uses the matching major chord.
    notes=score.notes if score else (0,2,4,5,7,9,11,12)
    chord=score.chord if score else 0
    check(len(notes)==8 and all(0<=n<=24 for n in notes) and 0<=chord<12,"invalid shard music")
    keys=[PITCHES[n%12]+str(2+n//12) for n in notes]+["assemble_"+PITCHES[chord]+"_maj"]
    return [names["collects/splitupcube/"+path] for path in keys]

def key(name):
    return name.replace(" ^ ","/").replace("\\","/").lower()

def phases(flags):
    return sum(int(v)<<i for i,v in enumerate(flags))

def compile_score(content, bank):
    music={p[6:]:content.open(p).tracked_song() for p in content.index if p.startswith("music/")}
    names={track[2]:i for i,track in enumerate(bank)}
    def sound(path):
        path=key(path)
        if path not in names:
            check(path in content.songs,"missing stem "+path)
            names[path]=len(bank)
            bank.append(("BGM",str(len(bank)),path,"0"))
        return names[path]

    data=bytearray()
    # The 32-cube film switches songs without changing levels. Append
    # a virtual room so existing level and sample indices stay stable.
    for scene in [*NAMES, "film32"]:
        film=scene=="film32"
        level=content.open("levels/"+("VILLAGEVILLE_3D_END_32" if film else scene)).level()
        for first in (False,True):
            song=(level.song or "").lower()
            muted=set(map(key,level.muted))
            heights,override={},{}
            for script in level.scripts.values():
                for trigger in script.triggers:
                    for action in script.actions:
                        if action.entity[0]!="Sound" or not action.args:
                            continue
                        op,args=action.operation,action.args
                        name=key(args[0])
                        if trigger.event=="Start" and trigger.entity[0]=="Level":
                            if any(c.prop!="FirstVisit" or (c.value=="True")!=first
                                   for c in script.conditions):
                                continue
                            if op=="ChangeMusic":
                                song=name
                            if op=="ChangePhases":
                                override[name]=phases(a=="True" for a in args[1:])
                            if op in ("MuteTrack","MuteAmbience"):
                                muted.add(name)
                            if op in ("UnmuteTrack","UnmuteAmbience"):
                                muted.discard(name)
                        elif trigger.event=="GoHigher" and trigger.entity[1] in level.volumes:
                            v=level.volumes[trigger.entity[1]]
                            if op in ("MuteAmbience","UnmuteAmbience","MuteTrack","UnmuteTrack"):
                                heights[name]=((v.start[1]+v.end[1])*.5,
                                               float(args[1]) if len(args)>1 else 0,
                                               BELOW if op.startswith("Mute") else ABOVE)
            if film:
                song="32bit"
            score=music[song] if song else None
            entries=[]
            def part(path,duration,repeats,period,delay,mask,flags):
                path=key(path)
                threshold,fade,zone=heights.get(path,(0,0,0))
                flags|=zone
                if path in muted and not zone:
                    flags|=MUTE
                entries.append(struct.pack("<7HBB2f",sound(path),duration,delay,*repeats,*period,
                                           override.get(path,mask),flags,threshold,fade))
            if score:
                for loop in score.loops:
                    mode=FRACTIONAL*loop.fractional|EXCLUSIVE*loop.exclusive|CUT*loop.cut
                    part(loop.name,loop.length,loop.repeats,loop.trigger,loop.delay,phases(loop.phase),mode)
            for path,phase in level.ambience:
                part(path,0,(1,1),(0,0),0,phases(phase),AMBIENT)
            order=bytes(score.order if score else [])
            check(len(entries)<=32 and len(order)<=24,scene+": song capacity")
            data.extend(struct.pack("<6H24s9H",sorted(music).index(song)+1 if score else 0,
                                   score.tempo if score else 60,score.meter if score else 4,
                                   len(entries),len(order),int(score.random) if score else 0,order,
                                   *pickup_sounds(score,names)))
            data.extend(b"".join(entries))
    return data
