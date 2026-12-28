"""Compile the original RANDOM tileset for the live QUANTUM effect.

Store a tile once, including all its individual trixel faces. The renderer
chooses its donor pool on entry, independently of the player's save. Real
collision data is generated from the unmodified level by world.projections.
"""
import struct

from fez_content import check
import packed
from village import front_faces
from world import blocks, project

# ActorType.IsTreasure and the split cube. GoldenCube is scenery here.
EXCLUDE = frozenset((23, 25, 40, 55, 56, 57, 58, 59, 66, 69, 84))


def project_face(side, point):
    """Right-handed face basis. On the top face, increasing V points along +Z."""
    if side < 4:
        return project(side, point)
    x, y, z = point
    return (x, -z, y) if side == 4 else (x, z, -y)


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
        # Share exact RGB texels using the level's own atlas.
        lookup = {}
        for key, tile in sorted(tileset.tiles.items()):
            if not tile.mesh.indices or tile.actor in EXCLUDE:
                continue
            sides = []
            for side in range(6):
                faces = list(front_faces(tile.mesh, side, project_face))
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
                    atlas.add(name,tex,"cap" if side>=4 else "mesh",rect=(x,y,w,h))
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

    def write(self, file):
        tex = self.texture
        def uv(name,x,y,p):
            ox,oy = self.atlas.origins[name]
            _,kind,sx,sy,w,h = self.atlas.items[name]
            if kind == "cap":
                # These islands use nearest sampling without a gutter. Bias
                # only the outer edges inward by one UV unit (1/16 texel).
                def inset(t, size):
                    return t*16 + (t == 0) - (t == size)
                return ((ox+sx)*16+inset(round(p[0]*tex.w)-x,w),
                        (oy+sy)*16+inset(round(p[1]*tex.h)-y,h))
            return ((ox+sx+round(p[0]*tex.w)-x)*16,
                    (oy+sy+round(p[1]*tex.h)-y)*16)

        # Keep the four sides contiguous for the orthographic hot path.
        # The two extra spans follow the same model index and quarter turn.
        def encode(first, stop, limit):
            spans = bytearray()
            faces = bytearray()
            n = 0
            for model in self.tiles:
                offsets = [n]
                for side in model[first:stop]:
                    for name,x,y,a,b,c,d,z,u,v in side:
                        faces.extend(struct.pack("<5bx4H",a,b,c,d,z,*uv(name,x,y,u),*uv(name,x,y,v)))
                        n += 1
                    offsets.append(n)
                check(n<=limit, "QUANTUM face capacity")
                spans.extend(struct.pack("<%dH"%len(offsets), *offsets))
            return n, spans, faces

        sides, models, faces = encode(0, 4, 40960)
        caps, ranges, planes = encode(4, 6, 32768)
        placed = b"".join(struct.pack("<4BH2x", *p) for p in self.placed)
        file.write(struct.pack("<4s4I", b"FQ02", len(self.tiles), sides, len(self.placed), caps))
        for block in (models,faces,placed,ranges,planes):
            packed.write(file, block)
