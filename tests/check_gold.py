"""Verify the rolling bit, diagonal wireframe and first piece in the receiver."""
from pathlib import Path
import csv
import sys


def verify(folder):
    names=(folder/'fez-run.bin.txt').read_text().splitlines()
    with (folder/'fez-trace.csv').open() as f:
        events={r['event']:r for r in csv.DictReader(f)}
    assert events['stable']['bits']=='1'
    def area(name,eye,x0,y0,x1,y1):
        key=f'stop-{names.index(name)+1:03}'
        assert events[key]['stereo']=='1'
        pixels=(folder/f'fez-{key}{eye}.raw').read_bytes()
        assert len(pixels)==400*240*3
        for x in range(x0,x1):
            for y in range(y0,y1):
                i=3*(240*x+239-y)
                b,g,r=pixels[i:i+3]
                yield x,y,r,g,b
    def gold(zone):
        return [(x,y,b) for x,y,r,g,b in zone if r>115 and g>100 and b+30<g and r>b*1.35]
    for eye in ("","-right"):
        widths,lights=[],[]
        for name in names:
            if not name.startswith('gold-'): continue
            points=gold(area(name,eye,268,97,298,136))
            assert len(points)>90,name
            x,y,b=zip(*points)
            widths.append(max(x)+1-min(x))
            lights.append(sum(b)/len(b))
        assert len(widths)>=34 and min(widths)<=12 and max(widths)>=17
        assert widths[0]==widths[-1] and max(lights)-min(lights)>25
        # SplitCollectorEffect adds six faint offset copies around a
        # bright primary lattice. Measure the two layers independently.
        points=list(area('wire-turn',eye,211,83,261,135))
        mesh=[(x,y) for x,y,r,g,b in points if r>180 and g>210 and b>135]
        halo=[(x,y) for x,y,r,g,b in points if 96<r<=180 and g>210 and b>135]
        x,y=zip(*mesh)
        assert 32<=max(x)-min(x)<=40 and 38<=max(y)-min(y)<=43
        assert len(halo)>160 and min(y)-min(j for i,j in halo)>=2
        assert max(j for i,j in halo)-max(y)>=2
        # The body diagonal is vertical. The two terminal rows converge
        # at the middle of the projection rather than forming a flat top.
        for edge in (min(y),max(y)):
            tip=[a for a,b in mesh if abs(b-edge)<=1]
            assert max(tip)-min(tip)<10
        assert len(gold(area('bit-takeoff',eye,238,42,277,100)))>130
        assert len(gold(area('wire-swoop',eye,183,91,219,124)))>130
        assert len(gold(area('wire-land',eye,213,78,246,112)))>=95
        print(eye or 'left','gold width',min(widths),max(widths),'highlight range',
              round(min(lights)),round(max(lights)),'wire spans',max(x)-min(x)+1,max(y)-min(y)+1)


def turning(path):
    """Keep the original fragment through two camera turns and one landing."""
    from check_four import Recording
    run=Recording(path)
    assert run.end['bits']=='1' and run.end['turns']=='2'
    assert run.end['side']=='0' and run.end['grounded']=='1'
    assert abs(float(run.end['x'])-41.165)<.01
    # Centres on the 400x240 transfer. The two eyes can see different
    # sides of a piece, especially while it is out in front of the house.
    arc=[('bit-takeoff',0,251,67),('bit-running',0,121,59),
         # Visible camera lags the face transition as in cameraTurns().
         ('bit-spin',.37214,154,79),('bit-angled',.93313,236,109),
         ('bit-return',.52710,186,124),('bit-home',.03818,186,121),('bit-in',0,202,94)]
    for label,angle,cx,cy in arc:
        row=run.at(label,1,3)
        assert abs(float(row['drawAngle'])-angle)<.01,label
        assert row['grounded']==('1' if label=='bit-in' else '0')
        for eye in ('','-right'):
            pixel=run.eye(label,eye)
            dots=[(x,y) for x in range(cx-12,cx+13) for y in range(cy-12,cy+13)
                  for r,g,b in (pixel(x,y),)
                  if r>160 and g>132 and g>b+52 and b*1.35<r<g*1.43]
            assert len(dots)>(80 if label=='bit-in' else 140),(label,eye,len(dots))
            u,v=zip(*dots)
            assert abs(sum(u)/len(u)-cx)<4 and abs(sum(v)/len(v)-cy)<4,(label,eye)
    cues=path/'fez-cues.txt'
    if cues.exists():
        sounds=[line.split()[2] for line in cues.read_text().splitlines()]
        assert [s for s in sounds if s.startswith(('Note','Chord','Rotate'))]==[
            'NoteA2','RotateRight','RotateLeft']
        assert sounds.index('RotateLeft')<sounds.index('Land')<sounds.index('DotVoice')
    print('OK: one bit, two turns in mid-air, seven stereo positions through landing')


if __name__=='__main__':
    verify(Path(sys.argv[1]))
    if len(sys.argv)>2:
        turning(Path(sys.argv[2]))
