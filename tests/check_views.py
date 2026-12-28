"""Check LCD pixels captured in the diagnostic view modes.

Run once per directory containing fez-render.log and its raw captures.
No emulator or external image library is needed to read the results.
"""
from pathlib import Path
import csv
import math
import sys


def read(path, name, right=False):
    data=(path / ("fez-"+name+("-right" if right else "")+".raw")).read_bytes()
    assert len(data)==400*240*3, name
    return data


def lit(pixels, x, y):
    i=(x*240+239-y)*3
    return min(pixels[i:i+3])>=217


def menu(pixels):
    # The selectable row is the only pair of horizontal lines inside
    # the outer frame. It can cross glyphs during interpolation.
    lines=[]
    for y in range(45,204):
        if not lit(pixels,200,y):
            continue
        a=b=200
        while a>11 and lit(pixels,a-1,y):
            a-=1
        while b<388 and lit(pixels,b+1,y):
            b+=1
        if b-a>90:
            lines.append((y,b-a+1))
    assert len(lines)>=2 and 20<=lines[-1][0]-lines[0][0]<=36, lines
    return (lines[0][0]+lines[-1][0])/2,min(b for _,b in lines)


def cube(pixels):
    # Exclude sky, caption and bright paper. The first page in the
    # fixture is a gold map, the first artifact is green.
    points=[(x,y) for x in range(128,273) for y in range(51,186) if lit(pixels,x,y)]
    assert len(points)>5
    return (sum(x for x,_ in points)/len(points),sum(y for _,y in points)/len(points))


def trajectory(path, face, right, steps):
    function=menu if face<2 else cube
    return [function(read(path,f"cursor-{face}-{s:03}",right)) for s in steps]


def selectors(path):
    for right in [False,True]:
        for face in [0,1]:
            a,b,c,d,e,f,g,h=trajectory(path,face,right,[7,9,10,12,16,31,42,55])
            y=[p[0] for p in (a,b,c,d,e,f)]
            assert all(i<=j for i,j in zip(y,y[1:])) and len(set(y))>=5, y
            # The LCD shows the preceding frame. At 9 and 10 we expect
            # the first two 30% steps after pressing down at 8.
            distance=f[0]-a[0]
            assert 28<=distance<=48 and abs(b[0]-a[0]-.30*distance)<1.6
            assert abs(c[0]-a[0]-.51*distance)<1.6
            assert g[0]>f[0]+distance*.85 and abs(h[0]-f[0])<4
            if face==0:
                assert a[1]<c[1]<f[1] and g[1]<f[1]-30
        for face in [2,3]:
            # Horizontal flip, vertical flip, then an immediate move back.
            steps=[7,*range(9,19),31,*range(33,43),55]
            points=trajectory(path,face,right,steps)
            start,goal=points[0],points[11]
            assert 29<goal[0]-start[0]<61 and abs(goal[1]-start[1])<8
            def span(values):
                assert len({round(v) for v in values})>=5
                assert max(abs(j-i) for i,j in zip(values,values[1:]))<20
            span([p[0] for p in points[:12]])
            span([p[1] for p in points[11:22]])
            assert 30<points[21][1]-goal[1]<60
            assert math.hypot(points[-1][0]-goal[0],points[-1][1]-goal[1])<10
    print("OK: both eyes move and resize the menu frame, flip both cube grids and return")


def stats(path,mono=False):
    rows={}
    for line in (path/'fez-render.log').read_text().splitlines():
        if line.startswith(("frames=","viewFrames=")):
            rows.update({k:int(v) for k,v in (kv.split("=") for kv in line.split())})
    assert rows["stereo"]==(0 if mono else rows["frames"]) and rows["fallbacks"]==0
    assert rows["peak"]<rows["capacity"]
    return rows


def pair(path,name):
    a=read(path,name)
    b=read(path,name,True)
    assert a!=b, "identical eyes in "+name
    # Allow black door interiors and the black grid in the CMY levels.
    # An unrendered eye, including a uniform sky clear, is an error.
    for img in (a,b):
        assert img!=img[:3]*(400*240), "blank transfer in "+name
    return a,b


def glasses(path,measure):
    assert measure["viewLoads"]==6 and measure["viewOverflow"]==0
    assert measure["viewFrames"]>=1500 and measure["frames"]==1080
    for level in range(6):
        for frame in [15,16,29,49,78,113,149,164,178]:
            a,b=pair(path,f"view-{level}-{frame:03}")
            if frame==78:
                # Tilted down at an entrance. Both eyes need a surface
                # directly below the doorway even if the opening is black.
                for raw in [a,b]:
                    n=sum(max(raw[i:i+3])>=45 for x in range(104,296,3)
                          for y in range(5,45,2) for i in [(x*240+y)*3])
                    assert n>800, (level,n)
    print("OK: enter, look down, pan, look up, exit in 6 levels, 54 stereo pairs")


def survey(path,measure):
    assert measure["viewLoads"]==109 and measure["viewOverflow"]==0
    assert measure["frames"]==156*14
    labels=sorted(path.glob("fez-survey-???-03.raw"))
    assert len(labels)==109
    for label in labels:
        for tick in [3,7,11]:
            pair(path,label.stem[4:-2]+f"{tick:02}")
    print("OK: 156 scene entries, 109 horizontal meshes, 327 distinct stereo pairs, no overflow")


def grips(path):
    with (path/'fez-trace.csv').open() as source:
        events={e["event"]:e for e in csv.DictReader(source)}
    def event(view, tick):
        return events[f"grip-{view}-{tick:03}"]
    for view,sign,anchor in ((0,1,35.36),(1,-1,31.64)):
        # LCD transfers show the previous tick. These are world positions
        # of the hands measured at both village corners in the PC version.
        for tick,offset,clip in [(17,.0142,20),(60,.84002,20),(61,1.14,18),
                                 (81,1.14,18),(88,1.14,18),(89,1.0258,20),
                                 (157,-.34119,20),(175,-.34119,20)]:
            e=event(view,tick)
            assert abs(float(e['drawX'])-(anchor+sign*offset))<.001, e
            assert int(e['drawClip'])==clip and int(e['climbing'])>=0,e
            assert abs(float(e['drawZ'])-(34.5 if clip==18 else 35.5))<.001,e
            pair(path,e['event'])
    # At the NATURE_HUB ledge the grassy cap used to cut through the
    # torso. Measure its opaque white area before, during and after a shimmy.
    assert [int(event(2,t)['drawFrame']) for t in (1,6,13,21)]==[0,1,2,3]
    for tick in (1,6,13,21,34,47,58,68):
        e=event(2,tick)
        assert int(e['hanging'])>=0 and int(e['drawClip']) in (22,25),e
        for img in pair(path,e['event']):
            area=sum(lit(img,x,y) for y in range(90,158) for x in range(125,181))
            assert 160<=area<=250,(tick,area)
    print("OK: both vine corners, release, return, four grab frames and unobscured hands in both eyes")


def region(raw, xs, ys):
    for x in xs:
        for y in ys:
            i=(x*240+239-y)*3
            yield raw[i+2],raw[i+1],raw[i]


def parlor(path,measure):
    assert measure["frames"]==400
    with (path/'fez-trace.csv').open() as source:
        events={e["event"]:e for e in csv.DictReader(source)}
    ticks=[10,*range(33,40),99,101,116,140,183,210,235,*range(248,329,4),364,380,395]
    for k in ticks:
        label=f"parlor-{k:03}"
        e=events[label]
        assert int(e["level"])==9 and int(e["side"])==1 and int(e["grounded"])==1,e
        # The PC walk reaches the invisible fireplace mask on tick 35.
        # Entering and leaving the glasses must preserve that depth.
        assert abs(float(e["x"])-(14.5 if k<35 else 15.502))<.001,e
        assert abs(float(e["y"])-1)<.001,e
        if k in (34,35):
            assert abs(float(e["z"])-(7.932755 if k==34 else 7.853441))<.001,e
        if k>99:
            assert abs(float(e["z"])-float(events["parlor-099"]["z"]))<.001,e
        for eye,raw in enumerate(pair(path,label)):
            if k in (210,235):
                # The hearth used to cover most of the wooden floor.
                wood=sum(r>120 and 47<=g<90 and b<88 for r,g,b in
                         region(raw,range(135,365,2),range(136,228,2)))
                assert wood>4500,(k,eye,wood)
            if k in (292,296,320):
                # The right wall remains in the frustum as we pan past
                # its tangent. The open doorway later in the pan is black.
                missing=sum(r+g+b<10 for r,g,b in
                            region(raw,range(342,398,2),range(10,205,2)))
                assert missing<50,(k,eye,missing)
    print("OK: fireplace contact, floor, right wall and return in 39 stereo pairs")


def interiors(path,measure):
    assert measure["frames"]==35*14
    labels=sorted(path.glob("fez-inside-???-03.raw"))
    assert len(labels)==35
    for label in labels:
        for tick in [*range(3,11),12]:
            pair(path,label.stem[4:-2]+f"{tick:02}")
    # DRAPES_GROUND and the underlying tiles share a height. Both
    # checker colours should be present without plain purple patches.
    for eye in (False,True):
        raw=read(path,"inside-088-08",eye)
        samples=list(region(raw,range(34,366,2),range(138,222,2)))
        plain=sum(175<r<190 and 100<g<120 and 184<b<200 for r,g,b in samples)
        light=sum(r>=210 and g>=185 and b>=185 for r,g,b in samples)
        dark=sum(r<125 and g<110 and b<160 for r,g,b in samples)
        assert plain<30 and light>900 and dark>900,(eye,plain,light,dark)
    print("OK: 35 rotatable interiors, 315 stereo pairs and coplanar floor decal")


def view_return(path,measure):
    repeated=measure["frames"]==736
    assert (repeated or measure["frames"]==550) and measure["viewLoads"]==1 and not measure["viewOverflow"]
    stereo=measure["stereo"]!=0
    assert measure["viewFrames"]==109*(2 if stereo else 1)*(2 if repeated else 1),measure
    with (path/'fez-trace.csv').open() as source:
        traces={int(e['frame']):e for e in csv.DictReader(source) if e['event'].startswith("exit-")}
    frames={}
    samples={}
    for tick in (156,238,265,266,267,269,282,296,328,418,546):
        row=traces[tick]
        assert int(row['level'])==3 and int(row['side'])==0 and int(row['grounded'])==1,row
        assert int(row['stereo'])==int(stereo),row
        for key in ('x','y','z','cameraX','cameraY'):
            assert abs(float(row[key])-float(traces[156][key]))<.002,(tick,key)
        label=row['event']
        samples[tick]=int(label.split('-')[-1])
        assert label==f"exit-{tick:03}-{samples[tick]}" and samples[tick] in (1,2,4),label
        image=f"exit-{tick:03}"
        frames[tick]=pair(path,image) if stereo else (read(path,image),)
    # The first transfer must already be clean. Keep checking as the
    # adaptive budget reacts to the first few normal frames. An Old 3DS
    # with SD readback included in its timings regressed at frame 269.
    records={}
    for line in (path/'fez-render.log').read_text().splitlines():
        if line.startswith("aaFrame="):
            record=dict((k,int(v)) for k,v in (kv.split("=") for kv in line.split()))
            records[record["aaFrame"]]=record
    if repeated:
        assert records, "missing second return telemetry"
    if records:
        assert set(records)==set(range(1,measure["frames"]))
        for tick,r in records.items():
            assert r["samples"] in (1,2,4) and r["samples"]==samples.get(tick,r["samples"]),r
            assert (r["captureUs"]>0)==(tick-1 in frames),r
            if 266<=tick<=296 or (repeated and 666<=tick<=696):
                start=156 if tick<556 else 556
                assert r["samples"]==records[start]["samples"],(tick,r,samples)
                if repeated:
                    assert r["terrainWork"]==0,("rebuilding side view",tick,r)
            if repeated and 556<=tick:
                assert not r["captureUs"],r
        if repeated:
            print("OK: two visits, one geometry load, both exits reused the terrain lists. "
                  "Without captures: %d -> %d -> %d" %
                  tuple(records[k]["samples"] for k in (556,638,666)))
    peaks=[0,0]
    for eye,a in enumerate(frames[156]):
        assert a!=frames[238][eye] and frames[266][eye]!=frames[265][eye],eye
        for tick in (266,267,269,282,296,328,418,546):
            assert samples[tick]>=samples[156],(eye,tick,samples)
            if tick<=296:
                assert samples[tick]==samples[156],(eye,tick,samples)
            elif samples[tick]>samples[156]:
                continue  # Late recovery to a higher resolution changes the raster.
            # The sun's shadow crosses the wall later in the sequence.
            # The lit timber below the grass stays clear through the final capture.
            zones=[(range(80,172),range(181,198))]
            if tick<=296:
                zones.append((range(200,291),range(103,123)))
            for index,zone in enumerate(zones):
                before,after=region(a,*zone),region(frames[tick][eye],*zone)
                changes=sum(max(abs(x-y) for x,y in zip(p,q))>22 for p,q in zip(before,after))
                assert changes<15,(eye,tick,zone,changes,samples)
                peaks[index]=max(peaks[index],changes)
    print("OK: return from glasses, %s, samples %d -> %d -> %d, peak changes through "
          "frame 296 on stone: %d, through frame 546 at same quality on timber: %d" %
          ("stereo" if stereo else "mono",samples[156],samples[238],samples[266],peaks[1],peaks[0]))


# The original camera uses the authored pixels per trixel at 720 lines.
SCALE_ZOOMS={2:5,3:3,19:2,22:2,38:4,95:2}
SCALE_CHOICES=range(3,9)
SCALE_FRAMES=len(SCALE_ZOOMS)*len(SCALE_CHOICES)*144


def scale_pixels(scene,step):
    if step==3:
        return SCALE_ZOOMS[scene]*16/3
    return 32 if scene==2 else step*4


def scale_check(path):
    mono=not (path/"fez-scale-002-4-014-right.raw").exists()
    summary=stats(path,mono)
    assert summary["frames"]==SCALE_FRAMES
    with (path/"fez-scales.csv").open() as f:
        rows=list(csv.DictReader(f))
    steps=(14,52,94,113,141)
    requests=[(scene,scale,k) for scene in SCALE_ZOOMS
              for scale in SCALE_CHOICES for k in steps]
    assert [(int(r["level"]),int(r["scale"]),int(r["frame"])) for r in rows]==requests
    differences=0
    lights=0
    for (scene,scale,k),r in zip(requests,rows):
        label=f"scale-{scene:03}-{scale}-{k:03}"
        px,hx,hy=map(float,(r["pixels"],r["heroX"],r["heroY"]))
        assert abs(px-scale_pixels(scene,scale))<.0001, (label,px)
        assert bool(int(r["look"]))==(scene!=2 and k==52),label
        assert bool(int(r["turn"]))==(scene!=2 and k==113),label
        eyes=[read(path,label)]
        if not mono:
            eyes.append(read(path,label,True))
            differences+=eyes[0]!=eyes[1]
        for data in eyes:
            assert data!=data[:3]*(400*240),label
            if scene not in (38,95) or k==52:
                continue
            # The cyan cave walls and the sewer's brightest midtone are
            # visible inside the light. The dithered halo is eight triles
            # across. Allow the small second pool by the hovering guide.
            ink=b"\xf0\xae\x00" if scene==38 else b"\x40\xc4\xae"
            pos=data.find(ink)
            inner=edge=outside=0
            while pos>=0:
                if pos%3==0:
                    i=pos//3
                    dist=((i//240+.5-hx)**2+(239.5-i%240-hy)**2)/(px*px)
                    if dist<4:
                        inner+=1
                    elif dist>4.1**2:
                        outside+=1
                    else:
                        edge+=1
                pos=data.find(ink,pos+1)
            assert inner>px*px and edge>.7*px*px and outside<px*px/8,(label,inner,edge,outside)
            lights+=1
    assert mono or differences>=100,differences
    print(f"OK: original camera and 5 fixed scales in 6 scenes, indoor framing, glasses, turns and {lights} LCD light masks")


def verify(path):
    if (path/"fez-scales.csv").exists():
        scale_check(path)
        return
    if (path/"fez-exit-156.raw").exists():
        mono=not (path/"fez-exit-156-right.raw").exists()
        view_return(path,stats(path,mono))
        return
    s=stats(path)
    if (path/"fez-cursor-0-007.raw").exists():
        assert s["frames"]==240
        selectors(path)
    elif (path/"fez-grip-0-001.raw").exists():
        assert s["frames"]==540
        grips(path)
    elif (path/"fez-parlor-010.raw").exists():
        parlor(path,s)
    elif (path/"fez-inside-088-08.raw").exists():
        interiors(path,s)
    elif (path/"fez-view-0-015.raw").exists():
        glasses(path,s)
    else:
        survey(path,s)


if __name__=="__main__":
    if not sys.argv[1:]:
        sys.exit("Pass sdmc directories for selectors, scale-check, grips, parlor-view, view-return, interiors, glasses or survey")
    for folder in sys.argv[1:]:
        verify(Path(folder))
