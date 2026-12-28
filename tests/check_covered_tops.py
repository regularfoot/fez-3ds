"""Compare host landings with the original level grid, before projection.

build/footing-test build/data --landings > landings.txt
python3 -B tests/check_covered_tops.py /path/to/Content landings.txt > covered.csv

Report only ordinary, full, stationary blocks with an unambiguous neighbour.
A row is a reproducible drop, not proof it is reachable on a normal route.
"""
import argparse
from collections import defaultdict
import csv
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from fez_content import Content
from levels import SCENES, NAMES
from prepare_room import rotate, trile_rotation
from world import normal


def static_cube(grid, tiles, grouped, cell):
    tile = grid.get(cell)
    if (not tile or tile.id < 0 or tile.overlap or tile.position != cell or
            cell in grouped):
        return None
    model = tiles[tile.id]
    if (model.actor or model.immaterial or model.thin or not model.mesh.indices or
            model.size != (1, 1, 1) or model.offset != (0, 0, 0)):
        return None
    return model


def covered(content, name, hits):
    level = content.open("levels/" + name).level()
    tiles = content.open("trile sets/" + level.tileset).trile_set().tiles
    attached = {a.group for a in level.arts.values() if a.group is not None}
    grouped = {t.position for key, group in level.groups.items()
               if group.movement or group.actor or key in attached for t in group.tiles}
    for side, x, y, z in hits:
        below = (x - .5, y - 1, z - .5)
        above = (x - .5, y, z - .5)
        base = static_cube(level.triles, tiles, grouped, below)
        if base is None:
            continue
        face = normal(side, trile_rotation(level.triles[below].phi), rotate)
        if base.faces[face] != 1:  # TopOnly
            continue
        cover = static_cube(level.triles, tiles, grouped, above)
        # A nonempty None face still covers the top. Immaterial does not.
        if cover is None:
            continue
        top_face = normal(side, trile_rotation(level.triles[above].phi), rotate)
        if cover.faces[top_face] != 3:
            yield side, x, y, z, base.name, cover.name


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("content", type=Path)
    parser.add_argument("landings", type=Path)
    args = parser.parse_args()
    content = Content(args.content)
    names = dict(zip(SCENES, NAMES))
    by_scene = defaultdict(list)
    for line in args.landings.read_text().splitlines():
        scene, side, x, y, z = line.split()
        if scene not in names or int(side) not in range(4):
            parser.error("Unexpected landing " + line)
        by_scene[scene].append((int(side), float(x), float(y), float(z)))
    if not by_scene:
        parser.error("No landings to compare")
    out = csv.writer(sys.stdout)
    out.writerow(("scene", "side", "x", "feet_y", "z", "base", "cover"))
    count = 0
    for scene, hits in by_scene.items():
        for result in covered(content, names[scene], hits):
            out.writerow((scene, *result))
            count += 1
    print(f"{count} covered landings across {len(by_scene)} scenes checked", file=sys.stderr)
    return int(count != 0)


if __name__ == "__main__":
    sys.exit(main())
