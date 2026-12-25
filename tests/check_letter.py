"""Confirm the size, sampling, progressive reveal and stereo registration of GEEZER_LETTER."""
from pathlib import Path
import sys


def verify(directory, sharp=False):
    names=(directory/"fez-run.bin.txt").read_text().splitlines()
    # The paper starts at (96, 62) on the upper LCD, in both eyes.
    left, top = 96, 62
    def area(name, eye=""):
        ident=names.index(name)+1
        data=(directory/f"fez-stop-{ident:03}{eye}.raw").read_bytes()
        assert len(data)==400*240*3
        if name==steps[-1]:
            def pixel(x,y):
                start=3*(x*240+239-y)
                return data[start:start+3][::-1]
            # Both paper edges and the first green prompt glyph are on the top LCD.
            for x in (left,left+107):
                assert pixel(x,top+88)==bytes.fromhex("f1e4c2"), ("paper",eye,x)
            prompt=bytes.fromhex("80ff80")
            assert any(pixel(left+1,y)==prompt for y in range(44,60)), ("prompt",eye)
        return bytes(data[3*(x*240+239-y)+2] for y in range(top+6,top+122)
                     for x in range(left+6,left+94))
    previous=set()
    steps=("letter-greeting","letter-typing","letter-complete") if "letter-complete" in names else (
           "mail-letter","mail-typing","mail-body","mail-full")
    for name in steps:
        ink=area(name)
        assert ink==area(name,"-right"),name
        dark={i for i,v in enumerate(ink) if v<120}
        assert previous<dark,(name,len(previous),len(dark))
        previous=dark
    # Dialogue capitals have more ink than the former mixed-case letter.
    assert 1100<len(dark)<1260
    # The English and Russian signatures sit on different lines.
    rows=sorted({i//88 for i in dark})
    # The sample starts six pixels into the sheet, the margin is ten.
    starts=[0]+[j for j in range(1,len(rows)) if rows[j]-rows[j-1]>1]
    for a,b in zip(starts,starts[1:]+[len(rows)]):
        if b-a==1:  # A detached accent, for example on Й.
            continue
        edge=min(i%88 for i in dark if rows[a]<=i//88<=rows[b-1])
        assert edge==4, ("letter left edge",rows[a],edge)
    gaps=[j for j in range(1,len(rows)) if rows[j]-rows[j-1]>=6]
    assert gaps and 90<=rows[gaps[-1]]<=108, "signature missing"
    signature=[i for i in dark if i//88>=rows[gaps[-1]]]
    assert len(signature)>16 and max(i%88 for i in signature)>21, "signature clipped"
    assert min(i%88 for i in dark)>0 and max(i%88 for i in dark)<87
    middle=sum(65<v<220 for v in ink)
    assert middle<120,middle  # Native-size glyphs always use point sampling.
    print("OK",directory.name,"ink",len(dark),"edge pixels",middle,"stereo match")


if __name__=="__main__":
    verify(Path(sys.argv[1]),"--point" in sys.argv)
