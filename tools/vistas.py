"""Compile the installed faraway thumbnails into one sparse page per room.

A 1024x2048 sign may contain fewer than 4% non-empty pixels. Keep the
original sampling grid, discard transparent 8x8 tiles and emit one triangle
list per entrance. Nothing is re-packed at run time or when turning.
"""
import struct
from functools import lru_cache

from fez_content import Record, check, take
from levels import NAMES, SIDES, links, midpoint
from world import project
import packed

PAGE = 512
SIDENAMES = ('front', 'right', 'back', 'left')
VERTEX = struct.Struct('<6h4B')
HEADER = struct.Struct('<4I')
FACE = struct.Struct('<3I5f')


def color(word):
    r,g,b=word>>11,(word>>5)&63,word&31
    return (r<<3|r>>2,g<<2|g>>4,b<<3|b>>2)


@lru_cache(maxsize=16384)
def palette(a,b,bc3):
    left,right=color(a),color(b)
    def blend(u,v,den):
        return tuple((x*u+y*v)//den for x,y in zip(left,right))
    if bc3 or a>b:
        return left,right,blend(2,1,3),blend(1,2,3)
    return left,right,blend(1,1,2),(0,0,0)


@lru_cache(maxsize=256)
def alpha_table(a,b):
    if a>b:
        return (a,b)+tuple((a*(7-i)+b*i)//7 for i in range(1,7))
    return (a,b)+tuple((a*(5-i)+b*i)//5 for i in range(1,5))+(0,255)


def tiles(reader):
    reader.tag("Texture2D")
    fmt,w,h,levels,n=reader.unpack("5i")
    bc3=fmt==6
    check(fmt in (4,6) and levels==1 and w%8==h%8==0 and 0<w<=2048 and 0<h<=2048 and
          n==(w*h if bc3 else w*h//2),reader.key+": expected a DXT1 or DXT5 distant view")
    data=take(reader,n)
    reader.done()
    grid={}
    for i in range(w*h//16):
        addr=i*(16 if bc3 else 8)
        if bc3:
            at=alpha_table(data[addr],data[addr+1])
            bits=int.from_bytes(data[addr+2:addr+8],'little')
            if at[1]==0 and bits==0x249249249249:
                continue
            addr+=8
        a,b,colors=struct.unpack_from('<HHI',data,addr)
        if not bc3 and a<=b and colors==0xffffffff:
            continue
        rgb=palette(a,b,bc3)
        x,y=i%(w//4),i//(w//4)
        start=(x&1)*16+(y&1)*32
        block=None
        for j in range(16):
            k=(colors>>(2*j))&3
            alpha=at[(bits>>(3*j))&7] if bc3 else (0 if a<=b and k==3 else 255)
            if not alpha:
                continue
            if block is None:
                block=grid.setdefault((x//2,y//2),bytearray(128))
            r,g,bv=rgb[k]
            # In the fog pass RGB has 1/8 weight. Retain the intermediate
            # alpha values in DXT5 and the binary cutouts of DXT1.
            if bc3:
                word=((r+8)//17<<12)|((g+8)//17<<8)|((bv+8)//17<<4)|max(1,(alpha+8)//17)
            else:
                word=(r>>3<<11)|(g>>3<<6)|(bv>>3<<1)|1
            q=start+(j&1)+((j&2)<<1)+((j&4)>>1)+(j&8)
            struct.pack_into('<H',block,q*2,word)
    check(grid,reader.key+": empty thumbnail")
    return w,h,bc3,grid


def bands(w,h,grid,side,atlas,vertices):
    # Each eight-row strip is contiguous in the Morton layout. Coalesce
    # runs in two dimensions where the breaks in the skyline coincide.
    spans={}
    for y in range(h//8):
        x=0
        while x<w//8:
            if (x,y) not in grid:
                x+=1
                continue
            start=x
            offset=len(atlas)//128
            limit=PAGE//8-offset%(PAGE//8)
            while x-start<limit and (x,y) in grid:
                atlas.extend(grid[x,y])
                x+=1
            end=len(atlas)//128
            check(end<=PAGE*PAGE//64,"faraway atlas overflow")
            u,v=offset%(PAGE//8),offset//(PAGE//8)
            key=start,x,u,v-y
            if key in spans and spans[key][-1][1]==y:
                spans[key][-1][1]=y+1
            else:
                spans.setdefault(key,[]).append([y,y+1])
    for (x0,x1,u,dy),rows in spans.items():
        for top,bottom in rows:
            for i in (0,1,2,2,1,3):
                x=x1 if i&1 else x0
                y=bottom if i&2 else top
                # One source texel spans 1/32 world unit. The VBO stores
                # position in 1/64 units and UVs in 1/16384 units.
                p=project(-side,(16*x-w,h-16*y,0))
                vertices.extend(VERTEX.pack(*p,64,(u+x-x0)*256,(y+dy)*256,32,32,32,255))


def convert_to_alpha(atlas):
    # A level may combine a BC1 image and a BC3 image on the same page.
    for i,(p,) in enumerate(struct.iter_unpack('<H',atlas)):
        if p:
            a=(p&0xf000)|((p<<1)&0xf00)|((p<<2)&0xf0)|15
            struct.pack_into('<H',atlas,i*2,a)


class Vistas:
    def __init__(self):
        self.rooms={}

    def add(self,level):
        self.rooms[level.name]=Record(size=level.size,volumes=level.volumes,
            far=[d for d in links(level)[0] if d.far],liquid=level.liquid,
            descending=level.weather[0],water=level.height)

    def write(self,content,output):
        with (output/"vistas.bin").open("wb") as file:
            file.write(struct.pack("<4sI",b"FV01",len(NAMES)))
            file.write(bytes(4*(len(NAMES)+1)))
            offsets=[]
            for name in NAMES:
                offsets.append(file.tell())
                self.page(file,content,name)
            offsets.append(file.tell())
            file.seek(8)
            file.write(struct.pack(f'<{len(offsets)}I',*offsets))

    def page(self,file,content,name):
        room=self.rooms[name]
        if not room.far:
            return
        seen=set()
        page=bytearray()
        geometry=bytearray()
        faces=bytearray()
        alpha=False
        for d in room.far:
            dest=self.rooms[d.name]
            vol=room.volumes[d.source]
            arrival=dest.volumes[d.target]
            side=SIDES.index(arrival.faces[0])
            key=f"other textures/faraway_thumbs/{d.name.lower()} ({SIDENAMES[side]})"
            if key in seen:
                continue
            seen.add(key)
            w,h,bc3,grid=tiles(content.open(key))
            if bc3 and not alpha:
                convert_to_alpha(page)
                alpha=True
            if alpha and not bc3:
                for block in grid.values():
                    convert_to_alpha(block)
            bands(w,h,grid,d.side,page,geometry)
            flags=int(d.submerged)|int(room.descending)<<1|int(not room.liquid and dest.liquid!=0)<<2
            x,y,_=project(d.side,midpoint(vol.start,vol.end))
            dx,dy,_=project(side,midpoint(arrival.start,arrival.end))
            cx,cy,_=project(side,tuple(k/2 for k in dest.size))
            u,v=getattr(vol,'offset',(0,0))
            along=x/2+(cx-dx)/4+u
            if d.submerged:
                height=room.water+(cy-dest.water)/4-3/8
            else:
                height=y/2+(cy-dy)/4+v+49/128
            faces.extend(FACE.pack(d.side,flags,len(geometry)//VERTEX.size,along,height,
                                  dest.water-cy-.5,w/64,h/64))
        check(len(seen)<=4 and len(geometry)<=VERTEX.size*4608,name+": distant geometry budget")
        file.write(HEADER.pack(len(seen),len(geometry)//VERTEX.size,len(page),int(alpha)))
        file.write(faces)
        packed.write(file,geometry)
        packed.write(file,page)

