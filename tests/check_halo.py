"""Check the halo-transition and halo-transition-mono diagnostic captures."""
from pathlib import Path
import sys
import csv
from check_lcd import sample
from check_views import read


def check(path, stereo):
    assert "fallbacks=0 " in (path / "fez-render.log").read_text()
    counts = {}
    if (path / "fez-lcd.bin").exists():
        with (path / "fez-lcd.bin").open("rb") as stream, (path / "fez-scales.csv").open() as table:
            rows = csv.DictReader(table)
            for scale in (4, 6, 8):
                for level in (38, 95):
                    for k in range(15, 91, 1 if scale == 6 else 5):
                        for eye in range(1 + stereo):
                            sample(stream, level, scale, k, eye, False)
                            row = next(rows)
                            key = level, scale, k, eye
                            assert tuple(int(row[x]) for x in ("level","scale","tick","eye")) == key
                            counts[key] = int(row["lit"])
                            assert 0 < counts[key] <= 96000
            assert not stream.read(1) and next(rows, None) is None
    checked = 0
    for level in (38, 95):
        for scale in (4, 6, 8):
            for eye in range(1 + stereo):
                lit = {}
                for k in range(15, 91, 1 if scale == 6 else 5):
                    name = f"halo-{level:03}-{scale}-{k:03}"
                    if counts:
                        lit[k] = counts[level, scale, k, eye]
                        checked += 1
                        continue
                    frame = read(path, name, bool(eye))
                    # Both palettes put the illuminated surfaces in the high green range.
                    lit[k] = sum(v > 145 for v in frame[1::3])
                    checked += 1
                assert lit[30] > lit[15] * 1.45, (name, "entry", lit)
                assert lit[65] > lit[90] * 1.45, (name, "exit", lit)
                assert .75 < lit[90] / lit[15] < 1.25, (name, "return", lit)
                if scale == 6:
                    # Fully zoomed camera must retain the lit palette on both sides
                    # of the idle interval. A cut to unlit CMY loses ~85% of pixels.
                    for k in (46, 57):
                        assert .65 < lit[k] / max(1, lit[k-1]) < 1.55, (name, k, lit)
    print(f"OK: {checked} captures, two levels, three scales, stereo={stereo}")


if __name__ == "__main__":
    for directory in sys.argv[1:]:
        p = Path(directory)
        check(p, not p.parent.name.endswith("-mono"))
