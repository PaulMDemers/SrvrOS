"""Decode one bounded Air6,2 observation. Nothing here authorizes a flip."""
import argparse
import json
from pathlib import Path
import re

HEADER = "width height pitch physical bytes pages kind reads samples"
ROW = "us frame bios driver kvm debug conf ddi htotal vtotal vblank source control stride linear surface offset live"


def fields(names):
    return "".join(fr" {name}=(?P<{name}>[0-9a-f]{{16}})" for name in names.split())


def parse(data, release):
    if len(data) >= 4096 or not re.fullmatch("[0-9a-f]{16}", release):
        raise ValueError("Invalid report size or release")
    lines = data.decode("ascii").split("\n")
    header = re.fullmatch(
        rf"air62-scanout-v1 release={release} result=(board|pci|framebuffer|busy|mapping|route|timer|sampled)"
        + fields(HEADER) + " writes=0 retained=0", lines[0])
    if not header or lines[-2:] != ["end", ""]:
        raise ValueError("Wrong release, incomplete or unsafe observation")
    h = {key: int(value, 16) for key, value in header.groupdict().items()}
    result = header[1]
    count = h["samples"]
    if (count > 3 or len(lines) != count + 3 or (count == 3) != (result == "sampled")
            or not count * 25 <= h["reads"] <= min(75, (count + 1) * 25)
            or (result not in ("sampled", "route", "timer") and h["reads"])
            or (result == "timer" and (not count or h["reads"] != count * 25))):
        raise ValueError("Inconsistent sample counts")
    rows, review, rates = [], [], []
    for line in lines[1:-2]:
        match = re.fullmatch("pipe-a" + fields(ROW), line)
        if not match:
            raise ValueError("Invalid pipe sample")
        row = {key: int(value, 16) for key, value in match.groupdict().items()}
        if not row["us"] or any(row[key] > 0xffffffff for key in row if key != "us"):
            raise ValueError("Invalid clock or register width")
        rows.append(row)
    if result != "sampled":
        review.append(result)
    if rows:
        pitch, pa = h["pitch"], h["physical"]
        if not (h["width"] == 1440 and h["height"] == 900 and 5760 <= pitch <= 8192
                and pitch % 64 == 0 and h["bytes"] == pitch * 900 and h["kind"] in (1, 7)
                and h["pages"] == (h["bytes"] + 4095) // 4096 and pa % 4096 == 0
                and 0xa0000000 <= pa <= 0xb0000000 - h["pages"] * 4096):
            raise ValueError("Inconsistent framebuffer")
        r = rows[0]
        if (not all(r[k] & (1 << 30) for k in ("bios", "driver", "kvm", "debug"))
                or r["conf"] >> 30 != 3 or r["ddi"] & 0x80003000 != 0x80000000
                or not r["control"] >> 31):
            review.append("power or route")
        if (r["source"] != (1439 << 16 | 899) or r["stride"] != pitch
                or r["surface"] != pa - 0xa0000000 or r["live"] != r["surface"]
                or r["offset"] or r["linear"]):
            review.append("layout")
        if (r["htotal"] & 65535 != 1439 or r["htotal"] >> 16 <= 1439
                or r["vtotal"] & 65535 != 899 or r["vtotal"] >> 16 <= 899
                or not 899 <= (r["vblank"] & 65535) < r["vblank"] >> 16 <= r["vtotal"] >> 16):
            review.append("timings")
        for key in ROW.split()[2:]:
            if any(other[key] != r[key] for other in rows[1:]):
                review.append("unstable " + key)
        for a, b in zip(rows, rows[1:]):
            dt = b["us"] - a["us"]
            frames = (b["frame"] - a["frame"]) & 0xffffffff
            if not 90000 <= dt <= 250000 or not 40 * dt <= frames * 1000000 <= 80 * dt:
                review.append("frame progression")
            elif dt:
                rates.append(round(frames * 1000000 / dt, 2))
    return dict(release=release, result=result, framebuffer=h, rows=rows,
                estimated_hz=rates, review=review)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=Path)
    parser.add_argument("release")
    args = parser.parse_args()
    with args.report.open("rb") as stream:
        print(json.dumps(parse(stream.read(4096), args.release), indent=2))
