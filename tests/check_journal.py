"""Read the unmodified slot rotation during a four-cube replay, then compare to the host."""
import argparse
from hashlib import sha256
from pathlib import Path
import struct
import time
import zlib

from check_resume import journal


def sequence(data, suffix):
    if len(data) != 2400 or struct.unpack_from("<I", data, -4)[0] != zlib.crc32(data[:-4]):
        return None  # The guest can be halfway through writing a slot.
    magic, serial, index = struct.unpack_from("<4sII", data)
    assert magic == b"F3S2" and serial > 0 and index == 0
    assert (serial % 2 == 1) == (suffix == "a")
    return serial


def capture(root):
    # A passive observer on the host. A and B alternate, so even saves
    # one tick apart remain readable until the next write to the same file.
    samples = root / "journal"
    samples.mkdir()
    trace = root / "fez-trace.csv"
    latest = {"a": None, "b": None}
    done = False
    while True:
        for suffix in latest:
            try:
                data = (root / "fez-replay" / ("slot1." + suffix)).read_bytes()
            except FileNotFoundError:
                continue
            if latest[suffix] == data:
                continue
            serial = sequence(data, suffix)
            if serial is None:
                continue
            with (samples / f"{serial}.bin").open("xb") as f:
                f.write(data)
            latest[suffix] = data
            print(f"Recorded {serial}", flush=True)
        if done:
            break
        if trace.is_file():
            with trace.open("rb") as f:
                f.seek(max(0, trace.stat().st_size - 512))
                done = b"99999,stable," in f.read()
        time.sleep(0.1)
    events, last = journal(root, 0)
    assert last == 104 and len(list(samples.glob("[0-9]*.bin"))) == len(events)


def verify(root, host, details):
    events, last = journal(root, 0)
    samples = root / "journal"
    # macOS can create ._ sidecars when copying sample sets to FAT.
    assert last == 104 and len(list(samples.glob("[0-9]*.bin"))) == last
    if details:
        print("serial,tick,level,bits,side,sha256")
    for serial, event in enumerate(events, 1):
        suffix = "a" if serial % 2 else "b"
        name = f"{serial}.bin"
        data = (samples / name).read_bytes()
        assert sequence(data, suffix) == serial
        reference = (host / name).read_bytes()
        assert data == reference, f"ARM and host differ at slot write {serial}"
        if serial >= last - 1:
            assert data == (root / "fez-replay" / ("slot1." + suffix)).read_bytes()
        if details:
            fields = struct.unpack_from("<5I5f3I", data, -56)
            print(serial, int(event["frame"]) + 1, fields[1], fields[-3], fields[3],
                  sha256(data).hexdigest(), sep=",")
    if not details:
        print(f"OK: all {last} ARM autosaves match the host byte for byte, {last * 2400} bytes with CRC")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sd", type=Path)
    parser.add_argument("snapshots", type=Path, nargs="?")
    parser.add_argument("--capture", action="store_true", help="start before the replay on an empty test SD")
    parser.add_argument("--details", action="store_true", help="emit CSV with hashes after comparison")
    args = parser.parse_args()
    if args.capture:
        capture(args.sd)
    if args.snapshots:
        verify(args.sd, args.snapshots, args.details)
    elif not args.capture:
        parser.error("Pass either --capture or the path to the host snapshots.")
