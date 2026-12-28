"""Compile the vertical surfaces visible during orthographic FEZ turns.

The camera rotates about Y. Each horizontal slice is therefore a 2D
visibility problem. Work on the actual 1/16-unit grid, before atlas packing.
"""
from collections import defaultdict

import glasses_mesh
import glasses_rows
from fez_content import Record, check
from village import GRID, NORMALS, Surface, front_faces, add_materials, neon


def project(side, point):
    """Screen right, up, depth for +Z, +X, -Z, -X."""
    x, y, z = point
    return ((x, y, z), (-z, y, x), (-x, y, -z), (z, y, -x))[side]


def blocks(level):
    def stack(b):
        # A -1 ID is an empty emplacement (its overlapping instances can
        # still be visible). It has no mesh and no collision of its own.
        if b.id >= 0:
            yield b
        for other in b.overlap:
            yield from stack(other)
    for tile in level.triles.values():
        yield from stack(tile)


def normal(side, rotation, rotate):
    return next(i for i, n in enumerate(NORMALS) if project(side, rotate(rotation, n))[2] > .99)


def faces(content, level, tileset, rotate, trile_rotation, data, no_silhouette=None):
    groups = [[] for _ in range(4)]
    templates, materials = {}, {}
    triangles = 0

    def add(key, mesh, texture, pos, rotation, door=False):
        nonlocal triangles
        triangles += len(mesh.indices)//3
        if not mesh.indices:
            return
        for side in range(4):
            model = (key, rotation, side)
            if model not in templates:
                # A cubemap has six separate UV islands. Crop by the model's
                # original face so turning does not allocate the unused islands.
                material = key + ":" + str(normal(side, rotation, rotate))
                materials[material] = texture
                transform = lambda r, p: project(side, rotate(r, p))
                templates[model] = material, list(front_faces(mesh, rotation, transform))
            material, quads = templates[model]
            px, py, pz = (round(a*GRID) for a in project(side, pos))
            for x0, y0, x1, y1, z, uv0, uv1 in quads:
                groups[side].append(Surface(material, x0+px, y0+py, x1+px, y1+py,
                                            z+pz, uv0, uv1, door))

    for tile in blocks(level):
        model = tileset.tiles[tile.id]
        x, y, z = tile.position
        door = data.tile.get(id(tile),0)
        if door < 0 or (level.quantum and door == 0):
            continue
        add(str(tile.id), model.mesh, tileset.texture, (x+.5, y+.5, z+.5),
            trile_rotation(tile.phi), door)
    props = {}
    for obj in level.arts.values():
        if data.art.get(id(obj),0)<0:
            continue
        if obj.name not in props:
            props[obj.name] = content.open("art objects/" + obj.name).art()
        model = props[obj.name]
        if no_silhouette is not None and model.no_silhouette:
            no_silhouette.add(obj.name)
        add(obj.name, model.mesh, model.texture, obj.position, obj.rotation, data.art.get(id(obj),0))
    return groups, materials, triangles


def direct(quads):
    # Viewed straight on, each pixel can only see the first opaque surface.
    offset = min(q.x0 for q in quads)
    masks = defaultdict(int)
    for i in sorted(range(len(quads)), key=lambda i: -quads[i].z):
        q = quads[i]
        bits = ((1 << (q.x1-q.x0)) - 1) << (q.x0-offset)
        if not q.door and all((masks[y] & bits) == bits for y in range(q.y0, q.y1)):
            continue
        yield i
        if not q.door:
            for y in range(q.y0, q.y1):
                masks[y] |= bits


def sweep(front, side):
    """Return all faces potentially visible between two adjacent views.

    Every ray during this quarter turn travels monotonically in two axes.
    A cell can see the camera only through its north or east edge. Scan
    back from the outside, propagating reachable heights as Python bitsets.
    This also keeps reveals through narrow gaps without sampling angles.
    """
    def edges(q, lateral):
        if lateral:
            return ((q.z, b) for b in range(1-q.x1, 1-q.x0))
        return ((a, q.z) for a in range(q.x0+1, q.x1+1))

    def heights(q):
        return ((1 << (q.y1-q.y0)) - 1) << q.y0

    def barriers(quads, lateral):
        grid = defaultdict(dict)
        for q in quads:
            if q.door:
                continue
            bits = heights(q)
            for x, z in edges(q, lateral):
                grid[z][x] = grid[z].get(x, 0) | bits
        return grid

    vertical, horizontal = barriers(front, False), barriers(side, True)
    bounds = list(vertical.values()) + list(horizontal.values())
    cols = range(max(map(max, bounds)), min(map(min, bounds))-1, -1)
    north = dict.fromkeys(cols, -1)
    for z in range(max(max(vertical), max(horizontal)), min(min(vertical), min(horizontal))-1, -1):
        east = -1
        row, lateral = vertical.get(z, {}), horizontal.get(z, {})
        for x in cols:
            top = north[x]
            # Once visited, replace the barrier by the heights that can see it.
            if x in row:
                row[x], top = top, top & ~row[x]
            if x in lateral:
                lateral[x], east = east, east & ~lateral[x]
            north[x] = east = top | east

    def visible(quads, grid, lateral):
        for i, q in enumerate(quads):
            mask = heights(q)
            if q.door or any(grid[z][x] & mask for x, z in edges(q, lateral)):
                yield i

    return visible(front, vertical, False), visible(side, horizontal, True)


def compile_mesh(content, level, tileset, rotate, trile_rotation, data, atlas):
    no_silhouette = set()
    groups, materials, source = faces(content, level, tileset, rotate, trile_rotation, data, no_silhouette)
    masks = [[0]*len(group) for group in groups]
    for i, quads in enumerate(groups):
        for index in direct(quads):
            masks[i][index] |= 1 << i
        other = (i+1) % 4
        front, side = sweep(quads, groups[other])
        for group, visible in ((i, front), (other, side)):
            for index in visible:
                masks[group][index] |= 16 << i

    # A house art object has a flush, dark inset at each front door.
    # Keep it separate so it can recede along with the moving panel.
    openings = {}
    for index, door in enumerate(data.links):
        if door.tiles:
            openings[door.side, round((door.left+door.right)*GRID), round(door.bottom*GRID)] = (index,door)
    def recess(q,i):
        if q.door or q.x1-q.x0!=12 or q.y1-q.y0!=30:
            return q
        match=openings.get((i,q.x0+q.x1,q.y0))
        if not match or abs(q.z/GRID-(match[1].depth+match[1].offset/32-.5))>.25:
            return q
        return Surface(q.material,q.x0,q.y0,q.x1,q.y1,q.z,q.uv0,q.uv1,64+match[0])
    visible = [(recess(q,i), i, mask | (0x200 if q.material.rpartition(':')[0] in no_silhouette else 0))
               for i in range(4) for q, mask in zip(groups[i], masks[i]) if mask]
    step, rows = glasses_rows.lookup(level.name)
    if level.name in glasses_mesh.ROOMS or rows:
        if rows:
            extra = glasses_mesh.strips(groups, masks, rows, step)
            dense = False
        else:
            air = glasses_mesh.exterior(level, tileset, data)
            extra = list(glasses_mesh.walls(groups, masks, air))
            dense = len(extra) > glasses_mesh.DENSE_WALLS
        for q, side in extra:
            mask = (glasses_mesh.wall_mask(data._glass_empty, q, side)
                    if dense else glasses_mesh.PERSPECTIVE)
            if q.material.rpartition(':')[0] in no_silhouette:
                mask |= 0x200
            visible.append((q, side, mask))
    add_materials(atlas, (q for q, _, _ in visible), materials)
    # Alpha-tested detail planes must not mask out any geometry behind them.
    for plane in level.planes.values():
        if plane.animated or plane.lightmap or neon(plane) or plane.name.upper()=="MORIA_GLOW":
            continue
        direction = rotate(plane.rotation, (0, 0, 1))
        if abs(direction[1]) > .99:  # Edge-on throughout a horizontal camera turn.
            continue
        key = "plane:" + plane.name
        # A plane can share its source texture with an instance of a
        # different colour or opacity. Bake each distinct material once.
        tint=(*plane.color[:3],round(255*plane.opacity))
        filtered=tint!=(255,255,255,255)
        if filtered:
            key+=":"+bytes(tint).hex()
        if key not in materials:
            tex=content.open("background planes/" + plane.name).texture()
            if filtered:
                tex=Record(w=tex.w,h=tex.h,pixels=bytes((c*tint[i%4]+127)//255
                                                        for i,c in enumerate(tex.pixels)))
            materials[key]=tex
            atlas.add(key, tex, "wall")
        facing = next(i for i in range(4) if project(i, direction)[2] > .99)
        x, y, z = (round(a*GRID) for a in project(facing, plane.position))
        w, h = (round(a*b*GRID/2) for a,b in zip(plane.size[:2],plane.scale))
        # Painted planes (notably VILLAGE_DARK_A..H) lie exactly on
        # the AO mesh. Keep them in their own batches for depth bias.
        flags = 0x100 | (1 << facing) | (16 << facing) | (16 << ((facing+3) % 4))
        if tint[3]<255:
            flags|=0x400
        visible.append((Surface(key, x-w, y-h, x+w, y+h, z, (0, 0), (1, 1), data.motion_tag(plane)), facing, flags))

    counts = [2*sum(bool(mask & (1 << i)) for _, _, mask in visible) for i in range(8)]
    return visible, dict(source_triangles=source, facing_triangles=2*sum(map(len, groups)),
                         visible_triangles=2*len(visible), sides=counts[:4], turns=counts[4:])


# Indices are local to 65532-vertex pages (an integral number of quads).
PAGE = 65532


def spatial_groups(groups):
    """Keep contiguous runs local even when a large part of the room is empty."""
    def spread(n):
        # Interleave the three cell coordinates (Morton order).
        n = (n | n << 16) & 0x30000ff
        n = (n | n << 8) & 0x300f00f
        n = (n | n << 4) & 0x30c30c3
        return (n | n << 2) & 0x9249249

    # Start at a four-block resolution. Scale the merge budget with
    # density so that empty space in sparse towers stays cheap to clip.
    sizes = [len(v) for (door, mask, _), v in groups.items() if not door and not mask & 0x100]
    limit = min(176, max(32, 2*sum(sizes)//max(1, len(sizes))))
    boxes = defaultdict(list)
    for (door, mask, cell), group in sorted(groups.items()):
        if door or mask & 0x100:
            boxes[door, mask, cell] = group
            continue
        for q, side in group:
            x, y, z = project(-side, (q.x0+q.x1, q.y0+q.y1, 2*q.z))
            a, b, c = (spread(v//(8*GRID)+512) for v in (x, y, z))
            boxes[door, mask, 4*b+2*a+c].append((q, side))

    pending = []
    last = None
    for (door, mask, _), group in sorted(boxes.items()):
        key = (door, mask)
        if pending and (last != key or len(pending)+len(group) > limit):
            yield last[0], last[1], pending
            pending = []
        last = key
        if door or mask & 0x100 or len(group) > limit:
            yield door, mask, group
            continue
        # Coalesce only neighbours whose joint bounds stay compact.
        bounds = list(zip(*(project(-side, (x, y, q.z)) for q, side in group
                            for x, y in ((q.x0, q.y0), (q.x1, q.y1)))))
        box = [(min(axis), max(axis)) for axis in bounds]
        if pending:
            merged = [(min(a, c), max(b, d)) for (a, b), (c, d) in zip(current, box)]
            if any(b-a > 8*GRID for a, b in merged):
                yield door, mask, pending
                pending = []
            else:
                box = merged
        current = box
        pending.extend(group)
    if pending:
        yield last[0], last[1], pending


def batches(scene, visible, spatial=False):
    dense = any(mask & glasses_mesh.PERSPECTIVE and mask & 0xf000 for _, _, mask in visible)
    groups = defaultdict(list)
    for q, side, mask in visible:
        x, y, z = project(-side, (q.x0, q.y0, q.z))
        cell = (y//96, x//128, z//128) if not q.door else (0, 0, 0)
        # Small boxes for the perspective frustum only. Keep the wide
        # side-view runs together for the ordinary camera and world turns.
        if dense and mask & glasses_mesh.PERSPECTIVE:
            cell = (y//64, x//48, z//48)
        groups[q.door, mask, cell].append((q, side))
    parts = []
    if spatial:
        ordered = spatial_groups(groups)
    else:
        ordered = ((door, mask, group) for (door, mask, _), group in sorted(groups.items()))
    for door, mask, group in ordered:
        offset = 0
        while offset < len(group):
            page, local = divmod(len(scene.vertices), PAGE)
            count = min((PAGE-local)//4, len(group)-offset)
            start = len(scene.indices)
            begin = len(scene.vertices)
            for q, side in group[offset:offset+count]:
                u0, v0 = scene.atlas.uv(q.material, *q.uv0)
                u1, v1 = scene.atlas.uv(q.material, *q.uv1)
                i = len(scene.vertices) - page*PAGE
                for a, b, u, v in ((q.x0, q.y0, u0, v1), (q.x1, q.y0, u1, v1),
                                   (q.x1, q.y1, u1, v0), (q.x0, q.y1, u0, v0)):
                    pos = project(-side, (a/GRID, b/GRID, q.z/GRID))
                    scene.vertex(pos, u, v, project(-side,(0,0,1)))
                scene.indices.extend((i, i+1, i+2, i, i+2, i+3))
            coords = list(zip(*scene.vertices[begin:]))[:3]
            parts.append((*map(min, coords), *map(max, coords), start, count*6, page, mask, int(door)))
            offset += count
    return parts


def projections(level, tileset, rotate, trile_rotation, data):
    """Keep physical contacts and the nearest deep face for each ray.

    A CollisionType.None trile occludes the platforms behind it. It is
    distinct from Immaterial, which is skipped by NearestTrile. Thin
    instances only supply the surface when a ray misses all deep triles.
    """
    supports, climbs, ranges = [], [], []
    # Flat locks free turns. A valve or a bolt (the totem in FRACTAL)
    # still drives the camera by quarter turns while Gomez holds it.
    driven = any(body[0] in (39,44,51,67) for body in data.bodies)
    sides = {data.front} | {d.side for d in data.links}
    for side in range(4):
        begin, first = len(supports), len(climbs)
        stacks = defaultdict(list)
        blockers = {}
        if not level.flat or driven or side in sides:
            for tile in blocks(level):
                model = tileset.tiles[tile.id]
                face = normal(side, trile_rotation(tile.phi), rotate)
                x, y, z = project(side, tuple(t+.5 for t in tile.position))
                kind = model.faces[face]
                if (kind in (0, 1, 2, 4) or id(tile) in data.shaped) and not model.immaterial:
                    rot=trile_rotation(tile.phi)
                    ox,oy,oz=project(side,rotate(rot,model.offset))
                    sx,sy,sz=map(abs,project(side,rotate(rot,model.size)))
                    # Size and offset are relative to the centre of one
                    # trile. Narrow rails and partial floors are not cubes.
                    top=y+.5*(oy+sy)
                    if sx>0 and sy>0 and sz>0:
                        motion=data.moving.get(tile.position,0)
                        # Interior None blocks can have an empty mesh. Keep
                        # them for wall contact and depth masking. They
                        # cast no visible face when tracing decorations.
                        mask_only=(not data.outside and kind==2 and not
                                   model.mesh.indices and not model.force_hugging)
                        entry=(x+.5*(ox-sx),x+.5*(ox+sx),top,z+oz*.5,
                               kind,model.surface | (128 if model.actor==20 else 0),motion,round(16*sy),top,
                               round(32*sz),int(model.thin) | int(model.force_hugging)<<1 |
                               int(mask_only)<<2 | data.shaped.get(id(tile),0)<<3)
                        if kind==2 and model.actor!=20 and not motion and id(tile) not in data.shaped:
                            # A static non-supporting face can mask many
                            # more identical rectangles deeper in the level.
                            key=(*entry[:3],entry[7],model.thin)
                            prev=blockers.get(key)
                            if not prev or entry[3]+sz/2>prev[3]+prev[9]/64:
                                blockers[key]=entry
                        else:
                            supports.append(entry)
                if model.actor in (1, 15) and model.face == face:
                    # A moving grip keeps its original owner even when it
                    # touches an adjacent ladder on a different mechanism.
                    group = data.body_tiles.get(id(tile), -1) + 1
                    motion = data.moving.get(tile.position, 0)
                    owner = model.actor | motion << 8 | group << 12
                    stacks[x-.5, z, owner].append(y-.5)
        for (x, z, actor), ys in sorted(stacks.items()):
            bottom = top = min(ys)
            for y in sorted(ys):
                if y > top:
                    climbs.append((x, x+1, bottom, top, z, actor))
                    bottom = y
                top = y+1
            climbs.append((x, x+1, bottom, top-int((actor & 255) == 1), z, actor))
        supports.extend(blockers.values())
        # The prologue is locked to the front: collapse coincident street layers
        # there only. A 3D turn must retain the exact block Gomez is standing on.
        if level.name=="VILLAGEVILLE_2D" and side==0:
            layers = {}
            for entry in supports[begin:]:
                key = (*entry[:3],entry[4],entry[7],entry[10])
                if key not in layers or layers[key][3]<entry[3]:
                    layers[key] = entry
            supports[begin:] = list(layers.values())
        supports[begin:] = sorted(supports[begin:])
        ranges.append((begin, len(supports)-begin, first, len(climbs)-first))
    return supports, climbs, ranges
