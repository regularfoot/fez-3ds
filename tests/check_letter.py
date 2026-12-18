"""Confirm the size, sampling, progressive reveal and stereo registration of GEEZER_LETTER."""
from pathlib import Path
import sys


def verify(directory, sharp=False):
    names=(directory/"fez-run.bin.txt").read_text().splitlines()
    def area(name, eye=""):
        ident=names.index(name)+1
        data=(directory/f"fez-stop-{ident:03}{eye}.raw").read_bytes()
        assert len(data)==400*240*3
        return bytes(data[3*(x*240+239-y)+2] for y in range(34,224) for x in range(69,220))
    previous=set()
    steps=("letter-greeting","letter-typing","letter-complete") if "letter-complete" in names else (
           "mail-letter","mail-typing","mail-body","mail-full")
    for name in steps:
        ink=area(name)
        assert ink==area(name,"-right"),name
        dark={i for i,v in enumerate(ink) if v<120}
        assert previous<dark,(name,len(previous),len(dark))
        previous=dark
    assert 3000<len(dark)<3700
    assert any(index>170*151 for index in dark),"signature missing"
    assert min(i%151 for i in dark)>0 and max(i%151 for i in dark)<150
    middle=sum(65<v<220 for v in ink)
    assert (middle<120 if sharp else middle>2200),middle
    print("OK",directory.name,"ink",len(dark),"edge pixels",middle,"stereo match")


if __name__=="__main__":
    verify(Path(sys.argv[1]),"--point" in sys.argv)
