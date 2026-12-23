"""Verify the console renderer probes, with optional comparison to an Azahar run."""
import argparse
import csv
from pathlib import Path
import re


LEVELS = re.findall(r"^LEVEL\(\w+, (\w+),", (Path(__file__).parents[1] / "source" /
                                              "levels.inc").read_text(), re.M)


def rooms(rows):
    want = [(16*i + offset, event, i) for i in range(len(LEVELS)) for offset, event in
            ((0, "load"), (5, f"room-{i:03}-entry"), (15, f"room-{i:03}-turn"))]
    observed = [(int(r["frame"]), r["event"], int(r["level"])) for r in rows[1:-1]]
    assert observed == want, "room load, entry or turn missing"
    return 16*len(LEVELS)


def gates(rows):
    hubs = ["nature_hub", "graveyard_gate", "sewer_hub", "industrial_hub", "zu_city_ruins"]
    views = [r for r in rows if r["event"].startswith("gate-")]
    assert len(views) == 40
    for i, row in enumerate(views):
        panel, turning = divmod(i, 2)
        hub, side = divmod(panel, 4)
        assert row["event"] == f"gate-{panel:02}-" + ("turn" if turning else "day")
        assert int(row["frame"]) == 40*panel+(23 if turning else 8)
        assert LEVELS[int(row["level"])] == hubs[hub] and int(row["side"]) == side
        assert abs(float(row["drawAngle"])-side-(.471559 if turning else 0)) < .001
    travel = [r for r in rows if r["event"].startswith("warp-")]
    assert [r["event"] for r in travel] == [f"warp-{i:04}" for i in range(28, 656, 36)]
    assert LEVELS[int(travel[0]["level"])] == hubs[0]
    assert LEVELS[int(rows[-1]["level"])] == hubs[-1] and rows[-1]["transitions"] == "1"
    return 1456


def endings(rows):
    # The second branch begins only after the first reaches Credits.
    last = -1
    # The original two-second blue hold moves the end of the second
    # movie by five draws, adding one sample of the CRT shutdown.
    # Older captures remain useful as a comparison baseline.
    legacy = any(r["event"].startswith("end64-1416-15-26-16") for r in rows)
    second = 70 if legacy else 71
    for branch, count, films in ((32, 115, set(range(22))), (64, second, {0, *range(22, 27)})):
        shots = [r for r in rows if r["event"].startswith(f"end{branch}-")]
        assert len(shots) == count and int(shots[0]["frame"]) > last, branch
        assert int(shots[0]["bits"])//8+int(shots[0]["anti"]) == branch
        assert {int(r["event"].split("-")[3]) for r in shots} == films, branch
        for r in shots:
            _, frame, _, _, screen = r["event"].split("-")
            assert int(frame) == int(r["frame"]) and int(screen) == int(r["screen"])
        last = int(shots[-1]["frame"])
    assert rows[-1]["screen"] == "16" and int(rows[-1]["flags"]) & 512
    assert last == (1416 if legacy else 1421), last
    return last+1


MODES = {p.__name__: p for p in (rooms, gates, endings)}


def read(path):
    with (path / "fez-trace.csv").open() as f:
        return list(csv.DictReader(f))


def compare(rows, reference):
    assert len(reference) == len(rows), "telemetry length changed"
    for row, expected in zip(rows, reference):
        for k in ("frame", "event", "level", "phase", "transitions", "side", "screen", "turns",
                  "bits", "anti", "maps", "hearts", "artifacts", "gold", "flags", "owls", "falls"):
            assert row[k] == expected[k], (row["event"], k, row[k], expected[k])
        # Player coordinates alone miss vertical framing regressions.
        fields = ("x", "y", "z", "drawAngle")
        if row["event"].startswith(("end32-", "end64-")):
            fields += ("cameraX", "cameraY", "cameraZ")
        for k in fields:
            assert abs(float(row[k])-float(expected[k])) < .001, (row["event"], k)


def film_images(sd, rows):
    """Catch bad texture resolves that leave gameplay telemetry intact."""
    def shots(branch, film):
        tags = [r["event"] for r in rows if r["event"].startswith(f"end{branch}-")
                and r["event"].endswith(f"-15-{film:02}-00")]
        for tag in tags:
            data = (sd / f"fez-{tag}.raw").read_bytes()
            assert len(data) == 400*240*3, tag
            yield data

    village = list(shots(32, 1))
    assert len(village) == 13
    # The village stays bright through the first half of the zoom.
    # Near the end Gomez is still visible over a purple background.
    for i, raw in enumerate(village[2:7], 2):
        assert sum(raw) > 105*len(raw), ("black village during zoom", i)
    late = village[-1]
    central = [3*(x*240+y) for x in range(160, 240) for y in range(76, 162)]
    assert sum(min(late[i:i+3]) > 195 for i in central) > 150, "lost Gomez before grid"
    cubes = list(shots(64, 23))
    assert min(sum(raw[1::3]) / (400*240) for raw in cubes[:2]) > 240, "short blue hold"
    dots = list(shots(64, 24))
    for raw in dots[4:6]:
        assert sum(raw) > 242*len(raw), "dot field lost white background"
        assert sum(abs(b-r)>18 for b,r in zip(raw[::3],raw[2::3])) > 500, "dot colours missing"
    snow = list(shots(64, 25))
    assert len(snow) == 2
    for raw in snow:
        assert 70 < sum(raw)/len(raw) < 105, "CRT brightness"
        assert sum(abs(b-r)>18 for b,r in zip(raw[::3],raw[2::3])) > 30000, "monochrome scanlines"


def check(sd, mode, reference=None):
    rows = read(sd)
    assert rows[0]["event"] == "start" and rows[-1]["event"] == "stable"
    assert not (sd / "fez-stall.log").exists() and not (sd / "fez-error.txt").exists()
    assert all(r["falls"] == "0" and "error" not in r["event"] for r in rows)
    # The first frame precedes the first pair of LCD transfers.
    assert all(r["stereo"] == "1" for r in rows if int(r["frame"]))
    frames = MODES[mode](rows)
    if reference is not None:
        compare(rows, read(reference))
    gpu = dict(s.split("=") for s in (sd / "fez-render.log").read_text().split() if "=" in s)
    assert int(gpu["frames"]) == int(gpu["stereo"]) == frames, gpu
    assert int(gpu["peak"]) < int(gpu["capacity"]) and int(gpu["linear"]) > 0
    assert gpu["lostTriangles"] == gpu["fallbacks"] == gpu["skyClipped"] == "0", gpu
    if mode == "rooms":
        assert gpu["quantumClipped"] == gpu["holeClipped"] == "0"
        assert int(gpu["quantumFrames"]) > 0 and int(gpu["holeFrames"]) > 0
    if mode == "endings":
        assert int(gpu["endingFrames"]) > 0 and int(gpu["pixelSamples"]) > 0
        # The compact network probe sends logs only.
        if next(sd.glob("fez-end*.raw"), None):
            film_images(sd, rows)
    audio = dict(s.split("=") for s in (sd / "fez-audio.txt").read_text().splitlines()[0].split())
    assert int(audio["buffers"]) > 0
    for k in ("setup", "underruns", "dropped", "readErrors", "discarded"):
        assert audio[k] == "0", (mode, k, audio)
    if mode != "endings":  # 25 simulation ticks per draw during the two films
        assert audio["limited"] == "0", audio
    print(f"OK: {mode}, {frames} stereo frames, {len(rows)} events, no falls or GPU drops")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sd", type=Path)
    parser.add_argument("mode", choices=MODES)
    parser.add_argument("--reference", type=Path)
    args = parser.parse_args()
    check(args.sd, args.mode, args.reference)
