#!/usr/bin/env python3
"""Check the real 3DS LCD transfers from the world controller replay."""
import csv
import sys
import zlib
from pathlib import Path
from math import floor

def verify(path):
    names=(path/"fez-run.bin.txt").read_text().splitlines()
    with (path/"fez-trace.csv").open() as f:
        rows=list(csv.DictReader(f))
    assert rows[-1]["event"]=="stable",rows[-1]
    assert len(set(names))==len(names)
    trace={r["event"]:r for r in rows}
    keys={name:f"stop-{i:03d}" for i,name in enumerate(names,1)}
    log={n:trace[k] for n,k in keys.items()}
    lcd={}
    for name,key in keys.items():
        assert int(log[name]["falls"])==0,name
        frame=(path/f"fez-bottom-{key}.raw").read_bytes()
        assert len(frame)==320*240*3,name
        if log[name]["dot"]=="0":
            assert not any(frame),name
        else:
            ink=len(frame)-frame.count(0)
            assert 5000<ink<180000,(name,ink)
        lcd[name]=zlib.crc32(frame)
        for eye in ("","-right"):
            assert (path/f"fez-{key}{eye}.raw").stat().st_size==400*240*3
    for status in ("setup","underruns","dropped","readErrors","discarded","limited"):
        assert status+"=0" in (path/"fez-audio.txt").read_text().split(),status
    if "paper-face" in log and "treasure-map" in log:
        assert lcd["paper-face"]!=lcd["treasure-map"]
    if "grip-back" in log:
        # Two quarter turns, same grip on the far face of the stone wall.
        front,back=log["vine"],log["grip-back"]
        assert (front["side"],back["side"])==("0","2")
        for field in ("drawX","drawY","drawZ","climbing"):
            assert front[field]==back[field],field
        assert front["climbing"]!="-1"
        def green(name,eye,lo,hi):
            r=log[name]
            x=200+(1 if name=="vine" else -1)*(floor(float(r["drawX"])*24+.5)-floor(float(r["cameraX"])*24+.5))
            y=120+floor(float(r["cameraY"])*24+.5)-floor(float(r["drawY"])*24+.5)
            data=(path/f"fez-{keys[name]}{eye}.raw").read_bytes()
            return sum(data[3*((x+i)*240+239-y+j)+1] for i in range(lo,hi) for j in range(7,22))/(15*(hi-lo))
        for eye in ("","-right"):
            actor=green("grip-back",eye,-5,5)
            wall=(green("grip-back",eye,-10,-5)+green("grip-back",eye,5,10))/2
            assert green("vine",eye,-5,5)>actor*2
            assert 0<actor<.84*wall,(eye,actor,wall)
        print("OK: stationary vine grip, visible sprite and dark silhouette in both eyes")
    if "map-help" in log and "tower" in log:
        assert lcd["tower"]!=lcd["map-help"]
    if "one-cube-glow" in log:
        assert float(log["one-cube-glow"]["z"])>=34.8125
        for prefix in ("one","two"):
            start,end=prefix+"-cube-door",prefix+"-cube-open"
            if end in log:
                assert log[start]["level"]==log[end]["level"] and log[start]["bits"]==log[end]["bits"]
                assert int(log[end]["frame"])>int(log[start]["frame"])+70
                assert all((path/f"fez-{keys[start]}{s}.raw").read_bytes()!=
                           (path/f"fez-{keys[end]}{s}.raw").read_bytes() for s in ("","-right"))
    print(f"OK: {len(log)} stereo stops, {len(set(lcd.values()))} lower LCD states, uninterrupted audio")
    if "chest-closed" in log:
        order="chest-ready chest-lift chest chest-far chest-back chest-rising chest-turn key".split()
        angles=[float(log[n]["drawAngle"]) for n in order]
        assert angles[0]==0 and angles[-1]==4 and angles==sorted(angles),angles
        assert all(log[n]["keys"]=="0" and log[n]["side"]=="0" and log[n]["reward"]=="3" for n in order)
        assert all(log[n]["keys"]=="1" and log[n]["reward"]=="0" for n in ["chest-open","chest-retry"])
        assert len({log[n]["drawFrame"] for n in order})>=6
        print("OK: 360 degree chest orbit, closed / moving / held / credited once")
    if "chest-finished" in log:
        assert log["chest-key"]["keys"]=="0" and log["chest-finished"]["keys"]=="1"
        assert log["village-return"]["anti"]=="2"
    if "map-locked" in log:
        assert log["map-locked"]["menu"]=="0"
    if "map-help" in log:
        assert log["map-help"]["menu"]!="0" and log["map-help"]["level"]=="12"
    if "tread" in log:
        assert log["nature_hub-flyover"]["act"]!="0" and log["nature-in"]["act"]=="0"
        assert log["nature-in"]["side"]=="2" and log["splash"]["grounded"]=="0"
        assert log["tread"]["clip"]=="33" and log["swim"]["clip"]=="34"
        assert abs(float(log["tread"]["y"])-8.03125)<.001
        assert float(log["jump-out"]["y"])>10 and log["wet-grip"]["hanging"]!="-1"
        assert log["dry"]["grounded"]=="1" and float(log["dry"]["y"])==11
        print("OK: Nature flyover, water entry, tread, stroke, jump, grab and climb ashore")
    if "ferry" not in log:
        return
    heights=[]
    for i in range(1,16):
        n="ride-"+str(i)
        r=log[n]
        assert r["ride"]==log["ferry"]["ride"]!="0" and r["grounded"]=="1"
        assert r["side"]=="0" and r["level"]=="12"
        heights.append(float(r["y"]))
        # The source support occupies X=[32,34] at 24 LCD pixels per block.
        # The trace includes the last submitted camera, one tick earlier.
        assert lcd[n]==lcd["ride-1"],(n,"unstable lower display")
        x=200+33*24-floor(float(r["cameraX"])*24+.5)
        y=120+floor(float(r["cameraY"])*24+.5)-floor(float(r["drawY"])*24+.5)
        for eye in ("","-right"):
            data=(path/f"fez-{keys[n]}{eye}.raw").read_bytes()
            def column(dx,dy):
                pos=((x+dx)*240+239-y-dy)*3
                return data[pos:pos+3]
            # Find the grass, the purple stone face below and the empty sky
            # underneath. These monitors are independent of simulated height.
            grass,stone=[],[]
            for dy in range(-8,54):
                line=[column(dx,dy) for dx in range(-11,12)]
                if sum(g>55 and b*2<g for b,g,r in line)>13:
                    grass.append(dy)
                # The cyan sky is also blue-heavy. Only the purple stone
                # has more blue than green by a substantial margin.
                if sum(b>70 and b>r+22 and b>g+25 and g>20 for b,g,r in line)>13:
                    stone.append(dy)
            assert grass and abs(grass[0])<=2,(n,eye,grass)
            assert stone and 3<=stone[0]-grass[0]<=8,(n,eye,grass,stone)
            assert 44<=stone[-1]-grass[0]<=48 and len(stone)>=36,(n,eye,grass,stone)
    assert max(heights)-min(heights)>1.92,heights
    assert log["second-cube"]["bits"]=="16" and log["memory-core"]["level"]=="13"
    print(f"OK: {len(heights)} lift samples in both eyes, y={min(heights):.3f}..{max(heights):.3f}, then 2 cubes and the Core")

if __name__=="__main__":
    verify(Path(sys.argv[1]))
