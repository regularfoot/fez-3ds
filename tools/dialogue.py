"""Compile the original dialogue for the upper LCD and its two typefaces."""
from collections import Counter
import re
import struct
from fez_content import check
from levels import NAMES as LEVELS, SIDES

# Group source lines into the same short bursts as the Zu speaker.
# The alien dialogue is only encoded for the Zu font.
HEX = {"A":(3,), "B":(3,3), "C":(4,), "D":(3,3), "E":(3,2),
       "F":(4,), "G":(3,3), "H":(4,)}

NAMES = {"Xavier": "Ксавьер", "Zoe": "Зои", "Izaac": "Исаак", "Mayor McMayor": "Мэр",
         "Oldy": "Старик", "brunette": "Жительница", "blonde": "Учительница", "Geezer":"Гизер"}


def wrap(text, metrics, width):
    """Use each font's real advances, keeping one-letter prepositions attached."""
    lines = []
    for paragraph in text.splitlines():
        words = paragraph.split()
        if not words:
            continue
        costs = [sum(metrics[ch].advance for ch in word) for word in words]
        check(max(costs)<=width,f"word too long in {paragraph}")
        best = [(0, [])]*(len(words)+1)
        for i in reversed(range(len(words))):
            options = []
            used = 0
            for j in range(i,len(words)):
                used+=costs[j] + (metrics[" "].advance if j>i else 0)
                if used>width:
                    break
                score=(width-used)**2+best[j+1][0]
                if len(words[j])==1 and j+1<len(words):
                    score+=width*width//3
                options.append((score,[" ".join(words[i:j+1])]+best[j+1][1]))
            best[i]=min(options)
        lines.extend(best[0][1])
    return lines


def paginate(raw, font):
    lines=wrap(raw,font,322)
    if len(lines)<=4:
        return [lines]
    options=[]
    for boundary in re.finditer(r"\s+",raw.strip()):
        a=raw.strip()[:boundary.start()]
        b=raw.strip()[boundary.end():]
        left,right=wrap(a,font,322),wrap(b,font,322)
        if max(len(left),len(right))>4:
            continue
        word=a.split()[-1]
        penalty=0 if word[-1] in ".!?" else 1 if word[-1] in ",:" else 3
        if len(word)==1:
            penalty+=5
        options.append((5*penalty+abs(len(left)-len(right)),[left,right]))
    if not options:
        return [lines[i:i+4] for i in range(0,len(lines),4)]
    return min(options,key=lambda pair:pair[0])[1]

def encode_line(text, capacity):
    data = text.encode("utf-16le")
    check(len(data) < capacity*2, "string storage exceeded")
    return data.ljust(capacity*2, b"\0")


def center(volume):
    return tuple((a+b)*.5 for a, b in zip(volume.start, volume.end))


def compile_story(content, font, zu, intro, world, output, events=None):
    text = content.open("resources/gametext")
    text.tag()
    tables = {}
    for _ in text.count():
        language = text.text()
        tables[language] = text.mapping(text.text, text.text)
    text.done()
    game = tables[""]
    latin = {g.ch:g for g in font.glyphs}
    symbols = {g.ch:g for g in zu.glyphs}
    pages, manifest = [], []
    if events is None:
        events = []
    def add(group, name, key, focus=0):
        events.append((group,name,focus,key))
        raw = game[key].replace("{RT}", "R").replace("{LT}", "L")
        raw=raw.replace("{LB}","ZL").replace("{RB}","ZR")
        for token,keycap in (("{BACK}","SELECT"),("{X}","X"),("{Y}","Y"),("{A}","A")):
            raw=raw.replace(token,keycap)
        if key=="GEEZER_LETTER":
            # The full letter uses the original sheet of paper in panel.bin.
            pages.append((group,name,focus,[raw.splitlines()[0]]))
        elif group&0x4000:
            # Majesty speakers use the raw string and the Zu typeface.
            # Preserve the authored line breaks, including short lines.
            top=wrap(raw,symbols,322)
            for start in range(0,len(top),4):
                pages.append((group,name,focus,top[start:start+4]))
        elif key.startswith("HEX_"):
            rows = raw.splitlines()
            for n in HEX[key[-1]]:
                top = wrap(" ".join(rows[:n]),symbols,322)
                check(len(top)<=4,(key,top))
                pages.append((group,name,focus,top))
                rows = rows[n:]
            check(not rows, key)
        else:
            for top in paginate(raw,latin):
                pages.append((group,name,focus,top))
        manifest.append(key)

    # Read event IDs and order from Level.Script, including the split at
    # LoadHexahedronAt and the camera destinations in Dot's tour.
    ritual = next(s for s in intro.scripts.values()
                  if any(a.operation=="Say" and a.args[0]=="GEEZER_TOP_A" for a in s.actions))
    trigger = next(q for q in ritual.conditions if q.prop=="GomezInside")
    top = intro.volumes[trigger.entity[1]]
    mail = next(s for s in intro.scripts.values() if any("TUTO_MAIL_2" in a.args and
                a.operation=="ShowScroll" for a in s.actions))
    box = intro.volumes[mail.triggers[0].entity[1]]
    sign = next(t for t in intro.triles.values() if hasattr(t,"settings") and t.settings.text)
    add(1, "Письмо Гизера", "GEEZER_LETTER")
    add(2, "Табличка", sign.settings.text)
    group = 3
    for action in ritual.actions:
        if action.operation == "Say":
            elder = action.entity[1]
            check(intro.npcs[elder].name == "Geezer", "unexpected speaker")
            add(group, "Гизер", action.args[0])
        if action.operation == "LoadHexahedronAt":
            cube = center(intro.volumes[action.entity[1]])
            group = 4
    for letter in HEX:
        add(5 if letter < "F" else (6 if letter == "F" else 8), "Гексаэдр", "HEX_"+letter)
    tour = next(s for s in world.scripts.values()
                if any(a.operation=="SpiralAround" for a in s.actions))
    sights = []
    wait = False
    for action in tour.actions:
        if action.operation == "Wait":
            check(float(action.args[0]) == 1, "unexpected Dot wait")
            wait = True
        if action.operation == "MoveDotWithCamera":
            sights.append(center(world.volumes[action.entity[1]]))
        if action.operation == "Say" and action.entity[0]=="Dot":
            start = len(pages)
            add(7, "Точка", action.args[0], len(sights))
            if wait:
                # Game.Wait belongs to the first LCD page of this speech.
                group,name,focus,text = pages[start]
                pages[start] = (group,name,focus | 0x100,text)
                events[-1] = (group,name,focus | 0x100,action.args[0])
            wait = False
    check(len(sights)==3, "unexpected Dot camera path")
    for base, level in [(100, intro), (200, world)]:
        for i, npc in level.npcs.items():
            for index,(key, _) in enumerate(npc.speech):
                add(base+i, NAMES[npc.name], key,index)
    for group,stem,suffixes in ((9,"BIT","ABCD"),(10,"CUBES_GET","ABC"),(11,"DOOR_OPEN","AB"),
                                (12,"TREASURE","CB"),(13,"KEY","AB"),(14,"LOCKED_DOOR","AB"),
                                (15,"TREASURE_MAP","ABCD"),(16,"ANTI","ABCD"),(17,"MAP_INFO","ABCD"),
                                (19,"INVENTORY","ABCD"),(20,"SECRET","ABCD"),(21,"MAP","ABCDEF")):
        for letter in suffixes:
            add(group,"Точка","DOT_"+stem+"_"+letter)
    core=content.open("levels/memory_core").level()
    tour=next(s for s in core.scripts.values() if any("DOT_CORE_A" in a.args for a in s.actions))
    view=0
    for action in tour.actions:
        if action.operation=="RotateTo":
            view=("Front","Right","Back","Left").index(action.args[0])
        elif action.operation=="Say":
            add(18,"Точка",action.args[0],view)
    holes = [[] for _ in LEVELS]
    for index,name in enumerate(LEVELS):
        if name in (intro.name,world.name):
            continue
        level=content.open("levels/"+name).level()
        for volume in level.volumes.values():
            if getattr(volume, "flags", (False,))[0]:
                check(all(a<b for a,b in zip(volume.start,volume.end)), name+": black hole bounds")
                holes[index].append((*volume.start,*volume.end))
        for i,npc in level.npcs.items():
            if not npc.speech:
                continue
            zuish=level.song=="Majesty"
            check(i<(64 if zuish else 16),name+": speech group")
            group=0x4000+64*index+i if zuish else 300+16*index+i
            actor="Зу" if zuish else {**NAMES,"Ghost":"Призрак","Owl":"Сова"}[npc.name]
            for line,(key,_) in enumerate(npc.speech):
                # Owls and ghosts finish the whole exchange before leaving.
                add(group,actor,key,0 if npc.actor in (38,76) else line)
    # Dot deliberately skips E when introducing the first black hole.
    for letter in "ABCDF":
        add(22,"Точка","DOT_BLACKHOLE_"+letter)
    # Read the trigger, facing, camera destination and order of each
    # exchange from the scripts (including the extra line at door 64).
    gates,targets=[],[]
    for group,(name,index) in enumerate((("zu_city",10),("water_pyramid",5),
                                         ("fractal",6),("arch",5)),23):
        level=content.open("levels/"+name).level()
        script=level.scripts[index]
        if group<25:
            trigger=script.triggers[0]
            check(trigger.entity[0]=="Volume" and trigger.event=="Enter",name+": Dot trigger")
            v=level.volumes[trigger.entity[1]]
            check(len(v.faces)==1,name+": Dot direction")
            gates.append((*v.start,*v.end,SIDES.index(v.faces[0])))
        remote=False
        for action in script.actions:
            if action.operation=="MoveDotWithCamera":
                targets.append(center(level.volumes[action.entity[1]]))
                remote=True
            if action.operation=="Say":
                check(action.entity[0]=="Dot" and (action.args[1]=="False")==remote,
                      name+": Dot speech position")
                add(group,"Точка",action.args[0],int(remote))
        check((group>=25)==remote,name+": missing Dot pan")
    check(len(gates)==len(targets)==2,"Dot destinations")
    check(sum(map(len,holes))<=256 and max(map(len,holes))<=16,"too many black holes")
    check(0 < len(pages) <= 384, "too many speech pages")
    with (output/"story.bin").open("wb") as file:
        sanctuary=content.open("levels/elders").level()
        origin=next(obj.position for obj in sanctuary.arts.values() if obj.name=="NEW_HEXAO")
        middle=tuple(sum(t.position[k] for t in world.triles.values())/len(world.triles)
                     for k in range(3))
        file.write(struct.pack("<4sII", b"FZB8", len(pages), elder))
        for point in (box.start, box.end, top.start, top.end, cube, origin, sign.position,
                      *sights, world.size, middle):
            file.write(struct.pack("<3f", *point))
        for i in [18,19,21,22,27,30,31,32,33,34]:
            v=intro.volumes[i]
            file.write(struct.pack("<6f",*v.start,*v.end))
        route=intro.paths[0].segments
        check(len(route)==16,"unexpected letter path")
        for segment in route:
            hit=(None,"MiscActors/LetterTubeHit","MiscActors/HitFloor").index(segment.camera.sound)
            file.write(struct.pack("<8fI",*segment.destination,segment.seconds,segment.before,
                                   segment.after,*segment.easing[:2],hit))
        for group, name, focus, upper in pages:
            file.write(struct.pack("<3I", group, focus, len(upper)))
            file.write(encode_line(name, 24))
            for line in upper + [""]*(4-len(upper)):
                file.write(encode_line(line,48))
        import navigation
        nodes=navigation.build(content,output,file)
        for group in holes:
            file.write(struct.pack("<B",len(group)))
            for bounds in group:
                file.write(struct.pack("<6f",*bounds))
        for gate in gates:
            file.write(struct.pack("<6fI",*gate))
        for point in targets:
            file.write(struct.pack("<3f",*point))
    return dict(pages=len(pages), holes=sum(map(len,holes)), keys=manifest, groups=dict(Counter(p[0] for p in pages)),nodes=nodes,
                summit=trigger.entity[1], mailbox=mail.triggers[0].entity[1], actor=elder)
