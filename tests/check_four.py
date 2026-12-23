"""Verify the four-cube route with real controls, both eyes and the lower LCD."""
from pathlib import Path
import csv
import math
import struct
import sys

import check_expedition
import check_prologue


class Recording:
    def __init__(self,path):
        self.path=path
        labels=(path/"fez-run.bin.txt").read_text().splitlines()
        assert len(labels)==len(set(labels))
        self.keys={n:f"stop-{i:03}" for i,n in enumerate(labels,1)}
        with (path/"fez-trace.csv").open() as source:
            rows=list(csv.DictReader(source))
        self.end=rows[-1]
        assert self.end["event"]=="stable" and self.end["falls"]=="0"
        self.events={r["event"]:r for r in rows}
        self.tape=(path/"fez-run.bin").read_bytes()
        self.magic,self.frames=struct.unpack_from("<4sI",self.tape)
        assert len(self.tape)==8+4*self.frames
        for counter in ("setup","underruns","dropped","readErrors","discarded","limited"):
            assert counter+"=0" in (path/"fez-audio.txt").read_text().split(),counter
        report=dict(v.split("=") for v in (path/"fez-render.log").read_text().split() if "=" in v)
        assert report["fallbacks"]=="0" and report["frames"]==report["stereo"]
        assert 0<int(report["peak"])<int(report["capacity"])

    def at(self,label,bits,room,side=None,reward=None,anti=0):
        row=self.events[self.keys[label]]
        assert row["stereo"]=="1" and row["falls"]=="0",label
        assert int(row["level"])==room and int(row["bits"])==bits,(label,row)
        assert int(row["anti"])==anti and int(row["keys"])==0,label
        if side is not None:
            assert int(row["side"])==side,(label,row)
        if reward is not None:
            assert int(row["reward"])==reward,(label,row)
        assert (self.path/f"fez-bottom-{self.keys[label]}.raw").stat().st_size==320*240*3
        return row

    def eye(self,name,suffix):
        raw=(self.path/f"fez-{self.keys[name]}{suffix}.raw").read_bytes()
        assert len(raw)==400*240*3
        def pixel(x,y):
            i=(x*240+239-y)*3
            return raw[i+2],raw[i+1],raw[i]
        return pixel

    def counter(self,name,value,y=90):
        # Five by five source digits are doubled on the lower screen.
        digits={2:(30,1,15,16,31),3:(30,1,14,1,30),4:(17,17,31,1,1),8:(14,17,14,17,14)}
        data=(self.path/f"fez-bottom-{self.keys[name]}.raw").read_bytes()
        # The two original fonts differ by one pixel of left bearing.
        # Compare the complete glyph and blank columns on either side.
        def matches(origin):
            for dy in range(10):
                for dx in range(-1,11):
                    i=3*((origin+dx)*240+239-y-dy)
                    ink=min(data[i:i+3])>230
                    if ink!=(0<=dx<10 and bool(digits[value][dy//2] & (16>>(dx//2)))):
                        return False
            return True
        assert sum(matches(x) for x in (64,65))==1,(name,value,y)

    def gate(self,name,cubes,state,anti=0):
        row=self.at(name,cubes*8,13,1,anti=anti)
        if anti:
            self.counter(name,cubes,64)
            self.counter(name,anti,115)
        else:
            self.counter(name,cubes)
        assert row["grounded"]=="1" and row["atDoor"]=="1",name
        x=round(200+(float(row["cameraZ"])-25)*24)
        for side in ("","-right"):
            pixel=self.eye(name,side)
            slots=[sum(gold(pixel(i,j)) for i in range(x-6,x+6) for j in range(y-5,y+5))
                   for y in (86,98,110,122)]
            # The last socket overlaps the red tassel at the lower edge.
            assert [v>18 for v in slots]==[state=="shut" and k<cubes for k in range(4)],(name,side,slots)
            blue=[sum(r<70 and g>100 and b>210 for i in range(x-6,x+6) for j in range(y-5,y+5)
                      for r,g,b in (pixel(i,j),)) for y in (86,98,110,122)]
            assert [v>18 for v in blue]==[state=="shut" and cubes<=k<cubes+anti for k in range(4)],(name,side,blue)
            black=[sum(max(pixel(i,j))<55 for i in range(x-16,x+16) for j in range(y-3,y+3))
                   for y in (75,100,115)]
            assert [v>150 for v in black]==[state=="open",state!="shut",state!="shut"],(name,side,black)
        return int(row["frame"])

    def assembly(self):
        for name in ("third-burst","third-prize"):
            self.at(name,24,30,1,2)
            self.counter(name,8,64)
            self.counter(name,2,115)
            for eye in ("","-right"):
                pixel=self.eye(name,eye)
                area=sum(gold(pixel(x,y)) for x in range(165,215) for y in range(86,125))
                assert area>230,(name,eye,area)
        self.at("third-cube",24,30,1,0)
        self.counter("third-cube",3)


def gold(rgb):
    r,g,b=rgb
    return r>190 and g>151 and b<128 and r>g


def locked(path):
    trial=Recording(path)
    assert trial.end["level"]=="13" and trial.end["bits"]=="24"
    trial.assembly()
    a=trial.gate("three-lights",3,"shut")
    b=trial.gate("three-still-locked",3,"shut")
    assert b-a>=60
    assert all(struct.unpack_from("<H",trial.tape,8+4*i)[0]&64 for i in range(a+1,b+1))
    print("OK: 24 bits, three gold sockets, gate remains shut for 60 ticks holding Up")


def mixed(path):
    trial=Recording(path)
    assert trial.end["level"]=="21" and trial.end["bits"]=="16" and trial.end["anti"]=="2"
    trial.gate("lights-four",2,"shut",2)
    trial.gate("gate-shake",2,"shut",2)
    trial.gate("gate-rise",2,"lifting",2)
    opened=trial.gate("gate-open",2,"open",2)
    if (path/"fez-lift.csv").exists():
        check_lift(path/"fez-lift.csv",opened,gold=2)
    trial.at("village-wall",16,21,3,anti=2)
    print("OK: two golden cubes and two anti-cubes, gold and blue sockets, passage to Wall Village")


def check_audio(run):
    # film_cues.py reads the commands submitted to the 3DS mixer before
    # video encoding. Check the notes against the stops from the same run.
    cues=(run.path/"fez-cues.txt").read_text().splitlines()
    events=[]
    for line in cues:
        tick,time,sound,level=line.split()
        assert abs(float(time)-.017*int(tick))<.001 and int(tick)<run.frames,line
        if float(level)>0:
            events.append((int(tick),sound))
    def at(key):
        return int(run.events[run.keys[key]]["frame"])
    def ticks(name):
        return [t for t,s in events if s==name]
    # Villageville, Clear Skies, then Spire, silence (Arch), Forgotten.
    # Changing rooms changes the scale, preserving the current slot.
    scale="A2 B2 Csharp3 D3 E3 Fsharp3 Gsharp3 A3".split()
    notes=[(t,s[4:]) for t,s in events if s.startswith("Note")]
    chords=[(t,s[5:]) for t,s in events if s.startswith("Chord")]
    assert [s for t,s in notes]==scale*2+"C2 D2 E2 F2 G2 C3 Csharp3 Dsharp3".split(),notes
    assert [s for t,s in chords]==["A","A","A","Dsharp","Dsharp"],chords
    for t,_ in notes[7::8]:
        assert [x-t for x,_ in chords if 0<x-t<260]==[177]
    sequence=["BeamAppear","Beam","Matrix","StarTrails","Whiteout","TinyBeam","BeamGrow","Explode"]
    assert [s for t,s in events if s in sequence]==sequence
    assert ticks("DotHello")[0]<=at("dot-arrives")<ticks("DotHello")[0]+10
    assert len(ticks("LesserRise"))==len(ticks("LesserActivate"))==1
    assert at("fourth-loose")<chords[-1][0]<at("fourth-pickup")
    assert at("fourth-reward")<ticks("LesserRise")[0]<at("gate-rising")
    assert at("lesser")<ticks("LesserActivate")[0]<at("warp-on")
    lights=[t for t in ticks("Light") if t>at("warped")]
    assert len(lights)==4 and lights[-1]<at("lights-four")
    assert all(3<=b-a<=6 for a,b in zip(lights,lights[1:])),lights
    assert sum(t>at("gate-open") for t in ticks("Enter"))==3
    print("OK: beam, Dot, 24 notes across 5 arrangements, A and D# chords, warp, four lights and three crossings")


def check_lift(file,opened,gold=4):
    with file.open() as f:
        rows=list(csv.DictReader(f))
    assert [int(r["tick"]) for r in rows]==list(range(opened-250,opened+1))
    # BitDoorState shakes for .5s and rises by four triles over 3s.
    # The gate-open stop follows three idle ticks on the controller.
    motion=math.ceil(3.5/.017)
    error=0
    for row in rows:
        left,right=int(row["left"]),int(row["right"])
        t=(int(row["tick"])-opened+3+motion)*.017
        phase=max(0,min(1,(t-.5)/3))
        height=4*24*(.5-.5*math.cos(math.pi*phase))
        error=max(error,abs(left-height),abs(right-height))
        assert abs(left-right)<=2 and error<2,(row,height)
    print(f"OK: gate opening in {len(rows)} stereo frames, 96 px travel, max error {error:.2f} px")
    sockets=[row for row in rows if row.get("left1")]
    assert len(sockets)==49,"run tests/film_cues.py with the lift CSV output"
    # Measure hue against the closed door and the fullbright source
    # textures. Each plane follows a delayed sine ease-in on the LCD.
    error=0
    for eye in ("left","right"):
        illuminated=[]
        for i in range(4):
            low,high=(-54,165) if i<gold else (-13,206)
            levels=[(int(row[f"{eye}{i+1}"])-low)/(high-low) for row in sockets]
            for tick,value in enumerate(levels,1):
                time=max(0,min(1,.034*tick-i/(.666*4+3.996)))
                error=max(error,abs(value-(1-math.cos(time*math.pi/2))))
            illuminated.append(next(t for t,value in enumerate(levels) if value>=.99))
        assert illuminated==[29,33,38,42],(eye,illuminated)
    assert error<.025,error
    print(f"OK: four socket fades across {len(sockets)} stereo frames, max colour error {error:.3f}")


def verify(path,complete=True):
    run=Recording(path)
    assert run.magic==b"FZK3" and run.end["level"]=="21" and run.end["bits"]=="32"
    assert run.end["maps"]=="1" and run.end["anti"]==run.end["keys"]=="0"
    if complete:
        check_prologue.verify(path)
        check_expedition.verify(path)
        if (path/"fez-cues.txt").exists():
            check_audio(run)
        run.at("first-bit",1,3)
        run.at("whole-cube",8,3)
        run.at("second-cube",16,12)
        run.gate("two-lights",2,"shut")
        for label,bits,room in (("forest-high",17,19),("forest-low",18,19),
                                ("arch-below",19,25),("arch-platform-bit",20,25),
                                ("arch-last",21,25),("tunnel-turn",22,30),("gap",23,30)):
            run.at(label,bits,room)
    run.assembly()
    run.at("fourth-loose",24,30,1,0)
    for name in ("fourth-pickup","fourth-show","fourth-reward"):
        run.at(name,24,30,1,2)
        run.counter(name,3)
    run.at("fourth",32,30,1,0)
    run.counter("fourth",4)
    for eye in ("","-right"):
        before=run.eye("fourth-loose",eye)
        # The longer path via the tunnel reaches the summit at night.
        # Check the whole projected cube, including its shaded faces.
        body=[(i,j) for i in range(137,188) for j in range(68,116)
              for r,g,b in (before(i,j),) if r>111 and g>94 and b<128 and r>g>b+35]
        assert 740<len(body)<1140,(eye,len(body))
        for axis in zip(*body):
            assert 30<=max(axis)-min(axis)<=44,(eye,min(axis),max(axis))
        active=run.eye("warp-on",eye)
        # Star-filled aperture must never draw through the levitating hero.
        hero=[(i,j) for i in range(150,180) for j in range(66,117)
              if min(active(i,j))>111]
        assert 145<len(hero)<320,(eye,len(hero))
        # A two-pixel star at the bottom of the aperture can also be white.
        body_rows=[y for y in range(66,117) if sum(yy==y for _,yy in hero)>=3]
        assert 20<=len(body_rows)<=26 and max(body_rows)-min(body_rows)<=26
        if "warp-flash" in run.keys:
            flash=run.eye("warp-flash",eye)
            assert min(min(flash(x,y)) for x in range(0,400,9) for y in range(0,240,9))>250
            for label in ("beam-white","closing"):
                image=run.eye(label,eye)
                assert min(min(image(x,y)) for x in range(0,400,9) for y in range(0,240,9))<225
    lift=[float(run.at(s,32,30,1)["drawY"]) for s in ("lesser","warp-on","ascending","ascending2")]
    assert lift==sorted(lift) and lift[-1]-lift[0]>2,lift
    run.at("warped",32,19,1)
    first=run.gate("lights-four",4,"shut")
    shake=run.gate("gate-shake",4,"shut")
    rise=run.gate("gate-rise",4,"lifting")
    opened=run.gate("gate-open",4,"open")
    assert 20<=shake-first<=30 and shake<rise<opened and opened-first>=180
    if (path/"fez-lift.csv").exists():
        check_lift(path/"fez-lift.csv",opened)
    run.at("village-wall",32,21,3)
    run.gate("gate-return",4,"open")
    run.at("through-again",32,21,3)
    for label in ("lesser","warped","village-wall","through-again"):
        run.counter(label,4)
    print("OK: lower LCD shows 8 parts + 2 cubes, then 3 and 4 after the respective rewards")
    assert run.end["turns"]=="109" and run.end["transitions"]=="32"
    print(f"OK: {run.frames} ticks, 109 turns, 32 transitions, 24 bits + 1 whole cube, warp, gate lift, cross, return, cross")


if __name__=="__main__":
    verify(Path(sys.argv[1]),"--tail" not in sys.argv)
    if len(sys.argv)>2 and not sys.argv[2].startswith("--"):
        locked(Path(sys.argv[2]))
    if len(sys.argv)>3 and not sys.argv[3].startswith("--"):
        mixed(Path(sys.argv[3]))
