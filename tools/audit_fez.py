"""Read the four local content packs and decode XNB. Never execute installers or assemblies."""
import io
import re
import struct
import subprocess
import tarfile
from support import program

PACKS = ("Essentials", "Updates", "Other", "Music")


def check(ok, message):
    if not ok:
        raise ValueError(message)


def take(f, size):
    data = f.read(size)
    check(len(data) == size, "truncated input")
    return data


def u32(f):
    return int.from_bytes(take(f, 4), "little")


def varint(f):
    result = 0
    for shift in range(0, 35, 7):
        byte = take(f, 1)[0]
        result |= (byte & 127) << shift
        if byte < 128:
            return result
    raise ValueError("invalid 7-bit integer")


def string(f):
    return take(f, varint(f)).decode("utf-8")


def read_packs(path, extras=None):
    with path.open("rb") as src:
        match = re.search(rb"(?m)^arcsz=(\d+)$", src.read(8192))
        check(match, "Choose the installed FEZ folder or Content directory containing all four PAKs.")
        src.seek(-int(match[1]), 2)
        try:
            from compression import zstd
        except ImportError as exc:
            raise ValueError("This archive needs Python 3.14 with zstd. You can also select the installed Content directory.") from exc
        wanted = {f"FEZ/Content/{p}.pak": p for p in PACKS}
        packs = {}
        with zstd.open(src, "rb") as raw, tarfile.open(fileobj=raw, mode="r|", bufsize=262144) as tar:
            for member in tar:
                if not member.isfile():
                    continue
                if extras is not None and member.name=="FEZ/Content/Sounds/SoundLevels.sdl":
                    check(member.size<1024*1024, member.name)
                    extras["volumes"]=take(tar.extractfile(member),member.size)
                if member.name in wanted:
                    label = wanted[member.name]
                    check(label not in packs and member.size <= 256 * 2**20, member.name)
                    packs[label] = take(tar.extractfile(member), member.size)
            while raw.read(262144):
                pass
    check(set(packs) == set(PACKS), "missing PAK")
    return packs


def unpack_xnb(data):
    check(data[:5] == b"XNBw\x05" and data[5] in (1, 129), "unexpected XNB version or flags")
    check(int.from_bytes(data[6:10], "little") == len(data), "XNB size mismatch")
    if data[5] == 1:
        return data[10:]
    # Reframe XNB LZX chunks as one in-memory CAB file for libarchive.
    # bsdtar reads stdin and only writes the uncompressed payload to stdout.
    src = io.BytesIO(data[10:])
    size = u32(src)
    check(0 < size <= 32 * 2**20, "unexpected XNB expansion")
    blocks = []
    remaining = size
    while remaining:
        first = take(src, 1)
        if first == b"\xff":
            plain, packed = struct.unpack(">HH", take(src, 4))
        else:
            plain, packed = 32768, int.from_bytes(first + take(src, 1), "big")
        check(0 < plain <= min(remaining, 32768) and packed, "bad LZX block")
        blocks.append(struct.pack("<IHH", 0, packed, plain) + take(src, packed))
        remaining -= plain
    check(not src.read().strip(b"\0"), "trailing LZX data")
    entry = struct.pack("<IIHHHH", size, 0, 0, 0, 0, 32) + b"data.bin\0"
    start = 44 + len(entry)
    body = b"".join(blocks)
    header = struct.pack("<4s5IBB5H", b"MSCF", 0, start + len(body), 0, 44, 0, 3, 1, 1, 1, 0, 1, 0)
    folder = struct.pack("<IHH", start, len(blocks), 0x1003)  # LZX, 64 KiB window
    result = subprocess.run([program("bsdtar"), "-xOf", "-", "data.bin"], check=True,
                            input=header + folder + entry + body, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0), stdout=subprocess.PIPE)
    check(len(result.stdout) == size, "LZX size mismatch")
    return result.stdout
