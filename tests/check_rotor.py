"""Measure edge-on blade coverage over a whole 12.5 second revolution.
Use after tests/rotor.txt with world-skip-film@910 at ordinary daylight.
"""
from pathlib import Path
import csv
import struct
import sys

def frames(file,selected=0):
    magic, period, eyes, mix = struct.unpack('<4sIII',file.read(16))
    assert magic in (b'FZM1',b'FZM2') and period==408 and eyes in (1,2) and 0<=selected<eyes
    while file.read(mix):
        for eye in range(eyes):
            n, = struct.unpack('<I',file.read(4))
            assert 0<n<=96000
            data=file.read(n*4)
            assert len(data)==n*4
            if eye==selected:
                yield data
        if magic==b'FZM1' and not file.read(mix):
            break

def height(data):
    pos=0
    rows=set()
    for b,g,r,count in struct.iter_unpack('4B',data):
        end=pos+count+1
        if end>141*240 and r>105 and r>g*1.95 and r>b*1.34:
            for i in range(max(pos,141*240),min(end,151*240)):
                y=239-i%240
                if 20<=y<=145: rows.add(y)
        if end>=151*240: break
        pos=end
    return len(rows)

def check(file,eye,first):
    with file.open('rb') as src:
        sizes=[height(d) for n,d in enumerate(frames(src,eye)) if n>=first]
    print('Side view, eye',eye,'frames',len(sizes),'min / max red rows',min(sizes),max(sizes),
          'largest change',max(abs(x-y) for x,y in zip(sizes,sizes[1:])))
    assert len(sizes)>=367 and min(sizes)>=40
    assert max(sizes)-min(sizes)>=15
    assert max(abs(x-y) for x,y in zip(sizes,sizes[1:]))<15


if __name__=='__main__':
    folder=Path(sys.argv[1])
    file=folder/'fez-film.bin'
    # The approach and turn have changed with the movement timing. The
    # fixed column is meaningful only after reaching the edge-on view.
    labels=(folder/'fez-run.bin.txt').read_text().splitlines()
    key=f"stop-{labels.index('side')+1:03}"
    with (folder/'fez-trace.csv').open() as source:
        events={r['event']:r for r in csv.DictReader(source)}
    row=events[key]
    assert row['side']=='3' and float(row['drawAngle'])==3 and 'stable' in events
    cfg=(folder/'fez-test.cfg').read_text().strip()
    start=int(cfg.split('@')[1]) if '@' in cfg else 0
    with file.open('rb') as src:
        magic,_,eyes,_=struct.unpack('<4sIII',src.read(16))
    stride=1 if magic==b'FZM2' else 2
    first=(int(row['frame'])-start+stride-1)//stride
    assert first>=0
    assert eyes in (1,2)
    for eye in range(eyes):
        check(file,eye,first)
