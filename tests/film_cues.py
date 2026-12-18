"""Read the actual timed audio commands in the 3DS diagnostic recording."""
from pathlib import Path
import csv
import re
import struct
import sys


def events(path,pictures=(),output=None):
    sounds=(Path(__file__).resolve().parents[1]/"source"/"sounds.inc").read_text()
    names=re.findall(r"^SFX\((\w+),",sounds,re.M)
    with path.open("rb") as f:
        magic,rate,eyes,size=struct.unpack("<4s3I",f.read(16))
        if magic not in (b"FZM1",b"FZM2") or rate not in (400,408) or eyes not in (1,2) or size<268:
            raise ValueError("not a diagnostic film")
        stride=1 if magic==b"FZM2" else 2
        if pictures and (stride!=1 or eyes!=2 or rate!=408):
            raise ValueError("the gate test needs both eyes on every tick")
        tick=0
        while raw:=f.read(size):
            if len(raw)!=size:
                raise ValueError("short audio frame")
            count,=struct.unpack_from("<I",raw,size-244)
            if count>12:
                raise ValueError("bad event count")
            for i in range(count):
                number,level,pan,limit,skip=struct.unpack_from("<IffII",raw,size-240+i*20)
                yield tick,tick*rate/24000,names[number],level
            if not tick%stride:
                for eye in range(eyes):
                    n,=struct.unpack("<I",f.read(4))
                    if not 0<n<=96000:
                        raise ValueError("bad picture")
                    if tick in pictures:
                        raw=f.read(n*4)
                        assert len(raw)==n*4
                        output(tick,eye,raw)
                    else:
                        f.seek(n*4,1)
            tick+=1


def door(path,output):
    root=path.parent
    labels=(root/"fez-run.bin.txt").read_text().splitlines()
    with (root/"fez-trace.csv").open() as f:
        rows={r["event"]:r for r in csv.DictReader(f)}
    def row(name):
        return rows[f"stop-{labels.index(name)+1:03}"]
    mode=(root/"fez-test.cfg").read_text().strip()
    start=int(mode.split("@")[1]) if "@" in mode else 0
    end=int(row("gate-open")["frame"])
    x=round(200+(float(row("lights-four")["cameraZ"])-25)*24)
    samples={}
    lights={}
    gold=int(row("lights-four")["bits"])//8
    assert gold+int(row("lights-four")["anti"])==4

    def measure(tick,eye,raw):
        # Count the exposed dark doorway on both sides of Gomez, outside
        # his silhouette and the coloured sockets. Framebuffer order is
        # column-major, starting at the bottom of the LCD.
        columns=[x-17,x-14,x+14,x+17]
        counts=[0]*4
        # Track the top three rows of each socket across the pan. The
        # bottom of the fourth one is briefly behind the red tassel.
        markers=end-237<=tick+start<=end-189
        hue=[-255]*4
        first,last=x-7,x+43
        stop_at=(last if markers else columns[-1]+1)*240
        pos=0
        for b,g,r,n in struct.iter_unpack("4B",raw):
            stop=pos+n+1
            if stop>columns[0]*240 and max(b,g,r)<55:
                for i,u in enumerate(columns):
                    counts[i]+=max(0,min(stop,u*240+183)-max(pos,u*240+87))
            if markers and stop>first*240:
                for u in range(max(first,pos//240),min(last,(stop-1)//240+1)):
                    for j,y in enumerate((86,98,110,122)):
                        if stop>240*u+241-y and pos<240*u+244-y:
                            shade=min(r,g)-b if j<gold else min(b,g)-r
                            hue[j]=max(hue[j],shade)
            pos=stop
            if pos>=stop_at:
                break
        assert pos>columns[-1]*240
        samples.setdefault(tick+start,[]).append(sorted(counts)[2])
        if markers:
            lights.setdefault(tick+start,[]).extend(hue)

    frames=range(end-start-250,end-start+1)
    yield from events(path,frames,measure)
    assert len(samples)==len(frames) and all(len(pair)==2 for pair in samples.values())
    with output.open("w") as f:
        markers=[f"{eye}{i}" for eye in ("left","right") for i in range(1,5)]
        print("tick","left","right",*markers,sep=",",file=f)
        for tick,(left,right) in samples.items():
            print(tick,left,right,*lights.get(tick,[""]*8),sep=",",file=f)


if __name__=="__main__":
    source=Path(sys.argv[1])
    log=door(source,Path(sys.argv[2])) if len(sys.argv)>2 else events(source)
    for tick,time,name,level in log:
        print(f"{tick:6d} {time:9.3f} {name:24s} {level:.2f}")
