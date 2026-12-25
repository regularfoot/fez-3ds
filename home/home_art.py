"""Stage the user's existing HOME artwork, independently of the game data."""
import hashlib
from pathlib import Path
import sys


def stage(folder, icon, banner):
    images = []
    for name, digest in (
        ("icon.bin", "3c595263680610a2a6a17f732887d897c1161d94ebe3ae860acd49f60ecc6efa"),
        ("banner.bin", "39fb3770295cc8dae22e9e1aae3220e78f275cdf04de370929002a20ba4ba47e"),
    ):
        data = (folder / name).read_bytes()
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f"Unexpected HOME artwork: {name}")
        images.append(data)
    icon.write_bytes(images[0])
    banner.write_bytes(images[1])


if __name__ == "__main__":
    stage(*(Path(arg) for arg in sys.argv[1:]))
