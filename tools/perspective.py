"""Compile FEZ's horizontal XNB faces for stereoscopic first-person views."""
from collections import defaultdict
from heapq import heappop, heappush
from pathlib import Path
import struct
import zlib

from fez_content import Record, check
from lighting import Lighting
import glasses_mesh
import levels
import packed
from village import NORMALS
import world

MAGIC = b"FZVIEW01"
FILE = "perspective.bin"
PAGE = world.PAGE // 4
# Share the dormant small-mesh pool with the first-person view.
QUADS = 20699
SLOTS = 32
VERTEX = struct.Struct("<6h4B")
MODEL = struct.Struct("<6h4H2B2x")
PLACEMENT = struct.Struct("<3hH4B")


def objects(content, level, tileset, data):
    from prepare_room import trile_rotation
    for tile in world.blocks(level):
        owner = data.tile.get(id(tile), 0)
        if owner < 0 or (level.quantum and owner == 0):
            continue
        yield (str(tile.id), tileset.tiles[tile.id].mesh, tileset.texture, owner,
               tuple(n + .5 for n in tile.position), trile_rotation(tile.phi))
    models = {}
    for prop in level.arts.values():
        owner = data.art.get(id(prop), 0)
        if owner < 0:
            continue
        if prop.name not in models:
            models[prop.name] = content.open("art objects/" + prop.name).art()
        model = models[prop.name]
        yield prop.name, model.mesh, model.texture, owner, prop.position, prop.rotation


def horizontal(mesh, rotation):
    from prepare_room import rotate
    sides = {}
    for j in range(0, len(mesh.indices), 6):
        indices = mesh.indices[j:j+6]
        index = mesh.vertices[indices[0]][3]
        normal = rotate(rotation, NORMALS[index])
        if abs(normal[1]) < .99:
            continue
        # Preserve UVs and the original winding even on mirrored islands.
        # The two triangles need not have the same diagonal in each asset.
        unique = set(indices)
        check(len(unique) == 4, "horizontal face")
        shared = [i for i in indices[:3] if i in indices[3:]]
        check(len(shared) == 2, "shared diagonal")
        a, b = shared
        c, = set(indices[:3]) - set(shared)
        d, = set(indices[3:]) - set(shared)
        if indices[(indices.index(a)+1) % 3] != c:
            a, b = b, a
        sign = int(normal[1] > 0)
        dest = sides.setdefault((index, sign), [])
        for i in (a, c, b, d):
            p = mesh.vertices[i]
            check(p[3] == index, "horizontal normal")
            xyz = tuple(round(v*64) for v in rotate(rotation, p[:3]))
            dest.append((*xyz, *p[4:6]))
    return sides


def plan(sizes, repeats):
    # Spend available space on the most frequently repeated geometry.
    # Position and lighting are per instance. A draw can fit up to 32
    # copies in the PICA vertex-uniform bank, including both eyes.
    copies = {k: 1 for k in sizes}
    remaining = QUADS - sum(sizes.values())
    check(remaining >= 0, "too many distinct horizontal faces")
    queue = []
    def add(k):
        n = copies[k]
        if n < min(SLOTS, repeats[k]):
            heappush(queue, (-repeats[k] / (sizes[k]*n*(n+1)), k))
    for k in sizes:
        add(k)
    while queue and remaining > 0:
        _, k = heappop(queue)
        if sizes[k] <= remaining:
            remaining -= sizes[k]
            copies[k] += 1
            add(k)
    return copies


def build(content, level, tileset, data, out):
    from prepare_room import Atlas
    atlas = Atlas()
    light = Lighting(data, tileset)
    shapes, instances, materials = {}, defaultdict(list), defaultdict(list)
    templates, textures = {}, {}
    total = 0
    for name, mesh, texture, owner, pos, rotation in objects(content, level, tileset, data):
        model = (name, tuple(rotation))
        if model not in templates:
            templates[model] = []
            for (normal, sign), verts in horizontal(mesh, rotation).items():
                key = (*model, normal, sign)
                material = name + ":" + str(normal)
                materials[material].extend((x,y,z,normal,u,v) for x,y,z,u,v in verts)
                textures[material] = texture
                shapes[key] = (material, verts)
                templates[model].append(key)
        for key in templates[model]:
            sign = key[-1]
            coords = tuple(round(v*64) for v in pos)
            rgb = light.sample(pos, (0, 1 if sign else -1, 0))
            instances[key].append((owner, coords, rgb))
            total += len(shapes[key][1]) // 4
    if level.name in glasses_mesh.ROOMS:
        air = glasses_mesh.exterior(level, tileset, data)
        shapes, instances, total = glasses_mesh.caps(air, shapes, instances, data._glass_core)
    if not shapes:
        return None
    for material, verts in materials.items():
        atlas.add(material, textures[material], "mesh", Record(vertices=verts))
    atlas.pack()
    check(atlas.size == 512, level.name + " horizontal atlas")
    sizes = {k:len(v[1])//4 for k,v in shapes.items()}
    copies = plan(sizes, {k:len(v) for k,v in instances.items()})
    models, placements, vertices = bytearray(), bytearray(), bytearray()
    # Fill the first page from the largest to the smallest block. A
    # template is never split across two local 16-bit index pages.
    todo = sorted(sizes, key=lambda k: (-copies[k]*sizes[k], k))
    while todo:
        base = len(vertices)//(4*VERTEX.size)
        room = PAGE - base % PAGE
        index = next((i for i,k in enumerate(todo) if copies[k]*sizes[k] <= room), None)
        if index is None:
            vertices.extend(bytes(room*4*VERTEX.size))
            continue
        key = todo.pop(index)
        mat, verts = shapes[key]
        count = copies[key]
        if base + sizes[key]*count > QUADS:
            # At most one alignment gap in the supported two-page pool.
            count = (QUADS - base) // sizes[key]
        check(1 <= count <= SLOTS, "horizontal page overflow " + level.name)
        xyz = list(zip(*verts))[:3]
        low, high = map(min,xyz), map(max,xyz)
        models.extend(MODEL.pack(*low,*high, base,sizes[key],len(placements)//PLACEMENT.size,
                                 len(instances[key]),count,key[-1]))
        for owner,p,color in sorted(instances[key]):
            placements.extend(PLACEMENT.pack(*p,owner,*color))
        for slot in range(count):
            for x,y,z,u,v in verts:
                s,t = atlas.uv(mat,u,v)
                vertices.extend(VERTEX.pack(x,y,z,slot,round(s*16384),round(t*16384),255,255,255,255))
    n, m, q = len(models)//MODEL.size, len(placements)//PLACEMENT.size, len(vertices)//(4*VERTEX.size)
    check(n <= 1024 and m <= 50000 and q <= QUADS, f"{level.name} horizontal geometry limits {n}, {m}, {q}")
    start = out.tell()
    out.write(struct.pack("<4I",n,m,q,total))
    digest = 0
    for raw in (models, placements, vertices, atlas.tiled()):
        digest = zlib.crc32(raw,digest)
        packed.write(out,raw)
    return (start,out.tell()-start,digest,n,m,q,total,sum(sizes.values()))


class Bundle:
    def __init__(self, path):
        self.table = [(0,0,0)]*len(levels.NAMES)
        self.file = Path(path).open("wb")
        self.file.write(MAGIC + bytes(len(self.table)*12))

    def __enter__(self):
        return self

    def __exit__(self, kind, value, trace):
        if kind is not None:
            self.file.close()
        else:
            self.close()

    def level(self, content, level, tileset, data):
        if not data.outside:
            return
        stats = build(content, level, tileset, data, self.file)
        if stats:
            self.table[levels.NAMES.index(level.name)] = stats[:3]
        return stats

    def close(self):
        self.file.seek(len(MAGIC))
        for row in self.table:
            self.file.write(struct.pack("<3I",*row))
        self.file.close()

