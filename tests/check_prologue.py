"""Verify the cold-boot controller replay, including the two title sequences."""
import csv
from pathlib import Path
import re
import struct
import subprocess
import sys
import check_ceremony
import check_dot
import check_letter


def speech(path,names,events,complete=True):
    sent=[]
    for i,name in enumerate(names,1):
        if not re.fullmatch(r'(?:elder|hello|gift|dot)-(?:[0-9]+|button)',name):
            continue
        key=f'stop-{i:03}'
        if key not in events:
            assert not complete
            break
        row=events[key]
        page=int(row["page"])
        assert page>=0 and int(row["drawPage"])==page,(name,row)
        button=name.endswith('-button')
        if button:
            assert page==sent[-1][1] and int(row["frame"])>sent[-1][3]+18
        sent.append((i,page,int(button),int(row["frame"])))
    if complete:
        dot_count=sum(bool(re.fullmatch(r'dot-[0-9]+',s)) for s in names)
        assert dot_count in (32,33)
        assert len(sent)==23+dot_count and len({e[1] for e in sent})==19+dot_count
    if sent:
        subprocess.run(["build/dialogue-test","--lcd",path],
                       input="".join(f"{i} {page} {button}\n" for i,page,button,t in sent),
                       text=True,check=True)


def verify(path,sharp=False):
    names=(path/"fez-run.bin.txt").read_text().splitlines()
    assert len(set(names))==len(names)
    replay=(path/"fez-run.bin").read_bytes()
    magic,steps=struct.unpack_from("<4sI",replay)
    assert magic==b"FZK3" and len(replay)==8+steps*4
    with (path/"fez-trace.csv").open() as source:
        rows=list(csv.DictReader(source))
    assert rows[-1]["event"]=="stable",rows[-1]
    events={r["event"]:r for r in rows}
    keys={name:f"stop-{i:03}" for i,name in enumerate(names,1)}
    log={n:events[k] for n,k in keys.items()}
    counters=[int(row["frame"]) for row in log.values()]
    assert counters==[i for i in range(steps) if struct.unpack_from("<H",replay,10+4*i)[0]]
    def screen(name,eye=""):
        frame=(path/f"fez-{keys[name]}{eye}.raw").read_bytes()
        assert len(frame)==400*240*3
        return frame
    for name,row in log.items():
        assert row["falls"]=="0" and row["stereo"]=="1",name
        for eye in ("","-right"):
            screen(name,eye)
        lower=(path/f"fez-bottom-{keys[name]}.raw").read_bytes()
        assert len(lower)==320*240*3
        if row["dot"]=="0":
            assert not any(lower),name
    for eye in ("","-right"):
        # A red 1x1 face projected at 240/14 pixels per world unit.
        # Its centre is 2.5 units above the middle of the screen.
        face=screen("notice",eye)
        red=[]
        for x in range(160,240):
            for y in range(28,101):
                i=3*(240*x+239-y)
                b,g,r=face[i:i+3]
                if r>245 and max(g,b)<90:
                    red.append((x+.5,y+.5))
        assert 260<=len(red)<=330,(eye,len(red))
        for expected,coords in zip((200,120-2.5*240/14),zip(*red)):
            assert abs(sum(coords)/len(coords)-expected)<.5
        counts=[sum(x>20 for x in screen(name,eye)) for name in ("first-pixel","zoom","room-close")]
        assert 0<counts[0]<1000<counts[1]<50000<counts[2],counts
    for name in ("room-awake","out","vine-top","with-fez","world","side","back-home"):
        assert screen(name)!=screen(name,"-right"),name
    for name,level in (("room-awake",0),("out",1),("elder-1",1),("hello-1",18),("prompt",18),
                       ("with-fez",2),("dot-1",3),("world",3),("back-home",2)):
        assert int(log[name]["level"])==level,(name,log[name])
    assert log["hat-contact"]["fez"]=="0" and log["burst"]["fez"]=="1"
    assert log["dot-1"]["dot"]=="0" and log["back-home"]["dot"]=="1"
    assert log["world"]["side"]=="0" and log["side"]["side"]=="1"
    assert log["back-home"]["grounded"]=="1"
    check_letter.verify(path,sharp)
    speech(path,names,events)
    check_ceremony.verify(path)
    if "dot-flight-13" in keys:
        check_dot.verify(path)
    audio=(path/"fez-audio.txt").read_text().split()
    for counter in ("setup","underruns","dropped","readErrors","discarded","limited"):
        assert counter+"=0" in audio,audio
    diag=dict(re.findall(r"(\w+)=(\d+)",(path/"fez-render.log").read_text()))
    assert diag["fallbacks"]=="0" and diag["stereo"]==diag["frames"]
    assert int(diag["peak"])<int(diag["capacity"])
    if "matrix-trails" in keys:
        sky,uploads,peak,clipped=(int(diag[key]) for key in
                                ("skyFrames","skyUploads","skyPeak","skyClipped"))
        assert sky>5000 and 1000<uploads<sky-130,(sky,uploads)
        assert 5500<peak<=6400 and clipped==0,(peak,clipped)
        print(f"OK: {sky} sky frames, {uploads} uploads, {peak} peak stars, none clipped")
    finish="Wall Village" if "through-again" in log else "home"
    print("OK",steps,"controller ticks,",len(log),f"stereo checks, first boot to {finish}, no falls or audio errors")


if __name__=="__main__":
    verify(Path(sys.argv[1]),"--point" in sys.argv)
