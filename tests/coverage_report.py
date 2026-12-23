"""Join the native save ledger and four ARM probes in a local, offline report."""
import argparse
import csv
from datetime import datetime
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import tempfile

import check_atlas
import check_journal
import check_scenes

ROOT = Path(__file__).resolve().parents[1]
FIELDS = ("flags", "bits", "loose", "inside", "antiFlags", "hearts", "maps", "artifacts", "keys", "chests")


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def validate(campaign, host, data, reference=None):
    signature = digest(data/"manifest.f3d")
    facts = {}
    for mode in ("rooms", "gates", "endings", "atlas"):
        sd = campaign/mode/"sdmc"
        meta = json.loads((sd/"campaign.json").read_text())
        assert meta["mode"] == mode and meta["manifest"] == signature, f"{mode}: stale build"
        ref = reference/mode/"sdmc" if reference else None
        if mode == "atlas":
            assert (sd/"fez-test.cfg").read_text().strip() == "world-marks-log"
            for src, dst in (("atlas.log", "atlas.log"), ("atlas.bin", "fez-run.bin"),
                             ("atlas.bin.txt", "fez-run.bin.txt")):
                assert digest(host/src) == digest(sd/dst) == meta[dst], f"{dst}: wrong native route"
            check_atlas.check(host, sd, telemetry_only=True, reference=ref)
        else:
            assert (sd/"fez-test.cfg").read_text().strip() == mode+"-log"
            check_scenes.check(sd, mode, reference=ref)
        render = dict(x.split("=") for x in (sd/"fez-render.log").read_text().split() if "=" in x)
        facts[mode] = int(render["frames"])
    return signature, facts


def ledger(host, data, writes):
    # Rebuild from the actual successful CRC-checked snapshot chain. Avoid using
    # a CSV left over from an older run or a different language.
    with tempfile.TemporaryDirectory() as work:
        path = Path(work)/"collection.csv"
        subprocess.run([host.parent/"collection-test", data, host/"atlas-snapshots",
                        str(writes), path], check=True)
        assert path.read_bytes() == (host/"collection.csv").read_bytes(), "stale item ledger"
        with path.open() as stream:
            return [{k: (v if k == "scene" else int(v)) for k, v in row.items()}
                    for row in csv.DictReader(stream)]


def collect(campaign, host, data):
    signature, probes = validate(campaign, host, data)
    aliases = re.findall(r'^LEVEL\(\w+, (\w+), (\w+), "([^"]+)"\)',
                         (ROOT/"source/levels.inc").read_text(), re.M)
    log = (host/"atlas.log").read_text()
    writes = len(re.findall(r"^Autosave ", log, re.M))
    rows = ledger(host, data, writes)
    assert len(rows) == len(aliases) == 156
    for i, (row, (scene, asset, title)) in enumerate(zip(rows, aliases)):
        assert scene == row["scene"]
        row.update(id=i, asset=asset, title=title, stops=[])
    sd = campaign/"atlas"/"sdmc"
    labels = (sd/"fez-run.bin.txt").read_text().splitlines()
    trace = check_scenes.read(sd)
    for event in trace:
        if event["event"].startswith("stop-"):
            label = labels[int(event["event"][5:])-1]
            rows[int(event["level"])]["stops"].append([int(event["frame"]), label])
    assert sum(len(row["stops"]) for row in rows) == len(labels)
    assert {row["node"] for row in rows if row["node"] >= 0} == set(range(138))
    assert all(row["stops"] for row in rows if row["node"] >= 0)
    totals = {f: sum(row[f] for row in rows) for f in FIELDS}
    totals.update(stops=len(labels), saves=writes,
                  visited=sum(bool(row["stops"]) for row in rows),
                  ticks=struct.unpack_from("<I", (host/"atlas.bin").read_bytes(), 4)[0])
    last = trace[-1]
    totals.update(gold=int(last["gold"]), owls=int(last["owls"]), anti=int(last["anti"]),
                  cubes=int(last["bits"])//8)
    assert totals["bits"]//8 + totals["loose"] + totals["inside"] == totals["cubes"] == 32
    assert totals["anti"] == 32 and totals["gold"] == 138 and totals["visited"] == 153
    return dict(rows=rows, totals=totals, probes=probes, manifest=signature,
                tape=digest(host/"atlas.bin"), recorded=datetime.now().astimezone().isoformat(timespec="minutes"))


def lab_result(run, modes, routes):
    info = json.loads((run/"result.json").read_text())
    assert info["port"] == "fez" and info["status"] == "PASS", f"{run}: FEZ pass required"
    assert info["mode"] in modes, f"{run}: unexpected test type"
    tests = info["tests"]
    assert sorted(t["route"] for t in tests) == sorted(routes), f"{run}: wrong scenario list"
    assert all(t["status"] == "PASS" for t in tests), f"{run}: incomplete run"
    return info


def add_evidence(report, campaign, host, data, journal=None, networks=()):
    if journal:
        info = lab_result(journal, ("journal",), ("atlas",))
        sd = journal/"atlas/sdmc"
        assert (sd/"fez-test.cfg").read_text().strip() == "world-save-log", "expected full journal"
        meta = json.loads((sd/"campaign.json").read_text())
        assert meta["manifest"] == report["manifest"] and meta["fez-run.bin"] == report["tape"]
        assert meta["atlas.log"] == digest(host/"atlas.log") == digest(sd/"atlas.log")
        binary = host.parent/"fez-diagnostics.3dsx"
        if binary.is_file():
            assert info["sha256"] == digest(binary), "diagnostic binary changed"
        check_atlas.check(host, sd, telemetry_only=True)
        count = report["totals"]["saves"]
        check_journal.verify(sd, host/"atlas-snapshots", False, expected=count)
        gpu = dict(s.split("=") for s in (sd/"fez-render.log").read_text().split() if "=" in s)
        report["journal"] = dict(frames=int(gpu["stereo"]), saves=count, build=info["sha256"])
    for run in networks:
        info = lab_result(run, ("wifi", "ARM loopback"), report["probes"])
        client = info.get("client_sha256", "")
        assert re.fullmatch(r"[a-f0-9]{64}", client), "missing ARM client identity"
        assert report.setdefault("client", client) == client, "different ARM clients in network runs"
        _, frames = validate(run, host, data, reference=campaign)
        assert frames == report["probes"], "stereo frame count changed"
        target = "console" if info["mode"] == "wifi" else "loopback"
        assert target not in report, f"duplicate {target} report"
        sound = {}
        for route in frames:
            first = (run/route/"sdmc/fez-audio.txt").read_text().splitlines()[0]
            counters = dict(field.split("=", 1) for field in first.split() if "=" in field)
            assert all(int(counters[k]) == 0 for k in ("setup", "underruns", "dropped", "readErrors", "discarded"))
            assert int(counters["buffers"]) > 0
            sound[route] = {k: int(counters[k]) for k in ("heap", "cached", "fxBytes", "buffers") if k in counters}
        report[target] = dict(routes=len(frames), frames=sum(frames.values()), audio=sound)


def write(out, document):
    out.mkdir(parents=True, exist_ok=True)
    raw = json.dumps(document, ensure_ascii=False, separators=(",", ":"))
    template = Path(__file__).with_suffix(".html").read_text()
    assert template.count("/*REPORT*/") == 1
    (out/"coverage.json").write_text(raw+"\n")
    (out/"index.html").write_text(template.replace("/*REPORT*/", raw.replace("<", r"\u003c")))
    print(out/"index.html")


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Enable assertions to generate a validation report")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--campaign", type=Path, default=ROOT/"build/campaign")
    parser.add_argument("--host", type=Path, default=ROOT/"build/test-objects")
    parser.add_argument("--data", type=Path, default=ROOT/"build/data")
    parser.add_argument("--out", type=Path, default=ROOT/"build/validation")
    parser.add_argument("--journal", type=Path, help="Test Lab full ARM journal directory")
    parser.add_argument("--network", type=Path, action="append", default=[],
                        help="Test Lab Wi-Fi or ARM loopback run with all four probes")
    args = parser.parse_args()
    document = collect(args.campaign, args.host, args.data)
    add_evidence(document, args.campaign, args.host, args.data, args.journal, args.network)
    write(args.out, document)
