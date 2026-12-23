"""Cross-check every FEZ NPC in the handheld pack against a local PC installation."""
import argparse
from functools import lru_cache
import io
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from fez_content import Content

ACTIONS = ("None", "Idle", "Idle2", "Idle3", "Walk", "Turn", "Talk",
           "Burrow", "Hide", "ComeOut", "TakeOff", "Fly", "Land")


def compare(content, dump):
    assets = (ROOT / "source/sounds.inc").read_text()
    effects = re.findall(r'^SFX\(\w+, "([^"]+)"', assets, re.M)
    loops = re.findall(r'^BGM\(\w+, "@(npc/talkloop[^"]+)"', assets, re.M)
    expected_levels = set(re.findall(r"^LEVEL\(\w+, \w+, (\w+),", (ROOT / "source/levels.inc").read_text(), re.M))
    stream = io.BytesIO(dump)
    issues = []
    rooms = set()
    seen = set()
    visited = set()
    expected = set()
    sheets = set()
    people = animals = owls = clips = ticks = frames = boundaries = 0

    @lru_cache(None)
    def animation(path):
        return content.open(path).animation()

    def mismatch(what):
        issues.append([level, key, what])

    def check_actions():
        if pending:
            mismatch(f"missing actions {sorted(pending)}")

    level = key = None
    pending = {}
    while line := stream.readline():
        code, *values = line.decode("ascii").split()
        if code == "L":
            check_actions()
            level, = values
            assert level in expected_levels and level not in visited
            visited.add(level)
            actors = content.open("levels/" + level).level().npcs
            if actors:
                rooms.add(level)
            expected.update((level, i) for i in actors)
            pending = {}
        elif code == "N":
            check_actions()
            key, actor, voice, animal, trigger, effect = map(int, values[:6])
            assert (level, key) not in seen
            seen.add((level, key))
            npc = actors[key]
            base = "character animations/" + npc.name.lower() + "/"
            meta = content.open(base + "metadata")
            meta.tag("NpcMetadata")
            speed, flee, sound = meta.real(), meta.boolean(), meta.text()
            triggers = meta.array(meta.integer, "List")
            meta.done()
            if actor != npc.actor or bool(animal) != flee:
                mismatch("actor or flight response")
            if actor == 76:
                owls += 1
            elif flee:
                animals += 1
                if ([trigger] if trigger else []) != triggers or (trigger and effects[effect] != sound.lower()):
                    mismatch("call or sound action")
            else:
                people += 1
                if actor != 38 and (not voice or loops[voice-1] != sound.lower() or triggers != [6]):
                    mismatch("speech loop")
            for n, (got, original) in enumerate(zip(map(float, values[6:]), (speed, *npc.position, *npc.offset))):
                if abs(got-original) > 1e-5:
                    mismatch(f"motion {n}: {got} vs {original}")
            pending = {i: base + a.animation.lower() for i, a in npc.actions.items()}
            for i, name in enumerate(ACTIONS):
                path = base + name.lower()
                if i not in (0, 1, 4, 6) and path in content.index:
                    pending.setdefault(i, path)
        elif code == "C":
            action, count = map(int, values)
            path = pending.pop(action)
            sheets.add(path)
            clip = animation(path)
            clips += 1
            if count != len(clip.frames):
                mismatch(f"{path} frame count")
            ends = []
            end = 0
            for i in range(count):
                tag, width, height, duration = stream.readline().split()
                assert tag == b"F"
                w, h = int(width), int(height)
                rgba = stream.read(w*h*4)
                frames += 1
                if i >= len(clip.frames):
                    continue
                frame = clip.frames[i]
                x, y, cw, ch = frame.rect
                tex = clip.texture
                pixels = b"".join(tex.pixels[(j*tex.w+x)*4:(j*tex.w+x+cw)*4] for j in range(y, y+ch))
                if (w, h) != (cw, ch) or rgba != pixels:
                    mismatch(f"{path} frame {i} RGBA")
                if abs(float(duration)-(frame.seconds or .1)) > 1e-6:
                    mismatch(f"{path} frame {i} duration")
                end += frame.seconds or .1
                ends.append(end)
            tag, *cells = stream.readline().split()
            assert tag == b"T" and cells
            if not (end-1e-5 <= len(cells)*.017 < end+.01701):
                mismatch(f"{path} cycle length")
            for t, actual in enumerate(map(int, cells)):
                ticks += 1
                when = t*.017
                expect = next((j for j, stop in enumerate(ends) if when < stop), count-1)
                if expect == actual:
                    continue
                if abs(expect-actual) == 1 and abs(when-ends[min(expect, actual)]) <= 1e-5:
                    boundaries += 1
                else:
                    mismatch(f"{path} tick {t}: {actual} vs {expect}")
        else:
            raise ValueError(f"Unknown animation record {code}")
    check_actions()
    assert visited == expected_levels and len(visited) == 156
    assert seen == expected and seen
    return dict(status="FAIL" if issues else "PASS", levels=len(visited), populated=len(rooms),
                actors=len(seen), residents=people, animals=animals, owls=owls,
                clips=clips, sheets=len(sheets), frames=frames, ticks=ticks,
                float_boundaries=boundaries, issues=issues)


def verify(pc, data):
    with tempfile.TemporaryDirectory() as work:
        exe = Path(work)/"npc_frames"
        subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-O2", "-ffp-contract=off",
                        "-I", ROOT/"source", ROOT/"tests/npc_frames.cpp", ROOT/"source/room.cpp",
                        "-o", exe], check=True)
        return compare(Content(pc), subprocess.check_output([exe, data]))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pc", required=True, type=Path)
    parser.add_argument("--data", default=ROOT/"build/data", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    result = verify(args.pc, args.data)
    if args.json:
        print(json.dumps(result, ensure_ascii=False))
    else:
        print(result["status"], {k: v for k, v in result.items() if k not in ("status", "issues")})
        for row in result["issues"][:10]:
            print(*row)
    sys.exit(int(bool(result["issues"])))
