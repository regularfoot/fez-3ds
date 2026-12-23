"""Convert the local XNA sound bank and Vorbis stems to seekable IMA blocks."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from support import schema, program
import re
import struct
import subprocess
from fez_content import Content, check, take, u32
from score import compile_score
from levels import NAMES

RATE = 24000
BLOCK = 512

def convert(args, data):
    return subprocess.run([program("ffmpeg"),"-v","error","-nostdin","-xerror",*args[:args.index("--")],
                           "-i","pipe:0",*args[args.index("--")+1:],"pipe:1"],
                          input=data, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0), stdout=subprocess.PIPE, check=True).stdout

def ima(data, channels):
    wav = convert(["-f","s16le","-ar",str(RATE),"-ac",str(channels),"--",
                   "-c:a","adpcm_ima_wav","-block_size",str(BLOCK),"-f","wav"], data)
    check(wav[:4]==b"RIFF" and wav[8:12]==b"WAVE", "expected IMA WAV")
    pos = 12
    while pos+8<=len(wav):
        key, size=struct.unpack_from("<4sI", wav, pos)
        pos+=8
        if key==b"fmt ":
            check(struct.unpack_from("<HH",wav,pos)==(17,channels) and
                  struct.unpack_from("<H",wav,pos+12)[0]==BLOCK,"IMA format")
        if key==b"data":
            blob=wav[pos:pos+size]
            check(len(blob)%BLOCK==0 and len(blob)//BLOCK*(BLOCK*2//channels-7)>=len(data)//(channels*2),
                  "truncated audio")
            return blob
        pos+=size+(size&1)
    raise ValueError("missing IMA WAV data")

def build(content, output):
    levels={k.lower().replace("\\\\","/"): float(v) for k,v in re.findall(
        r'sound key="([^"]+)"\s*\{\s*level\s*([\d.]+)',content.volumes)}
    defs = re.findall(r'^(SFX|BGM)\((\w+), "([^"]+)", (\d+)\)',schema("sounds.inc"),re.M)
    check(len(defs)==len(set(name for _, name, _, _ in defs)) and len(defs)>60, "bank indices")
    fixed=len(defs)
    score=compile_score(content,defs)
    check(len(defs)<=464,"music bank capacity")
    def encode(entry):
        kind, name, key, ms = entry
        ms=int(ms)
        stream=kind=="BGM" and not key.startswith("@")
        if stream:
            data=content.songs[key]
            channels=data[39]
            args=["-f","ogg"]
        else:
            key=key.removeprefix("@")
            f=content.open("sounds/"+key)
            f.tag("SoundEffect")
            fmt,ch,hz,_,_,bits=struct.unpack("<HHIIHH",take(f,u32(f))[:16])
            check(fmt==1 and bits==16 and ch in (1,2),key)
            data=take(f,u32(f))
            f.unpack("3i")
            f.done()
            channels=1
            args=["-f","s16le","-ar",str(hz),"-ac",str(ch)]
        args+=["--"]
        if ms:
            args+=["-af",f"atrim=end={ms/1000},afade=t=out:st={(ms-100)/1000}:d=0.1"]
        pcm=convert([*args,"-ar",str(RATE),"-ac",str(channels),"-f","s16le"],data)
        frames=len(pcm)//(channels*2)
        check(frames>0 and channels in (1,2),key)
        gain=1. if stream else levels.get(key,1.)
        return ima(pcm,channels),frames,channels,gain
    # Short effects are contiguous and cached in ordinary RAM. Longer stems
    # stay on the SD card, with independently decodable 512-byte blocks.
    count=sum(d[0]=="SFX" for d in defs)
    offset=(28+len(defs)*16+len(score)+BLOCK-1)//BLOCK*BLOCK
    records=[]
    with (output/"audio.bin").open("wb") as f, ThreadPoolExecutor(max_workers=4) as pool:
        f.seek(offset)
        for blob,frames,channels,gain in pool.map(encode,defs):
            records.append((f.tell(),frames,channels,gain))
            f.write(blob)
        total=f.tell()
        # The tail shares the stream page cache once the resident budget is full.
        resident=min(8*1024*1024,records[count][0])
        check(total<=256*1024*1024,"streaming audio exceeds bank size")
        f.seek(0)
        f.write(struct.pack("<4s6I",b"FZA3",RATE,count,fixed,len(defs),(len(NAMES)+1)*2,len(score)))
        for r in records: f.write(struct.pack("<IIIf",*r))
        f.write(score)
        check(f.tell()<=offset,"audio data overlap")
    return dict(rate=RATE,effects=count,streams=len(defs)-count,
                resident=resident,bytes=total,level_settings=len(levels),
                paths=[entry[2] for entry in defs])

if __name__=="__main__":
    import sys
    print(build(Content(sys.argv[1],audio=True),Path(sys.argv[2])))
