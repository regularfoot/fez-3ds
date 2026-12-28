"""Package an offline importer from the pinned public launcher files only."""
from pathlib import Path
import hashlib
import importlib.metadata
import os
import platform
import shutil
import subprocess
import sys
import zipfile
from desktop import FILES
from package import SCHEMAS, VERSION

root = Path(__file__).resolve().parents[1]
work = Path.cwd()
mac = sys.platform == "darwin"
exe = "" if mac else ".exe"
name = "FEZ-Importer"
arch = "macOS-" + platform.machine() if mac else "Windows-x64"
out = work / "bundle"
out.mkdir(exist_ok=True)
source = work / "ffmpeg-7.1.3"
assets = work / "assets"
args = [sys.executable, "-m", "PyInstaller", "--clean", "--noconfirm", "--windowed",
        "--onedir", "--name", name, "--add-binary", str(source / ("ffmpeg"+exe))+":bin"]
for rel, digest in FILES.items():
    path = assets / Path(rel).name
    if rel.endswith(".3dsx"):
        with zipfile.ZipFile(assets / f"fez-3ds-v{VERSION}.zip") as z:
            path.write_bytes(z.read(rel))
    if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
        raise ValueError(f"Unexpected launcher: {path}")
    args += ["--add-data", str(path)+":payload"]
for stem in SCHEMAS:
    args += ["--add-data", str(root / "source" / (stem+".inc"))+":source"]
subprocess.run(args + [str(root/"tools/standalone.py")], check=True)
app = work / "dist" / (name+".app" if mac else name)
binary = app / ("Contents/MacOS/"+name if mac else name+exe)
if mac:
    subprocess.run(["codesign","--force","--deep","--sign","-",str(app)],check=True)
    subprocess.run(["codesign","--verify","--deep","--strict",str(app)],check=True)
result = subprocess.run([str(binary),"--self-test"],timeout=120)
if result.returncode:
    if Path("self-test-error.log").exists():
        print(Path("self-test-error.log").read_text(encoding="utf-8"))
    result.check_returncode()
print("Self-test OK",arch,flush=True)
target = out / app.name
if not target.exists():
    shutil.copytree(app, target, symlinks=True)
else:
    raise ValueError("Build in an empty bundle directory")
licenses = out / "Licenses"
licenses.mkdir()
for package in ("lz4","pyinstaller"):
    dist = importlib.metadata.distribution(package)
    for f in dist.files:
        if f.name.lower().startswith(("license","copying")):
            shutil.copyfile(dist.locate_file(f), licenses/(package+"-"+f.name))
for pattern in ("**/tk8.*/license.terms","**/tcl8.*/license.terms"):
    for path in Path(sys.base_prefix).glob(pattern):
        shutil.copyfile(path, licenses/(path.parent.name+".txt"))
for base in (Path(sys.base_prefix),Path(os.__file__).parent):
    for f in ("LICENSE.txt","LICENSE"):
        if (base/f).is_file():
            shutil.copyfile(base/f,licenses/"Python.txt")
shutil.copyfile(source/"COPYING.LGPLv2.1",licenses/"FFmpeg-LGPL.txt")
shutil.copyfile(work/"ffmpeg-7.1.3.tar.xz",licenses/"ffmpeg-7.1.3.tar.xz")
shutil.copyfile(root/"tools/importer_ffmpeg.sh",licenses/"importer_ffmpeg.sh")
shutil.copyfile(root/"NOTICE.md",out/"NOTICE.md")
(out/"README.txt").write_text(f"""FEZ³DS {VERSION} — Offline installer
Extract the entire ZIP. Open FEZ-Importer. Choose your own FEZ 1.12 installation
and the SD card root. Back up saves first. Review the folders and click Install.
For all ten languages, select both the English and Russian editions of FEZ.
Put the second edition in the optional third field. Reimport even if you
already use 1.0.3. For Homebrew Launcher, the importer updates the 3DSX.
For HOME Menu, install the new /cias/FEZ-Mini.cia with FBI.
Select Language in Game Settings and press B to save.
Windows 10/11 x64 requires system tar.exe with CAB support. macOS uses /usr/bin/bsdtar.
No separate Python, FFmpeg or 3DS SDK installation is required.
The app is not notarized or signed by a verified publisher.
FFmpeg 7.1.3 is an unmodified separate executable under LGPL 2.1 or later.
Its source and build script are in Licenses. Windows builds use MSYS2 UCRT64
with --extra-ldflags=-static. Python, Tcl/Tk, PyInstaller and LZ4 are bundled.

Распакуйте весь архив и запустите FEZ-Importer. Выберите установленную FEZ 1.12
и корень SD-карты. Сохраните резервную копию сейвов. Проверьте пути и нажмите
Install. Запускайте игру через Homebrew Launcher или установите FEZ-Mini.cia
из папки cias через FBI. Для выбора языка повторите импорт, даже если у вас
уже установлена 1.0.3. Для всех десяти языков укажите русскую и английскую
версии FEZ в первом и третьем полях. В настройках игры выберите язык
и нажмите B для сохранения. Игра и игровые ресурсы в архив не входят.
""",encoding="utf-8")
archive = work/f"{name}-{VERSION}-{arch}.zip"
if mac:
    subprocess.run(["ditto","-c","-k","--norsrc",str(out),str(archive)],check=True)
else:
    shutil.make_archive(str(archive)[:-4],"zip",out)
print(archive,hashlib.sha256(archive.read_bytes()).hexdigest())
