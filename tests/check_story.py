"""Verify the story, stereo parallax and 1:1 trixels in Azahar's actual transfers."""
import argparse
import csv
from math import floor
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from fez_content import Content, check
from prepare_room import CLIPS, rotate, trile_rotation
from world import faces, project
from village import Surface
from levels import Layout


def pixel(data, x, y):
    p = (x*240+239-y)*3
    return data[p:p+3]


def grid(row, scale):
    side = int(row["side"])
    x, y, _ = project(side, [float(row["camera"+axis]) for axis in "XYZ"])
    u, v, z = project(side, [float(row["draw"+axis]) for axis in "XYZ"])
    return 200-floor(x*scale+.5), 120+floor(y*scale+.5), u*scale, v*scale, z


def actor(row, frames, animation, scale):
    ox, oy, x, y, _ = grid(row, scale*16)
    u, v, w, h = animation.frames[int(row["drawFrame"])].rect
    left = ox+floor(x-w*scale*.5+.5)
    top = oy-floor(y+.5)-h*scale
    matched = opaque = reds = 0
    for j in range(h*scale):
        for i in range(w*scale):
            p = ((v+j//scale)*animation.texture.w+u+i//scale)*4
            r, g, b, a = animation.texture.pixels[p:p+4]
            if a!=255 or (row["fez"]=="0" and r>g+40):
                continue
            px = left+(w*scale-1-i if row["drawLeft"]=="1" else i)
            matched += all(pixel(f, px, top+j)==bytes((b, g, r)) for f in frames)
            opaque += 1
            reds += r>g+40
    check(matched == opaque > 75, f"{row['event']}: player in both eyes {matched}/{opaque}")
    if row["fez"]=="1":
        check(reds>0, f"{row['event']}: missing fez")
    return opaque


def geometry(content, level):
    scene = content.open("levels/" + level).level()
    tileset = content.open("trile sets/" + scene.tileset).trile_set()
    # Read unculled level geometry. Neither the 3DS atlas, masks, index
    # pages, shader nor a screenshot of a previous build is used as truth.
    layout=Layout(scene,tileset,rotate,trile_rotation)
    groups, materials, _ = faces(content,scene,tileset,rotate,trile_rotation,layout)
    # The sides of the houses are covered by semi-open foliage and shadow
    # planes. Resolve their alpha holes independently of the GPU atlas.
    for plane in scene.planes.values():
        if plane.animated:
            continue
        normal = rotate(plane.rotation, (0, 0, 1))
        for side in range(4):
            if project(side,normal)[2]<.99:
                continue
            key = "alpha:" + plane.name
            if key not in materials:
                materials[key] = content.open("background planes/"+plane.name).texture()
            tex = materials[key]
            x, y, z = (round(a*16) for a in project(side,plane.position))
            left, bottom = x-tex.w//2, y-tex.h//2
            groups[side].append(Surface(key,left,bottom,left+tex.w,bottom+tex.h,z,(0,0),(1,1),False))
    for group in groups:
        group.sort(key=lambda q: q.z)
    return groups, materials


def landscape(mesh, row, strength):
    groups, textures = mesh
    ox, oy, _, _, depth = grid(row, 16)
    projected = {}
    for q in groups[int(row["side"])]:
        if q.door or q.y1<oy-240 or q.y0>oy:
            continue
        amount = strength*(1.25-.25*abs(strength))
        shift = floor(max(-2, min(2, (q.z/16-depth)*.23))*amount+.5)
        x0, y0 = ox+q.x0+shift, oy-q.y1
        w, h = q.x1-q.x0, q.y1-q.y0
        if x0>=400 or x0+w<=0:
            continue
        tex = textures[q.material]
        alpha = q.material.startswith("alpha:")
        u0, v0 = round(q.uv0[0]*tex.w), round(q.uv0[1]*tex.h)
        u1, v1 = round(q.uv1[0]*tex.w), round(q.uv1[1]*tex.h)
        check((u1-u0, v1-v0)==(w, h), f"non-native UVs {q.material}")
        for j in range(max(-y0, 0), min(h, 240-y0)):
            p = ((v0+j)*tex.w + u0)*4
            for i in range(max(-x0, 0), min(w, 400-x0)):
                if alpha and tex.pixels[p+i*4+3]<128:
                    continue
                projected[x0+i, y0+j] = tex.pixels[p+i*4:p+i*4+3][::-1]
    check(len(projected)>10000, "no visible geometry")
    return projected


def accuracy(frame, reference):
    return sum(pixel(frame, x, y)==bgr for (x,y),bgr in reference.items()) / len(reference)


def verify(directory, content):
    with (directory / "fez-trace.csv").open(newline="") as file:
        rows = list(csv.DictReader(file))
    by_name = {r["event"]:r for r in rows}
    check(rows[-1]["event"]=="stable" and all(r["falls"]=="0" and r["linearFree"]==rows[0]["linearFree"]
          for r in rows), "interrupted test, fall or change in free linear space")
    check([r["level"] for r in rows if r["event"]=="switch"]==["1","3","2"], "broken door route")
    pages = [int(r["drawPage"]) for r in rows if r["event"].startswith("text-")]
    check(pages==[0, 1, 64, *range(3,59)], "missed or repeated dialogue page")
    check(by_name["falling-fez"]["fez"]=="0" and by_name["victory"]["fez"]=="1", "hat timing")
    check(by_name["first-turn"]["fez"]=="1" and .25<float(by_name["first-turn"]["drawAngle"])<.75,
          "first rotation missing")
    check(by_name["reboot"]["turns"]=="1" and by_name["home3d"]["level"]=="2", "no reboot")
    check(by_name["world"]["dot"]=="1", "tour did not finish")
    for names, sides in [("home3d home-left home-back home-right home-front", "10321"),
                         ("world east3d south3d west3d north3d", "01230")]:
        sequence = [by_name[k] for k in names.split()]
        check("".join(r["side"] for r in sequence)==sides, "wrong rotation sequence")
        check(len({(r["x"], r["y"], r["z"]) for r in sequence})==1 and
              all(r["grounded"]=="1" for r in sequence), "drift after full rotation")
    check(by_name["side-run"]["drawClip"]=="4" and
          float(by_name["side-run"]["z"])-float(by_name["side-stop"]["z"])>1.3, "no rotated run")
    check(by_name["back-grip"]["side"]=="2" and by_name["back-grip"]["drawClip"]=="8"
          and float(by_name["back-grip"]["y"])==25.25, "failed to climb on the back of the island")
    check(by_name["turn-in-air"]["grounded"]=="0" and by_name["turn-in-air"]["drawClip"]=="3"
          and 1.1<float(by_name["turn-in-air"]["drawAngle"])<1.9, "no mid-air turn")
    check(by_name["rotated-landing"]["grounded"]=="1" and by_name["rotated-landing"]["side"]=="1"
          and float(by_name["rotated-landing"]["y"])==26, "wrong platform after turn")
    check(rows[-1]["level"]=="2" and rows[-1]["phase"]=="0" and rows[-1]["atDoor"]=="1" and
          rows[-1]["fez"]=="1" and rows[-1]["turns"]=="13", "did not arrive home with the fez")

    def read(name):
        data = (directory / f"fez-{name}.raw").read_bytes()
        check(len(data)==400*240*3, name)
        return data

    def eyes(name):
        left = read(name)
        if name.startswith("flat-"):
            check(by_name[name]["stereo"]=="0", name)
            return [left]
        right = read(name+"-right")
        check(by_name[name]["stereo"]=="1" and left!=right, "no stereo for "+name)
        return [left, right]

    # Track the same upper wall texture in all five buffers, without using
    # the projection code. The protagonist is checked separately below.
    room = read("flat-room")
    def offset(data):
        def part(image, x):
            return image[x*720+3*164:x*720+3*209]
        score, shift = max((sum(part(room,x)==part(data,x+d) for x in range(80,320)),d)
                           for d in range(-6,7))
        check(score>190, "room wall distorted")
        return shift
    middle = [offset(f) for f in eyes("half-room")]
    full = [offset(f) for f in eyes("stereo-room")]
    check(full==[-2,2] and -2<middle[0]<0<middle[1]<2, "invalid static stereo depth")
    print(f"OK: fixed 2D room, wall disparity {middle[1]-middle[0]} / {full[1]-full[0]} px")

    for name in "summon beam falling-fez victory first-turn home-spin rotate-east rotate-south rotate-west rotate-north turn-in-air".split():
        eyes(name)
    check(read("reboot")==read("reboot-right"), "boot text has parallax")
    sprites = {}
    total = 0
    for name in ("flat-room half-room stereo-room flat-street half-street stereo-street "
                 "stereo-ladder stereo-vine wearing-fez home3d home-left home-back home-right "
                 "home-front home-exit world east3d south3d west3d north3d side-run side-stop "
                 "back-vines back-grip vine-jump rotated-jump rotated-landing side-sprint "
                 "world-door home-again").split():
        row = by_name[name]
        clip = CLIPS[int(row["drawClip"])] if name!="wearing-fez" else "idlewink"
        if row["fez"]=="1":
            clip = clip.removesuffix("_nohat")
        if clip not in sprites:
            sprites[clip] = content.open("character animations/gomez/"+clip).animation()
        total += actor(row, eyes(name), sprites[clip], 1 if int(row["level"])%2 else 2)
    print(f"OK: letter, summit, hat, reboot, Dot, 13 turns, vine jump, landing and return, {total} source sprite pixels")

    scores = []
    for level, names in [("villageville_2d","flat-street half-street stereo-street"),
                         ("villageville_3d","world east3d south3d west3d north3d")]:
        mesh = geometry(content,level)
        for name in names.split():
            strength = 0 if name.startswith("flat-") else .5 if name.startswith("half-") else 1
            pair = eyes(name)
            for i, frame in enumerate(pair):
                target = landscape(mesh,by_name[name],strength*(-1 if i else 1))
                ratio = accuracy(frame,target)
                print(f"{name} eye {i}: {ratio:.2%}")
                if strength:
                    other = accuracy(pair[1-i],target)
                    check(ratio>other+.03, f"eyes swapped or zero parallax in {name}")
                scores.append(ratio)
    check(min(scores)>.94, "stereo does not match the source geometry")
    print(f"OK: native village at 0/50/100%, all four views, {len(scores)} LCDs, {min(scores):.2%}..{max(scores):.2%}")


if __name__=="__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory",type=Path)
    parser.add_argument("game",type=Path,help="path to FEZ Content")
    args=parser.parse_args()
    verify(args.directory,Content(args.game))
