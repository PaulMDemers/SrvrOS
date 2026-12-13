"""Audit J113 sheet 63 using Poppler word positions, independent of firmware code."""
import hashlib
from pathlib import Path
import re
import subprocess
import sys
from xml.etree import ElementTree

J113 = "78423473663ef9202c2329c4d8fa1fd2eece9647c89d4556f9371b330a48dc36"
DQS = bytes.fromhex("01000302050406070100030205040706")


def extract(sheet, channel, signal, size):
    # The left column is ordered by package pin index. Rows with no '='
    # alias repeat the CPU net name, e.g. B DQS3 on the upper chip (sheet 23).
    rows = []
    for word in sheet.iter():
        match = re.fullmatch(rf"(=?)MEM_{channel}_{signal}<(\d+)>", word.text or "")
        if match:
            rows.append((round(float(word.get("yMin")), 1), float(word.get("xMin")),
                         match[1], int(match[2])))
    rows.sort()
    if len(rows) != size*2:
        raise ValueError(f"missing pins on {channel} {signal}")
    mapping = {}
    for pad, (left, right) in enumerate(zip(rows[::2], rows[1::2])):
        if (left[0] != right[0] or right[1] - left[1] < 100 or right[2] or
                left[3] != (pad if left[2] else right[3])):
            raise ValueError(f"ambiguous row {channel} {signal} {pad}")
        mapping[right[3]] = pad
    if sorted(mapping) != list(range(size)):
        raise ValueError(f"non-bijective {channel} {signal} mapping")
    return [mapping[i] for i in range(size)]


def check(path):
    if hashlib.sha256(path.read_bytes()).hexdigest() != J113:
        raise ValueError("expected drawing 051-00385, J113")
    sheet = ElementTree.fromstring(subprocess.check_output(
        ["pdftotext", "-bbox", "-f", "63", "-l", "63", path, "-"]))
    for index, channel in enumerate("AB"):
        bits = extract(sheet, channel, "DQ", 64)
        pos = extract(sheet, channel, "DQS_P", 8)
        neg = extract(sheet, channel, "DQS_N", 8)
        if pos != neg or bytes(pos) != DQS[index*8:index*8+8]:
            raise ValueError(f"strobe mismatch on channel {channel}")
        for bit, pad in enumerate(bits):
            if pos[bit//8] != pad//8:
                raise ValueError(f"strobe mismatch on channel {channel} bit {bit}")
        print(f"J113 channel {channel} CPU to package bytes {pos}, 64 DQ and 16 DQS nets agree")


if __name__ == "__main__":
    check(Path(sys.argv[1]))
