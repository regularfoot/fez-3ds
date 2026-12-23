"""Resource schemas and external tools used by the desktop converter."""
from functools import lru_cache
import os
from pathlib import Path
import shutil
import sys
import zipfile


def schema(name):
    if getattr(sys, "frozen", False):
        return (Path(sys._MEIPASS) / "source" / name).read_text(encoding="utf-8")
    # The release is a single zipapp. The checkout uses exactly the same files.
    archive = getattr(__loader__, "archive", None)
    if archive:
        with zipfile.ZipFile(archive) as app:
            return app.read("source/" + name).decode("utf-8")
    return (Path(__file__).resolve().parents[1] / "source" / name).read_text(encoding="utf-8")


@lru_cache(maxsize=None)
def program(name):
    if getattr(sys, "frozen", False):
        if name == "bsdtar":
            path = Path(os.environ["SystemRoot"]) / "System32/tar.exe" if sys.platform == "win32" else Path("/usr/bin/bsdtar")
        elif name == "ffmpeg":
            path = Path(sys._MEIPASS) / "bin" / ("ffmpeg.exe" if sys.platform == "win32" else "ffmpeg")
        else:
            raise ValueError(name)
        if not path.is_file():
            raise ValueError(f"Missing component: {path}")
        return str(path)
    candidates = [name]
    if sys.platform == "win32" and name == "bsdtar":
        candidates.append("tar.exe")
    search = os.environ.get("PATH", os.defpath)
    if sys.platform == "darwin":
        search += ":/opt/homebrew/bin:/usr/local/bin"
    for candidate in candidates:
        path = shutil.which(candidate, path=search)
        if path:
            return str(Path(path).absolute())
    raise ValueError(f"{name} is missing. Install it and make sure it is on PATH.")
