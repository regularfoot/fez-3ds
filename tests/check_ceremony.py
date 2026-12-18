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
                (r>123 and g>94 and b+40<g and g+5<r)):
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


def check_beam(frame):
    def pixel(raw,x,y):
        i=(x*240+239-y)*3
        b,g,r=raw[i:i+3]
        return r,g,b

    def hero(label):
        raw=frame(label)
        ys=[y for x in range(194,206) for y in range(150,207)
            if min(pixel(raw,x,y))>220]
        assert len(ys)>28,label
        return sum(ys)/len(ys)

    y=[hero(name) for name in ("beam","beam-lift","matrix-start")]
    assert y[0]>y[1]>y[2] and y[0]-y[2]>24,y
    raw=frame("beam-lift")
    # Between the cube and Gomez the gradient spans 5 9/16 triles.
    # Exclude the gap in the middle under Gomez made by the stencil.
    widths=[sum(pixel(raw,x,y)[0]>68 for x in range(152,248))
            for y in range(145,151)]
    assert 57<=sorted(widths)[3]<=63,widths
    assert pixel(raw,181,147)[2]>pixel(raw,181,197)[2]+38
    streaks=[]
    for label in ("matrix-start","matrix-trails","matrix-peak","matrix-end"):
        raw=frame(label)
        streaks.append(sum(sum(pixel(raw,x,y))>292 for x in range(400) for y in range(60)))
    assert max(streaks[0],streaks[3])<100<streaks[1]<5000<streaks[2],streaks
    raw=frame("matrix-trails")
    assert sum(r>120 and g>96 and b>152 for x in range(170,230) for y in range(139,206)
               for r,g,b in (pixel(raw,x,y),))>120
    # Multiply2X fades to half grey, not black. Just before the words
    # vanish only the dark pixels on Gomez's face may remain in this box.
    raw=frame("matrix-end")
    dark=sum(max(pixel(raw,x,y))<20 for x in range(172,228) for y in range(141,205))
    assert dark<16,("black glyphs in the fading beam",dark)
    print("OK beam, rise and return from star trails",widths,streaks,"dark pixels",dark)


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
    for eye in ('','-right'):
        if 'matrix-trails' in names:
            check_beam(lambda label: frame(label,eye))
        for label in ('hat-contact','burst'):
            hats.append(bounds(frame(label,eye),True))
        centers=[]
        for label in ('hexa-up','turning','hexa-down'):
            x,y,r,b,n=bounds(frame(label,eye),False)
            assert n>800
            centers.append(((x+r+1)/2,(y+b+1)/2))
        for axis in zip(*centers):
            assert max(axis)-min(axis)<=2,centers
        print(eye or 'left','hexahedron centers',centers)
    assert len(set(hats))==1 and hats[0][-1]>=175,hats
    print('OK hat contact and worn sprite',hats[0],'both eyes')


if __name__=='__main__':
    verify(Path(sys.argv[1]))
