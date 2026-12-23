"""Cross-check the ARM-compatible sampler against a full LCD buffer."""
import io
from pathlib import Path
import sys
import check_lcd as lcd


def reject(fn,*args):
    try:
        fn(*args)
    except ValueError:
        return
    raise AssertionError('Invalid sample accepted')


def bitmap(point):
    bits=bytearray(lcd.MASK)
    for x in range(400):
        for y in range(240):
            if point(x,y):
                i=x*240+239-y
                bits[i//8]|=1<<(i%8)
    return bytes(bits)


def verify(file):
    s=io.BytesIO(file.read_bytes())
    raw=s.read(288000)
    grid=lcd.grid_rgb(raw)
    for i,level in enumerate((38,95,3)):
        rgb,mask=lcd.sample(s,level,4+i,14,i%2,i<2)
        assert grid==rgb
        if not i:
            assert mask==bitmap(lambda x,y:(x,y) in ((0,0),(399,239)))
        else:
            assert mask==(bitmap(lambda x,y:(x,y)==(19,4)) if i==1 else b'')
    assert not s.read()
    fragment=file.read_bytes()[288000:288000+14896]
    args=(38,4,14,0,True)
    reject(lcd.sample,io.BytesIO(fragment[:-1]),*args)
    reject(lcd.sample,io.BytesIO(fragment),38,4,14,1,True)
    reject(lcd.sample,io.BytesIO(fragment[:16]+bytes(14880)),*args)
    circle=bitmap(lambda x,y:(x+.5-180)**2+(y+.5-120)**2<64**2)
    assert lcd.area(circle,180,120,16,'check')[2]==0
    reject(lcd.area,circle,219,120,16,'flipped')
    reject(lcd.area,circle,180,120,32,'bad scale')
    print("OK: LCD orientation, stereo ordering, full light masks, bad crop, zoom and read failures")


if __name__=='__main__':
    verify(Path(sys.argv[1]))
