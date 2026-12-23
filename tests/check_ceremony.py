"""Check the beam, star trails, hat contact and hexahedron in both eyes."""
import csv
import sys
from pathlib import Path


def bounds(frame, is_hat):
    assert len(frame)==400*240*3
    xs,ys=[],[]
    for x in range(145,255):
        for y in range(65,174):
            i=(x*240+239-y)*3
            b,g,r=frame[i:i+3]
            if ((r>150 and g<100 and b<100) if is_hat else
                # Match the hue through the full ambient-to-diffuse range.
                # A rotated face can fall to 35% without moving the cube.
                (r>75 and 69*r<=100*g<=95*r and 100*b<65*g)):
                xs.append(x)
                ys.append(y)
    assert xs
    # The source star field includes single gold and red points. Only
    # measure the contiguous object, never the gap to a passing star.
    points=set(zip(xs,ys))
    largest=[]
    while points:
        group=[points.pop()]
        for x,y in group:
            for xy in ((x-1,y),(x+1,y),(x,y-1),(x,y+1)):
                if xy in points:
                    points.remove(xy)
                    group.append(xy)
        if len(group)>len(largest):
            largest=group
    xs,ys=zip(*largest)
    return min(xs),min(ys),max(xs),max(ys),len(xs)


def lift_pose(raw):
    """Estimate white sprite coverage after the LCD downsample, in pixels."""
    assert len(raw)==400*240*3
    # In the three beam samples the background peaks at 67 and the
    # brightest neutral sprite texels are 248. Count partial coverage
    # instead of discarding the AA skirt on the physical LCD transfer.
    area=mx=my=0.
    core=0
    for x in range(192,208):
        for y in range(164,210):
            i=(x*240+239-y)*3
            value=min(raw[i:i+3])
            if value<=72:
                continue
            coverage=min(1.,(value-72)/176)
            area+=coverage
            mx+=x*coverage
            my+=y*coverage
            core+=value>220
    # The 720-line reference projects to 32/3 pixels per block at 240 lines.
    assert 61*.8**2<=area<=92*.8**2 and core>=int(43*.8**2),("lift coverage",round(area,2),core)
    assert abs(mx/area-199)<1.5,("lift alignment",mx/area)
    return mx/area,my/area,area


def check_lift(frame):
    poses=[lift_pose(frame(name)) for name in ("beam","beam-lift","matrix-start")]
    y=[p[1] for p in poses]
    assert all(abs(a-b)<2.5 for a,b in zip(y,(199,178,171))),y
    assert y[0]>y[1]>y[2] and y[0]-y[2]>25,y
    return poses


def check_beam(frame):
    def pixel(raw,x,y):
        i=(x*240+239-y)*3
        b,g,r=raw[i:i+3]
        return r,g,b

    check_lift(frame)
    raw=frame("matrix-start")
    # The three visible faces have distinct lighting. These are the
    # dominant gold samples from the aligned PC model, in linear RGB8.
    gold=[pixel(raw,x,y) for x in range(160,240) for y in range(50,145)]
    for target in ((255,219,65),(206,176,53),(160,137,41)):
        hits=sum(all(abs(a-b)<=4 for a,b in zip(p,target)) for p in gold)
        assert hits>275*.8**2,(target,hits)
    raw=frame("hat-4")
    # The gradient continues behind the close-up. No radial white flare.
    for y in (16,134,176):
        row=sorted(pixel(raw,x,y) for x in range(150,244))
        r,g,b=row[len(row)//2]
        assert 45<r<98 and b>r+12 and r>g+12, (y,r,g,b)
    raw=frame("beam-lift")
    # Between the cube and Gomez the gradient spans 5 9/16 triles.
    # Exclude the gap in the middle under Gomez made by the stencil.
    widths=[sum(pixel(raw,x,y)[0]>68 for x in range(148,252))
            for y in range(151,159)]
    assert 58<=sorted(widths)[4]<=61,widths
    assert pixel(raw,176,154)[2]>pixel(raw,176,216)[2]+38
    streaks=[]
    for label in ("matrix-start","matrix-trails","matrix-peak","matrix-end"):
        raw=frame(label)
        streaks.append(sum(sum(pixel(raw,x,y))>292 for x in range(400) for y in range(48)))
    assert max(streaks[0],streaks[3])<100<streaks[1]<5000<streaks[2],streaks
    raw=frame("matrix-trails")
    assert sum(r>120 and g>96 and b>152 for x in range(163,237) for y in range(146,228)
               for r,g,b in (pixel(raw,x,y),))>120
    # Multiply2X fades to half grey, not black. Just before the words
    # vanish only the dark pixels on Gomez's face may remain in this box.
    raw=frame("matrix-end")
    dark=sum(max(pixel(raw,x,y))<20 for x in range(165,235) for y in range(146,226))
    assert dark<16,("black glyphs in the fading beam",dark)
    print("OK beam, rise and return from star trails",widths,streaks,"dark pixels",dark)


def check_explosion(frame):
    # The first displayed frame has already advanced the screen fade by
    # one tick. Glitches should be behind this fade, even on black texels.
    for name,target in (("flash",164),("shatter",166)):
        raw=frame(name)
        assert len(raw)==400*240*3
        low=min(raw[2::3])
        assert abs(low-target)<=3 and max(raw[2::3])>244,(name,low)

    # Count both color and spatial coverage. Isolated stars or a yellow
    # glitch patch must not hide a missing mesh in the packed index tail.
    for name in ("shatter","bits"):
        raw=frame(name)
        # Compare the hue after removing the neutral white flash. Bright
        # highlights legitimately approach pure white on the first frame.
        white=166 if name=="shatter" else 0
        gold=[i for i,(b,g,r) in enumerate(zip(raw[0::3],raw[1::3],raw[2::3]))
              if r-white>.32*(255-white) and .65*(r-white)<=g-white<=.97*(r-white)
              and g-b>.08*(255-white)]
        spread=len({(i//(240*20),i%240//20) for i in gold})
        assert len(gold)>2500 and spread>35,(name,len(gold),spread)
        if name=="bits":
            reds=sorted(raw[3*i+2] for i in gold)
            assert reds[len(reds)//5]+48<reds[4*len(reds)//5],("unlit shard faces",reds[len(reds)//5],reds[4*len(reds)//5])
        print("OK",name,len(gold),"gold pixels in",spread,"tiles")


def verify(path):
    names=(path/'fez-run.bin.txt').read_text().splitlines()
    with (path/'fez-trace.csv').open() as source:
        events={row['event']:row for row in csv.DictReader(source)}
    assert 'stable' in events
    def frame(name,eye):
        key=f'stop-{names.index(name)+1:03}'
        assert events[key]['stereo']=='1'
        return (path/f'fez-{key}{eye}.raw').read_bytes()
    hats=[]
    masks=[]
    for eye in ('','-right'):
        if 'shatter' in names:
            check_explosion(lambda label: frame(label,eye))
        if 'matrix-trails' in names:
            check_beam(lambda label: frame(label,eye))
        for label in ('hat-contact','burst'):
            pixels=frame(label,eye)
            hats.append(bounds(pixels,True))
            masks.append({i for i,(b,g,r) in enumerate(zip(pixels[::3],pixels[1::3],pixels[2::3]))
                          if 145<=i//240<255 and 65<=239-i%240<174 and r>150 and max(g,b)<100})
        centers=[]
        for label in ('hexa-up','turning','hexa-down'):
            x,y,r,b,n=bounds(frame(label,eye),False)
            assert n>1900*.8**2
            centers.append(((x+r+1)/2,(y+b+1)/2))
        for axis in zip(*centers):
            assert max(axis)-min(axis)<=2,centers
        print(eye or 'left','hexahedron centers',centers)
    assert len(set(hats))==1 and hats[0][-1]==4*2*5*5,hats
    assert all(mask==masks[0] for mask in masks), "hat moved at contact"
    print('OK hat contact and worn sprite',hats[0],'both eyes')


if __name__=='__main__':
    verify(Path(sys.argv[1]))
