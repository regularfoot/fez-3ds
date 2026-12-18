"""Lighting on the trixel grid and animated sky shadow masks."""
import struct
from fez_content import check
from math import floor, sqrt
from world import blocks


class ShadowMasks:
    """Keep the original single-channel texture, including partial shades.

    Identical blue and waterfront skies share one mask. The game keeps
    only the active 512x512 page in linear memory.
    """
    def __init__(self):
        self.levels=[]
        self.pages={}
        self.ids={}

    def add(self,content,level):
        info=(0,0,0,0,0,0)
        if level.sky and not level.skip_post:
            sky=content.open("skies/"+level.sky).sky()
            if sky.shadows:
                path="skies/"+level.sky+"/"+sky.shadows
                if path not in self.ids:
                    image=content.open(path).texture()
                    check((image.w,image.h)==(512,512),path)
                    mask=bytes(image.pixels[::4])
                    self.ids[path]=self.pages.setdefault(mask,len(self.pages)+1)
                info=(self.ids[path],sky.foliage,sky.wind,sky.spacing[9],level.ambient,level.diffuse)
        self.levels.append(info)

    def write(self,output):
        offsets=[(i&1)|((i&4)>>1)|((i&16)>>2) for i in range(64)]
        tile=[offsets[i]+512*offsets[i>>1] for i in range(64)]
        with (output/"shadows.bin").open("wb") as file:
            file.write(struct.pack("<4sII",b"FZM2",len(self.levels),len(self.pages)))
            for entry in self.levels:
                file.write(struct.pack("<2I4f",*entry))
            for page in self.pages:
                file.write(bytes(page[start+t] for y in range(0,512,8)
                                 for start in range(512*y,512*y+512,8) for t in tile))


class Lighting:
    def __init__(self, data, tileset):
        level = data.level
        self.outside = data.outside
        self.room = data.anchor()
        self.sky = level.sky.upper()
        self.ambient = level.ambient
        self.diffuse = level.diffuse
        self.cache = {}
        self.solid = {(floor(x+.5),floor(y+.5),floor(z+.5)) for tile in blocks(level)
                      for model in [tileset.tiles[tile.id]] for x,y,z in [tile.position]
                      if model.mesh.indices and not model.immaterial and not model.thin and
                      not (model.see_through and data.outside) and not data.tile.get(id(tile))}
        self.lights = [obj.position for obj in level.arts.values()
                       if any(name in obj.name.upper() for name in ("FIREPLACE", "BOILERAO","LAMP","TORCH"))]

    def sample(self, pos, normal):
        x,y,z = pos
        nx,ny,nz = normal
        if self.outside:
            # Cache quarter-block samples. Offset into the air to avoid self-shadow.
            key = round(x*4),round(y*4),round(z*4),nx,ny,nz
            if key in self.cache:
                return self.cache[key]
            x,y,z = key[0]*.25+.4*nx,key[1]*.25+.03,key[2]*.25+.4*nz
            solid = self.solid
            occlusion = 0
            for t in (.23,.66,1.2,2.,3.,4.5,6.5):
                if (floor(x-.56*t),floor(y+t),floor(z+.42*t)) in solid:
                    occlusion = 1-.08*t
                    break
            nearby = sum((floor(x+u*nz),floor(y+h),floor(z+u*nx)) in solid
                         for u,h in ((0,.69),(.46,.22),(-.46,.22),(0,-.55)))
            sun = .91+.09*(-nx*.8+nz)
            ao = 1-nearby*.027
            shade = (1-self.ambient)*occlusion
            if self.sky == "MEMORY_GRID":
                result = self.rgb(ao*(sun-.25*shade),.93,.84,1.06)
            else:
                result = self.rgb(ao*(sun-.31*shade),1.04-.105*shade,1.02-.04*shade,1+.065*shade)
            self.cache[key] = result
            return result
        cx,cy,cz = self.room
        # The window light is high and warm. Preserve the painted backgrounds
        # and place an extra local source at each fireplace or boiler.
        shadow = min(1.,.07*abs(y-cy-1.6)+.02*abs(x-cx)+.027*abs(z-cz))
        glow = max((max(0,1-sqrt((x-a)**2+(y-b)**2+(z-c)**2)/5.5) for a,b,c in self.lights),default=0)
        base = (1-(1-self.ambient)*shadow)*(.97-.025*nx+.02*nz+.03*ny)
        return self.rgb(base,1.04+.36*glow,1+.13*glow,.97-.08*glow)

    def rgb(self, value, r,g,b):
        value *= .88+.12*self.diffuse
        return tuple(min(255,max(0,round(value*255*c))) for c in (r,g,b)) + (255,)
