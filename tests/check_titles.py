"""Confirm smooth FEZ zoom and the colour separations during the second intro."""
from pathlib import Path
import re
import sys


def verify(sd):
    log = (sd / "fez-render.log").read_text()
    stats = {k:int(v) for k,v in re.findall(r"(\w+)=(\d+)", log)}
    assert stats["frames"] == stats["stereo"] == 744
    assert stats["fallbacks"] == stats["titleOverflow"] == 0
    assert stats["titleFrames"] == 743 and 0 < stats["titlePeak"] <= 6400
    samples = [{}, {}]
    remaining = 0
    pulses = 0
    for path in sorted(sd.glob("fez-logo-?-???-?.raw")):
        _, _, intro, tick, count = path.stem.split("-")
        intro, tick, count = map(int,(intro,tick,count))
        image = path.read_bytes()
        assert len(image) == 400*240*3
        assert image == (sd/(path.stem+"-right.raw")).read_bytes(),path
        if count:
            assert intro == 1 and 44 < tick < 330 and count <= 6, path
            assert not remaining or count == remaining, path
            remaining = count-1
            pulses += 1
            # A shifted strip of the monochrome image cannot produce
            # the overlapping chromatic projections of the second title.
            separated = sum(max(p)-min(p)>55 for p in zip(*(image[i::3] for i in range(3))))
            assert separated > 4500,(path,separated)
        else:
            assert not remaining, path
            samples[intro][tick] = image
    assert not remaining and pulses == stats["titlePulses"] > 0
    assert len(samples[0]) == 32 and len(samples[1]) >= 20
    for t, image in samples[1].items():
        assert samples[0][t] == image,t
    zoom = [image for t,image in samples[0].items() if 84 <= t <= 348]
    assert len(zoom) == len(set(zoom)) == 23
    assert samples[0][60].count(255)>200000 and samples[0][370].count(255)<1000
    print(f"OK: {len(zoom)} zoom poses, {pulses} RGB frames, matched stereo, original outline and full-screen stars")


if __name__ == "__main__":
    verify(Path(sys.argv[1]))
