"""Compose controller routes from named sections. 'bag' only checks the inventory."""
from pathlib import Path
import subprocess
import sys


def section(route,first=None,last=None):
    a=route.index(first) if first else 0
    b=route.index(last,a)+1 if last else len(route)
    return route[a:b]


def chapter(path):
    # The second ascent must work with exactly the same controls. Verify
    # the different reward and prompt without forking all prologue inputs.
    for row in path.read_text().splitlines():
        if row!="repeat-intro":
            yield row
            continue
        intro=(path.parent.parent/"prologue.txt").read_text().splitlines()
        yield "pad 1 A"
        checks={"mark hat-4":"plus descending","mark flash":"plus contact","mark prompt":"plus view"}
        first=True
        for step in section(intro,"screen 29","at world 0 22"):
            if step.startswith(("mark ","read ")):
                command,label=step.split(" ",1)
                if label.startswith("hat-"):
                    label="glasses-"+label[4:]
                yield command+" plus-"+label
            else:
                yield step
            # The next flight starts at the in-game reboot.
            if first:
                yield "plus begin"
                first=False
            if step in checks:
                yield checks[step]


def main(out):
    def read(scene):
        return Path(__file__).with_name(scene+".txt").read_text().splitlines()

    def save(name,lines):
        (out/(name+".txt")).write_text("\n".join(lines)+"\n")

    islands=read("expedition")
    # Jump across a seam between two front masks while still behind
    # the upper house. The reverse projection has a gap at this point.
    save("rearjump",section(islands,last="mark high-above")+[
        "drop","face 0","walk 36.5","reach","walk 34.5","at world 0 45",
        "mark before-rotation","face 2","layer back","depth -36.5","mark covered",
        "pad 18 lA behind","mark rising","pad 16 l behind","mark highest",
        "pad 11 l behind","mark falling","pad 3 l behind","mark before-seam",
        "pad 1 l behind","mark crossing","pad 3 l behind","mark after-seam",
        "pad 3 l","depth -36.5","layer front","mark descend","pad 10 r",
        "at world 2 45","depth -36.5","mark landing","pad 80","mark after",
        "at world 2 45","depth -36.5","face 3","mark turned","pad 45",
        "at world 3 45","layer front","mark turned-still","pad 25","falls 0"])
    # Turn away and back in the middle of a flight, before the first
    # shard can land and trigger the tutorial.
    save("turnpiece",section(read("gold"),last="mark bit-takeoff")+[
        "pad 19 l","mark bit-running","pad 1 R","pad 11","mark bit-spin",
        "pad 16","mark bit-angled","pad 7","pad 1 L","pad 13","mark bit-return",
        "pad 17","mark bit-home","pad 58","mark bit-in","idle","bag 1 0 0 0",
        "at world 0 22","falls 0"])
    initial=section(islands,last="mark nature-right")
    finish=read("four")
    four=read("prologue")+["pad 40","door world"]+section(initial,"at world 0 22")+finish
    save("four",four)
    # The short four-cube tape stays comparable to the previous preview.
    # In the complete route, talk to the teacher twice before taking the bit.
    atlas=four.copy()
    desk=atlas.index("walk 7.5",atlas.index("mark school"))+1
    atlas[desk:desk]=[
        "pad 1 B","pad 5","conversation approach","mark teacher-approach",
        "pad 70","conversation speak","mark teacher-talk","idle","pad 1",
        "pad 1 B","pad 42","conversation speak","mark teacher-repeat","idle","walk 7.5"]
    for path in sorted(Path(__file__).with_name("atlas").glob("[0-9][0-9]-*.txt")):
        atlas.extend(chapter(path))
    markers=[line for line in atlas if line.startswith("mark ")]
    assert len(set(markers))==len(markers), "duplicate capture name in atlas"
    save("atlas",atlas)
    # Enter the same room and deliberately overshoot the safe jump.
    # This branch must trigger exactly one full capture and then recover.
    save("holes",section(atlas,last="door nuzu_abandoned_b")+[
        "pad 1","hole -1","mark hole-first","pad 60","mark hole-fill",
        "pad 72","mark hole-before","press 256:27 32:24 33:6","check i0",
        "pad 23","hole 1","mark hole-caught","pad 31","hole 1","mark hole-pull",
        "pad 40","hole 1","mark hole-disappear","falls 0",
        "pad 33","hole -1","mark hole-return","falls 1","check d0"])
    save("three",initial+section(finish,last="mark third-cube")+read("three"))

    # Two secret cubes replace the trip through Nature, Arch and Two Walls.
    # Continue on the same roof after the boiler room and skip the second key.
    def with_secrets(lines):
        return [" ".join(row.split()[:2])+" 0 2 1" if row.startswith("bag ") else row for row in lines]

    secrets=section(read("secrets"),"door parlor")
    secrets=[row.replace("bag 0 ","bag 1 ") for row in secrets]
    tower=section(section(initial,"mark treasure-map"),"at world 0 30","at core 0 40")
    save("mixed",section(initial,last="mark hidden-floor")+secrets+
         with_secrets(section(initial,"walk 32.5","mark summit"))+
         ["drop","walk 35.7","drop","drop","at world 0 42","walk 30.5","drop","drop","drop","walk 35.5"]+
         with_secrets(tower)+["bag 16 0 2 1"]+section(finish,"walk 21.5","mark village-wall")+
         ["bag 16 0 2 1","checkpoint","falls 0"])


def gate_controls(out):
    # Branch from the real approach after the last warp. Continue using
    # buttons only. Each run starts with an empty slot and its own journal.
    prefix=section((out/"four.txt").read_text().splitlines(), last="mark lights-four")
    variants={
        "early Up": ["pad 300 u","at core 1 40","gate height 4"],
        "turned away": ["face 0","pad 210","face 1","walk -25","gate height 4"],
        "walked away": ["walk -27.8","pad 200","walk -25","gate height 4"],
        "pause halfway": ["pad 99","gate height 2","pad 1 P","pad 180","screen 11",
                          "gate height 2","pad 1 B","pad 190","gate height 4"],
        "door previews": ["gate open","preview off","door wall_village","pad 80","preview off",
                          "walk 18.5","walk 20.5","pad 70","preview core","door core","pad 80",
                          "walk -27.5","walk -25","pad 80","preview wall_village"],
    }
    script=out/"gate-controls.txt"
    for label,actions in variants.items():
        complete=["door wall_village","bag 32 0 0 1","falls 0"]
        script.write_text("\n".join(prefix+actions+complete)+"\n")
        with (out/"gate-controls.log").open("w") as log:
            subprocess.run(["build/travel-test","build/data",script],stdout=log,check=True)
        print("OK: four-cube gate with",label,flush=True)


if __name__=="__main__":
    if sys.argv[2:]==["--gates"]:
        gate_controls(Path(sys.argv[1]))
    else:
        main(Path(sys.argv[1]))
