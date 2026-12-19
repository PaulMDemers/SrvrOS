"""Check Pro11,2 battery key metadata against the read-only SMC contract."""
import argparse
import json
from pathlib import Path
import re

KEYS = (("ACIN", "flag"), ("BBIN", "flag"), ("B0AC", "si16"),
        ("B0AV", "ui16"), ("B0RM", "ui16"), ("B0FC", "ui16"), ("BRSC", "ui16"))


def analyze(text):
    rows = re.findall(r"^pro112-smc-info: (.*)$", text, re.M)
    if len(rows) != len(KEYS):
        raise ValueError("Missing or duplicate battery descriptors")
    flags = {}
    for index, ((key, kind), row) in enumerate(zip(KEYS, rows), 1):
        size = 1 if kind == "flag" else 2
        match = re.fullmatch(rf"key={key} size={size} type=(0x[0-9a-fA-F]+) "
                             rf"flags=(0x[0-9a-fA-F]+) match=1 fans={index}", row)
        if not match or int(match[1], 16) != int.from_bytes(kind.encode(), "big"):
            raise ValueError(f"Unexpected descriptor for {key}: {row}")
        flags[key] = int(match[2], 16)
        if not 128 <= flags[key] <= 255:
            raise ValueError(f"Unreadable {key}")
    end, = re.findall(r"^pro112-smc-end: (.*)$", text, re.M)
    match = re.fullmatch(r"count=7 mask=127 fans=(\d+) failures=0", end)
    if not match or int(match[1]) < 8:
        raise ValueError("Missing clean post-inspection fan sample")
    pairs = int(match[1])
    status, = re.findall(r"^smc: state=3 .*?$", text, re.M)
    if (" fans=2 " not in status or
            f" samples={pairs} transactions={4 + 2*pairs + 7} failures=0 error=0 " not in status):
        raise ValueError("Unexpected fan service transaction count or failure")
    (left, right), = re.findall(rf"^smc-fans: fan0_millirpm=(\d+) fan1_millirpm=(\d+) "
                             rf"flags=1 sample_us=\d+ samples={pairs}$", text, re.M)
    if not re.search(r"^pro112-unified: .* stopped=1$", text, re.M):
        raise ValueError("Missing SMC handback")
    return dict(flags=flags, fan_pairs=pairs, final_millirpm=[int(left), int(right)])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    print(json.dumps(analyze(parser.parse_args().log.read_text()), indent=2))
