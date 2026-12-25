"""Exercise the actual Sync receiver and Mac sender using local sockets and a fake SD."""
from pathlib import Path
import runpy
import socket
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
sync = runpy.run_path(str(root / "tools/sync/FEZ-Sync.command"))["sync"]
harness = """
#include "sync.cpp"
int main(int, char** argv) {
    Session s{};
    auto* data=static_cast<Byte*>(malloc(Limit));
    if (!data || !recover()) return 2;
    bool ok=syncOnce(atoi(argv[1]),s,data);
    free(data);
    return ok ? 0 : 1;
}
"""

with tempfile.TemporaryDirectory() as work:
    sd = Path(work)
    folder = sd / "3ds/fez-physics"
    folder.mkdir(parents=True)
    (sd / "test.cpp").write_text(harness)
    subprocess.run(["c++", "-std=c++17", "-Itools/sync", str(sd / "test.cpp"),
                    "-x", "c++", "tools/sync/sha256.c", "-o", str(sd / "server")],
                   cwd=root, check=True)
    live = folder / "fez-physics.3dsx"
    backup = folder / "physics.bak"
    backup.write_bytes(b"old")
    (sd / "fez-physics.log").write_bytes(b"report")
    (sd / "private.sav").write_bytes(b"private")

    def exchange(binary, key=bytes(32), corrupt=False):
        client, server = socket.socketpair()
        with client, server:
            client.settimeout(8)
            fd = server.fileno()
            proc = subprocess.Popen([sd / "server", str(fd)], cwd=folder, pass_fds=(fd,))
            server.close()

            class Wire:
                recv = client.recv

                def sendall(self, payload):
                    if corrupt and len(payload) > 1024:
                        payload = payload[:-1] + bytes([payload[-1] ^ 1])
                    client.sendall(payload)

            try:
                sync(Wire(), key, binary, sd / "reports")
            except ConnectionError:
                assert corrupt or key != bytes(32)
            else:
                assert not corrupt and key == bytes(32)
        assert proc.wait(timeout=10) == int(corrupt or key != bytes(32))

    binary = b"3DSX" + bytes(range(256)) * 12000
    exchange(b"")
    assert live.read_bytes() == b"old"
    exchange(binary, key=b"x"*32)
    exchange(binary, corrupt=True)
    assert live.read_bytes() == b"old"
    exchange(binary)
    assert live.read_bytes() == binary and backup.read_bytes() == b"old"
    (sd / "cias").mkdir()
    cia = sd / "cias/FEZ-Physics.cia"
    package = bytearray(0x4000)
    package[:4] = b"  \0\0"
    package[0x3a00:0x3a04] = b"NCCH"
    package[0x3a18:0x3a20] = bytes.fromhex("00433e0f00000400")
    exchange(bytes(package))
    assert cia.read_bytes() == package and live.read_bytes() == binary
    assert (sd / "private.sav").read_bytes() == b"private"
    files = list((sd / "reports").glob("*/*"))
    assert len(files) == 4 and all(f.name=="fez-physics.log" and f.read_bytes()==b"report" for f in files)
    print("OK: reports, authentication, tamper rejection, recovery, update and backup")

    # Run the console writer and the unmodified receiver with both launch orders.
    (sd / "sdmc:").symlink_to(sd, target_is_directory=True)
    (sd / "archive.cpp").write_text("""
#include "physics_reports.hpp"
int main(int argc, char**) { return !fez::reports::archive(argc > 1); }
""")
    subprocess.run(["c++", "-std=c++17", "-Itests", str(sd / "archive.cpp"),
                    "-o", str(sd / "archive")], cwd=root, check=True)
    known = {}
    for i, mode in enumerate(("3dsx", "cia", "3dsx", "3dsx")):
        names = ("fez-physics.log", "fez-render.log", "fez-trials.log")
        known[mode] = {n: f"{i} {mode} {n}\n".encode() for n in names}
        for name, body in known[mode].items():
            (sd / name).write_bytes(body)
        args = ["homebrew"] if mode == "3dsx" else []
        subprocess.run([sd / "archive", *args], cwd=sd, check=True)
        before = set((sd / "reports").iterdir())
        exchange(b"")
        report, = set((sd / "reports").iterdir()) - before
        for launch, expected in known.items():
            directory = report if launch == mode else report / launch
            for name, body in expected.items():
                assert (directory / name).read_bytes() == body
    print("OK: latest 3DSX and CIA reports survive repeated launches")
