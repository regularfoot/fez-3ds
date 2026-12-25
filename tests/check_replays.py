"""Reject stale Azahar reports after a change to the controller routes."""
import csv
from pathlib import Path
import struct
import sys


ROUTES = ("prologue expedition rotor facades shadow rearjump pace-0 pace-2 "
          "gold turnpiece four three mixed continue roof-save roof-resume").split()


def verify(host, report, route=None, *, telemetry_only=False, embedded=None):
    name = route or report.name
    route = name
    tape = (host / f"{route}.bin").read_bytes()
    labels = (host / f"{route}.bin.txt").read_bytes()
    if embedded is None:
        assert tape == (report / "fez-run.bin").read_bytes(), f"{name}: controller input changed"
        assert labels == (report / "fez-run.bin.txt").read_bytes(), f"{name}: stop names changed"
        mode = (report / "fez-test.cfg").read_text().strip()
    else:
        # The standalone build reads the tape from its 3DSX RomFS and
        # ignores SD configs. Stop labels are checked against the host log.
        assert name == "atlas" and telemetry_only and tape.startswith(b"FZK3")
        image = embedded.read_bytes()
        assert image[:4] == b"3DSX" and len(image) >= 44
        offset, = struct.unpack_from("<I", image, 40)
        assert 44 <= offset < len(image) and tape in image[offset:], "Atlas input changed"
        mode = "world-marks-log"
    magic, steps = struct.unpack_from("<4sI", tape)
    assert magic in (b"FZK1", b"FZK2", b"FZK3") and len(tape) == 8+4*steps, name
    if telemetry_only:
        assert mode in ("world-marks-log", "world-save-log"), (name, mode)
        assert not next(report.glob("fez-*.raw"), None), "Unexpected framebuffer in telemetry mode"
        mode = mode[:-4]
    else:
        assert not mode.endswith("-log"), "This report has no framebuffer captures"
    # probe::skipDraw keeps frame zero and the 180 steps before filming.
    start = 1
    if mode.startswith("world-skip-"):
        start = max(1, min(int(mode.split("@")[1]), steps) - 180)
    marks = [(i, n) for i, (_, n) in enumerate(struct.iter_unpack("<HH", tape[8:])) if n]
    assert [n for i, n in marks] == list(range(1, len(labels.splitlines())+1)), name
    expected = [(i, f"stop-{n:03}") for i, n in marks if not i or i >= start]
    with (report / "fez-trace.csv").open() as source:
        rows = list(csv.DictReader(source))
    stops = [(int(r["frame"]), r["event"]) for r in rows if r["event"].startswith("stop-")]
    assert expected and stops == expected, f"{name}: stop frame mismatch"
    expected_falls = "1" if name == "holes" else "0"
    assert rows[0]["event"] == "start" and rows[0]["frame"] == "0", name
    assert not any("error" in row["event"] for row in rows), name
    assert rows[-1]["event"] == "stable" and rows[-1]["falls"] == expected_falls, name
    assert not (report / "fez-stall.log").exists(), name
    screens = (("", "", 400), ("", "-right", 400), ("bottom-", "", 320))
    for _, mark in (() if telemetry_only else stops):
        for prefix, eye, width in screens:
            path = report / f"fez-{prefix}{mark}{eye}.raw"
            assert path.stat().st_size == 240*width*3, path
    # One last stereo frame is rendered at the end of the tape.
    render = dict(x.split("=") for x in (report / "fez-render.log").read_text().split() if "=" in x)
    if mode == "world-marks":
        # Each page ends with twelve frames of pre-roll. Also draw both
        # real stereo transfers at every requested stop, including overlaps.
        windows = {i for m, _ in marks for i in range(max(0, m-12), min(steps, m+2))}
        windows.update(range(min(13, steps)))
        for end in (*range(2048, steps, 2048), steps):
            windows.update(range(max(0, end-12), end))
        assert int(render["frames"]) == len(windows)+1, (name, render["frames"], len(windows))
    else:
        assert int(render["frames"]) == steps - (start-1) + 1, name
    assert int(render["peak"]) < int(render["capacity"]), name
    assert render["frames"] == render["stereo"] and render["fallbacks"] == "0", name
    if telemetry_only or name in ("atlas", "holes"):
        assert render["lostTriangles"] == render["skyClipped"] == "0", name
        for field in ("holeClipped", "quantumClipped"):
            assert render.get(field, "0") == "0", (name, field)
        assert int(render["linear"]) > 0, name
    audio = (report / "fez-audio.txt").read_text().splitlines()[0].split()
    if telemetry_only or name in ("atlas", "holes"):
        assert int(dict(x.split("=") for x in audio)["buffers"]) > 0, name
    # A sampled replay queues multiple cues between draws. Test channel
    # limiting on real-time replays, never on a compressed soundtrack.
    counters = ("setup", "underruns", "dropped", "readErrors", "discarded")
    for field in counters + (() if mode == "world-marks" else ("limited",)):
        assert f"{field}=0" in audio, (name, field)
    return steps, len(stops)


def compare_prologue(reports):
    """The standalone replay and the start of the full journey use the same buttons."""
    first, full = reports / "prologue", reports / "four"
    prefix = (first / "fez-run.bin").read_bytes()[8:]
    assert (full / "fez-run.bin").read_bytes()[8:].startswith(prefix)
    with (full / "fez-trace.csv").open() as source:
        rows = list(csv.DictReader(source))
    last_save, checked, icons = -100, 0, 0
    for row in rows:
        t, event = int(row["frame"]), row["event"]
        if t >= len(prefix)//4:
            break
        if event.startswith("save-"):
            last_save = t
        if not event.startswith("stop-"):
            continue
        checked += 1
        # Only the full journey writes a journal. Its red square rotates
        # about (357.14, 200) for .7 seconds and only on the top LCD.
        saving = 0 < (t-last_save)*.017 < .7
        icons += saving
        for side in ("", "-right", "bottom"):
            name = f"fez-bottom-{event}.raw" if side == "bottom" else f"fez-{event}{side}.raw"
            a, b = (first / name).read_bytes(), (full / name).read_bytes()
            if not saving or side == "bottom":
                assert a == b, (t, name)
                continue
            changed = [i//3 for i, (x, y) in enumerate(zip(a, b)) if x != y]
            assert changed and all(344 <= i//240 <= 370 and 187 <= 239-i%240 <= 213
                                   for i in changed), (t, name)
    assert checked == 155 and icons, (checked, icons)
    print(f"OK: {checked} prologue captures repeated exactly outside {icons} save indicators")


if __name__ == "__main__":
    host, reports = map(Path, sys.argv[1:])
    steps, stops = zip(*(verify(host, reports / name) for name in ROUTES))
    print(f"OK: {len(steps)} current controller tapes, {sum(steps)} ticks, "
          f"{sum(stops)} matching stereo and bottom captures")
    compare_prologue(reports)
