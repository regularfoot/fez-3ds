"""Verify every checkpoint of a long controller run on the console or Azahar."""
import csv
from pathlib import Path
import re

from check_replays import verify


def check_lens(sd, labels):
    # Detect inverted GPU targets even when every input and coordinate
    # matched. Compare the two ends of the dolly with the actual adjacent
    # orthographic frame, tolerating the small change in field of view.
    if "lens-before" not in labels:
        return
    for eye in ("","-right"):
        def frame(label):
            k=labels.index(label)+1
            return (sd / f"fez-stop-{k:03}{eye}.raw").read_bytes()
        for outside,inside in (("lens-before","lens-start"),("lens-after","lens-last")):
            ref,target=frame(outside),frame(inside)
            def distance(flip_x,flip_y):
                error=0
                for x in range(5,400,5):
                    for y in range(5,240,5):
                        u=399-x if flip_x else x
                        v=239-y if flip_y else y
                        a=(x*240+y)*3
                        b=(u*240+v)*3
                        error+=sum(abs(ref[a+c]-target[b+c]) for c in range(3))
                return error/(79*47*3)
            direct=distance(False,False)
            mirrored=min(distance(True,False),distance(False,True),distance(True,True))
            assert direct<.8*mirrored and direct<39,(inside,eye,direct,mirrored)
        # A stale snapshot would also match the reference orientation.
        poses=[frame(label) for label in ("perspective","perspective-up","perspective-down")]
        assert all(max(f)-min(f)>70 for f in poses)
        for a,b in zip(poses,poses[1:]):
            assert sum(abs(x-y)>18 for x,y in zip(a,b))>len(a)//5
    print("OK: perspective target orientation and camera response in both eyes")


def check_seam(sd, labels):
    # The world crosses y=0 between the last two marks. Match the moving
    # foreground rather than the stationary dark backdrop or player.
    seam = ("low-seam", "middle-seam", "high-seam")
    if not all(name in labels for name in seam):
        return
    for eye in ("", "-right"):
        frames = [(sd / f"fez-stop-{labels.index(name)+1:03}{eye}.raw").read_bytes()
                  for name in seam]
        steps = []
        for before, after in zip(frames, frames[1:]):
            # 3DS framebuffers are column major, with y=0 at the bottom.
            offsets = [(x*240+y)*3 for x in range(165,261,2) for y in range(85,223,2)
                       if before[(x*240+y)*3+1] > 70]
            assert len(offsets) >= 70, ("missing vines", eye, len(offsets))
            def residual(dy):
                return sum(abs(before[i+1]-after[i+1+3*dy]) for i in offsets)/len(offsets)
            dy = min(range(-10,11), key=residual)
            assert 2 <= dy <= 5 and residual(dy) < min(15, .55*residual(0)), (eye,dy,residual(dy))
            steps.append(dy)
        assert abs(steps[0]-steps[1]) <= 1, (eye,steps)
    print("OK: continuous vertical foreground motion across the seam in both eyes")


def check_quantum(sd, labels):
    # The donor pool and the shuffle are deliberately different on each
    # visit. Compare two fixed-camera frames from the same visit, per eye.
    if not all(name in labels for name in ("quantum-entry", "quantum-stable")):
        return
    for eye in ("", "-right"):
        before, after = [(sd / f"fez-stop-{labels.index(name)+1:03}{eye}.raw").read_bytes()
                         for name in ("quantum-entry", "quantum-stable")]
        def changes(left, right):
            return sum(abs(before[k]-after[k])>16 for x in range(left,right,2)
                       for y in range(53,187,2) for k in [(x*240+y)*3+1])
        center=changes(168,232)
        edges=changes(0,100)+changes(320,400)
        assert center<185 and edges>600, ("unstable platform or static field",eye,center,edges)
    stats=sd/"fez-render.log"
    if stats.is_file():
        report=stats.read_text()
        assert "quantumClipped=0" in report and re.search(r"quantumPeak=[1-9]",report),report
    print("OK: stable nearby platforms and moving distant tiles in both eyes")


def check_holes(sd, labels):
    if "hole-disappear" not in labels:
        return
    # This patch stays inside the volume through the turn in NUZU.
    # A shard is still flying when the second projection sucks Gomez in.
    # Overwriting the hole stream with the shard mesh exposed the wall.
    stars = None
    for eye in ("", "-right"):
        for label in ("hole-first", "hole-before", "hole-caught", "hole-pull", "hole-disappear"):
            k = labels.index(label) + 1
            raw = (sd / f"fez-stop-{k:03}{eye}.raw").read_bytes()
            offsets = [(240*x+239-y)*3 for x in range(206, 272) for y in range(48, 132)]
            dark = sum(max(raw[i:i+3]) < 8 for i in offsets)
            if label == "hole-first":
                assert dark < 300, (label, eye, dark)
                continue
            assert dark > 3700, (label, eye, dark)
            # Fixed on the LCD, white stars should survive the separate
            # colour passes and the transition between the two views.
            bright = {i for i in offsets if min(raw[i:i+3]) > 192}
            if stars is None:
                stars = bright
            assert len(stars) >= 12 and len(stars & bright) >= .7*len(stars), (label, eye, len(bright))


def check_scope(sd, labels):
    # The entire message is encoded by two one-texel stars. A correct
    # timing log alone will still pass if nearest sampling loses them.
    required = ("scope-zero", "scope-one", "scope-gap")
    if not set(required).issubset(labels):
        return
    for eye in ("", "-right"):
        def stars(label):
            key = labels.index(label) + 1
            raw = (sd / f"fez-stop-{key:03}{eye}.raw").read_bytes()
            return {(i // 720, 239 - i // 3 % 240)
                    for i in range(2, len(raw), 3) if raw[i] >= 168}
        zero, one, gap = map(stars, required)
        assert len(gap) == 35, ("missing background stars", eye, len(gap))
        assert zero == gap | {(145, 75)}, ("zero star", eye, zero ^ gap)
        assert one == gap | {(150, 70)}, ("one star", eye, one ^ gap)
        for i, count in enumerate((44, 47, 32), 1):
            name = f"scope-field-{i}"
            if name in labels:
                assert len(stars(name)) == count, ("telescope field", name, eye)


def check_tome(sd, labels):
    spreads = [f"tome-L-spread-{n}" for n in range(1, 10)]
    if not set(spreads).issubset(labels):
        return
    for eye in ("", "-right"):
        def ink(name):
            key = labels.index(name) + 1
            raw = (sd / f"fez-stop-{key:03}{eye}.raw").read_bytes()
            def page(start, end):
                return bytes(max(raw[k:k+3]) < 100
                             for x in range(start, end) for y in range(102, 151)
                             for k in [(x * 240 + 239 - y) * 3])
            return page(118, 155), page(173, 219)
        book = [ink(s) for s in spreads]
        assert not any(book[0][0]) and not any(book[-1][1]), ("endpapers", eye)
        pages = [leaf for pair in book for leaf in pair][1:-1]
        assert min(map(sum, pages)) > 500 and len(set(pages)) == 16, ("book pages", eye)
        for n in (7, 8):
            back = f"tome-R-spread-{n}"
            if back in labels:
                assert ink(back) == book[n-1], ("page after reverse flip", eye, n)


def check_rain(sd, labels):
    # Equal player/camera positions on both sides of the flash. Check
    # the masks on each LCD separately, allowing for stereo displacement.
    names = ["rain-"+s for s in ("lead", "drops", "bolt", "white", "back")]
    if not set(names).issubset(labels):
        return
    for eye in ("", "-right"):
        before, drops, bolt, flash, back = [
            (sd / f"fez-stop-{labels.index(n)+1:03}{eye}.raw").read_bytes() for n in names
        ]
        px = range(0, len(flash), 3)
        moving = sum(1 for i in px if abs(before[i]-drops[i]) >= 9 and
                     abs(before[i+2]-drops[i+2]) <= abs(before[i]-drops[i]))
        yellow = sum(1 for i in px if bolt[i+2] >= 238 and bolt[i+1] >= 235 and 125 < bolt[i] < 185)
        dark = sum(1 for i in px if max(flash[i:i+3]) < 14)
        cloud = [sum(1 for i in px if abs(flash[i+2]-gray) < 6 and abs(flash[i]-gray) < 6)
                 for gray in (204, 230, 255)]
        assert moving > 80 and yellow > 300, ("rain/bolt", eye, moving, yellow)
        assert dark > 30000 and min(cloud) > 400, ("flash layers", eye, dark, cloud)
        assert sum(abs(a-b) for a,b in zip(before, back)) < 12*len(back), ("flash recovery", eye)


def check_heart(sd, labels):
    # A missing texture combiner can turn all eight pink fragments white
    # without affecting any of the progression checks below.
    sequence = ("heart-view", "heart-burst-2", "heart-burst-3", "heart-shine", "heart-white")
    if not set(sequence).issubset(labels):
        return
    for eye in ("", "-right"):
        def pixels(name):
            raw = (sd / f"fez-stop-{labels.index(name)+1:03}{eye}.raw").read_bytes()
            pink = []
            for x in range(120, 320):
                for y in range(96):
                    k = (240*x + 239-y)*3
                    b, g, r = raw[k:k+3]
                    if r >= 170 and g <= 145 and b >= 45:
                        pink.append(y)
            white = sum(min(raw[i:i+3]) >= 190 for i in range(0, len(raw), 3))
            return len(pink), sum(pink)/max(1, len(pink)), white
        start, moving, breaking, shine, flash = map(pixels, sequence)
        assert start[0] > 1100 and moving[0] > 780, ("heart colour", eye, start, moving)
        assert start[1]-moving[1] > 18 and 100 < breaking[0] < moving[0]*.7, (eye, breaking)
        assert shine[0] < 95 and flash[2] > max(24000, 2*shine[2]), (eye, shine, flash)
        if "last-heart-view" in labels:
            assert pixels("last-heart-view")[0] < 100, ("reappeared after reboot", eye)


def check_conversations(rows, labels):
    if "teacher-approach" not in labels:
        return
    by_name = {labels[int(row["event"][5:])-1]:row for row in rows
               if row["event"].startswith("stop-")}
    pairs = [("teacher-approach", "teacher-talk")]
    if "last-heart-view" in labels:
        pairs += [(name+"-step", name+"-speech")
                  for name in ("forest", "visitor", "cataract", "windmill")]
    for walk, talk in pairs:
        a, b = by_name[walk], by_name[talk]
        assert a["level"] == b["level"] and a["side"] == b["side"]
        assert a["clip"] == a["drawClip"] == "2" and a["page"] == a["drawPage"] == "-1", walk
        assert b["clip"] == b["drawClip"] == "1" and b["page"] == b["drawPage"] != "-1", talk
        assert a["grounded"] == b["grounded"] == "1" and a["y"] == b["y"], talk
        axis, depth = ("z", "x") if int(a["side"]) % 2 else ("x", "z")
        assert .05 < abs(float(a[axis])-float(b[axis])) < 2.125 and a[depth] == b[depth], talk
    assert by_name["teacher-repeat"]["page"] == by_name["teacher-talk"]["page"]
    print(f"OK: {len(pairs)} approaches, no early bubble, first line repeated at school")


def check_displays(sd, rows, labels):
    # The upper display may legitimately fade to a solid frame in both
    # eyes. A single blank eye is a failed transfer even during a fade.
    # A blank lower display is expected until the introductory Dot tour.
    def blank(raw):
        return raw[:3]*(len(raw)//3) == raw

    pairs = hud = 0
    for r in rows:
        stop = r["event"]
        if not stop.startswith("stop-"):
            continue
        label = labels[int(stop[5:])-1]
        left, right = [(sd / f"fez-{stop}{eye}.raw").read_bytes() for eye in ("", "-right")]
        assert blank(left) == blank(right), f"{label}: one blank eye"
        pairs += 1
        if r["screen"] == r["act"] == "0" and r["fez"] == r["dot"] == "1":
            bottom = (sd / f"fez-bottom-{stop}.raw").read_bytes()
            assert not blank(bottom), f"{label}: blank lower display during play"
            hud += 1
    print(f"OK: {pairs} stereo pairs and {hud} active lower displays")


def check_lifts(rows, labels):
    if "first-bolt-called" not in labels:
        return
    stops = {labels[int(row["event"][5:])-1]:row for row in rows
             if row["event"].startswith("stop-")}
    for label, floor in (("first-bolt", 125), ("first-bolt-called", 124), ("first-bolt-high", 132)):
        state = stops[label]
        assert abs(float(state["y"])-floor) < .02 and state["grounded"] == "1", label
    if "summit-lava" not in stops:
        return
    raft = [stops[name] for name in ("lava-raft", "eruption", "raft-lift", "second-rise", "summit-lava")]
    assert all(r["level"] == raft[0]["level"] and r["grounded"] == "1" and r["ride"] == "0"
               and r["falls"] == raft[0]["falls"] for r in raft)
    assert all(abs(float(r[k])-float(raft[0][k])) < .02 for r in raft for k in ("x", "z"))
    assert [float(r["y"]) for r in raft[:2]] == [135, 135]
    assert 135 < float(raft[2]["y"]) < 136 and 189.8 < float(raft[-1]["y"]) <= 190.1
    # After floating free, the platform follows the second RaiseWater rate.
    start, end = raft[2:4]
    seconds = (int(end["frame"])-int(start["frame"]))*.017
    assert abs(float(end["y"])-float(start["y"])-seconds*.875) < .05
    print("OK: bolt return to 124, lava lift at 0.875 trile/s, no loss of contact")


def compare_reference(rows, reference):
    # The CPU trace does not see the LCD transfer or the intermediate
    # switch and pickup samples. Compare them to the independent ARM run.
    with (reference / "fez-trace.csv").open() as source:
        expected = list(csv.DictReader(source))
    assert len(rows) == len(expected), ("events", len(rows), len(expected))
    fields = ("frame", "event", "level", "phase", "transitions", "falls", "atDoor", "clip",
              "drawClip", "drawFrame", "drawLeft", "act", "page", "fez", "dot", "side",
              "turns", "stereo", "drawPage", "grounded", "bits", "keys", "anti", "maps", "reward",
              "menu", "climbing", "hanging", "ride", "hearts", "artifacts", "gold", "owls", "flags", "screen")
    for r, ref in zip(rows, expected):
        for k in fields:
            assert r[k] == ref[k], (ref["frame"], ref["event"], k, r[k], ref[k])
        for k in ("x", "y", "z", "cameraX", "cameraY", "cameraZ", "drawX", "drawY", "drawZ", "drawAngle"):
            assert abs(float(r[k])-float(ref[k])) < .001, (ref["frame"], ref["event"], k, r[k], ref[k])


def check(host, sd, route="atlas", *, telemetry_only=False, reference=None, embedded=None):
    ticks, count = verify(host, sd, route, telemetry_only=telemetry_only, embedded=embedded)
    scenes = re.findall(r"^LEVEL\(\w+, (\w+),", (Path(__file__).parents[1] / "source" /
                                                "levels.inc").read_text(), re.M)
    labels = (host / f"{route}.bin.txt").read_text().splitlines()
    assert len(set(labels)) == count, "duplicate label"
    pattern = re.compile(
        r"^\d+ (\d+) (\S+) (\w+)\.(\d+) u=\S+ xyz=\(([^)]+)\).* "
        r"bits(\d+) keys(\d+) anti(\d+) maps(\d+).* screen(\d+) bg\d+ "
        r"hearts(\d+) artifacts(\d+) gold(\d+) owls(\d+) flags(\d+) falls(\d+)$", re.M)
    states = {(int(t)-1, label): (level, side, xyz, counters)
              for t, label, level, side, xyz, *counters in
              pattern.findall((host / f"{route}.log").read_text())}
    with (sd / "fez-trace.csv").open() as source:
        rows = list(csv.DictReader(source))
    check_conversations(rows, labels)
    check_lifts(rows, labels)
    if reference is not None:
        compare_reference(rows, reference)
    if embedded is None and (sd / "fez-test.cfg").read_text().strip() in ("world-save", "world-save-log"):
        from check_resume import compare_writes, journal
        writes, _ = journal(sd, 0, four=False)
        compare_writes(writes, host / f"{route}.log")
    visited = set()
    fields = ("bits", "keys", "anti", "maps", "screen", "hearts", "artifacts",
              "gold", "owls", "flags", "falls")
    for r in rows:
        allowed = ("0", "1") if route == "holes" else ("0",)
        assert r["falls"] in allowed, r["frame"]
        if not r["event"].startswith("stop-"):
            continue
        label = labels[int(r["event"][5:])-1]
        level, side, xyz, expected = states[int(r["frame"]), label]
        for field, value in zip(fields, expected):
            assert r[field] == value, (label, field, r[field], value)
        assert r["stereo"] == "1", label
        assert scenes[int(r["level"])] == level and r["side"] == side, (label, level, side, r)
        for key, coord in zip("xyz", xyz.split(",")):
            # The native trace prints 3 decimal places and the device prints 4.
            assert abs(float(r[key])-float(coord)) < .0006, (label, key, r[key], coord)
        visited.add(level)
    if route == "holes":
        assert rows[-1]["falls"] == "1" and "hole-return" in labels
    if "hole-pull" in labels or "first-black-hole" in labels:
        report = (sd / "fez-render.log").read_text()
        assert "holeClipped=0" in report and re.search(r"holePeak=[1-9]", report), report
    last = rows[-1]
    if "last-heart-view" in labels or telemetry_only and route == "atlas":
        # These three source files have no inbound route in the original
        # campaign. The independent rooms probe renders them as well.
        unused = {"waterfall_alt", "octoheahedron", "zu_house_ruin_gate"}
        assert set(scenes) - visited == unused, set(scenes) - visited
        assert "last-heart-view" in labels and scenes[int(last["level"])] == "temple_of_love"
        assert [int(last[k]) for k in fields[:-2]] == [256, 0, 32, 9, 0, 3, 4, 138, 4], last
        required_flags = 256 | 512 | 2048 | 8192  # both endings, stereo glasses, heart reboot
        assert int(last["flags"]) & required_flags == required_flags, last
        report = (sd / "fez-render.log").read_text()
        for key in ("holeFrames", "quantumFrames", "endingFrames", "pixelSamples", "skyFrames"):
            assert re.search(rf"\b{key}=[1-9]", report), key
    if not telemetry_only:
        check_displays(sd, rows, labels)
        for image_test in (check_lens, check_seam, check_quantum, check_holes, check_scope,
                           check_tome, check_rain, check_heart):
            image_test(sd, labels)
    cubes, bits = divmod(int(last["bits"]), 8)
    kind = "telemetry" if telemetry_only else "captures"
    print(f"OK: {ticks} input ticks, {count} matched stereo stops ({kind}) in {len(visited)} locations, "
          f"{cubes} cubes + {bits} bits, {last['anti']} anti-cubes, {last['maps']} maps, "
          f"{last['hearts']} hearts, {last['artifacts']} artifacts, {last['gold']} gold nodes")


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host", type=Path)
    parser.add_argument("sd", type=Path)
    parser.add_argument("route", nargs="?", default="atlas")
    parser.add_argument("--telemetry-only", action="store_true")
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--embedded", type=Path, help="Standalone Atlas 3DSX used for this run")
    args = parser.parse_args()
    check(args.host, args.sd, args.route, telemetry_only=args.telemetry_only, reference=args.reference,
          embedded=args.embedded)
