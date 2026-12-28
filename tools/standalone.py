"""Entry point for the packaged desktop application."""
from pathlib import Path
import struct
import sys
import tempfile
import traceback

import desktop
from import_game import run, failure
from import_window import choose


def smoke():
    from languages import INDEX, SETTINGS, LABELS
    assert INDEX.size==60 and len(SETTINGS)==10 and len(LABELS)>80
    from support import schema
    from packed import compressor
    from audio import convert, ima
    from audit_fez import unpack_xnb
    import tkinter as tk
    for name in ("art", "gomez", "labels", "levels", "sounds"):
        assert schema(name + ".inc")
    assert tk.Tcl().eval("info patchlevel")
    assert len(compressor()(bytes(65536))) < 65536
    # Synthetic uncompressed LZX block inside the same CAB wrapper as the game.
    p = struct.pack("<HHIII", 0x3000, 0x80, 1, 1, 1) + b"FEZ test"
    x = b"XNBw\x05\x81" + struct.pack("<II", 19+len(p), 8) + b"\xff" + struct.pack(">HH", 8,len(p)) + p
    assert unpack_xnb(x) == b"FEZ test"
    pcm = convert(["-f","s16le","-ar","48000","-ac","2","--","-af","atrim=end=0.1,afade=t=out:st=0:d=0.1",
                   "-ar","24000","-ac","1","-f","s16le"], bytes(48000))
    assert pcm and ima(pcm,1)
    with tempfile.TemporaryDirectory() as tmp:
        sd = Path(tmp) / "SD test"
        path = sd / desktop.DESTINATION
        path.parent.mkdir(parents=True)
        for name in ("Essentials", "Updates", "Other", "Music"):
            (sd / (name+".pak")).touch()
        save = path.parent / "slot1.a"
        save.write_bytes(b"keep")
        launcher = path.parent / "fez.3dsx"
        launcher.write_bytes(b"previous")
        try:
            desktop.install(lambda *_: (_ for _ in ()).throw(OSError("test conversion failure")), sd, path, print)
        except OSError as err:
            assert str(err) == "test conversion failure"
            pass
        assert launcher.read_bytes() == b"previous"
        desktop.install(lambda *_: "OK", sd, path, print)
        assert save.read_bytes() == b"keep"
        for name, digest in desktop.FILES.items():
            assert desktop.hashlib.sha256((sd / name).read_bytes()).hexdigest() == digest


if __name__ == "__main__":
    if sys.argv[1:] == ["--self-test"]:
        try:
            smoke()
        except Exception:
            Path("self-test-error.log").write_text(traceback.format_exc(), encoding="utf-8")
            raise
    else:
        sys.exit(choose(run, failure, desktop))
