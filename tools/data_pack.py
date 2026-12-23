"""Versioned SD data. The console checks the index and file sizes on startup.
The desktop importer also reads back and hashes every byte after conversion.
"""
import hashlib
from pathlib import Path
import shutil
import stat
import struct
import tempfile
import zlib

from levels import files

NAMES = tuple(files())
INDEX = "manifest.f3d"
MAGIC = b"FEZ3DATA"
VERSION = 14
HEADER = struct.Struct("<8sIII")
RECORD = struct.Struct("<32sI32s")
DESTINATION = Path("3ds") / "fez" / "data"


def fingerprint(path):
    if path.is_symlink() or not path.is_file():
        raise ValueError(f"Missing file: {path.name}")
    digest = hashlib.sha256()
    size = 0
    with path.open("rb") as src:
        for chunk in iter(lambda: src.read(1024 * 1024), b""):
            size += len(chunk)
            digest.update(chunk)
    if not 0 < size < 2**32:
        raise ValueError(f"Unexpected size: {path.name}")
    return size, digest.digest()


def write_manifest(folder):
    table = bytearray()
    for name in NAMES:
        size, digest = fingerprint(folder / name)
        table.extend(RECORD.pack(name.encode("ascii"), size, digest))
    header = HEADER.pack(MAGIC, VERSION, len(NAMES), zlib.crc32(table))
    (folder / INDEX).write_bytes(header + table)


def verify(folder):
    path = folder / INDEX
    if not path.is_file() or path.is_symlink():
        raise ValueError(f"No data index at {path}. Run the importer first.")
    if path.stat().st_size != HEADER.size + RECORD.size * len(NAMES):
        raise ValueError("Incomplete or incompatible data index. Import again.")
    index = path.read_bytes()
    magic, version, count, checksum = HEADER.unpack_from(index)
    table = index[HEADER.size:]
    if (magic, version, count) != (MAGIC, VERSION, len(NAMES)) or zlib.crc32(table) != checksum:
        raise ValueError("Invalid data index. Use the importer from this release.")
    total = 0
    for name, (entry, length, digest) in zip(NAMES, RECORD.iter_unpack(table)):
        if entry != name.encode("ascii").ljust(32, b"\0"):
            raise ValueError("Incompatible data layout. Use the importer from this release.")
        if fingerprint(folder / name) != (length, digest):
            raise ValueError(f"{name} is damaged. Import again.")
        total += length
    return total


def safe_target(folder):
    if folder.is_symlink():
        raise ValueError(f"Refusing a linked output directory: {folder}")
    if not folder.exists():
        return
    if not folder.is_dir():
        raise ValueError(f"Expected a directory: {folder}")
    entries = list(folder.iterdir())
    if not entries:
        return
    # Never rename/delete a directory with saves, source packs or personal files.
    names = {INDEX, *NAMES}
    allowed = names | {"._" + name for name in names} | {".DS_Store"}
    for entry in entries:
        if entry.name not in allowed or not stat.S_ISREG(entry.lstat().st_mode):
            raise ValueError(f"Output contains an unrelated file. Move it first: {entry}")
    marker = folder / INDEX
    if not marker.is_file():
        raise ValueError(f"Unrecognized data directory. Move it aside first: {folder}")
    with marker.open("rb") as f:
        if f.read(len(MAGIC)) != MAGIC:
            raise ValueError(f"Unknown data index. Move the old directory aside first: {folder}")


def install(folder, convert, progress):
    """Build next to the destination. A failed conversion cannot modify a live set."""
    folder = folder.absolute()
    previous = folder.with_name(folder.name + ".previous")
    if previous.exists() or previous.is_symlink():
        raise ValueError(f"Found an earlier backup: {previous}. Check it before importing again.")
    safe_target(folder)
    folder.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=folder.parent, prefix=".fez-import-") as work:
        stage = Path(work) / "new"
        stage.mkdir()
        convert(stage, progress)
        progress("Writing the data index...")
        write_manifest(stage)
        safe_target(stage)
        progress(f"Checking all {len(NAMES)} files...")
        total = verify(stage)
        safe_target(folder)
        if folder.exists():
            folder.rename(previous)
        try:
            stage.rename(folder)
        except BaseException:
            if previous.exists() and not folder.exists():
                previous.rename(folder)
            raise
        if previous.exists():
            safe_target(previous)
            shutil.rmtree(previous)
    return total
