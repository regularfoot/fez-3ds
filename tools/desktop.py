"""Desktop-only install helpers. The ordinary zipapp remains data-only."""
from pathlib import Path
import hashlib
import os
import plistlib
import subprocess
import re
import shutil
import sys
import tempfile

from fez_content import installed
from data_pack import DESTINATION

FILES = {
    "3ds/fez/fez.3dsx": "83426d1cece9d0309fdecb3437ab2a0477d912e2d66cc1f734a1e8e70c79caee",
    "cias/FEZ-Mini.cia": "dc63824048955fcf4cfe089b70c2d7d0cf206ddb9186ca4014718813abf1fb92",
}


def mac_card(drive):
    try:
        info = plistlib.loads(subprocess.check_output(
            ["/usr/sbin/diskutil", "info", "-plist", str(drive)],
            timeout=3, stderr=subprocess.DEVNULL))
    except (OSError, ValueError, subprocess.SubprocessError, plistlib.InvalidFileException):
        return False
    return (info.get("FilesystemType") == "msdos" and info.get("Writable")
            and info.get("RemovableMedia") and info.get("MountPoint") == str(drive))


def discover():
    games = [Path("/Applications/FEZ.app"), Path.home() / "Applications/FEZ.app"]
    libraries = [Path.home() / "Library/Application Support/Steam"]
    if sys.platform == "win32":
        import ctypes
        import winreg
        try:
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam") as key:
                libraries.append(Path(winreg.QueryValueEx(key, "SteamPath")[0]))
        except OSError:
            pass
        for var in ("ProgramFiles(x86)", "ProgramFiles"):
            if os.environ.get(var):
                libraries.append(Path(os.environ[var]) / "Steam")
        drives = [Path(c + ":/") for c in "DEFGHIJKLMNOPQRSTUVWXYZ"
                  if ctypes.windll.kernel32.GetDriveTypeW(c + ":\\") == 2]
    else:
        drives = list(Path("/Volumes").glob("*"))
    for library in list(libraries):
        try:
            config = (library / "steamapps/libraryfolders.vdf").read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        libraries.extend(Path(p.replace("\\\\", "\\")) for p in re.findall(r'"path"\s+"([^"]+)"', config))
    for library in libraries:
        folder = library / "steamapps/common/FEZ"
        games.extend([folder, folder / "FEZ.app"])
    game = ""
    for folder in games:
        try:
            installed(folder)
        except (ValueError, OSError):
            continue
        game = str(folder)
        break
    cards = []
    for drive in drives:
        try:
            if sys.platform == "darwin" and not mac_card(drive):
                continue
            if (drive / "boot.firm").is_file() and (drive / "Nintendo 3DS").is_dir():
                cards.append(str(drive))
        except OSError:
            pass
    return game, cards[0] if len(cards) == 1 else ""


def stage_apps(root, payload, pending):
    for relative, expected in FILES.items():
        dest = root / relative
        source = payload / dest.name
        if dest.is_symlink() or (dest.exists() and not dest.is_file()):
            raise ValueError(f"Unexpected destination: {dest}")
        if dest.parent.resolve() != root.resolve()/Path(relative).parent:
            raise ValueError(f"Unexpected linked folder: {dest.parent}")
        dest.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=dest.parent, delete=False) as out:
            pending.append((Path(out.name), dest))
            with source.open("rb") as src:
                shutil.copyfileobj(src, out)
        if hashlib.sha256(pending[-1][0].read_bytes()).hexdigest() != expected:
            raise ValueError(f"Damaged launcher: {source.name}")


def install(run, game, folder, progress):
    if game is None:
        return run(None, folder, progress)
    root = folder.absolute().parents[2]
    if folder.absolute() != root / DESTINATION:
        raise ValueError("Select the root of your SD card.")
    installed(game.expanduser())
    pending = []
    try:
        stage_apps(root, Path(sys._MEIPASS) / "payload", pending)
        result = run(game, folder, progress)
        for temp, dest in pending:
            temp.replace(dest)
        return result + "\n\nLaunch with Homebrew Launcher or install cias/FEZ-Mini.cia with FBI."
    finally:
        for temp, _ in pending:
            temp.unlink(missing_ok=True)
