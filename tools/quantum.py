"""Compile the original RANDOM tileset for the live QUANTUM effect.

Store a tile once, including all its individual trixel faces. The renderer
chooses its donor pool on entry, independently of the player's save. Real
collision data is generated from the unmodified level by world.projections.
"""
import struct

from fez_content import check
import packed
from village import GRID, front_faces
from world import blocks, project

# ActorType.IsTreasure and the split cube. GoldenCube is scenery here.
EXCLUDE = frozenset((23, 25, 40, 55, 56, 57, 58, 59, 66, 69, 84))


class Palette:
    def __init__(self, data, tileset, atlas):
        level = data.level
        check(level.size == (98, 104, 101), "Unexpected QUANTUM dimensions")
        self.tiles = []
        self.placed = []
        self.atlas = atlas
        self.texture = tex = tileset.texture
        material = {}
        # Different models in RANDOM share many identical UV islands.
        # Retain exact RGB texels with a gutter using the level's own atlas.
        lookup = {}
        for key, tile in sorted(tileset.tiles.items()):
            if not tile.mesh.indices or tile.actor in EXCLUDE:
                continue
            sides = []
            for side in range(4):
                faces = list(front_faces(tile.mesh, side, project))
                if not faces:
                    sides.append([])
                    continue
                corners = [(round(u*tex.w), round(v*tex.h))
                           for f in faces for u,v in f[-2:]]
                us, vs = zip(*corners)
                x, y = min(us), min(vs)
                w, h = max(us)-x, max(vs)-y
                pixels = b"".join(tex.pixels[(j*tex.w+x)*4:(j*tex.w+x+w)*4]
                                  for j in range(y,y+h))
                identity = w,h,pixels
                if identity not in material:
                    name = "quantum/" + str(len(material))
                    atlas.add(name,tex,"mesh",rect=(x,y,w,h))
                    material[identity] = name
                name = material[identity]
                sides.append([(name,x,y,*f) for f in faces])
            if any(sides):
                lookup[key] = len(self.tiles)
                self.tiles.append(sides)
        for t in blocks(level):
            # Always keep actors in their usual dynamic render batches.
            if data.tile.get(id(t),0) or t.id not in lookup:
                continue
            coords = tuple(round(v*2) for v in t.position)
            check(tuple(v/2 for v in coords)==t.position, "fractional QUANTUM cell")
            self.placed.append((*coords,(t.phi-2)&3,lookup[t.id]))
        check(250 <= len(self.tiles) <= 1024 and len(self.placed) <= 1024,
              "QUANTUM tileset exceeds runtime capacity")

    def write(self, file, lighting):
        models = bytearray()
        faces = bytearray()
        placed = bytearray()
        light = bytearray()
        tex = self.texture
        def uv(name,x,y,p):
            ox,oy = self.atlas.origins[name]
            _,_,sx,sy,_,_ = self.atlas.items[name]
            return ((ox+sx+round(p[0]*tex.w)-x)*16,
                    (oy+sy+round(p[1]*tex.h)-y)*16)
        n = 0
        for model in self.tiles:
            spans = []
            for side in model:
                spans.append(n)
                for name,x,y,a,b,c,d,z,u,v in side:
                    faces.extend(struct.pack("<5bx4H",a,b,c,d,z,*uv(name,x,y,u),*uv(name,x,y,v)))
                    n += 1
            models.extend(struct.pack("<5H",*spans,n))
        for x,y,z,q,model in self.placed:
            placed.extend(struct.pack("<4BHH",x,y,z,q,model,len(light)//16))
            for side,group in enumerate(self.tiles[model]):
                direction = (side+q)&3
                normal = project(-direction,(0,0,1))
                for _,_,_,a,b,c,d,depth,_,_ in group:
                    for u,v in ((a,b),(c,b),(c,d),(a,d)):
                        offset = project(-direction,(u/GRID,v/GRID,depth/GRID))
                        point = tuple(coord/2+.5+delta for coord,delta in zip((x,y,z),offset))
                        light.extend(lighting.sample(point, normal))
        sky = bytes(c for s in range(4) for c in lighting.sample(
            (-2,110,-2),project(-s,(0,0,1))))
        check(n<=40960 and len(light)//16<=49152, "QUANTUM face capacity")
        file.write(struct.pack("<4s4I", b"FQ01", len(self.tiles), n, len(self.placed), len(light)//16))
        for block in (sky,models,faces,placed,light):
            packed.write(file, block)

