"""Synthetic LCD buffers for the beam detector. Runs without game data."""
from check_ceremony import check_lift


def pose(y, ox=0, rows=10, bright=248, edge=176):
    raw=bytearray([52])*(400*240*3)
    for j in range(rows):
        for i in range(-5,6):
            x=199+ox+i
            k=3*(240*x+239-y-j+5)
            raw[k:k+3]=bytes([bright if abs(i)<=2 else edge])*3
    return raw


def trial():
    expected=dict(zip(('beam','beam-lift','matrix-start'),(219,192,184)))
    frames={key:pose(y) for key,y in expected.items()}
    for measured,target in zip(check_lift(frames.get),expected.values()):
        assert abs(measured[1]-target)<1
    for bad in (pose(219,rows=0),pose(219,rows=4),pose(219,rows=14),
                pose(219,ox=3),pose(219,bright=178),pose(192),pose(207)):
        frames['beam']=bad
        try:
            check_lift(frames.get)
        except AssertionError:
            continue
        raise AssertionError("missing, shifted, clipped or dimmed sprite was accepted")


if __name__=='__main__':
    trial()
