#!/bin/sh
set -eu
cd "$(dirname "$0")"
T=$(mktemp -d)
trap 'rm -f "$T/mini.cia" "$T/public.icn" "$T/quiet.wav" "$T/mark.png" "$T/public.bnr" "$T/physics.rsf"; rmdir "$T"' EXIT
case "$*" in
    "") stem=fez; name=FEZ-Mini; rsf=fez.rsf ;;
    --physics)
        stem=fez-physics; name=FEZ-Physics; rsf="$T/physics.rsf"
        sed 's/0xF3E42/0xF3E43/;s/CTR-H-FZ3H/CTR-H-FZ3T/;s/"FEZ3DS"/"FEZTEST"/' fez.rsf > "$rsf"
        ;;
    *) echo "usage: $0 [--physics]" >&2; exit 2 ;;
esac
export PATH="$DEVKITPRO/devkitARM/bin:$DEVKITPRO/tools/bin:$PATH"
: "${DEVKITPRO:?}" "${C:?}" "${T:?}"
python3 -B - "$T" "../build/$stem.3dsx" <<'PY'
import sys,wave,struct
from pathlib import Path
t=Path(sys.argv[1])
b=bytearray(Path(sys.argv[2]).read_bytes()[-0x36c0:])
assert b[:4]==b'SMDH'
sys.path.insert(0,"../tools")
from brand import cube
from boot_art import make
cover=make()
for path in [Path(sys.argv[2]),Path(sys.argv[2]).with_suffix('.elf')]:
    if cover not in path.read_bytes():
        raise SystemExit(f"public boot art required in {path}")
import zlib
pixels=[bytearray(256*4) for _ in range(128)]
def dot(x,y,w,h,rgb):
    pixels[y][4*x:4*x+4]=rgb.to_bytes(3,'big')+bytes([255])
cube(128,64,54,54,dot)
def chunk(tag,b):
    return struct.pack('>I',len(b))+tag+b+struct.pack('>I',zlib.crc32(tag+b))
png=bytes.fromhex('89504e470d0a1a0a')+chunk(b'IHDR',struct.pack('>IIBBBBB',256,128,8,6,0,0,0))
png+=chunk(b'IDAT',zlib.compress(b''.join(bytes([0])+row for row in pixels)))+chunk(b'IEND',b'')
(t/'mark.png').write_bytes(png)
b[0x2028]|=0x21
struct.pack_into('<I',b,0x2018,0x7fffffff)
(t/'public.icn').write_bytes(b)
with wave.open(str(t/'quiet.wav'),'wb') as f:
 f.setparams((1,2,22050,0,'NONE','NONE'))
 f.writeframes(bytes(4410))
PY
# The local full and Mini installers share the same verified HOME art.
# A standalone checkout has only the generated public mark.
art=${FEZ_HOME_ART:-../../../private/full-cia/multi}
if [ "$stem" = fez ] && { [ -d "$art" ] || [ -n "${FEZ_HOME_ART:-}" ]; }; then
    python3 -B home_art.py "$art" "$T/public.icn" "$T/public.bnr"
else
    "$C/banner" makebanner -i "$T/mark.png" -a "$T/quiet.wav" -o "$T/public.bnr"
fi
"$C/makerom" -f cia -o "$T/mini.cia" -rsf "$rsf" -elf "../build/$stem.elf" -icon "$T/public.icn" -banner "$T/public.bnr" -DREMASTER=1026 -major 1 -minor 0 -micro 2
python3 -B ../tools/check_mini.py "$T/mini.cia" "$T/public.icn" "$T/public.bnr" 1026 "$@"
cp "$T/mini.cia" "../build/$name.cia"
