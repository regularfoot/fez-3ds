"""Check the real 400x240 village transfers, XNB source pixels and traversal trace."""
import csv
from math import floor
from pathlib import Path

from fez_content import check
from prepare_room import CLIPS, rotate, trile_rotation
import front


def landscape(content):
    """Project the original front faces onto the integer trixel grid before packing."""
    level = content.open("levels/villageville_2d").level()
    tileset = content.open("trile sets/" + level.tileset).trile_set()
    faces, textures, _ = front.geometry(content, level, tileset, rotate, trile_rotation,
                                          level.volumes[4])
    result = {}
    for q in sorted(faces, key=lambda a: a.z):
        if q.door:  # The animated door and characters can hide some of the static mesh.
            continue
        tex = textures[q.material]
        u0, v0 = round(q.uv0[0]*tex.w), round(q.uv0[1]*tex.h)
        u1, v1 = round(q.uv1[0]*tex.w), round(q.uv1[1]*tex.h)
        check((u1-u0, v1-v0) == (q.x1-q.x0, q.y1-q.y0), "scaled village texture")
        for j in range(v1-v0):
            p = ((v0+j)*tex.w + u0)*4
            for i in range(u1-u0):
                result[q.x0+i, q.y1-j] = tex.pixels[p:p+3][::-1]
                p += 4
    return result


def compare_pixels(frame, row, world, animation):
    def lcd(x, y):
        p = (x*240 + 239-y)*3
        return frame[p:p+3]

    # The camera in the trace is unsnapped. Compute the expected native grid
    # directly from world coordinates, independently of the projection matrix.
    def trixels(field):
        return float(row[field])*16

    ox = 200 - floor(trixels("cameraX") + .5)
    oy = 120 + floor(trixels("cameraY") + .5)
    total = matched = 0
    for (x, y), bgr in world.items():
        px, py = ox+x, oy-y
        if 0 <= px < 400 and 0 <= py < 240:
            total += 1
            matched += lcd(px, py) == bgr

    u, v, w, h = animation.frames[int(row["drawFrame"])].rect
    tex = animation.texture
    left = ox + floor(trixels("drawX") - w*.5 + .5)
    top = oy - floor(trixels("drawY") + .5) - h
    opaque = correct = 0
    for j in range(h):
        for i in range(w):
            p = ((v+j)*tex.w + u+i)*4
            r, g, b, a = tex.pixels[p:p+4]
            if a != 255 or r > g+40:  # The prologue hides the fez.
                continue
            x = left + (w-1-i if int(row["drawLeft"]) else i)
            correct += lcd(x, top+j) == bytes((b, g, r))
            opaque += 1
    return matched, total, correct, opaque


def check_route(content, directory):
    def frame(name):
        data = (directory / f"fez-{name}.raw").read_bytes()
        width = 320 if name.startswith("bottom") else 400
        check(len(data) == width*240*3, f"{name}: truncated framebuffer")
        return data

    path = directory / "fez-trace.csv"
    if not path.exists():
        check(not (directory / "fez-village.raw").exists(), "missing village trace")
        return
    with path.open(newline="") as file:
        rows = list(csv.DictReader(file))
    check(rows and rows[0]["event"] == "start" and rows[-1]["event"] == "stable",
          "unfinished capture or linear memory changed")
    check(all(r["falls"] == "0" and r["linearFree"] == rows[0]["linearFree"] for r in rows),
          "fall or change in free linear memory")
    events = {r["event"]: r for r in reversed(rows)}
    check(frame("bottom-door") == Path("build/exit.raw").read_bytes(), "missing exit prompt")
    if "exit-ready" not in events:
        check(rows[-1]["transitions"] == "0", "incomplete route")
        return
    stress = "roof" in events
    crossings = [r for r in rows if r["event"] == "switch"]
    check(len(crossings) == (20 if stress else 2), "missing or extra level changes")
    for number, row in enumerate(crossings, 1):
        check(int(row["transitions"]) == number and int(row["level"]) == number % 2
              and row["phase"] == "2" and row["atDoor"] == "1", f"wrong transition {number}")
    check(rows[-1]["level"] == "0" and rows[-1]["atDoor"] == "1" and rows[-1]["phase"] == "0",
          "did not finish inside the house")
    check(float(events["east"]["x"]) > 29 and float(events["west"]["x"]) < 14
          and float(events["village-jump"]["y"]) > 23, "incomplete outdoor movement")
    for name in ("exit-ready", "village", "return-ready", "home"):
        check(events[name]["atDoor"] == "1" and events[name]["phase"] == "0", name)
    for name, phase, clip in [("exit", "1", "6"), ("emerging", "2", "7"), ("going-home", "1", "6")]:
        check(events[name]["phase"] == phase and events[name]["drawClip"] == clip and any(frame(name)),
              f"missing door animation: {name}")
    # The final pose is centred within the doorway. Every other pixel in
    # the room (including the prompt) must still have its initial 2x scale.
    home = frame("home")
    check(all(168 <= i//720 < 204 and 176 <= 239-i//3%240 < 216
              for i, (a, b) in enumerate(zip(frame("exit-ready"), home)) if a != b),
          "room changed scale or orientation after returning from the village")
    names = "village run east village-jump panorama west return-ready".split()
    panels = [("bottom-village", "enter"), ("bottom-street", "street"), ("bottom-home", "exit")]
    if stress:
        names += "roof balcony ladder-base ladder bridge vines vine-top upper-roof upper-street".split()
        names += "sky-step summit drop-high street-level threshold".split()
        panels.append(("bottom-vine", "vine"))
        check(float(events["roof"]["y"]) == 23 and float(events["bridge"]["y"]) == 28
              and events["ladder"]["clip"] == events["vines"]["clip"] == "8"
              and float(events["vines"]["y"]) > 30 and float(events["vine-top"]["y"]) == 33.25,
              "failed roof, ladder or vine")
        for name, height in [("upper-roof", 36), ("upper-street", 40), ("summit", 50),
                             ("drop-high", 28), ("street-level", 20)]:
            check(float(events[name]["y"]) == height and events[name]["clip"] == "1", name)
        check(events["back-inside"]["level"] == "0" and events["back-inside"]["atDoor"] == "1",
              "failed to get home from the summit")
        check(frame("back-inside") == home, "return from the summit changed the home frame")
    for name, reference in panels:
        check(frame(name) == Path(f"build/{reference}.raw").read_bytes(), f"wrong panel at {name}")
    world = landscape(content)
    sprites = {}
    ratios, pixels = [], 0
    for name in names:
        row = events[name]
        data = frame(name)
        check(row["level"] == "1", f"bad village transfer: {name}")
        clip = CLIPS[int(row["drawClip"])]
        if clip not in sprites:
            sprites[clip] = content.open("character animations/gomez/" + clip).animation()
        matches, total, correct, opaque = compare_pixels(data, row, world, sprites[clip])
        # Moving villagers, plants, the door and Gomez hide parts of the static geometry.
        # Near the summit most of the view is sky.
        check(total > 5000 and matches > .97*total, f"{name}: misaligned landscape {matches}/{total}")
        check(opaque > 100 and correct == opaque, f"{name}: misaligned Gomez {correct}/{opaque}")
        ratios.append(matches / total)
        pixels += opaque
    print(f"OK: {len(crossings)} crossings, no falls, {rows[0]['linearFree']} linear bytes free throughout")
    print(f"OK: 1:1 across {len(names)} outdoor frames, static mesh {min(ratios):.2%}..{max(ratios):.2%}, "
          f"Gomez {pixels}/{pixels} opaque source pixels")
