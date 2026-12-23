"""Audit the executable, icon, SD layout and every file in the desktop zipapp."""
from pathlib import Path
import struct
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from brand import banner
from boot_art import make as public_cover
from package import TITLE, importer


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def executable(data, *, private_cover=None):
    require(len(data) >= 68 and data[:4] == b"3DSX", "invalid 3DSX header")
    header, reloc = struct.unpack_from("<HH", data, 4)
    require((header, reloc) == (44, 8), "unexpected 3DSX layout")
    code, ro, rw, bss, offset, size, romfs = struct.unpack_from("<7I", data, 16)
    require(romfs == 0, "RomFS must be absent")
    relocations = sum(struct.unpack_from("<6I", data, header))
    end = header + 3*reloc + code + ro + rw - bss + relocations*4
    require(rw >= bss and code > 0 and end == offset, "unexpected payload before SMDH")
    require(size == 0x36c0 and offset+size == len(data), "unexpected payload after SMDH")
    require(len(data) <= 4*1024*1024, "unexpectedly large program, review before release")
    if private_cover is None:
        require(public_cover() in data[:offset], "private or unknown loading cover")
    else:
        require(len(private_cover)==400*240*3 and private_cover in data[:offset],
                "expected private loading cover is missing")
    icon = data[offset:]
    require(icon[:4] == b"SMDH", "missing icon")
    require((TITLE+"\0").encode("utf-16le") in icon[:0x2008], "wrong title")
    require(len(set(icon[0x2040:0x24c0])) > 5 and len(set(icon[0x24c0:])) > 5,
            "missing launcher graphics")
    for marker in (b"FEZ3DATA", b"sdmc:/3ds/fez\0", b"sdmc:/3ds/fez/data\0", b"DVLB"):
        require(marker in data[:offset], f"missing {marker!r}")
    for marker in (b"romfs:", b"sdmc:/fez-", b"fez-check", b"FZK3", b"XNBw\x05",
                   b"OggS", b"/Users/", b"/Volumes/", b"repack"):
        require(marker not in data, f"private or diagnostic content: {marker!r}")


def verify(build, *, private_cover=None):
    image = (build / "fez.3dsx").read_bytes()
    executable(image, private_cover=private_cover)
    with zipfile.ZipFile(build / "fez-sd.zip") as sd:
        path = "3ds/fez/fez.3dsx"
        require(sd.namelist() == [path] and sd.read(path) == image, "incorrect SD archive")
    app = build / "import.pyz"
    require(app.read_bytes() == importer(), "unexpected or stale contents in the importer")
    with zipfile.ZipFile(app) as desktop:
        for name in desktop.namelist():
            require(name.endswith((".py", ".inc")) and b"\0" not in desktop.read(name),
                    f"unexpected importer file: {name}")
            if name.endswith(".py"):
                compile(desktop.read(name), name, "exec")
    require((ROOT / "docs/fez-3ds.svg").read_text(encoding="utf-8") == banner(), "run tools/brand.py")
    print(f"OK: {TITLE} ({len(image)} bytes), no RomFS, no saves, one SD file, source-only importer")


if __name__ == "__main__":
    if len(sys.argv)==3 and sys.argv[1]=="--private-cover":
        print("Checking a local build with private artwork. Do not publish.")
        verify(ROOT / "build", private_cover=Path(sys.argv[2]).read_bytes())
    else:
        require(len(sys.argv)==1, "unexpected arguments")
        verify(ROOT / "build")
