"""Small visibility fixtures. No game installation or 3DS SDK required."""
from dataclasses import replace
from pathlib import Path
from random import Random
import sys
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import glasses_mesh as mesh
from village import Surface


def face(x=0, y=0, z=0):
    return Surface("wall", x, y, x+16, y+16, z, (1, 0), (0, 1), 0)


def cells(q):
    return {(x, y) for x in range(q.x0, q.x1) for y in range(q.y0, q.y1)}


class MeshTest(unittest.TestCase):
    def test_unpaired_surfaces_cannot_occlude(self):
        rotation = (0, 0, 0, 1)
        vertices, indices = [], []
        model = SimpleNamespace(vertices=vertices, indices=indices)
        for normal, z in ((5, .5), (2, -.5)):
            base = len(vertices)
            for u, v in ((0, 0), (1, 0), (1, 1), (0, 1)):
                vertices.append((u-.5, v-.5, z, normal, u, v))
            indices.extend(base+k for k in (0, 1, 2, 0, 2, 3))
            self.assertEqual(mesh.solid_mask(model, rotation), 0 if normal == 5 else mesh.FULL)

    def test_partial_coverage_preserves_uv_and_union(self):
        random = Random(71)
        q = face(17, 47)
        for _ in range(50):
            remaining = [random.getrandbits(16) << q.y0 for _ in range(16)]
            expected = {(x, y) for x, y in cells(q) if remaining[x-q.x0] & (1 << y)}
            found = set()
            for piece in mesh.cut(q, remaining):
                area = cells(piece)
                self.assertTrue(found.isdisjoint(area))
                found.update(area)
                self.assertEqual(piece.uv0, ((q.x1-piece.x0)/16, (q.y1-piece.y1)/16))
                self.assertEqual(piece.uv1, ((q.x1-piece.x1)/16, (q.y1-piece.y0)/16))
            self.assertEqual(found, expected)

    def test_opposite_faces_offset_by_half_a_tile(self):
        # Like the second entrance of MINE_WRAP. Project the back face
        # back into the same X direction before checking the union.
        a, b = face(0, 16, 32), face(-24, 16, -32)
        parts = mesh.walls([[a], [], [b], []], [[0], [], [0], []], {})
        seen = set()
        for q, side in parts:
            points = cells(q) if side == 0 else {(-1-x, y) for x, y in cells(q)}
            self.assertTrue(points.isdisjoint(seen))
            seen.update(points)
        self.assertEqual(seen, cells(a) | cells(face(8, 16, 32)))

    def test_neighbour_is_not_a_permanent_barrier_if_it_moves(self):
        front, back = face(), face(-16)
        def select(w):
            return list(mesh.walls([[front], [], [w], []], [[0], [], [4], []], {}))
        self.assertEqual(select(back), [])
        self.assertEqual(select(replace(back, door=128)), [(front, 0)])
        self.assertEqual(mesh.PERSPECTIVE & 0x7ff, 0)

    def test_any_open_trixel_keeps_the_wall(self):
        for side in range(4):
            q = face()
            # Origin in world coordinates of the cell outside each face.
            p = [(0, 0, 0), (0, 0, -1), (-1, 0, -1), (-1, 0, 0)][side]
            self.assertFalse(mesh.wall_exposed({p: 0}, q, side))
            self.assertTrue(mesh.wall_exposed({}, q, side))
            self.assertTrue(mesh.wall_exposed({p: mesh.FULL}, q, side))
        self.assertTrue(mesh.wall_exposed({(0, 0, 0): 1 << (15+16*15)}, face(), 0))

    def test_strip_uses_original_coordinates_not_order(self):
        # The depth block is behind the face even at a negative boundary.
        a = replace(face(-16, 16, -16), material="12:1")
        b = replace(a, x0=0, x1=16)
        rows = {(0, -1, 24, -2)}
        for group in ([a, b], [b, a]):
            parts = mesh.strips([group, [], [], []], [[0, 0], [], [], []], rows)
            self.assertEqual(list(parts), [(a, 0)])
        self.assertEqual(mesh.strip_key(1, -8, 24, 0, 26, 0, 4), (1, -1, 25, -1))

    def test_strip_occlusion_and_moving_owners(self):
        a = replace(face(), material="12:2")
        back = face(-16)
        rows = {(0, 0, 8, -1)}

        def select(b, mask):
            return list(mesh.strips([[a, a], [], [b], []], [[0, 0], [], [mask], []], rows))

        self.assertEqual(select(back, 0), [])
        self.assertEqual(select(back, 4), [])
        self.assertEqual(select(replace(back, door=128), 4), [(a, 0)])
        self.assertEqual(list(mesh.strips([[replace(a, door=1)], [], [], []],
                                          [[0], [], [], []], rows)), [])

    def test_large_prop_is_cut_against_drawn_tiles_only(self):
        # A patch of visible masonry does not cover the adjacent opening.
        prop = replace(face(), x1=32, material="prop:0")
        a, b = face(-16), face(-32)
        parts = list(mesh.strips([[prop], [], [a, b], []], [[0], [], [4, 0], []],
                                 {(0, 1, 8, -1)}))
        self.assertEqual(len(parts), 1)
        piece, side = parts[0]
        self.assertEqual((side, piece.x0, piece.x1, piece.uv0), (0, 16, 32, (.5, 0)))

    def test_spatial_order_keeps_masks_decals_and_motion(self):
        from collections import Counter
        from world import spatial_groups
        groups = {(0, 1, (0, x, 0)): [(face(x*128+i), 0) for i in range(24)]
                  for x in range(4)}
        for door, mask in [(0, 0x101), (0, mesh.PERSPECTIVE), (128, 1)]:
            groups[door, mask, (0, 0, 0)] = [(replace(face(), door=door), 2)]
        ordered = list(spatial_groups(groups))
        self.assertEqual(Counter((d, m, q) for (d, m, _), group in groups.items() for q in group),
                         Counter((d, m, q) for d, m, group in ordered for q in group))
        self.assertEqual([group for d, m, group in ordered if d or m & 0x100],
                         [groups[0, 0x101, (0, 0, 0)], groups[128, 1, (0, 0, 0)]])

    def test_generated_coverage(self):
        import glasses_rows
        self.assertFalse(mesh.ROOMS.intersection(glasses_rows.ROWS))
        for name in glasses_rows.ROWS:
            step, rows = glasses_rows.lookup(name)
            self.assertIn(step, (4, 16))
            self.assertTrue(rows)
            self.assertTrue(all(0 <= side < 4 for side, *_ in rows))

    def test_floor_ceiling_and_moving_owners(self):
        top = [(x, 0, z, 0, 0) for x, z in ((0, 0), (64, 0), (64, 64), (0, 64))]
        key = ("floor", (), 4, 1)
        closed = {(0, 0, 0): 0}
        self.assertTrue(mesh.cap_exposed(closed, top, (0, 0, 0), True))
        self.assertTrue(mesh.cap_exposed(closed, top, (0, 0, 0), False))
        self.assertTrue(mesh.cap_exposed(closed, top, (0, 0, 0), True, {(0, 0, 0)}))
        buried = {(0, 0, 0), (0, 1, 0)}
        self.assertFalse(mesh.cap_exposed(closed, top, (0, 0, 0), True, buried))
        self.assertFalse(mesh.cap_exposed({(0, 1, 0): 0}, top, (0, 128, 0), False, buried))
        self.assertTrue(mesh.cap_exposed({}, top, (0, 128, 0), False, buried))
        self.assertFalse(mesh.cap_exposed(closed, top, (0, 4, 0), True))
        self.assertFalse(mesh.cap_exposed(closed, top, (0, 4, 0), False))
        self.assertTrue(mesh.cap_exposed(closed, top, (1, 4, 0), True))
        fixed = (0, (0, 4, 0), (255,)*4)
        moving = (128, (0, 4, 0), (255,)*4)
        shapes, items, count = mesh.caps(closed, {key: ("a", top)}, {key: [moving, fixed]})
        self.assertEqual((len(shapes), count), (1, 1))
        self.assertEqual(list(items.values()), [[moving]])

    def test_low_ceiling_remains_visible_from_a_ledge(self):
        tile = SimpleNamespace(immaterial=False, thin=False, faces={2: 1}, mesh=None)
        beam = SimpleNamespace(immaterial=False, thin=True, faces={2: 2}, mesh=None)
        models = SimpleNamespace(tiles={0: tile, 1: beam})
        locations = [(0, 0, 0), (0, 1, 0), (0, 2, 0), (1, 2, 0), (2, 3, 0), (3, 2, 0)]
        level = SimpleNamespace(triles={p: SimpleNamespace(id=int(p[1] == 1), position=p,
                                                          phi=2, overlap=[]) for p in locations})
        data = SimpleNamespace(tile={})
        with patch.object(mesh, "solid_mask", return_value=mesh.FULL):
            air = mesh.exterior(level, models, data)
        self.assertNotIn((0, 1, 0), data._glass_empty)
        self.assertNotIn((0, 2, 0), air)
        self.assertNotIn((1, 2, 0), air)
        self.assertNotIn((2, 3, 0), air)
        self.assertEqual(air[(3, 2, 0)], 0)

    def test_normal_requires_complete_solid_backing(self):
        wall = replace(face(), material="179:2")
        tile = replace(wall, y1=8)
        for side, p in enumerate(((0, 0, -1), (-1, 0, -1), (-1, 0, 0), (0, 0, 0))):
            solid = {p: 0}
            mask = mesh.PERSPECTIVE
            self.assertEqual(mesh.wall_mask(solid, wall, side), mask)
            self.assertEqual(mesh.wall_mask(solid, tile, side), mask | (0x1000 << side))
            self.assertEqual(mesh.wall_mask(solid, replace(tile, material="prop:2"), side), mask)
            self.assertEqual(mesh.wall_mask({}, tile, side), mask)
            # A single missing trixel is enough to require both windings.
            bit = (15*256, 15, 0, 0)[side]
            self.assertEqual(mesh.wall_mask({p: 1 << bit}, tile, side), mask)


if __name__ == "__main__":
    unittest.main()
