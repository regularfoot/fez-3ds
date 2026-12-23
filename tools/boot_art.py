"""Generate the public loading screen from the project's own icon."""
import random
import sys
from pathlib import Path
from brand import cube

def make():
    data=bytearray(400*240*3)
    def dot(x,y,w,h,rgb):
        offset=3*(240*x+239-y)
        data[offset:offset+3]=rgb.to_bytes(3,'little')
    for y in range(240):
        t=y/239
        rgb=(round(18+35*t)<<16)|(round(107+81*t)<<8)|round(180+51*t)
        for x in range(400):
            dot(x,y,1,1,rgb)
    rng=random.Random(43)
    for _ in range(135):
        x,y=rng.randrange(400),rng.randrange(210)
        if (x-200)**2+(y-109)**2>85**2:
            dot(x,y,1,1,rng.choice([0xb7ecff,0xffffff,0x6fd7fc]))
    cube(200,109,61,61,dot,0x2291cb)
    return bytes(data)

if __name__=='__main__':
    Path(sys.argv[1]).write_bytes(make())
