"""Generate source/solid_caps.inc from a local game installation.

Legacy collision records retain dimensions and footstep materials but not
the trile model. Use material pairs only for compatible TopOnly stacks.
A None trile can be a recessed model, an empty mask or a flush wall. The
projection packer can even drop it behind another blocker. For these joins
record the exposed faces of the original grid before packing.
"""
import sys
from collections import defaultdict
from functools import lru_cache

from fez_content import Content
from levels import ROWS
from prepare_room import rotate, trile_rotation
from village import GRID, NORMALS
from world import blocks, project


def cube(model):
    vertices = [v[:3] for v in model.mesh.vertices]
    indices = model.mesh.indices
    if len(indices) != 36 or len(set(map(tuple, vertices))) != 8:
        return False
    if any(abs(x) != .5 for v in vertices for x in v):
        return False
    faces = defaultdict(list)
    for i in range(0, 36, 3):
        triangle = {tuple(vertices[j]) for j in indices[i:i+3]}
        if len(triangle) != 3:
            return False
        for axis, values in enumerate(zip(*triangle)):
            if len(set(values)) == 1:
                faces[axis, values[0]].append(triangle)
    if len(faces) != 6:
        return False
    for triangles in faces.values():
        if len(triangles) != 2:
            return False
        # Both halves must share a diagonal, not an outside edge.
        common = triangles[0] & triangles[1]
        if len(common) != 2:
            return False
        a, b = common
        if sum(x != y for x, y in zip(a, b)) != 2:
            return False
    return True


def footprint(model, phi, lower):
    """Project horizontal trile quads onto the original 16 by 16 grid."""
    mesh = model.mesh
    rotation = trile_rotation(phi)
    cells = set()
    normal_y = 1 if lower else -1
    for i in range(0, len(mesh.indices), 6):
        indices = mesh.indices[i:i+6]
        vertex = mesh.vertices[indices[0]]
        if NORMALS[vertex[3]][1] != normal_y:
            continue
        # The lower top must meet the contact plane. Allow just one
        # trixel of bevel on the underside, never a recessed ceiling.
        if (lower and vertex[1] != .5) or (not lower and vertex[1] > -.5 + 1/GRID):
            continue
        quad = [rotate(rotation, mesh.vertices[j][:3]) for j in indices]
        xs, ys, zs = map(set, zip(*quad))
        if len(ys) != 1 or len(xs) != 2 or len(zs) != 2 or len(set(quad)) != 4:
            return set()
        x0, x1 = sorted(round(x*GRID) for x in xs)
        z0, z1 = sorted(round(z*GRID) for z in zs)
        cells.update((x, z) for x in range(x0, x1) for z in range(z0, z1))
    return cells


def wall_joints(level, tiles, front, cells):
    """TopOnly to None seams, in world space with a mask of exterior views."""
    attached = {a.group for a in level.arts.values() if a.group is not None}
    grouped = {t.position for key, group in level.groups.items()
               if group.movement or group.actor or key in attached for t in group.tiles}

    def ordinary(pos, kind):
        t = level.triles.get(pos)
        if not t or t.id < 0 or t.overlap or t.position != pos or pos in grouped:
            return None
        m = tiles[t.id]
        if (m.actor or m.immaterial or m.thin or not m.mesh.indices or
                m.size != (1, 1, 1) or m.offset != (0, 0, 0) or
                set(m.faces.values()) != {kind}):
            return None
        return t

    for pos in level.triles:
        lower = ordinary(pos, 1)
        if not lower:
            continue
        x, y, z = pos
        upper = ordinary((x, y+1, z), 2)
        if not upper:
            continue
        # The same grid column can support a different, rear route after
        # turning. Do not mask an interior contact on a hidden projection.
        views = 0
        for side in range(4):
            h, v, d = project(side, pos)
            if front[side, h, v] == d:
                views |= 1 << side
        if not views:
            continue
        top = cells(lower.id, lower.phi, True)
        if not top or not top.issubset(cells(upper.id, upper.phi, False)):
            continue
        if not all(0 <= n < 256 and int(n) == n for n in (x, y+1, z)):
            raise ValueError(f'Unrepresentable wall joint {pos}')
        yield int(x), int(y+1), int(z), views


def contacts(content, name):
    level = content.open('levels/' + name).level()
    tiles = content.open('trile sets/' + level.tileset).trile_set().tiles
    columns = defaultdict(list)
    front = {}
    for instance in blocks(level):
        model = tiles[instance.id]
        if model.immaterial or model.thin or model.size != (1, 1, 1):
            continue
        pos = tuple(instance.position)
        for side in range(4):
            x, y, d = project(side, pos)
            front[side, x, y] = max(d, front.get((side, x, y), d))
        if 1 in model.faces.values():
            columns[pos].append(instance)

    @lru_cache(None)
    def cells(idx, phi, lower):
        return footprint(tiles[idx], phi, lower)

    @lru_cache(None)
    def full_cube(idx):
        return cube(tiles[idx])

    def buried(lower, upper):
        # Only infer shaped joins on exposed stacks. A flush join is
        # buried even if the upper block itself has another row above it.
        for side in range(4):
            h, v, d = project(side, upper.position)
            if front[side, h, v] == front[side, h, v-1] == d:
                break
        else:
            return False
        top = cells(lower.id, lower.phi, True)
        covered = cells(upper.id, upper.phi, False)
        if not top or not covered:
            return False
        margin = top - covered
        if not margin:
            return True
        # Keep the more conservative rule for an inexact bevel match.
        x, y, z = upper.position
        if any(tiles[t.id].surface == tiles[upper.id].surface
               for t in columns.get((x, y+1, z), ())):
            return False
        # A single outer corner trixel outside a bevel cannot form a step.
        if len(margin) != 1 or len(top) == 1:
            return False
        x, z = next(iter(margin))
        edges = (-GRID//2, GRID//2-1)
        return x in edges and z in edges

    pairs = defaultdict(list)
    for (x, y, z), row in columns.items():
        for upper in columns.get((x, y+1, z), ()):
            for lower in row:
                pair = tiles[lower.id].surface, tiles[upper.id].surface
                if pair[0] != pair[1]:
                    pairs[pair].append((lower, upper))
    result = []
    for pair, joints in pairs.items():
        full = (all(full_cube(u.id) for _, u in joints) and
                any(full_cube(l.id) for l, _ in joints))
        if full or all(buried(lower, upper) for lower, upper in joints):
            result.append(pair)
    return sorted(result), sorted(wall_joints(level, tiles, front, cells))


def generate(content):
    print('// Generated by tools/solid_caps.py for existing F3DD collision data.')
    print('static bool closedCap(unsigned scene,unsigned lower,unsigned upper) {')
    print('    switch (scene) {')
    walls = []
    first = [0]
    for symbol, _, name, _ in ROWS:
        pairs, joints = contacts(content, name)
        walls.append((symbol, joints))
        first.append(first[-1] + len(joints))
        if pairs:
            print(f'    case {symbol}:')
            print('        return ' + ' ||\n               '.join(
                f'(lower=={a} && upper=={b})' for a, b in pairs) + ';')
    print('    default: return false;')
    print('    }')
    print('}')
    if first[-1] > 65535:
        raise ValueError('Too many wall joints')
    print()
    print('struct WallJoint { uint8_t x,y,z,views; };')
    print('static constexpr WallJoint wallJoints[]={')
    for symbol, joints in walls:
        if not joints:
            continue
        print(f'    // {symbol}')
        for start in range(0, len(joints), 6):
            print('    ' + ''.join('{%d,%d,%d,%d},' % j for j in joints[start:start+6]))
    print('};')
    print('static constexpr uint16_t firstJoint[]={')
    for start in range(0, len(first), 16):
        print('    ' + ''.join(f'{index},' for index in first[start:start+16]))
    print('};')
    print('static_assert(sizeof(firstJoint)/sizeof(*firstJoint)==LocationCount+1, "wall index");')
    print('static_assert(firstJoint[LocationCount]==sizeof(wallJoints)/sizeof(*wallJoints), "wall count");')


if __name__ == '__main__':
    generate(Content(sys.argv[1]))
