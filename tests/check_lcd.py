"""Verify small F3L1 recordings locally. No upload of framebuffer dumps."""
import argparse
import csv
import json
from pathlib import Path
import struct
import statistics

from check_biomes import NAMES, read as read_biomes
from check_views import SCALE_CHOICES, SCALE_FRAMES, SCALE_ZOOMS, scale_pixels, stats

HEAD=struct.Struct("<4sHHHBBI")
SIZE=40*24*3
MASK=400*240//8
MODES=("biomes-mono","scale-check-mono","scale-check")


def sample(stream,level,value,frame,eye,masked):
    tag=f"scene {level}, step {value}, frame {frame}, eye {eye}"
    header=stream.read(HEAD.size)
    size=SIZE+MASK*int(masked)
    if header!=HEAD.pack(b'F3L1',level,value,frame,eye,int(masked),size):
        raise ValueError(f"{tag}: missing or misordered LCD recording")
    buf=stream.read(size)
    if len(buf)!=size:
        raise ValueError(f"{tag}: truncated LCD recording")
    grid=buf[:SIZE]
    if grid==grid[:3]*(SIZE//3) and not (NAMES[level]=='HEX_REBUILD' and min(grid)>=245):
        raise ValueError(f"{tag}: blank display")
    return grid,buf[SIZE:]


def grid_rgb(raw):
    """Match the ARM tile average from an independent column-major raw file."""
    if len(raw)!=288000:
        raise ValueError("Invalid raw top screen size")
    # Summing the ten runs separately avoids an allocation per pixel.
    out=bytearray()
    for y in range(230,-1,-10):
        for x in range(0,400,10):
            for c in (2,1,0):
                start=(x*240+y)*3+c
                total=sum(sum(raw[p:p+30:3]) for p in range(start,start+7200,720))
                out.append((total+50)//100)
    return bytes(out)


def area(mask,hx,hy,px,label):
    inner=edge=outside=0
    for byte,bits in enumerate(mask):
        while bits:
            i=byte*8+(bits&-bits).bit_length()-1
            bits&=bits-1
            d=((i//240+.5-hx)**2+(239.5-i%240-hy)**2)/(px*px)
            if d<4:
                inner+=1
            elif d>4.1**2:
                outside+=1
            else:
                edge+=1
    if inner<=px*px or edge<=.7*px*px or outside>=px*px/8:
        raise ValueError(f"{label}: light coverage {inner}/{edge}/{outside} at {hx:g},{hy:g}")
    return inner,edge,outside


def schedule(path,mode):
    if mode=='biomes-mono':
        for row in read_biomes(path):
            level,h=int(row['level']),int(row['hour'])
            tick=int(row['tick'])
            if tick!={12:14,18:29,0:44,6:59}[h]:
                raise ValueError(f"{level}: wrong time sample")
            yield level,h,tick,f"biome-{level:03}-{h:02}",None
        return
    with (path/'fez-scales.csv').open() as f:
        rows=list(csv.DictReader(f))
    steps=[(n,s,k) for n in SCALE_ZOOMS for s in SCALE_CHOICES for k in (14,52,94,113,141)]
    if [(int(r['level']),int(r['scale']),int(r['frame'])) for r in rows]!=steps:
        raise ValueError("Missing or reordered steps in scale capture")
    for (n,s,k),r in zip(steps,rows):
        label=f"scale-{n:03}-{s}-{k:03}"
        px,x,y=float(r['pixels']),float(r['heroX']),float(r['heroY'])
        if (not abs(px-scale_pixels(n,s))<.0001 or int(r['look'])!=int(n!=2 and k==52) or
                int(r['turn'])!=int(n!=2 and k==113)):
            raise ValueError(f"{label}: incorrect zoom, look or turn")
        yield n,s,k,label,(x,y,px) if n in (38,95) and k!=52 else None


def audit(path,mode,reference=None):
    if mode not in MODES:
        raise ValueError("Unknown LCD probe")
    mono=mode.endswith('-mono')
    biome=mode=='biomes-mono'
    info=stats(path,mono)
    if info['frames']!=(156*60 if biome else SCALE_FRAMES):
        raise ValueError("Incomplete render")
    samples=[]
    stereo=masks=0
    lcd=path/'fez-lcd.bin'
    with lcd.open("rb") as stream:
        for level,value,frame,label,mask in schedule(path,mode):
            eyes=[]
            for eye in range(1 if mono else 2):
                key=label+('-right' if eye else '')
                grid,bits=sample(stream,level,value,frame,eye,bool(mask))
                eyes.append(grid)
                row=dict(label=key,level=level,eye=eye)
                if mask:
                    row['coverage']=area(bits,*mask,key)
                    masks+=1
                if reference is not None:
                    original=grid_rgb((reference/('fez-'+key+'.raw')).read_bytes())
                    delta=[abs(a-b) for a,b in zip(grid,original)]
                    row['mean']=round(sum(delta)/SIZE,4)
                    row['peak']=max(delta)
                    row['changed']=sum(max(delta[i:i+3])>8 for i in range(0,SIZE,3))
                    # Ignore isolated edge texels and the small changes in
                    # resolve precision between hardware and the emulator.
                    row['review']=row['mean']>5 or row['changed']>96
                samples.append(row)
            if not mono and eyes[0]!=eyes[1]:
                stereo+=1
        if stream.read(1):
            raise ValueError("Unexpected trailing LCD samples")
    if not mono and stereo<100:
        raise ValueError(f"Only {stereo} distinct stereo pairs")
    summary=dict(mode=mode,frames=info['frames'],images=len(samples),lights=masks,
                 stereo=stereo,bytes=lcd.stat().st_size)
    if reference is not None:
        summary.update(mean=round(statistics.mean(s['mean'] for s in samples),4),
                       different=sum(s['peak']>0 for s in samples),
                       review=sum(s['review'] for s in samples))
    return dict(summary=summary,samples=samples)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('sd',type=Path)
    p.add_argument('mode',choices=MODES)
    p.add_argument('--reference',type=Path,help='Matching full-resolution Azahar recording')
    p.add_argument('--output',type=Path)
    args=p.parse_args()
    result=audit(args.sd,args.mode,args.reference)
    print(json.dumps(result['summary']))
    if args.output:
        args.output.write_text(json.dumps(result,indent=2)+'\n')

