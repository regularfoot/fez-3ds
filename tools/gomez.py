"""One lossless palette for the player's complete set of character sheets."""
from support import schema
import re
import struct
from fez_content import check

CLIPS=tuple(re.fullmatch(r"ANIM\((\w+),([\w/]+)\)",line).groups()
            for line in schema("gomez.inc").splitlines())
PREFIX="character animations/gomez/"


def build(content,output):
    catalog={k[len(PREFIX):] for k in content.index if k.startswith(PREFIX)}
    palette={}
    ranges=[]
    sheets={}
    frames=[]
    pixels=bytearray()
    regions={}
    for bare in (False,True):
        for clip,base in CLIPS:
            key=base+"_nohat" if bare and base+"_nohat" in catalog else base
            if key not in sheets:
                anim=content.open(PREFIX+key).animation()
                tex=anim.texture
                sheets[key]=(len(frames),len(anim.frames))
                for f in anim.frames:
                    x,y,w,h=f.rect
                    check(0<w<=64 and 0<h<=64 and 0<=f.seconds<16,key)
                    check(x>=0 and y>=0 and x+w<=tex.w and y+h<=tex.h,key)
                    raw=b"".join(tex.pixels[(j*tex.w+x)*4:(j*tex.w+x+w)*4] for j in range(y,y+h))
                    if (w,h,raw) not in regions:
                        regions[w,h,raw]=len(pixels)
                        for i in range(0,len(raw),4):
                            color=raw[i:i+4]
                            pixels.append(palette.setdefault(color,len(palette)))
                    # AnimationTiming uses 100 ms for an unspecified duration.
                    frames.append((regions[w,h,raw],0,0,w,h,f.seconds or .1))
            ranges.append(sheets[key])
    check(catalog==set(sheets),f"unmapped Gomez animations: {catalog-set(sheets)}")
    check(len(palette)<=256 and len(frames)<=2048 and len(pixels)<=1048576,"Gomez capacity")
    with (output/"gomez.bin").open("wb") as f:
        f.write(struct.pack("<4s4I",b"FGM1",len(CLIPS),len(frames),len(pixels),len(palette)))
        f.write(b"".join(color[::-1] for color in palette))
        for entry in ranges:
            f.write(struct.pack("<2I",*entry))
        for frame in frames:
            f.write(struct.pack("<I4Hf",*frame))
        f.write(pixels)
    return dict(sheets=len(sheets),frames=len(frames),unique=len(regions),size=len(pixels),
                colors=len(palette),clips={k:dict(first=a,frames=n,
                    duration=round(sum(x[-1] for x in frames[a:a+n]),6))
                    for k,(a,n) in sorted(sheets.items())})
