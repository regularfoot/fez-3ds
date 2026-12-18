"""Follow the upper village jump through a gap in the reverse projection."""
from pathlib import Path
import sys

from check_four import Recording


def verify(path):
    run=Recording(path)
    stages=("before-rotation","covered","rising","highest","falling","before-seam",
            "crossing","after-seam","descend","landing","after","turned","turned-still")
    heights=[]
    positions=[]
    frames=[]
    for i,name in enumerate(stages):
        row=run.at(name,7,3,3 if i>=11 else 2 if i else 0)
        frames.append(int(row["frame"]))
        heights.append(float(row["y"]))
        positions.append(float(row["x"]))
        assert (row["grounded"]=="1")==(i<2 or i>=9),name
        for field in ("z","drawZ"):
            assert abs(float(row[field])-36.5)<.004,(name,field,row[field])
        for eye in ("","-right"):
            pixel=run.eye(name,eye)
            if not 1<=i<=10:
                continue
            x=round(200-(float(row["drawX"])-float(row["cameraX"]))*24)
            y=round(120+(float(row["cameraY"])-float(row["drawY"]))*24)
            def white(top):
                return sum(min(pixel(x+u,y+v))>110
                           for u in range(-5,6) for v in range(top,top+5))
            if i<=3:
                def luma(start):
                    return sum(sum(pixel(x+u,y+v))
                               for u in range(start,start+9) for v in range(-22,-11))
                wall=(luma(-19)+luma(9))*.5
                assert .35*wall<luma(-5)<.7*wall and not white(-17),(name,eye)
            elif name=="crossing":
                # The pipe still hides the face, but the feet are already clear.
                assert white(-22)<16 and not white(-17) and white(-7)>20,(name,eye)
            elif name=="after-seam":
                assert white(-22)<16 and white(-17)>30,(name,eye)
            elif i>=8:
                assert white(-17)>30,(name,eye)
    assert frames[6]==frames[5]+1 and frames[7]==frames[6]+3
    assert heights[0]==heights[1]==heights[9]==heights[10]==45
    assert heights[2]>47 and heights[3]>47.8 and heights[5]>46.9>heights[6]>46.7
    assert heights[3:10]==sorted(heights[3:10],reverse=True)
    assert positions[1:10]==sorted(positions[1:10]) and positions[9]-positions[1]>3
    assert positions[-1]==positions[-2]==positions[-3] and heights[-1]==45
    print(f"OK: {len(stages)} stereo stops, jump over the upper village at depth 36.5, "
          "silhouette, partial occlusion, landing and quarter-turn")


if __name__=="__main__":
    verify(Path(sys.argv[1]))
