"""Verify the GPU's opening projection against original FEZ texels, not a reference render."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from fez_content import Content, check
from check_route import check_route


def check_wall(frame, wall):
    check(len(frame) == 400 * 240 * 3, "expected the 3DS top-screen BGR8 framebuffer")
    check((wall.w, wall.h) == (128, 96), "unexpected opening wall size")
    count = [0] * 4
    # 3DS LCD memory is column-major with its origin at bottom left.
    for py in range(wall.h * 2):
        for px in range(wall.w * 2):
            p = ((72 + px) * 240 + 239 - (24 + py)) * 3
            rgb = frame[p:p + 3][::-1]
            for orient in range(4):
                x = wall.w - 1 - px // 2 if orient & 2 else px // 2
                y = wall.h - 1 - py // 2 if orient & 1 else py // 2
                q = (y * wall.w + x) * 4
                count[orient] += rgb == wall.pixels[q:q + 3]
    ratio = [n / (wall.w * wall.h * 4) for n in count]
    print("GOMEZ_HOUSE_A matches: original {:.2%}, flip Y {:.2%}, flip X {:.2%}, both {:.2%}".format(*ratio))
    # Props, the bed, shelves and the player legitimately hide part of the wall.
    check(ratio[0] > .75 and max(ratio[1:]) < .30, "unexpected UVs, colors or projection")


def check_sequence(directory):
    def frame(name):
        image = (directory / f"fez-{name}.raw").read_bytes()
        width = 320 if name.startswith("bottom") else 400
        check(len(image) == width * 240 * 3, f"{name}: truncated framebuffer")
        return image

    def actor(name, end=224):
        # Ignore the white bass drum in the front view. Only Gomez has these
        # bright neutral colors in the remaining region of the screenshot.
        data = frame(name)
        white = [(i // 720, 239 - i // 3 % 240) for i in range(0, end * 720, 3)
                 if min(data[i:i+3]) >= 244]
        check(len(white) > 160, f"{name}: missing Gomez")
        xs, ys = zip(*white)
        return (min(xs)+max(xs)) / 2, min(ys)

    bed, door, jump = actor("room"), actor("door"), actor("jump")
    check(actor("sleep")[1] > bed[1] + 15, "missing wakeup")
    check(55 < door[0] - bed[0] < 80 and door[1] == bed[1] + 20, "walk to door")
    check(jump[0] == door[0] and 75 < door[1]-jump[1] < 90, "jump height")
    check(frame("door") == frame("land"), "incorrect landing")
    check(frame("room") != frame("turn") != frame("side"), "missing camera motion")
    front, back = frame("room"), frame("return")
    # Idle animation may blink while returning to the same camera.
    check(all(108 <= i//720 < 136 and 156 <= 239-i//3%240 < 196
              for i, (a, b) in enumerate(zip(front, back)) if a != b), "camera did not return")
    shelf, side = actor("shelf"), actor("shelf-side", 400)
    check(shelf[0] == bed[0] and shelf[1] == bed[1] - 76, "shelf height")
    check(abs(side[0] - 280) < 4 and side[1] == shelf[1], "shelf depth")
    check(actor("drop") == bed, "drop to bed")
    for name, reference in [("bottom", "controls"), ("bottom-side", "inspect")]:
        check(frame(name) == Path(f"build/{reference}.raw").read_bytes(), f"{name}: panel mismatch")
    print("OK: wakeup, orbit, camera return, door, jump, landing, shelf depth, drop, both panels")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path, help="fez-room.raw or the directory with all test captures")
    parser.add_argument("game", type=Path, help="path to FEZ Content")
    args = parser.parse_args()
    content = Content(args.game)
    raw = args.raw / "fez-room.raw" if args.raw.is_dir() else args.raw
    check_wall(raw.read_bytes(), content.open("background planes/gomez_house_a").texture())
    if args.raw.is_dir():
        check_sequence(args.raw)
        check_route(content, args.raw)
