"""Independent front-view reference for the original 2D scene."""
from collections import defaultdict
from fez_content import check
from village import GRID, Surface, front_faces


def geometry(content, level, tileset, rotate, trile_rotation, portal):
    # All transforms in this level are grid-aligned, so visibility can be tested
    # exactly in trixels. Partly visible quads keep their original UVs and depth.
    templates, materials, surfaces = {}, {}, []
    source_triangles = 0

    def add(key, mesh, texture, pos, rotation, door=False):
        nonlocal source_triangles
        source_triangles += len(mesh.indices)//3
        if not mesh.indices:
            return
        model = key, rotation
        if model not in templates:
            templates[model] = list(front_faces(mesh, rotation, rotate))
        materials[key] = texture
        px, py, pz = (round(f*GRID) for f in pos)
        for x0, y0, x1, y1, z, uv0, uv1 in templates[model]:
            surfaces.append(Surface(key, x0+px, y0+py, x1+px, y1+py, z+pz, uv0, uv1, door))

    props = {}
    for tile in level.triles.values():
        check(not tile.overlap, "unexpected overlapping triles")
        model = tileset.tiles[tile.id]
        x, y, z = tile.position
        door = (model.actor == 41 and portal.start[0] <= x < portal.end[0]
                and portal.start[1] <= y < portal.end[1] and z == portal.end[2])
        add(str(tile.id), model.mesh, tileset.texture, (a+.5 for a in tile.position),
            trile_rotation(tile.phi), door)
    for obj in level.arts.values():
        check(obj.scale == (1, 1, 1), f"non-unit art object {obj.name}")
        if obj.name not in props:
            props[obj.name] = content.open("art objects/" + obj.name).art()
        model = props[obj.name]
        add(obj.name, model.mesh, model.texture, obj.position, obj.rotation)

    occluded = defaultdict(int)
    visible = []
    for q in sorted(surfaces, key=lambda a: a.z, reverse=True):
        check(q.x0 >= 0, "negative visibility grid")
        mask = ((1 << (q.x1-q.x0)) - 1) << q.x0
        if all((occluded[y] & mask) == mask for y in range(q.y0, q.y1)):
            continue
        visible.append(q)
        if not q.door:
            for y in range(q.y0, q.y1):
                occluded[y] |= mask
    counts = dict(source_triangles=source_triangles, facing_triangles=len(surfaces)*2,
                  visible_triangles=len(visible)*2)
    return visible, materials, counts
