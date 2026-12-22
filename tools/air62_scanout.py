"""Decode one bounded Air6,2 observation. Nothing here authorizes a flip."""
import argparse
import json
from pathlib import Path
import re

HEADER = "width height pitch physical bytes pages kind reads samples"
ROW = "us frame bios driver kvm debug conf ddi htotal vtotal vblank source control stride linear surface offset live"


def fields(names):
    return "".join(fr" {name}=(?P<{name}>[0-9a-f]{{16}})" for name in names.split())


BACKING = ("gc base end table top tile arb fence enabled passes maps words checks extra "
           "us0 us1 first present stolen contiguous occupied0 occupied1 free ram")
OUTCOMES = ("skipped|scratch|layout|clock|bridge|reservation|endpoint|arb|fences|table|timeout|"
            "front|tiling|occupied|ram|candidate")


def backing_summary(line, report):
    match = re.fullmatch("backing result=(" + OUTCOMES + ")" + fields(BACKING) + " ownership=0", line)
    if not match:
        raise ValueError("Malformed backing observation")
    b = {key: int(value, 16) for key, value in match.groupdict().items()}
    outcome = match[1]
    if ((report["result"] == "sampled") == (outcome == "skipped")
            or b["passes"] > 2 or b["maps"] > 1032 or b["words"] > 1048964
            or b["checks"] > 36 or b["extra"] > 904):
        raise ValueError("Inconsistent backing observation")
    if outcome != "candidate":
        report["review"].append(outcome)
    else:
        h = report["framebuffer"]
        r = report["rows"][0]
        gc, base, end, table, top = (b[k] for k in ("gc", "base", "end", "table", "top"))
        gms = (gc >> 3) & 31
        ram = b["ram"]
        chunk = 8 << 20
        if (report["review"] or h["physical"] != 0xa0000000 or h["kind"] != 7 or h["pitch"] != 6144
                or r["control"] != 0xd8004400 or r["ddi"] != 0x82200000 or r["conf"] != 0xc0000018
                or r["htotal"] != 0x063f059f or r["vtotal"] != 0x039d0383 or r["vblank"] != r["vtotal"]
                or [r[k] for k in ("bios", "driver", "kvm", "debug")] != [0xc0000000] + [0x40000000]*3
                or (b["passes"], b["maps"], b["words"], b["checks"], b["extra"]) != (2, 1032, 1048964, 36, 904)
                or not all(0 < b[k] <= 2000000 for k in ("us0", "us1"))
                or gc > 65535 or (gc >> 8) & 3 != 2 or not 1 <= gms <= 16
                or (base | table | top) & 0xfffff or end != base + (gms << 25)
                or max(end, table + 0x200000) > top or top > 0xa0000000
                or (base < table + 0x200000 and table < end)
                or b["first"] & 4095 != 1 or not base <= b["first"] - 1 <= end - 1356*4096
                or any(b[k] != 1356 for k in ("present", "stolen", "contiguous"))
                or b["tile"] or b["arb"] & (3 << 13) or b["enabled"] != 1 or b["fence"] != 0x00fff02f00000001
                or b["occupied0"] or b["occupied1"] or b["free"] < 4096
                or not ram or ram % chunk or ram + 2*chunk > min(base, table)):
            raise ValueError("Unsubstantiated double-buffer candidate")
        b["buffer_bytes"] = 1356*4096
        b["ggtt_offsets"] = [0x14000000, 0x14800000]
        b["ram_candidates"] = [ram, ram + chunk]
    report["backing"] = dict(b, result=outcome, ownership=False)
    return report


REGION = "start end zero invalid front stolen external same tail slot page0 linear repeated longest flags"
BOUNDS = (0, 65536, 81920, 83968, 86016, 262144, 524288)
REGIONS = ("aperture", "managed_low", "slot0", "slot1", "managed_high", "upper")
TILE_PAGES = 1356
STEP = 2048


def ggtt_summary(lines, report):
    """Describe zero spans without authorizing either a bind or a change of ownership."""
    b = report["backing"]
    if b["passes"] != 2:
        if lines != ["ggtt incomplete"] or b["result"] in ("candidate", "occupied", "ram", "front", "tiling"):
            raise ValueError("Missing or premature GGTT survey")
        return {"complete": False, "ownership": False}
    if (len(lines) != 8 or b["result"] not in ("candidate", "occupied", "ram", "front", "tiling")
            or (b["maps"], b["words"], b["checks"], b["extra"]) != (1032, 1048964, 36, 904)
            or not all(0 < b[k] <= 2000000 for k in ("us0", "us1"))):
        raise ValueError("Incomplete GGTT comparison")
    runs = re.fullmatch(r"zero-runs ((?:[0-9a-f]{10}){0,386})", lines[-1])
    if not runs:
        raise ValueError("Malformed zero intervals")
    spans = []
    for start, end in re.findall(r"(.{5})(.{5})", runs[1]):
        lo, hi = int(start, 16), int(end, 16)
        if hi > BOUNDS[-1] or hi - lo < TILE_PAGES or (spans and lo <= spans[-1][1]):
            raise ValueError("Invalid or overlapping zero intervals")
        spans.append((lo, hi))

    regions = {}
    for i, name in enumerate(REGIONS):
        match = re.fullmatch("region" + fields(REGION), lines[i])
        if not match:
            raise ValueError("Malformed GGTT region")
        r = {key: int(value, 16) for key, value in match.groupdict().items()}
        lo, hi = BOUNDS[i:i+2]
        size = hi-lo
        used = size-r["zero"]
        valid = used-r["invalid"]
        overlaps = [min(end, hi)-max(start, lo) for start, end in spans if start < hi and end > lo]
        longest = max(overlaps, default=0)
        if (r["start"] != lo or r["end"] != hi or r["flags"] & ~0x80f
                or valid != sum(r[k] for k in ("front", "stolen", "external"))
                or any(r[k] > used for k in ("same", "slot", "tail", "repeated"))
                or r["page0"] > used or r["linear"] > valid
                or r["linear"] + r["repeated"] > min(size-1, used)
                or sum(overlaps) > r["zero"] or not longest <= r["longest"] <= r["zero"]
                or bool(r["longest"]) != bool(r["zero"])
                or (r["longest"] >= TILE_PAGES and r["longest"] != longest)
                or (i in (2, 3) and used != b["occupied" + str(i-2)])):
            raise ValueError("Inconsistent GGTT region " + name)
        regions[name] = r

    if b["result"] in ("candidate", "occupied", "ram"):
        if (bool(b["occupied0"] or b["occupied1"]) != (b["result"] == "occupied")
                or regions["aperture"]["front"] < TILE_PAGES or regions["aperture"]["page0"] < 1
                or any(b[k] != TILE_PAGES for k in ("present", "contiguous", "stolen"))
                or any(r["page0"] > r["front"] for r in regions.values())
                or (spans and spans[0][0] < TILE_PAGES)):
            raise ValueError("GGTT summary disagrees with backing")

    # Check every 8 MiB slot independently against the kernel occupancy map.
    mask = re.fullmatch("occupied" + fields("a b c d"), lines[6])
    if not mask:
        raise ValueError("Missing GGTT occupancy map")
    occupied = sum(int(word, 16) << (64*i) for i, word in enumerate(mask.groups()))
    vacant = [j for j in range(256) if not (occupied >> j) & 1]
    from_runs = [j for lo, hi in spans for j in range((lo+STEP-1)//STEP, hi//STEP)]
    if any((40+i in vacant) != (b[f"occupied{i}"] == 0) for i in range(2)):
        raise ValueError("GGTT slot occupancy mismatch")
    if vacant != from_runs:
        raise ValueError("GGTT vacancy mismatch")
    # Restrict the search results to the managed range above the CPU aperture.
    # Exclude the two original slots even if one has become empty.
    alternatives = [j*STEP*4096 for j in vacant if 32 <= j < 128 and j not in (40, 41)]
    return dict(complete=True, ownership=False, regions=regions, zero_page_intervals=spans,
                vacant_8mib_count=len(vacant), alternative_offsets=alternatives)


def parse(data, release, require_backing=False, require_ggtt=False):
    if data.startswith(b"air62-scanout-v3 "):
        if len(data) >= 12288:
            raise ValueError("Oversized GGTT report")
        lines = data.decode("ascii").split("\n")
        if len(lines) < 5 or lines[-2:] != ["end", ""]:
            raise ValueError("Truncated GGTT report")
        boundary = next((i+1 for i, line in enumerate(lines) if line.startswith("backing ")), 0)
        if not boundary:
            raise ValueError("Missing backing observation")
        lines[0] = lines[0].replace("air62-scanout-v3 ", "air62-scanout-v2 ", 1)
        report = parse("\n".join(lines[:boundary]+lines[-2:]).encode("ascii"), release, True)
        report["ggtt"] = ggtt_summary(lines[boundary:-2], report)
        return report
    if require_ggtt:
        raise ValueError("Expected Air6,2 GGTT survey")
    if len(data) >= 4096 or not re.fullmatch("[0-9a-f]{16}", release):
        raise ValueError("Invalid report size or release")
    lines = data.decode("ascii").split("\n")
    if lines[0].startswith("air62-scanout-v2 "):
        if len(lines) < 4:
            raise ValueError("Missing backing data")
        lines[0] = lines[0].replace("air62-scanout-v2 ", "air62-scanout-v1 ", 1)
        backing = lines.pop(-3)
        return backing_summary(backing, parse("\n".join(lines).encode("ascii"), release))
    if require_backing:
        raise ValueError("Expected Air6,2 backing report")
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
    parser.add_argument("--require-backing", action="store_true")
    parser.add_argument("--require-ggtt", action="store_true")
    args = parser.parse_args()
    with args.report.open("rb") as stream:
        print(json.dumps(parse(stream.read(12288), args.release, args.require_backing, args.require_ggtt), indent=2))
