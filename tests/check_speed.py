"""Validate an uninterrupted speed run and summarize the measured display intervals."""
import argparse
import csv
from ctypes import c_float
import json
from pathlib import Path

# Trial order is part of the probe protocol. IDs match levels.inc.
TRIALS = (
    (0, "room", 1), (0, "room", 2),
    (1, "village", 1), (1, "village", 2),
    (3, "world", 1), (3, "world", 2),
    (19, "nature_hub", 2), (26, "waterfall", 2), (37, "clock", 2),
    (71, "mine_wrap", 2), (62, "lava", 2), (77, "observatory", 2),
)
MODES = ("before", "full", "half", "native", "auto")
COUNT, WARM = 120, 30
SPAN = WARM + COUNT + 1


def require(test, error):
    if not test:
        raise ValueError(error)


def fields(line):
    row = {}
    for pair in line.split():
        name, value = pair.split("=", 1)
        require(name not in row, "Duplicate field " + name)
        row[name] = value if name in ("scene", "mode") else int(value)
    return row


def verify(sd):
    logs = (sd / "fez-render.log").read_text().splitlines()
    header, = (fields(line) for line in logs if line.startswith("bench="))
    frames, = (fields(line) for line in logs if line.startswith("frames="))
    tests = [fields(line) for line in logs if line.startswith("trial=")]
    version = header["bench"]
    trials = TRIALS + (((3, "glasses", 2), (0, "title", 2)) if version == 2 else ())
    n = len(trials) * len(MODES)
    require(version in (1, 2) and header == dict(bench=version, runs=n, warm=WARM, count=COUNT) and len(tests) == n,
            "Incomplete speed run")
    require(frames["frames"] == n * SPAN and frames["fallbacks"] == 0 and
            frames["stereo"] == SPAN * len(MODES) * sum(eyes - 1 for _, _, eyes in trials),
            "Frame count or stereo mode changed")
    if version == 2:
        logo, = (fields(line) for line in logs if line.startswith("titleFrames="))
        require(logo["titleFrames"] == SPAN * len(MODES) and logo["titlePulses"] > 0 and
                logo["titleOverflow"] == 0, "Title loop did not run cleanly")
        view, = (fields(line) for line in logs if line.startswith("viewFrames="))
        require(view["viewFrames"] >= COUNT * len(MODES) and view["viewOverflow"] == 0,
                "Missing stereo glasses geometry")
    with (sd / "fez-trace.csv").open() as f:
        rows = list(csv.DictReader(f))
    require(rows and rows[0]["event"] == "start" and rows[-1]["event"] == "stable" and
            len(rows) == 2 * n + 2, "Incomplete gameplay trace")
    require(not (sd / "fez-stall.log").exists(), "Stall in benchmark")
    sound = fields((sd / "fez-audio.txt").read_text().splitlines()[0])
    require(sound["setup"] == 0 and sound["buffers"] > 0 and not any(
        sound[field] for field in ("underruns", "readErrors", "discarded", "dropped")),
        "Incomplete audio playback")
    # Play runs on one continuous screen. newGame() resets the action
    # timer, but the screen clock counts every 17 ms tick across trials.
    # Stars starts a new screen at 1.5 s on each title trial. Reproduce
    # the single-precision accumulation, including drift on long runs.
    if "screenTime" in rows[0]:
        tick = c_float(.017).value
        clock = 0.
        for i, (_, scene, _) in enumerate(trials):
            for m in range(len(MODES)):
                ntrial = i * len(MODES) + m
                if scene == "title":
                    clock = 1.5
                for step in range(SPAN):
                    clock = c_float(clock + tick).value
                    if step in (WARM - 3, SPAN - 1):
                        sample = rows[1 + 2 * ntrial + (step == SPAN - 1)]
                        require(abs(float(sample["screenTime"]) - clock) < .000002,
                                f"Trial {ntrial}, {scene} at {step}: screen clock drift")
    for i, t in enumerate(tests):
        k, m = divmod(i, len(MODES))
        level, scene, eyes = trials[k]
        error = f"Trial {i}, {scene} {MODES[m]}"
        require((t["trial"], t["scene"], t["eyes"], t["mode"], t["turn"]) ==
                (i, scene, eyes, MODES[m], int(scene == "world")), error + " identity")
        # Older logs predate the two-refresh limit on automatic glasses.
        interval = t.get("interval", 1)
        if "interval" in t:
            require(interval == (2 if scene == "glasses" and MODES[m] == "auto" else 1),
                    error + " wrong refresh target")
        require(t["stereo"] == COUNT * (eyes - 1), error + " incorrect stereo")
        counts = (t["x1"], t["x2"], t["x4"])
        require(min(counts) >= 0 and sum(counts) == COUNT, error + " missing samples")
        if m < 4:
            require(counts[(2, 2, 1, 0)[m]] == COUNT, error + " wrong resolve")
        require(0 < t["p50"] <= t["p95"] <= t["p99"] <= t["worst"] <= t["elapsed"] and
                0 <= t["missed"] <= COUNT and t["unsynced"] == 0 and
                t["blanks"] >= COUNT * interval + t["missed"] and
                t["triangles"] > 0 and t["draws"] > 0, error + " invalid timing or draw count")
        for j, (suffix, at) in enumerate((("a", WARM - 3), ("b", SPAN - 1))):
            f = rows[1 + 2 * i + j]
            require((f["event"], int(f["frame"]), int(f["level"]), int(f["stereo"])) ==
                    (f"bench-{i:02}-{suffix}", i * SPAN + at, level, eyes - 1), error + " wrong input window")
            require(f["falls"] == "0" and int(f["turns"]) == (4 if scene == "world" and j else 0),
                    error + " missing rotation or fall")
            # Verify the inputs did the same work across all five render paths.
            ref = rows[1 + 2 * (i - m) + j]
            require(all(v == ref[key] for key, v in f.items() if key not in ("frame", "event", "screenTime")), error + " state drift")
        t["fps"] = round(1e6 * COUNT / t["elapsed"], 2)
        t["full_rate"] = t["missed"] == 0 and t["blanks"] == COUNT * interval and 59 <= t["fps"] * interval <= 61
    return dict(count=COUNT, warm=WARM, trials=tests, frames=frames, audio=sound)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sd", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    result = verify(args.sd)
    if args.json:
        args.json.write_text(json.dumps(result, indent=2) + "\n")
    print("Scene / eyes      FPS before   full   half native   auto   p95 ms  missed CPU95 GPU95")
    rows = result["trials"]
    for i in range(0, len(rows), len(MODES)):
        group = rows[i:i + len(MODES)]
        v = group[-1]
        print(f"{v['scene']:16s} {v['eyes']}", *(f"{t['fps']:6.2f}" for t in group),
              f"{v['p95']/1000:8.2f} {v['missed']:6} {v['cpu95']/1000:5.2f} {v['gpu95']/1000:5.2f}")


if __name__ == "__main__":
    main()
