#!/usr/bin/env python3
"""Check all three menu starts, actual LCD transfers and both journal pages."""
import csv
import re
import struct
import sys
import zlib
from pathlib import Path


def check(path):
    with (path / "fez-trace.csv").open() as f:
        rows = list(csv.DictReader(f))
    assert rows[-1]["event"] == "stable", rows[-1]
    trace = {r["event"]: r for r in rows}
    assert "save-error" not in trace
    frames = ("grid", "zoom", "near", "awake", "door", "up", "down", "control", "walk")
    for mode in range(3):
        prefix = f"boot-{mode}-"
        steps = [trace[prefix + label] for label in frames]
        assert all(int(b["frame"]) > int(a["frame"]) for a, b in zip(steps, steps[1:]))
        assert all(s["level"] == "0" for s in steps[:4])
        assert all(s["level"] == "1" for s in steps[4:])
        assert all(s["phase"] == "2" for s in steps[4:7])
        assert all(s["phase"] == "0" for s in steps[7:])
        assert float(steps[5]["cameraY"]) > float(steps[6]["cameraY"]) + 4
        assert abs(float(steps[8]["x"]) - float(steps[7]["x"])) > .8
        crc = []
        stereo = [int(s["stereo"]) for s in steps]
        if mode < 2:
            assert set(stereo) == {mode}
        else:
            assert set(stereo) == {0, 1}
        for s in steps:
            for eye in ("", "-right") if int(s["stereo"]) else ("",):
                data = (path / f'fez-{s["event"]}{eye}.raw').read_bytes()
                assert len(data) == 400 * 240 * 3 and any(data), (s["event"], eye)
                if not eye:
                    crc.append(zlib.crc32(data))
        assert len(set(crc)) == len(crc), (mode, crc)
        pages = []
        for suffix in "ab":
            data = (path / f"fez-startup/slot{mode+1}.{suffix}").read_bytes()
            assert len(data) == 2400
            magic, serial, index = struct.unpack_from("<4sII", data)
            assert magic == b"F3S2" and index == mode and "ba"[serial % 2] == suffix
            assert zlib.crc32(data[:-4]) == struct.unpack_from("<I", data, len(data)-4)[0]
            location = struct.unpack_from("<I", data, len(data)-52)[0]
            pages.append((serial, location))
        assert abs(pages[0][0]-pages[1][0]) == 1 and max(pages)[1] == 1, pages
    stats = {k:int(v) for k,v in re.findall(r"(\w+)=(\d+)", (path / "fez-render.log").read_text())}
    assert not stats["fallbacks"] and 0 < stats["peak"] < stats["capacity"]
    assert all(stats[k] for k in ("flight", "zoom", "house", "village"))
    assert 0 < stats["stereo"] < stats["frames"]
    audio = (path / "fez-audio.txt").read_text().splitlines()[0]
    assert "readErrors=0" in audio and "discarded=0" in audio
    print(f'OK: 3 starts, 6 valid saves, {stats["frames"]} frames, {stats["stereo"]} stereo, '
          f'peak {stats["peak"]}/{stats["capacity"]} bytes. {audio}')


if __name__ == "__main__":
    check(Path(sys.argv[1]))
