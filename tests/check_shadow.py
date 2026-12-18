"""A moving player should neither be pulled forward nor vanish behind a facade."""
from pathlib import Path
import csv
import struct
import sys
import zlib
import film_cues


def movement(path,stops,record):
    # Full-rate stereo capture. Inspect the entire path across the roof,
    # excluding the two camera rotations. A villager passes on the
    # ledge during sunset. Its white sprite starts at line 135, below
    # Gomez's head. Count the body in columns that reach the head strip.
    tape=(path/"fez-run.bin").read_bytes()
    buttons=[held for held,_ in struct.iter_unpack("<HH",tape[8:])]
    turn=next(t for t in range(stops["skid"],len(buttons)) if buttons[t] & (256|512))
    initial=range(stops["behind"]-14,stops["reverse"]+1)
    held=range(stops["held"]-15,turn)
    ticks=set(initial).union(held)
    samples={}

    def measure(tick,eye,raw):
        pos=0
        body=[0]*245
        head=set()
        for b,g,r,n in struct.iter_unpack("4B",raw):
            stop=pos+n+1
            if stop>125*240 and min(b,g,r)>213:
                for x in range(max(pos//240,125),min(stop//240+1,245)):
                    a=max(pos-x*240,87)
                    b=min(stop-x*240,117)
                    if b>a:
                        body[x]+=b-a
                        if b>105:
                            head.add(x)
            pos=stop
            if pos>=245*240:
                break
        assert pos>=245*240
        samples.setdefault(tick,[]).append(sum(body[x] for x in head))

    if record:
        list(film_cues.events(path/"fez-film.bin",ticks,measure))
    else:
        with (path/"fez-shade.csv").open() as f:
            for row in csv.DictReader(f):
                samples[int(row["tick"])]=[int(row["left"]),int(row["right"])]
    assert set(samples)==ticks and all(len(pair)==2 for pair in samples.values())
    for eye in (0,1):
        on=[t for t in initial if samples[t][eye]]
        assert on and on==list(range(on[0],on[-1]+1)),eye
        assert abs(on[0]-stops["edge"])<=3 and on[-1]<stops["reverse"]-40
        assert samples[stops["clear"]][eye]>140
        assert all(samples[t][eye]==0 for t in held),eye
        assert sum(10<samples[t][eye]<140 for t in on)>=10
    if record:
        with record.open("w") as f:
            print("tick,left,right",file=f)
            for tick,(left,right) in samples.items():
                print(tick,left,right,sep=",",file=f)
    print(f"OK: {len(ticks)} stereo frames on the rear roof, one visible interval per eye, none during reversal")


def verify(path,record=None):
    names=(path/"fez-run.bin.txt").read_text().splitlines()
    with (path/"fez-trace.csv").open() as stream:
        events={row["event"]:row for row in csv.DictReader(stream)}
    end=events["stable"]
    resumed=names[0]=="behind"
    assert end["turns"]==("6" if resumed else "8") and end["falls"]=="0"
    assert names[-2:]==["held","skid"]
    positions={}
    for i,name in enumerate(names,1):
        key=f"stop-{i:03}"
        row=events[key]
        front=name in ("side-lit","lit")
        assert row["stereo"]=="1" and row["side"]==("0" if front else "2")
        assert row["grounded"]=="1"
        assert abs(float(row["drawY"])-26)<.01 and abs(float(row["drawZ"])-38.5)<.01
        positions[name]=float(row["drawX"])
        x=round(200+(1 if front else -1)*(float(row["drawX"])-float(row["cameraX"]))*24)
        y=round(120+(float(row["cameraY"])-float(row["drawY"]))*24)
        for eye in ("","-right"):
            data=(path/f"fez-{key}{eye}.raw").read_bytes()
            assert len(data)==400*240*3

            def pixel(u,v):
                off=((x+u)*240+239-y-v)*3
                return data[off:off+3]

            def luma(left):
                return sum(sum(pixel(u,v)) for u in range(left,left+7) for v in range(-21,-10))

            whites=sum(min(pixel(u,v))>213 for u in range(-11,12) for v in range(-27,-2))
            if front or name=="clear":
                assert whites>140,(name,eye,whites)
            elif name=="edge":
                assert whites<40,(name,eye,whites)
            else:
                # A white sprite and an entirely missing sprite must both fail.
                body=luma(-7)+luma(0)
                fence=luma(-15)+luma(9)
                assert whites<8 and .25*fence<body<.8*fence,(name,eye,whites,body,fence)
    walk=[positions[k] for k in ("behind","stride","run","edge","clear")]
    assert walk==sorted(walk)
    assert walk[-1]-walk[0]>2.5 and abs(positions["reverse"]-walk[0])<.05
    assert positions["held"]>positions["skid"]>positions["lit"]
    print("OK: walk, run, emerge and return, depth 38.5 on both LCD views")
    if record or (path/"fez-shade.csv").exists():
        movement(path,{name:int(events[f"stop-{i:03}"]["frame"]) for i,name in enumerate(names,1)},record)


def reboot(parked,continued):
    def trace(root):
        labels=(root/"fez-run.bin.txt").read_text().splitlines()
        with (root/"fez-trace.csv").open() as f:
            events={r["event"]:r for r in csv.DictReader(f)}
        assert "stable" in events and "save-error" not in events
        last=max(int(k[5:]) for k in events if k.startswith("save-"))
        raw=(root/"fez-replay"/("slot1.a" if last&1 else "slot1.b")).read_bytes()
        assert len(raw)==2400 and struct.unpack_from("<4sII",raw)==(b"F3S2",last,0)
        assert zlib.crc32(raw[:-4])==struct.unpack_from("<I",raw,len(raw)-4)[0]
        flags,level,_,side,_,x,y,z=struct.unpack_from("<5I3f",raw,len(raw)-56)
        assert flags&32 and level==3 and side==2
        assert abs(x-36.502)<.005 and y==26 and z==38.5
        return events[f'stop-{labels.index("behind")+1:03}'],last,raw
    start,serial,data=trace(parked)
    restored,after,_=trace(continued)
    assert after==serial+1 and (continued/"fez-replay"/("slot1.a" if serial&1 else "slot1.b")).read_bytes()==data
    for field in ("level","side","x","y","z","grounded","bits","keys","anti","maps"):
        assert start[field]==restored[field],field
    print(f"OK: roof save {serial} read back in a fresh launch at {restored['x']}, 26, 38.5")
    verify(continued)


def compare_visibility(day,sunset):
    def samples(root):
        with (root/"fez-shade.csv").open() as f:
            data=[(int(r["tick"]),int(r["left"])>0,int(r["right"])>0)
                  for r in csv.DictReader(f)]
        return [(t-data[0][0],left,right) for t,left,right in data]
    original=samples(day)
    resumed=samples(sunset)
    assert len(original)==327 and original==resumed
    print(f"OK: Gomez visible at the same instants in daylight and after Continue at sunset, {len(original)} stereo frames")


if __name__=="__main__":
    if sys.argv[1]=="--reboot":
        reboot(*map(Path,sys.argv[2:]))
    elif sys.argv[1]=="--compare":
        compare_visibility(*map(Path,sys.argv[2:]))
    else:
        verify(*map(Path,sys.argv[1:]))
