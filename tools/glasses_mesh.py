"""Static visibility for rooms with recesses hidden in all eight side views.

Do this once in the importer. Moving meshes never seal a cell. In particular
a door, a breakable wall or a lift can expose the faces behind it later.
"""
from collections import defaultdict, deque
from functools import lru_cache
from itertools import combinations

from village import GRID, Surface

ROOMS = frozenset(("LIGHTHOUSE", "GLOBE", "MINE_A", "MINE_WRAP"))
# Outside the side and turn masks (bits 0-7), and the stencil/decal flags.
PERSPECTIVE = 0x800
# On Old 3DS, subdividing the smaller sets costs more CPU time than the
# GPU saves. Only the denser scenes need normal-specific groups.
DENSE_WALLS = 10240

# Each static trile is a 16³ bitset in X, Y, Z order. Keep the low plane of
# each axis to prevent a shift across a row, layer or cell boundary.
FULL = (1 << (GRID**3)) - 1
LOW_X = FULL // ((1 << GRID) - 1)
LOW_Y = FULL // ((1 << (GRID**2)) - 1) * ((1 << GRID) - 1)
LOW_Z = (1 << (GRID**2)) - 1
EDGES = ((1, 0, 0, 1, LOW_X), (0, 1, 0, GRID, LOW_Y), (0, 0, 1, GRID**2, LOW_Z))


@lru_cache(maxsize=256)
def rectangle(w, h, dx, dy):
    return (((1 << (w*dx)) - 1) // ((1 << dx) - 1) *
            (((1 << (h*dy)) - 1) // ((1 << dy) - 1)))


def solid_mask(mesh, rotation):
    """Fill between paired Z crossings. Ignore open and oversized meshes."""
    from prepare_room import rotate
    from world import front_faces, project
    flips = 0
    half = GRID // 2
    for side in (0, 2):
        def transform(r, p):
            return project(side, rotate(r, p))
        for x0, y0, x1, y1, z, *_ in front_faces(mesh, rotation, transform):
            if side:
                x0, x1, z = -x1, -x0, -z
            if min(x0, y0, z) < -half or max(x1, y1, z) > half:
                return 0
            start = x0+half + GRID*(y0+half) + GRID**2*(z+half)
            flips ^= rectangle(x1-x0, y1-y0, 1, GRID) << start
    # Inclusive prefix XOR along Z, including the last boundary at Z=16.
    step = 1
    while step <= GRID:
        flips ^= flips << (GRID**2 * step)
        step *= 2
    return 0 if (flips >> (GRID**3)) & LOW_Z else flips & FULL


def exterior(level, tileset, data):
    """Cache reachable empty trixels for the two mesh passes of one room."""
    from prepare_room import trile_rotation
    from world import blocks
    if hasattr(data, "_glass_air"):
        return data._glass_air
    solid, shapes, ledges = {}, {}, set()
    for tile in blocks(level):
        if data.tile.get(id(tile), 0):
            continue
        p = tuple(map(int, tile.position))
        if p != tuple(tile.position):
            continue
        model = tileset.tiles[tile.id]
        if model.immaterial or model.thin:
            continue
        if any(face in (0, 1, 4) for face in model.faces.values()):
            ledges.add(p)
        key = tile.id, trile_rotation(tile.phi)
        if key not in shapes:
            shapes[key] = solid_mask(model.mesh, key[1])
        if shapes[key]:
            solid[p] = solid.get(p, 0) | shapes[key]

    # Every unknown cell is open, including a void fully surrounded by
    # blocks. Only discard sealed detail inside known, fixed triles.
    air = dict.fromkeys(solid, 0)
    queue = deque()
    for (x, y, z), mask in solid.items():
        if mask == FULL:
            continue
        seeds = 0
        for i, j, k, stride, edge in EDGES:
            if (x-i, y-j, z-k) not in solid:
                seeds |= edge
            if (x+i, y+j, z+k) not in solid:
                seeds |= edge << ((GRID-1)*stride)
        if seeds & ~mask:
            queue.append(((x, y, z), seeds))
    while queue:
        p, seeds = queue.popleft()
        free = FULL ^ solid[p]
        bits = air[p] | (seeds & free)
        if bits == air[p]:
            continue
        while True:
            expanded = bits
            for _, _, _, stride, edge in EDGES:
                expanded |= ((bits << stride) & ~edge) | ((bits & ~edge) >> stride)
            expanded &= free
            if expanded == bits:
                break
            bits = expanded
        air[p] = bits
        x, y, z = p
        for i, j, k, stride, edge in EDGES:
            shift = (GRID-1)*stride
            for dest, incoming in (((x-i, y-j, z-k), (bits & edge) << shift),
                                   ((x+i, y+j, z+k), (bits >> shift) & edge)):
                if incoming and dest in solid and incoming & ~(solid[dest] | air[dest]):
                    queue.append((dest, incoming))
    # Keep actual empty space separate from reachable air. A sealed
    # cavity is not proof that a face has a solid backing.
    data._glass_empty = {p: FULL ^ mask for p, mask in solid.items()}
    # In a one-block gap the head is only 0.1 below the ceiling.
    # The near clip plane can reach its internal detail when looking up.
    # From the edge of a platform an oblique ray can cross two cells
    # before hitting the next layer of a recessed ceiling.
    for x, y, z in ledges:
        if (x, y+1, z) not in solid and (x, y+2, z) in solid:
            for i in range(-2, 3):
                for k in range(-2, 3):
                    air.pop((x+i, y+2, z+k), None)
                    air.pop((x+i, y+3, z+k), None)
    # Keep structural floors at the edge of a shaft or an opening.
    # A fully buried cell must also have solid neighbours on all sides.
    data._glass_core = {(x, y, z) for (x, y, z), mask in solid.items()
                        if mask == FULL and all(solid.get(pos) == FULL for pos in (
                            (x-1, y, z), (x+1, y, z), (x, y, z-1), (x, y, z+1)))}
    data._glass_air = air
    return air


def exposed(air, xyz, size):
    """Keep the entire face on any uncertainty or cross-cell placement."""
    x, y, z = (v % GRID for v in xyz)
    w, h, d = size
    if min(size) <= 0 or max(x+w, y+h, z+d) > GRID:
        return True
    block = air.get(tuple(v//GRID for v in xyz))
    if block is None:
        return True
    if not block:
        return False
    if h == 1:
        mask = rectangle(w, d, 1, GRID**2)
    elif d == 1:
        mask = rectangle(w, h, 1, GRID)
    else:
        mask = rectangle(d, h, GRID**2, GRID)
    return bool((block >> (x+GRID*y+GRID**2*z)) & mask)


def wall_exposed(air, q, side, inset=0):
    w, h = q.x1-q.x0, q.y1-q.y0
    if side == 0:
        return exposed(air, (q.x0, q.y0, q.z-inset), (w, h, 1))
    if side == 1:
        return exposed(air, (q.z-inset, q.y0, -q.x1), (1, h, w))
    if side == 2:
        return exposed(air, (-q.x1, q.y0, -q.z-1+inset), (w, h, 1))
    return exposed(air, (-q.z-1+inset, q.y0, q.x0), (1, h, w))


def wall_mask(empty, q, side):
    # Only trile materials have numeric keys. Mark the outward normal
    # only if the entire first layer behind this rectangle is solid.
    # Limit this to fine detail. A full wall can also be the back of a
    # shaft visible through an opening several blocks away in MINE_WRAP.
    if (min(q.x1-q.x0, q.y1-q.y0) < GRID and
            q.material.partition(':')[0].isdecimal() and
            not wall_exposed(empty, q, side, inset=1)):
        return PERSPECTIVE | (0x1000 << side)
    return PERSPECTIVE


def columns(plane, q, reverse=False):
    """Claim a rectangle and return just the newly covered bits per column."""
    bits = ((1 << (q.y1-q.y0))-1) << q.y0
    target = plane.setdefault(-q.z if reverse else q.z, {})
    result = []
    for x in range(q.x0, q.x1):
        col = -1-x if reverse else x
        old = target.get(col, 0)
        result.append(bits & ~old)
        target[col] = old | bits
    return result


def cut(q, left):
    """Split only partial overlaps. Preserve the source UV direction."""
    full = ((1 << (q.y1-q.y0))-1) << q.y0
    if all(b == full for b in left):
        yield q
        return

    def uv(x, y):
        return (q.uv0[0] + (x-q.x0)/(q.x1-q.x0)*(q.uv1[0]-q.uv0[0]),
                q.uv0[1] + (q.y1-y)/(q.y1-q.y0)*(q.uv1[1]-q.uv0[1]))

    for j in range(len(left)):
        while left[j]:
            bits = left[j]
            y0 = (bits & -bits).bit_length()-1
            rest = bits >> y0
            y1 = y0 + ((rest ^ (rest+1)).bit_length()-1)
            piece = ((1 << (y1-y0))-1) << y0
            end = j
            while end < len(left) and left[end] & piece == piece:
                left[end] ^= piece
                end += 1
            x0, x1 = q.x0+j, q.x0+end
            yield Surface(q.material, x0, y0, x1, y1, q.z, uv(x0, y1), uv(x1, y0), 0)


def walls(groups, masks, air):
    # The renderer draws both sides. Canonicalize opposite normals so
    # that partial overlaps (including half-tile offsets) have one owner.
    claimed = ({}, {})
    for side, group in enumerate(groups):
        for q, mask in zip(group, masks[side]):
            if mask and not q.door:
                columns(claimed[side % 2], q, side >= 2)
    for side, group in enumerate(groups):
        # Matching sides of touching solids seal an internal seam.
        covered = {}
        for q in groups[side ^ 2]:
            if not q.door:
                columns(covered, q, True)
        for q, mask in zip(group, masks[side]):
            if mask and not q.door:
                columns(covered, q)
        for q, mask in zip(group, masks[side]):
            if mask or q.door or not any(columns(covered, q)) or not wall_exposed(air, q, side):
                continue
            for part in cut(q, columns(claimed[side % 2], q, side >= 2)):
                yield part, side


def strip_key(side, x0, y0, x1, y1, z, step):
    # Assign boundaries to the material side, including negative depths.
    return side, (x0+x1)//(2*step), (y0+y1)//2, (z-1)//step


def strips(groups, masks, rows, step=GRID):
    """Complete an open strip using the installed meshes, including its ends.

    A row describes a block or quarter-block across the line of sight.
    One visible fragment can be part of a stepped ledge made of many quads.
    Only fixed surfaces can own coverage. Moving walls can leave the row.
    """
    needed = [[], [], [], []]
    planes = [set(), set()]
    for side, group in enumerate(groups):
        for q, mask in zip(group, masks[side]):
            if mask or q.door:
                continue
            key = strip_key(side, q.x0, q.y0, q.x1, q.y1, q.z, step)
            if key in rows:
                needed[side].append(q)
                planes[side % 2].add(-q.z if side >= 2 else q.z)

    for axis, depths in enumerate(planes):
        if not depths:
            continue
        claimed = {}
        for side in (axis, axis+2):
            for q, mask in zip(groups[side], masks[side]):
                if mask and not q.door and (-q.z if side >= 2 else q.z) in depths:
                    columns(claimed, q, side >= 2)
        for side in (axis, axis+2):
            opposite = {}
            depths_here = {q.z for q in needed[side]}
            for q in groups[side ^ 2]:
                if not q.door and -q.z in depths_here:
                    columns(opposite, q, True)
            for q in needed[side]:
                # A prop can span a whole wall of backing tiles. Their
                # opposite winding does not seal a recess seen from
                # inside. Subtract only actually emitted coverage there.
                if q.material.partition(":")[0].isdecimal() and not any(columns(opposite, q)):
                    continue
                for part in cut(q, columns(claimed, q, side >= 2)):
                    yield part, side


def cap_exposed(air, vertices, pos, up, core=None):
    # The horizontal mesh is stored on the finer 1/64 grid.
    xyz = list(zip(*vertices))
    if any((v+pos[k]) % 4 for k in range(3) for v in xyz[k]):
        return True
    x, y, z = ((min(xyz[k])+pos[k])//4 for k in range(3))
    # Require two buried layers on the viewing side of a structural
    # floor. A single layer can be clipped from just below a low beam.
    if y % GRID == 0:
        i, j, k = x//GRID, y//GRID if up else y//GRID-1, z//GRID
        if not core or (i, j, k) not in core or (i, j+(1 if up else -1), k) not in core:
            return True
    w = (max(xyz[0])-min(xyz[0]))//4
    d = (max(xyz[2])-min(xyz[2]))//4
    return exposed(air, (x, y if up else y-1, z), (w, 1, d))


def caps(air, shapes, instances, core=None):
    """Share similar variants without dropping faces needed by any copy."""
    variants = {}
    placements = {}
    total = 0
    for key, (material, verts) in shapes.items():
        parts = range(0, len(verts), 4)
        groups = defaultdict(list)
        for obj in instances[key]:
            owner, pos, _ = obj
            keep = frozenset(parts) if owner else frozenset(
                k for k in parts if cap_exposed(air, verts[k:k+4], pos, key[-1], core))
            if keep:
                groups[keep].append(obj)

        def penalty(pair):
            a, b = pair
            return len(a-b)*len(groups[b]) + len(b-a)*len(groups[a])

        # Bound template growth in the shared 3DS mesh pool. A union can
        # draw extra hidden detail but can never introduce a hole.
        while len(groups) > 1:
            a, b = min(combinations(groups, 2), key=penalty)
            if penalty((a, b)) > 2 and len(groups) <= 5:
                break
            merged = groups.pop(a) + groups.pop(b)
            groups[a | b].extend(merged)
        for keep, items in groups.items():
            ordered = tuple(sorted(keep))
            variant = (*key[:-1], ordered, key[-1])
            variants[variant] = (material, [v for k in ordered for v in verts[k:k+4]])
            placements[variant] = items
            total += len(keep)*len(items)
    return variants, placements, total
