"""Read the unmodified slot rotation during a controller replay, then compare to the host."""
import argparse
from hashlib import sha256
from pathlib import Path
import time
from save_record import FOUR_WRITES, record, valid_record

from check_resume import journal


def sequence(data, suffix):
    if not valid_record(data):
        return None  # The guest can be halfway through writing a slot.
    serial, index, _ = record(data)
    assert index == 0
    assert (serial % 2 == 1) == (suffix == "a")
    return serial


def capture(root, expected=FOUR_WRITES):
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
                tail = f.read()
                done = b"\n99999,stable," in tail
                if b"\n99999,input-error," in tail or b"\n99999,buffer-error," in tail:
                    raise RuntimeError("3DS diagnostic replay failed")
        time.sleep(0.02)
    events, last = journal(root, 0, four=expected == FOUR_WRITES)
    assert last == expected and len(list(samples.glob("[0-9]*.bin"))) == len(events)


def verify(root, host, details, expected=FOUR_WRITES):
    events, last = journal(root, 0, four=expected == FOUR_WRITES)
    samples = root / "journal"
    # macOS can create ._ sidecars when copying sample sets to FAT.
    assert last == expected and len(list(samples.glob("[0-9]*.bin"))) == last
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
            _, _, fields = record(data)
            print(serial, int(event["frame"]) + 1, fields[1], fields[-3], fields[3],
                  sha256(data).hexdigest(), sep=",")
    if not details:
        print(f"OK: all {last} ARM autosaves match the host byte for byte, {last * len(data)} bytes with CRC")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sd", type=Path)
    parser.add_argument("snapshots", type=Path, nargs="?")
    parser.add_argument("--capture", action="store_true", help="start before the replay on an empty test SD")
    parser.add_argument("--details", action="store_true", help="emit CSV with hashes after comparison")
    parser.add_argument("--writes", type=int, default=FOUR_WRITES,
                        help="expected saves from a longer host run")
    args = parser.parse_args()
    if args.capture:
        capture(args.sd, args.writes)
    if args.snapshots:
        verify(args.sd, args.snapshots, args.details, args.writes)
    elif not args.capture:
        parser.error("Pass either --capture or the path to the host snapshots.")
