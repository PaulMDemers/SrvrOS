"""Decode one Air6,2 Desktop Diagnostics snapshot. Never infer a safe shutdown here."""
import argparse
import json
from pathlib import Path
import re

OBSERVATIONS = "scroll input display redraw power sensors audio jack files".split()
COUNTERS = ("seconds samples missing cpu_updates fan_updates cpu_c peak_c fan_rpm warnings "
            "ac_cycle frames resized left right up down").split()


def decode(data):
    if len(data) > 2048 or not data.endswith(b"\n"):
        raise ValueError("Invalid or truncated snapshot")
    lines = data.decode("ascii").splitlines()
    keys = COUNTERS + ["ssd"] + ["operator." + k for k in OBSERVATIONS]
    if lines[0] != "Air62 Desktop Diagnostics v1" or len(lines) != len(keys)+1:
        raise ValueError("Unexpected diagnostics format")
    values = {}
    for key, line in zip(keys, lines[1:]):
        name, sep, value = line.partition("=")
        if not sep or name != key:
            raise ValueError(f"Expected {key}")
        if key in COUNTERS:
            if not re.fullmatch(r"-?[0-9]{1,10}", value):
                raise ValueError(f"Invalid counter {key}")
            value = int(value)
            if not (-1 if key in ("cpu_c", "fan_rpm") else 0) <= value < 2**32:
                raise ValueError(f"Invalid counter {key}")
        elif key == "ssd":
            if value not in ("inactive", "read-only"):
                raise ValueError("Unexpected SSD mount")
        elif value not in ("pending", "pass", "fail", "skip"):
            raise ValueError(f"Unexpected observation {key}")
        values[key] = value
    if (not values["samples"] or values["ac_cycle"] > 3 or values["resized"] > 1
            or values["peak_c"] < values["cpu_c"] or any(values[k] > values["samples"]
            for k in ("missing", "warnings", "cpu_updates", "fan_updates"))):
        raise ValueError("Inconsistent counters")
    review = [key for key in keys if key.startswith("operator.") and values[key] != "pass"]
    if values["ac_cycle"] != 3:
        review.append("AC cycle incomplete")
    if values["seconds"] < 30 or min(values["cpu_updates"], values["fan_updates"]) < 2:
        review.append("insufficient sampling")
    if values["missing"] or values["warnings"] or min(values["cpu_c"], values["fan_rpm"]) < 0:
        review.append("review sensor readings")
    for key in ("left", "right", "up", "down", "resized", "frames"):
        if not values[key]:
            review.append("no " + key)
    return dict(snapshot=values, review=review)


def summarize(before, after, workspace, ssd, receipt):
    """Bind newly saved documents and reports to an already verified daily receipt."""
    if (ssd.get("status") != "PASS" or ssd.get("mounted") is not False or ssd.get("replay") is not False
            or ssd["launches"] != ssd["exits"] or ssd["launches"] < 2
            or not ssd["desktop_bytes"] or not ssd["console_bytes"]
            or receipt != f"srvros-work/air62-ssd-browse-{ssd['release']}.log"
            or receipt in before or receipt not in after):
        raise ValueError("Missing verified daily SSD session")
    changed = sorted(path for path in before.keys() | after.keys() if before.get(path) != after.get(path))
    reports = {}
    unexpected = []
    document = "srvros-work/Documents/M3.txt"
    for path in changed:
        if path in (receipt, ".srvros/meta"):
            continue
        if path not in before and path == document:
            continue
        if path not in before and re.fullmatch(r"srvros-work/Air62-[0-9]+-[0-9]+\.txt", path):
            with (workspace / path).open("rb") as stream:
                reports[path] = decode(stream.read(2049))
        else:
            unexpected.append(path)
    review = []
    if ssd["smart"]["status"] != "ok":
        review.append("Review SMART status")
    if not reports:
        review.append("No new Diagnostics report")
    if not any(r["snapshot"]["ssd"] == "read-only" for r in reports.values()):
        review.append("No snapshot with read-only SSD")
    if document in before or not after.get(document, {}).get("size"):
        review.append("Missing new nonempty M3.txt")
    if unexpected:
        review.append("Review workspace changes")
    for path, report in reports.items():
        review.extend(f"{path}: {reason}" for reason in report["review"])
    return dict(release=ssd["release"], storage_status=ssd["status"], launches=ssd["launches"],
                exits=ssd["exits"], console_bytes=ssd["console_bytes"], desktop_bytes=ssd["desktop_bytes"],
                smart=ssd["smart"]["status"], reads=ssd["performance"]["reads"],
                snapshots=reports, unexpected=unexpected, review=review)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("snapshot", type=Path)
    args = parser.parse_args()
    with args.snapshot.open("rb") as stream:
        print(json.dumps(decode(stream.read(2049)), indent=2))
