"""Recompute or verify sparse visibility from a local FEZ install and packed rooms.

From the project root, after importing the same game version:
  python3 tests/bake_glasses.py /path/to/FEZ build/data
  python3 tests/bake_glasses.py /path/to/FEZ build/data --output /tmp/glasses_rows.py

The second command excludes previously added walls and also probes platform
centres and original wall fragments. Review the generated rows and re-import
before verifying. Only coarse visibility hints go into the desktop importer.
"""
import argparse
from base64 import b64encode
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from itertools import chain
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

from fez_content import Content
import glasses_mesh
import levels
import mechanisms
from prepare_room import rotate, trile_rotation
import world

FACE = struct.Struct("<6hH")
HEADER = '''"""Offline first-person visibility hints. Rebuild with tests/bake_glasses.py.

Each set identifies potentially open strips by facing, lateral block,
height (in trixels) and depth block. No face indices, materials or UVs.
"""
from base64 import b64decode
from struct import iter_unpack
from zlib import decompress


def lookup(name):
    if name not in ROWS:
        return 16, set()
    step, data = ROWS[name]
    return step, set(iter_unpack("<Bhhh", decompress(b64decode(data))))


ROWS = {
'''


def sources(content, directory):
    directory.mkdir()
    for i, name in enumerate(levels.NAMES):
        level = content.open('levels/' + name).level()
        tileset = content.open('trile sets/' + level.tileset).trile_set()
        data = levels.Layout(level, tileset, rotate, trile_rotation)
        if not data.outside or level.quantum or name in glasses_mesh.ROOMS:
            continue
        mechanisms.extract(content, data, tileset, rotate, trile_rotation)
        groups, _, _ = world.faces(content, level, tileset, rotate, trile_rotation, data)
        with (directory / f'{i}.bin').open('wb') as out:
            for side, faces in enumerate(groups):
                for q in faces:
                    out.write(FACE.pack(q.x0, q.y0, q.x1, q.y1, q.z, side, q.door))


def encode(directory, selected, output):
    with output.open("w", encoding="ascii", newline="\n") as out:
        out.write(HEADER)
        for i in sorted(selected):
            raw = (directory / f"{i}.bin").read_bytes()
            # Bound vertex growth in the most detailed meshes.
            step = 4 if len(selected[i]) >= 800 else 16
            rows = set()
            for ordinal in selected[i]:
                x, y, a, b, z, side, _ = FACE.unpack_from(raw, (ordinal-1)*FACE.size)
                rows.add(glasses_mesh.strip_key(side, x, y, a, b, z, step))
            data = b"".join(struct.pack("<Bhhh", *row) for row in sorted(rows))
            text = b64encode(zlib.compress(data, 9)).decode("ascii")
            print(f'    "{levels.NAMES[i]}": ({step},', file=out)
            for k in range(0, len(text), 96):
                print(f'        b"{text[k:k+96]}"', file=out)
            print("    ),", file=out)
        print("}", file=out)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("data", type=Path)
    parser.add_argument("--jobs", type=int, default=3)
    parser.add_argument("--output", type=Path, help="bake to a new Python module instead of checking")
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        units = "room panel story game adventure elders warp flow save menu".split()
        binary = work / "bake"
        subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-O3", "-ffp-contract=off",
                        "-Isource", "tests/glasses_bake.cpp", *(f"source/{u}.cpp" for u in units),
                        "-o", binary], cwd=ROOT, check=True)
        sources(Content(args.game.resolve()), work / "walls")

        def trace(worker):
            result = subprocess.run([binary, args.data.resolve(), str(args.jobs), str(worker),
                                     "bake" if args.output else "verify"],
                                    cwd=work, stdout=subprocess.PIPE, check=True)
            return result.stdout.splitlines()

        selected = defaultdict(set)
        with ThreadPoolExecutor(args.jobs) as pool:
            for line in chain.from_iterable(pool.map(trace, range(args.jobs))):
                room, ordinal = map(int, line.split())
                selected[room].add(ordinal)
        if args.output:
            encode(work / "walls", selected, args.output)
        elif selected:
            raise SystemExit("Open sightlines in " + ", ".join(levels.NAMES[i] for i in sorted(selected)))


if __name__ == "__main__":
    main()
