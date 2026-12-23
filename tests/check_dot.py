"""Compare the scripted flight with both LCD views on the same input tape."""
from pathlib import Path
import math
import csv
import sys


def check_film(path,samples):
    with path.open() as f:
        rows=list(csv.DictReader(f))
    assert [int(r['tick']) for r in rows]==list(samples),'missing LCD frame'
    peak=0
    for row in rows:
        l,r=float(row['left']),float(row['right'])
        # Compensate for motion and the change in scale before looking at
        # colour differences. A missing or suddenly displaced tesseract
        # would expose different sky or scenery through the sampled patch.
        assert 150<min(l,r)<=max(l,r)<245 and abs(l-r)<20,row
        for key in ('changeLeft','changeRight'):
            change=float(row[key])
            assert 0<=change<30,row
            peak=max(peak,change)
    print(f"OK Dot: {len(rows)} consecutive stereo frames, max aligned colour change {peak:.2f}/255")


def check_descent(samples):
    # DotHost.SpiralAround stops adding the five-unit offset along
    # CameraManager.InverseView.Right when the sine progress reaches .75.
    # VILLAGEVILLE_3D is 58 triles high. Gomez starts at y=22.
    start=min(samples)
    span=(58+4-22-.46875)*.45
    handoff=start+math.ceil(span*2*math.asin(.75)/math.pi/.017)
    previous=None
    turns=[]
    peak=0
    for tick in range(start+1,max(samples)+1):
        a,b=samples[tick-1],samples[tick]
        delta=(b["x"]-a["x"],b["y"]-a["y"])
        speed=math.hypot(*delta)
        assert speed<4,(tick,speed)
        peak=max(peak,speed)
        if previous is not None and math.dist(previous,delta)>.5:
            if a["act"]!=19 and b["act"]==19:
                # The moving figure eight has a larger radius than the
                # idle animation. First-frame change depends on its phase.
                assert math.dist(previous,delta)<.7,(tick,previous,delta)
            else:
                turns.append(tick)
        previous=delta
    assert turns==[handoff],turns
    assert samples[handoff-2]["x"]<samples[handoff-1]["x"]>samples[handoff]["x"]
    print(f"OK Dot: max step {peak:.3f} px, change of direction at {handoff*.017:.3f}s matches the .75 spiral handoff")


def verify(path,track=Path('build/test-objects/dot.csv'),paced=False):
    with track.open() as f:
        samples={int(row['tick']):{k:float(v) for k,v in row.items()} for row in csv.DictReader(f)}
    names=(path/'fez-run.bin.txt').read_text().splitlines()
    with (path/'fez-trace.csv').open() as f:
        events={r['event']:r for r in csv.DictReader(f)}
    keys={name:f'stop-{i:03d}' for i,name in enumerate(names,1)}
    assert len(samples)>(1800 if paced else 5000) and len(samples)==max(samples)-min(samples)+1
    # Dot follows the localized prologue, whose page durations differ.
    # Anchor the checks to the captured entrance and first camera pan.
    arrival=int(events[keys["dot-arrives"]]["frame"])
    assert min(samples)<=arrival<=min(samples)+10
    if paced:
        assert (path/'fez-run.bin').read_bytes()==track.with_suffix('.bin').read_bytes()
        assert names==track.with_suffix('.bin.txt').read_text().splitlines()
        assert events['stable']['level']=='2' and events['stable']['falls']=='0'
        pages={int(s['page']) for s in samples.values() if s['page']>=0}
        assert len(pages) in (32,33) and max(pages)-min(pages)+1==len(pages)
    else:
        first_flight=next(k for k in keys if k.startswith("dot-flight-"))
        assert samples[int(events[keys[first_flight]]['frame'])-1]['act']==19
    check_descent(samples)
    greatest=0
    pans=0
    for tick in range(min(samples)+1,max(samples)+1):
        a,b=samples[tick-1],samples[tick]
        if b['act']==19:
            if a['act']!=19:
                pans+=1
            step=math.hypot(b['x']-a['x'],b['y']-a['y'])
            greatest=max(greatest,step)
        for k in ('left','top','right','bottom'):
            assert abs(a[k]-b[k])<5+1.6*a['scale'],(tick,k)
    assert pans==3 and greatest<1
    count=0
    for name,key in keys.items():
        if not name.startswith('dot-'):
            continue
        # The LCD transfer corresponds to the preceding tick.
        s=samples[int(events[key]['frame'])-1]
        l,r=s['left'],s['right']
        t,b=s['top'],s['bottom']
        x,y=s['x'],s['y']
        assert l<x<r and t<y<b
        if name.startswith('dot-flight'):
            assert s['act']==19 and s['page']<0
        means=[]
        for eye in ('','-right'):
            data=(path/f'fez-{key}{eye}.raw').read_bytes()
            # Sample the projected core, excluding the surrounding flare.
            intensities=[]
            for u in range(max(0,int(x-(r-l)/4)),min(400,int(x+(r-l)/4))):
                for v in range(max(0,int(y-(b-t)/4)),min(240,int(y+(b-t)/4))):
                    off=(u*240+239-v)*3
                    intensities.append(sum(data[off:off+3])/3)
            mean=sum(intensities)/len(intensities)
            assert mean>100,(name,eye,mean)
            means.append(mean)
        assert abs(means[0]-means[1])<20,(name,means)
        count+=1
    assert count>=(4 if paced else 40)
    print(f"OK Dot: {len(samples)} projections, {count} stereo stops, {pans} pans, max {greatest:.3f} px per tick")
    film=path/'fez-dot-samples.csv'
    if paced or film.exists():
        check_film(film,samples)


if __name__=='__main__':
    if sys.argv[1]=='--paced':
        verify(Path(sys.argv[2]),Path(sys.argv[3]),True)
    else:
        verify(*map(Path,sys.argv[1:]))
