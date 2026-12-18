"""Detect coplanar wall texture leaks in the shaded side panels of the village."""
import csv
from math import cos, floor, pi, sin
from pathlib import Path
import sys


def panel(row):
    # VILLAGEVILLE_3D plane 167, VILLAGE_DARK_G. The +X face is on
    # x=38.875, centred at y=28.1875, z=35.8125 and four units square.
    # Reproject the same two interior patches on each sweep. The original
    # fixed screen coordinates assumed that the player jumped forward
    # seven blocks when rotating back, putting the probe in the sky.
    cx, cy, cz = (floor(float(row["camera"+axis])*24+.5) for axis in "XYZ")
    angle = float(row["drawAngle"])*pi/2
    def x(z):
        return floor(200+(38.875*24-cx)*cos(angle)-(z*24-cz)*sin(angle)+.5)
    def y(height):
        return 120+cy-round(24*height)
    # Wall beside the window and the painted strip over the lintel.
    yield x(37.75), x(36.25), y(28.75), y(26.5)
    yield x(36.25), x(35.1875), y(29.125), y(28.25)


def verify(directory):
    labels=(directory/"fez-run.bin.txt").read_text().splitlines()
    with (directory/"fez-trace.csv").open() as source:
        events={row["event"]:row for row in csv.DictReader(source)}
    assert events["stable"]["turns"]=="4"
    count=0
    for name in ("back-corner","back-return"):
        key=f"stop-{labels.index(name)+1:03}"
        row=events[key]
        assert 1.1<float(row["drawAngle"])<1.9 and row["stereo"]=="1"
        assert abs(float(row["drawZ"])-38.5)<.004 and abs(float(row["cameraZ"])-38.5)<.02
        for eye in ("","-right"):
            data=(directory/f"fez-{key}{eye}.raw").read_bytes()
            assert len(data)==400*240*3
            # The unpainted model behind the panel is olive (red==green).
            # Cloud shadows multiply all channels. Compare hue, not brightness.
            for x0,x1,y0,y1 in panel(row):
                assert 0<=x0<x1<=400 and 0<=y0<y1<=240
                assert x1-x0>=15 and y1-y0>=20
                for x in range(x0,x1):
                    for y in range(y0,y1):
                        offset=3*(x*240+239-y)
                        b,g,r=data[offset:offset+3]
                        assert r>g and 100*(r-g)>5*r,(name,eye,x,y,r,g,b)
                        count+=1
    assert count>=4400
    print("OK",count,"shaded wall samples, both eyes, forward and reverse turns")


if __name__=="__main__":
    verify(Path(sys.argv[1]))
