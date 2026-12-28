"""Build a plain executable and a standalone desktop importer. Never scan data folders."""
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

from brand import icon

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
VERSION = "1.0.3"
TITLE = "FEZ³DS"
MODULES = ("audio", "audit_fez", "data_pack", "dialogue", "fez_content", "glasses_mesh", "glasses_rows", "gomez",
           "import_game", "import_window", "languages", "levels", "lighting", "mechanisms", "navigation", "packed",
           "prepare_room", "presentation", "perspective", "portals", "quantum", "score", "support", "village", "vistas", "world")
SCHEMAS = ("art", "gomez", "labels", "levels", "sounds")


def archive(entries):
    stream = io.BytesIO()
    with zipfile.ZipFile(stream, "w") as out:
        for name, payload in entries.items():
            entry = zipfile.ZipInfo(name)
            entry.create_system = 3
            entry.external_attr = (0o100755 if name.endswith(".command") else 0o100644) << 16
            out.writestr(entry, payload, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    return stream.getvalue()


def importer():
    entries = {"__main__.py": b"import import_game\nraise SystemExit(import_game.main())\n"}
    for stem in MODULES:
        entries[stem+".py"] = (ROOT / "tools" / (stem+".py")).read_bytes()
    for stem in SCHEMAS:
        name = f"source/{stem}.inc"
        entries[name] = (ROOT / name).read_bytes()
    return archive(entries)


def write(name, data):
    target = BUILD / name
    tmp = target.with_suffix(target.suffix + ".tmp")
    tmp.write_bytes(data)
    tmp.replace(target)
    print(target)


def package(stem):
    if stem not in ("fez", "fez-diagnostics", "fez-physics", "fez-atlas", "fez-sync"):
        raise ValueError("unknown executable")
    with tempfile.TemporaryDirectory(prefix="fez3ds-") as work:
        folder = Path(work)
        for size in (48, 24):
            (folder / f"{size}.png").write_bytes(icon(size))
        title = TITLE if stem == "fez" else TITLE + " Diagnostics"
        extra = []
        if stem == "fez-atlas":
            title = TITLE + " Atlas"
            tape = (BUILD / "test-objects/atlas.bin").read_bytes()
            if tape[:4] != b"FZK3" or not 8 < len(tape) == 8 + int.from_bytes(tape[4:8], "little") * 4:
                raise ValueError("Build a cold-boot atlas tape first")
            romfs = folder / "romfs"
            romfs.mkdir()
            (romfs / "atlas.bin").write_bytes(tape)
            extra.append(f"--romfs={romfs}")
        if stem == "fez-physics":
            title = TITLE + " Physics"
        if stem == "fez-sync":
            title = "FEZ Sync"
        meta = folder / "icon.smdh"
        subprocess.run(["smdhtool", "--create", title,
                        "Unofficial FEZ port for Nintendo 3DS", "FEZ3DS project",
                        folder / "48.png", meta, folder / "24.png"], check=True)
        executable = folder / "fez.3dsx"
        subprocess.run(["3dsxtool", BUILD / (stem+".elf"), executable, f"--smdh={meta}", *extra], check=True)
        write(stem+".3dsx", executable.read_bytes())
    if stem == "fez":
        write("import.pyz", importer())
        write("fez-sd.zip", archive({"3ds/fez/fez.3dsx": (BUILD / "fez.3dsx").read_bytes()}))


if __name__ == "__main__":
    package(sys.argv[1] if len(sys.argv)>1 else "fez")
