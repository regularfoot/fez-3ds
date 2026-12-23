"""Verify Continue on a second launch with only the test SD journal carried over."""
import csv
from pathlib import Path
import re
import struct
import sys
from save_record import FOUR_WRITES, record

from check_four import Recording


def make_tape(folder):
    # Reuse the exact title screen controls and the return trip. A used
    # slot selects Continue by default instead of showing the intro zoom.
    source=folder/"four.bin"
    names=(folder/"four.bin.txt").read_text().splitlines()
    data=source.read_bytes()
    tag,total=struct.unpack_from("<4sI",data)
    steps=list(struct.iter_unpack("<HH",data[8:]))
    assert tag==b"FZK3" and total==len(steps)
    stops={names[n-1]:i for i,(_,n) in enumerate(steps) if n}
    confirm=stops["new-game"]+1
    assert steps[confirm]==(1,0)
    resume=stops["village-wall"]+1
    buttons=[key for key,_ in steps[:confirm+1]]+[0]*80+[key for key,_ in steps[resume:]]
    offset=confirm+1+80-resume
    marks={stops["slot"]:"slot",confirm-1:"continue",resume+offset-1:"restored",
           stops["gate-return"]+offset:"gate-return",stops["through-again"]+offset:"through-again"}
    indices={tick:i for i,tick in enumerate(marks,1)}
    with (folder/"continue.bin").open("wb") as out:
        out.write(struct.pack("<4sI",tag,len(buttons)))
        for tick,key in enumerate(buttons):
            out.write(struct.pack("<HH",key,indices.get(tick,0)))
    (folder/"continue.bin.txt").write_text("\n".join(marks.values())+"\n")

    # Start with the return-home slot from the prologue. Climb onto the
    # roof, enter the shadow, and use START to force an ordinary write.
    # The next boot uses nothing except those two slot files.
    rooftop=folder/"shadow.bin"
    trace=list(struct.iter_unpack("<HH",rooftop.read_bytes()[8:]))
    roof_labels=(folder/"shadow.bin.txt").read_text().splitlines()
    split=next(i for i,(_,n) in enumerate(trace) if n and roof_labels[n-1]=="behind")
    title=[(key,0) for key in buttons[:confirm+1]]+[(0,0)]*80
    park=title+trace[:split+1]+[(0,0)]*20+[(8,0)]+[(0,0)]*90
    parked=roof_labels[:roof_labels.index("behind")+1]+["paused"]
    park[-4]=(0,len(parked))
    after=title[:-1]+[(0,1)]+[(key,n-1 if n else 0) for key,n in trace[split+1:]]
    for name,pads,labels in (("roof-save",park,parked),("roof-resume",after,roof_labels[1:])):
        with (folder/(name+".bin")).open("wb") as out:
            out.write(struct.pack("<4sI",tag,len(pads)))
            for step in pads:
                out.write(struct.pack("<HH",*step))
        (folder/(name+".bin.txt")).write_text("\n".join(labels)+"\n")


def journal(folder,initial,*,four=True):
    with (folder/"fez-trace.csv").open() as f:
        rows=[r for r in csv.DictReader(f) if r["event"].startswith("save-")]
    assert rows and not any(r["event"]=="save-error" for r in rows)
    last=initial+len(rows)
    assert [r["event"] for r in rows]==[f"save-{i}" for i in range(initial+1,last+1)]
    indexes=[]
    for suffix in ("a","b"):
        data=(folder/"fez-replay"/("slot1."+suffix)).read_bytes()
        serial,slot,fields=record(data)
        assert slot==0 and serial%2==(suffix=="a")
        flags,level,_,side=fields[:4]
        # Reading the letter is optional on the third start after both
        # endings. The short route explicitly reads it before the summit.
        required=31 if four else 29
        assert flags&required==required,fields
        if four:
            assert fields[-3:]==(32,0,0),fields
            assert (level,side)==((21,3) if serial==last else (13,1)),fields
            if serial==last:
                assert fields[5:8]==(20.5,16.,21.)
        indexes.append(serial)
    assert sorted(indexes)==[last-1,last]
    return rows,last


def compare_writes(before,host_log):
    expected=[tuple(map(int,m)) for m in re.findall(
        r"^Autosave (\d+) on tick (\d+) in \w+, bits (\d+),",host_log.read_text(),re.M)]
    observed=[(int(r["event"][5:]),int(r["frame"])+1,int(r["bits"])) for r in before]
    assert len(expected)==len(observed)>0,(len(expected),len(observed))
    for pc,arm in zip(expected,observed):
        assert pc==arm,("serial, tick, bits",pc,arm)
    print(f"OK: all {len(before)} 3DS writes match host serial, tick and gold count")


def verify(full,continued,host_log=None):
    first=Recording(full)
    before,serial=journal(full,0)
    assert first.end["level"]=="21" and first.end["bits"]=="32"
    assert serial==FOUR_WRITES
    assert before[0]["bits"]=="0" and before[-1]["bits"]=="32"
    print(f"OK: {serial} verified saves in the full 3DS route, last on tick {int(before[-1]['frame'])+1}")
    if host_log:
        compare_writes(before,host_log)
    # The loose cube's reward is complete and the slot has just been
    # written. Check the original rotating red face in LCD coordinates.
    frame=int(first.events[first.keys["fourth"]]["frame"])-1
    save=max(int(r["frame"]) for r in before if int(r["frame"])<=frame)
    assert 6<=frame-save<=35
    for eye in ("","-right"):
        pixel=first.eye("fourth",eye)
        red=[(x+.5,y+.5) for x in range(343,371) for y in range(186,214)
             for r,g,b in (pixel(x,y),) if r>240 and max(g,b)<30]
        assert 250<len(red)<330,(eye,len(red))
        for expected,positions in zip((200+5.5*400/14,200),zip(*red)):
            assert abs(sum(positions)/len(positions)-expected)<.6
    print("OK: save indicator in both eyes at the fourth cube")
    run=Recording(continued)
    _,last=journal(continued,serial)
    assert last>serial and run.end["transitions"]=="2" and run.end["falls"]=="0"
    for label in ("restored","through-again"):
        row=run.at(label,32,21,3)
        assert row["maps"]=="1" and row["grounded"]=="1" and row["atDoor"]=="1"
        assert tuple(float(row[k]) for k in ("x","y","z"))==(20.5,16.,21.)
        run.counter(label,4)
        for eye in ("","-right"):
            run.eye(label,eye)
    run.gate("gate-return",4,"open")
    # Taking the shortcut to Play is evidence of Continue. A fresh game
    # at this tick would still be moving through the star field.
    assert run.frames<2000
    print(f"OK: restarted in WALL_VILLAGE with 4 cubes, open gate both ways, save {last}, CRCs match")


if __name__=="__main__":
    if sys.argv[1]=="--build":
        make_tape(Path(sys.argv[2]))
    else:
        verify(*map(Path,sys.argv[1:]))
