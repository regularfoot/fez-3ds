"""Exercise the data contract and failure paths without any copy of FEZ."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from data_pack import DESTINATION, INDEX, NAMES, install, verify
from fez_content import installed
from check_package import executable

storage = Path(sys.argv[1]).absolute()
app = ROOT / "build/import.pyz"


def reject(reason, call, *args):
    try:
        call(*args)
    except (ValueError, OSError) as exc:
        assert reason.lower() in str(exc).lower(), exc
    else:
        raise AssertionError(f"expected rejection: {reason}")


def dummy(folder, progress):
    for name in NAMES:
        (folder / name).write_bytes(b"fixture:" + name.encode("ascii"))


def interrupted(folder, progress):
    (folder / NAMES[0]).write_bytes(b"partial")
    raise OSError("SD full")


def cli(*args, ok=True):
    result = subprocess.run([sys.executable, "-B", app, *args], cwd=app.parent,
                            capture_output=True, text=True)
    assert (result.returncode == 0) == ok, (result.stderr, result.stdout)
    assert "Traceback" not in result.stderr
    return result.stdout + result.stderr


with tempfile.TemporaryDirectory(prefix="fez test ") as work:
    root = Path(work)
    sd = root / "SD"
    sd.mkdir()
    folder = sd / DESTINATION
    folder.parent.mkdir(parents=True)
    saved = {folder.parent / n: n.encode() for n in ("slot1.a", "slot1.b", "settings.v1", "fez.3dsx")}
    for file, payload in saved.items():
        file.write_bytes(payload)

    def state(*expected):
        subprocess.run([storage, folder, *expected], check=True)

    def quiet(message):
        pass

    state("missing")
    assert "No data index" in cli("--verify", "--sd", sd, ok=False)
    assert "Missing:" in cli(root, "--sd", sd, ok=False)
    assert not folder.exists()
    content = root / "FEZ.app/Contents/Resources/cOnTeNt"
    content.mkdir(parents=True)
    for name in ("ESSENTIALS.PAK", "Other.pak", "updates.Pak", "Music.pak"):
        (content/name).write_bytes(bytes(4))
    assert installed(content) == installed(root / "FEZ.app")
    assert "Essentials" in installed(content)
    assert not folder.exists()
    first = install(folder, dummy, quiet)
    state("ready")
    assert first == verify(folder) and "Verified" in cli("--verify", "--sd", sd)
    original = (folder/INDEX).read_bytes()
    victim = folder/NAMES[-1]
    content = victim.read_bytes()
    victim.write_bytes(content[:-1])
    state("incomplete", victim.name)
    reject(victim.name, verify, folder)
    victim.unlink()
    state("incomplete", victim.name)
    victim.write_bytes(bytes(len(content)))
    assert victim.name in cli("--verify", "--output", folder, ok=False)
    victim.write_bytes(content)
    for damaged in (original[:-1], original[:8]+struct.pack("<I", 2)+original[12:],
                    original[:-1]+bytes([original[-1]^1])):
        (folder / INDEX).write_bytes(damaged)
        state("incompatible", INDEX)
        reject("index", verify, folder)
    (folder / INDEX).write_bytes(original)
    reject("SD full", install, folder, interrupted, quiet)
    assert first == verify(folder)
    assert not list(folder.parent.glob(".fez-import-*"))
    unrelated = folder / "my-notes.txt"
    unrelated.write_bytes(b"keep")
    reject("unrelated", install, folder, dummy, quiet)
    assert unrelated.read_bytes() == b"keep"
    unrelated.unlink()
    other = root / "another"
    other.mkdir()
    (other / NAMES[0]).write_bytes(b"keep")
    reject("unrecognized", install, other, dummy, quiet)
    assert (other / NAMES[0]).read_bytes() == b"keep"
    old_rename = Path.rename
    def fail_publish(src, dest):
        if src.name == "new":
            raise OSError("simulated rename failure")
        return old_rename(src, dest)
    with patch.object(Path, "rename", fail_publish):
        reject("rename failure", install, folder, dummy, quiet)
    assert first == verify(folder) and not folder.with_name("data.previous").exists()
    assert first == install(folder, dummy, quiet)
    for file, payload in saved.items():
        assert file.read_bytes() == payload
    state("ready")

    image = (ROOT / "build/fez.3dsx").read_bytes()
    reject("after SMDH", executable, image + b"hidden")
    reject("RomFS", executable, image[:40] + struct.pack("<I", len(image)) + image[44:])

print("OK: SD layout, missing/truncated/modified files, interrupted import, rollback, saves and archive guards")
