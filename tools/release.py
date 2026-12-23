"""Package only the public application, importer, instructions and notices."""
from hashlib import sha256
from pathlib import Path
import sys
import zipfile

from package import ROOT, BUILD, VERSION, archive
sys.path.insert(0, str(ROOT / "tests"))
from check_package import verify


def main():
    verify(BUILD)
    out = ROOT / "dist" / VERSION if VERSION.endswith("-dev") else ROOT / "dist"
    out.mkdir(parents=True, exist_ok=True)
    name = f"fez-3ds-v{VERSION}.zip"
    entries = {
        "3ds/fez/fez.3dsx": (BUILD / "fez.3dsx").read_bytes(),
        "import.pyz": (BUILD / "import.pyz").read_bytes(),
    }
    for path in ("README.md", "README.ru.md", "CHANGELOG.md", "NOTICE.md", "docs/fez-3ds.svg", "docs/testing.md"):
        entries[path] = (ROOT / path).read_bytes()
    target = out / name
    temp = target.with_suffix(".zip.tmp")
    temp.write_bytes(archive(entries))
    with zipfile.ZipFile(temp) as check:
        if check.namelist() != list(entries) or any(
                check.read(key) != data for key, data in entries.items()):
            raise ValueError("Unexpected release archive contents")
    temp.replace(target)
    digest = sha256(target.read_bytes()).hexdigest()
    (out / "SHA256SUMS").write_bytes(f"{digest}  {name}\n".encode("ascii"))
    print(f"{target}\nSHA-256 {digest}")


if __name__ == "__main__":
    main()
