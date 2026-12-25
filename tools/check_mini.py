"""Verify the final mini-CIA, after makerom applies RSF transforms."""
from pathlib import Path
import struct
import sys
import hashlib

TITLE = 0x000400000F3E4200
PHYSICS_TITLE = 0x000400000F3E4300


def require(ok, message):
    if not ok:
        raise ValueError(message)


def verify(blob, icon, banner, version, title=TITLE):
    def get(fmt, offset):
        return struct.unpack_from(fmt, blob, offset)[0]
    def area(n):
        return (get('<I', n) + 63) & ~63

    ticket = area(0) + area(8)
    tmd = ticket + area(12)
    start = tmd + area(16)
    size = get('<Q', 24)
    require(size >= 0xa00 and start + size <= len(blob), 'content outside CIA')
    require(blob[start+256:start+260] == b'NCCH', 'missing NCCH')
    require(get('<Q', start+0x118) == get('>Q', ticket+0x1dc) == get('>Q', tmd+0x18c) == title,
            'unexpected title ID')
    require(get('>H', ticket+0x1e6) == get('>H', tmd+0x1dc) == version,
            'incorrect ticket or title version')
    require(get('<I', start+0x180) == 0x400, 'unexpected exheader')
    # The RSF value alone failed to catch the Max Payne regression.
    require(blob[start+0x40f] == 48, 'main thread priority must be 48')
    for aci in (start+0x400, start+0x800):
        require(blob[aci+14] >> 4 == 3, 'expected Old 3DS 80MB application mode')
        require(blob[aci+13] & 15 == 2, 'expected New 3DS 178MB application mode')
    require(get('<Q', start+0x1b0) == 0, 'unexpected RomFS')
    exefs = start + 512 * get('<I', start+0x1a0)
    files = {}
    for i in range(10):
        key, off, length = struct.unpack_from('<8sII', blob, exefs+i*16)
        if not length:
            continue
        pos = exefs + 512 + off
        require(pos+length <= start+size, 'entry outside content')
        entry = blob[pos:pos+length]
        digest = exefs+480-32*i
        require(hashlib.sha256(entry).digest() == blob[digest:digest+32], 'ExeFS hash mismatch')
        files[key.rstrip(b'\0')] = entry
    require(set(files) == {b'.code', b'banner', b'icon'}, 'unexpected ExeFS layout')
    require(b'dsp::DSP' in blob[start+0x450:start+0x570] and b'hb:ldr' not in blob[start+0x450:start+0x570], 'unexpected service access')
    require(files[b'icon'] == icon and files[b'banner'] == banner, 'wrong launcher artwork')


if __name__ == '__main__':
    args = [Path(arg).read_bytes() for arg in sys.argv[1:4]]
    require(sys.argv[5:] in ([], ['--physics']), 'unexpected build type')
    verify(*args, int(sys.argv[4]), PHYSICS_TITLE if sys.argv[5:] else TITLE)
    print('OK: title and ticket, priority 48, 80/178MB, ExeFS, icon, banner, no RomFS')
