"""Audit FEZ 3DS biomes captures, optionally against local Mac backbuffers.

No game data or screenshots are stored in the repository. The scene score is
a way to choose shots for review, never a pass/fail visual equivalence test.
"""
import argparse
import csv
import json
from functools import lru_cache
import math
from pathlib import Path
import re
import sys
import zlib

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from levels import NAMES

HOURS=(12,18,0,6)


def read(path):
    with (path/"fez-biomes.csv").open() as file:
        rows=list(csv.DictReader(file))
    pairs=[(int(row['level']),int(row['hour'])) for row in rows]
    if pairs!=[(i,h) for i in range(len(NAMES)) for h in HOURS]:
        raise ValueError(f"{path}: missing, reordered or duplicate biome samples")
    return rows


def vector(v):
    x,y,z=map(float,re.findall(r'[XYZ]:([-+0-9.Ee]+)',v))
    return x,y,z


def reference(folder):
    with (folder/"pc.tsv").open() as file:
        frames={int(r["frame"]):r for r in csv.DictReader(file,delimiter='\t')}
    samples={}
    for path in folder.glob("pc-*.deflate"):
        row=frames[int(path.stem.split("-")[1])]
        fields=row["data"].split("|")
        h=round(float(fields[1])*24)%24
        if h in samples or row['level']!=folder.name or fields[6]!='False':
            raise ValueError(f"{path}: duplicate, loading or wrong level")
        samples[h]=path,row,fields
    if set(samples)!=set(HOURS):
        raise ValueError(f"{folder}: missing hours")
    return samples


def sample_grid(width,height):
    # Crop symmetrically at the same vertical field of view. The camera
    # zoom in the reconstruction sequence is tied to the screen height.
    scale=height/240
    margin=(width-scale*400)/2
    # Exclude the transient PC inventory counter in the upper left.
    for y0 in range(0,240,12):
        for x0 in range(2,398,12):
            if x0<50 and y0<96:
                continue
            taps=[]
            for y in range(y0+1,y0+12,3):
                for x in range(x0+1,x0+12,3):
                    a=((x*240+239-y)*3)
                    b=(int((y+.5)*scale)*width+int(margin+(x+.5)*scale))*4
                    taps.append((a,b))
            yield taps


@lru_cache(maxsize=2)
def grid(width,height):
    return list(sample_grid(width,height))


def metrics(current,pc,width=960,height=540,repeat=None,marks=None):
    # Compare block means so single-pixel dithering and the different
    # subpixel phases do not overwhelm the signal from the background.
    # A second run of the same installed game gives an independent
    # estimate of how much a tile changes without a renderer change.
    gaps=[]
    stable=[]
    spread=[]
    mean=[0,0,0,0,0,0]
    for taps in grid(width,height):
        b=g=r=R=G=B=0
        for a,p in taps:
            b+=current[a]
            g+=current[a+1]
            r+=current[a+2]
            R+=pc[p]
            G+=pc[p+1]
            B+=pc[p+2]
        for j,c in enumerate((r,g,b,R,G,B)):
            mean[j]+=c
        gap=(abs(r-R)+abs(g-G)+abs(b-B))/48
        gaps.append(gap)
        if repeat is not None:
            r2=g2=b2=0
            for _,p in taps:
                r2+=repeat[p]
                g2+=repeat[p+1]
                b2+=repeat[p+2]
            variability=(abs(R-r2)+abs(G-g2)+abs(B-b2))/48
            spread.append(variability)
            if variability<=8:
                stable.append(gap)
            if marks is not None and gap>=16:
                # The first tap lies at (x0+1,y0+1), in LCD memory order.
                x,y=divmod(taps[0][0]//3,240)
                marks.append((x-1,238-y,round(gap),int(variability>8)))
    count=len(gaps)
    gaps.sort()
    rgb=[round(c/(count*16),1) for c in mean]
    result=dict(gap=round(sum(gaps)/count,2),p90=round(gaps[int(.9*count)],2),
                ds=rgb[:3],mac=rgb[3:])
    if repeat is not None:
        result.update(repeatGap=round(sum(spread)/count,2),
                      stableFraction=round(len(stable)/count,4),
                      stableGap=round(sum(stable)/len(stable),2) if stable else None)
    return result


def check_picture(raw,w,h,lcd=False,allow_flash=False):
    # A host can report a settled camera and still present an empty world
    # with a perfectly valid HUD. Sample only the middle half, never alpha.
    first=None
    for y in range(h//4,3*h//4,5):
        for x in range(w//4,3*w//4,5):
            i=(x*h+h-1-y)*3 if lcd else (y*w+x)*4
            pixel=raw[i:i+3]
            if first is None:
                first=pixel
            elif pixel!=first:
                return
    # HEX_REBUILD opens on an intentional full-screen white flash.
    if allow_flash and first==b'\xff\xff\xff':
        return
    raise ValueError('uniform centre, check for a missing world layer')


def decode(pc):
    path,pose,fields=pc
    width,height=map(int,fields[14:16])
    if (width,height) not in ((960,540),(1280,720)):
        raise ValueError(f"{path}: unsupported camera resolution")
    original=zlib.decompress(path.read_bytes(),-15)
    if len(original)!=width*height*4:
        raise ValueError(f"{path}: expected {width}x{height} RGBA")
    try:
        check_picture(original,width,height,allow_flash=pose.get('level')=='HEX_REBUILD')
    except ValueError as exc:
        raise ValueError(f"{path}: {exc}") from exc
    return original,width,height


def registration(row,pc):
    path,pose,fields=pc
    x,y,z,side,pixels,px,py,pz=[float(row[k]) for k in ('x','y','z','side','pixels','px','py','pz')]
    a=side*math.pi/2
    nx,nz=math.sin(a),math.cos(a)

    def displacement(actual,x,y,z):
        u,v,w=vector(actual)
        return round(math.hypot((u-x)*nz-(w-z)*nx,v-y)*pixels,2)

    dx,dy,dz=vector(pose['object'])
    angle=math.degrees(math.acos(max(-1,min(1,dx*nx+dz*nz))))
    error=abs(120*float(fields[13])/pixels-1)
    camera=displacement(pose['hat'],x,y,z)
    actor=displacement(pose['player'],px,py,pz)
    halo=fields[5].split('/')
    liquid=int(row['liquid']) if 'liquid' in row else None
    depth=round(float(row['water'])-float(fields[9]),3) if 'water' in row else None
    matched=camera<=1.5 and angle<.5 and error<.002
    return dict(frame=path.stem,sky=fields[4],
                halo=halo[0]=='flare_dithered',lightVisible=halo[1:2]==['True'],
                liquid=liquid,waterDelta=depth if liquid!=0 else None,
                player=actor,camera=camera,angle=round(angle,3),scaleError=round(error,4),
                matched=matched,
                comparable=matched and actor<=1.5
                           and fields[7:9]==['False','False'] and (not liquid or (depth is not None and abs(depth)<.05)),
                cutscene=fields[7]=='True',hidden=fields[8]=='True')


def compare(row,raw,pc,repeat=None,marks=None):
    original,width,height=decode(pc)
    result=registration(row,pc)
    other=None
    if repeat is not None:
        second=registration(row,repeat)
        if result['comparable'] and second['comparable']:
            other,w,h=decode(repeat)
            if (width,height)!=(w,h) or second['sky']!=result['sky']:
                raise ValueError(f"{repeat[0]}: incompatible repeat capture")
        result['repeatMatched']=other is not None
    return dict(**metrics(raw,original,width,height,other,marks),width=width,height=height,**result)


def check_lava_player(raw,row):
    """The three fixed lava spawns show an unobstructed, red Gomez."""
    x,y,z,side,pixels,px,py,pz=[float(row[k]) for k in ('x','y','z','side','pixels','px','py','pz')]
    a=side*math.pi/2
    cx=round(200+pixels*((px-x)*math.cos(a)-(pz-z)*math.sin(a)))
    cy=round(120+pixels*(y-py))
    # Sample inside the head and torso. Ignore the fez, silhouette edges
    # and most of the red scenery around the sprite.
    dx,dy=round(pixels/4),round(pixels/3)
    if not (0<dx<=cx<=400-dx and 0<dy<=cy<=240-dy):
        raise ValueError('lava player outside LCD')
    red=white=0
    for u in range(cx-dx,cx+dx):
        for v in range(cy-dy,cy+dy):
            i=(u*240+239-v)*3
            b,g,r=raw[i:i+3]
            red+=r>175 and max(b,g)<20
            white+=min(r,g,b)>180
    # Allow sampling/filtering differences between the GPU and Azahar.
    count=4*dx*dy
    if red*3<count or white*10>count:
        raise ValueError(f'lava player palette: {red} red and {white} white out of {count}')


def check_waterfall(raw,row):
    # Noon, standard camera. The first 16 columns are inside the stream,
    # away from its white animated edges and above the spray.
    if (int(row['hour'])!=12 or int(row['tick'])!=14 or float(row['pixels'])!=24
            or float(row['side'])!=2 or abs(float(row['x'])-7.097)>.05):
        return
    for y in range(1,182):
        spikes=0
        for x in range(16):
            i=(x*240+239-y)*3
            if any(abs(raw[k]-raw[k-3])>24 and abs(raw[k]-raw[k+3])>24
                   and abs(raw[k-3]-raw[k+3])<10 for k in range(i,i+3)):
                spikes+=1
        if spikes>=12:
            raise ValueError(f'waterfall seam at y={y} across {spikes}/16 columns')


def audit(path,mac=None,repeat=None):
    results=[]
    for row in read(path):
        i,h=int(row['level']),int(row['hour'])
        name=NAMES[i]
        raw=(path/f"fez-biome-{i:03}-{h:02}.raw").read_bytes()
        if len(raw)!=400*240*3:
            raise ValueError(f"{name}: bad framebuffer")
        try:
            check_picture(raw,400,240,True,name=='HEX_REBUILD')
            if name=='WATERFALL':
                check_waterfall(raw,row)
            if name in ('LAVA','LAVA_FORK','LAVA_SKULL'):
                check_lava_player(raw,row)
        except ValueError as exc:
            raise ValueError(f'{name} {h:02}h: {exc}') from exc
        entry=dict(level=i,name=name,hour=h)
        if 'tick' in row:
            entry.update(tick=int(row['tick']),speech=bool(int(row['speech'])))
        if mac:
            if h==HOURS[0]:
                refs=reference(mac/name)
                second=reference(repeat/name) if repeat else None
            entry.update(compare(row,raw,refs[h],second[h] if second else None))
        results.append(entry)
    return results


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sd",type=Path)
    parser.add_argument("--mac",type=Path,help="Local reference captures, grouped by the original level name")
    parser.add_argument("--repeat",type=Path,help="Independent Mac repeat, using the same view, time and scene")
    parser.add_argument("--output",type=Path)
    args=parser.parse_args()
    if args.repeat and (not args.mac or args.repeat.resolve()==args.mac.resolve()):
        parser.error("--repeat requires a separate --mac directory")
    rows=audit(args.sd,args.mac,args.repeat)
    if args.output:
        args.output.write_text(json.dumps(rows,ensure_ascii=False,indent=1)+"\n")
    print(f"{len(NAMES)} locations, {len(rows)} LCD frames")
    if args.mac:
        matched=[r for r in rows if r['matched']]
        print(f"{len(matched)} matched views, {len(rows)-len(matched)} framing exceptions")
        good=[r for r in rows if r['comparable']]
        print(f"{len(good)} comparable samples, {sum(r['halo'] for r in rows)} with a player light")
        if args.repeat:
            matched=sum(bool(r.get('repeatMatched')) for r in good)
            print(f"{matched} comparable repeats, stable tiles have a Mac-to-Mac gap <= 8/255")
        for r in sorted(good,key=lambda x:-x['gap'])[:12]:
            print(f"{r['name']:24} {r['hour']:02}h  mean RGB gap {r['gap']:5.1f}/255  player {r['player']:.1f}px")


if __name__=="__main__":
    main()
