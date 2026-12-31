"""Check Pro11,2 battery key metadata against the read-only SMC contract."""
import argparse
import json
from pathlib import Path
import re

KEYS = (("ACIN", "flag"), ("BBIN", "flag"), ("B0AC", "si16"),
        ("B0AV", "ui16"), ("B0RM", "ui16"), ("B0FC", "ui16"), ("BRSC", "ui16"))


def desktop_summary(text, pairs):
    end, = re.findall(r"^pro112-power-end: (.*)$", text, re.M)
    match = re.fullmatch(r"phase=3 samples=(\d+) rejected=(\d+) reads=(\d+) ac=(\d+) dc=(\d+) "
                         r"partial=([0-7]) fan_half=([01]) state=4", end)
    if not match:
        raise ValueError("Incomplete source cycle or shutdown")
    attempts, rejected, reads, ac, dc, partial, half = map(int, match.groups())
    if not (reads == ac+dc and ac and dc and pairs in (attempts+7, attempts+8)
            and (not partial or pairs == attempts+8) and (not half or pairs == attempts+7)):
        raise ValueError("Inconsistent desktop or fan counters")
    phase = 0
    last = failures = 0
    for row in re.findall(r"^pro112-power: (.*)$", text, re.M):
        m = re.fullmatch(r"n=(\d+) fans=(\d+) ac0=([01]) present=1 ma=(-?\d+) mv=(\d+) "
                         r"remaining=(\d+) full=(\d+) soc=(\d+) ac1=([01]) us=(\d+) ok=([01]) error=(\d+)", row)
        if not m:
            raise ValueError("Malformed power receipt")
        n, fans, begin, ma, mv, remaining, full, soc, finish, duration, ok, error = map(int, m.groups())
        if not (last < n <= attempts and fans == n+7 and 0 < duration <= 1000000 and
                6000 <= mv <= 16000 and soc <= 100 and 0 < full < 65535 and remaining <= full
                and -32767 <= ma <= 32767):
            raise ValueError("Invalid power sample")
        last = n
        if begin != finish and not ok and error == 2:
            failures += 1
            continue
        if begin != finish or not ok or error:
            raise ValueError("Incoherent battery publication")
        if phase < 3 and begin == (phase != 1):
            phase += 1
    if phase != 3 or failures != rejected:
        raise ValueError("Source cycle or rejected samples unverified")
    return dict(attempts=attempts, rejected=rejected, ac_reads=ac, battery_reads=dc,
                transactions=8*attempts+partial+half)


def analyze(text, *, values=False, desktop=False):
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
    samples = []
    if values:
        rows = re.findall(r"^pro112-power: (.*)$", text, re.M)
        if len(rows) != 3 or pairs < 11:
            raise ValueError("Need three complete samples and a subsequent fan pair")
        for n, row in enumerate(rows, 1):
            match = re.fullmatch(
                rf"n={n} fans={7+n} ac0=1 present=1 ma=(-?\d+) mv=(\d+) remaining=(\d+) "
                r"full=(\d+) soc=(\d+) ac1=1 us=(\d+) ok=1 error=0", row)
            if not match:
                raise ValueError(f"Rejected or incomplete AC sample: {row}")
            ma, mv, remaining, full, soc, duration = map(int, match.groups())
            if not (-32767 <= ma <= 32767 and 6000 <= mv <= 16000 and
                    remaining <= full < 65535 and full and soc <= 100 and 0 < duration <= 1000000):
                raise ValueError("Out-of-range battery sample")
            samples.append(dict(current_ua=ma*1000, voltage_uv=mv*1000, charge_now=remaining*1000,
                                charge_full=full*1000, capacity=soc, duration_us=duration))
    extra = desktop_summary(text, pairs) if desktop else None
    power_ops = extra["transactions"] if desktop else 8*len(samples)
    # Standard Home adds one LKSB descriptor read. Brightness writes
    # are counted separately from the worker's completed read transactions.
    keylight = re.findall(r"^pro112-keylight: (.*)$", text, re.M)
    if keylight:
        if not desktop or len(keylight) != 1 or not re.fullmatch(
                r"checked=1 match=[01] flags=0x[0-9a-fA-F]+ first=[01] up=\d+ down=\d+ slider=\d+ "
                r"peak=\d+ level=0 auto_off=[01] errors=0", keylight[0]):
            raise ValueError("Unexpected keyboard light receipt")
    status, = re.findall(r"^smc: state=3 .*?$", text, re.M)
    if (" fans=2 " not in status or
            f" samples={pairs} transactions={4 + 2*pairs + 7 + power_ops + len(keylight)} failures=0 error=0 " not in status):
        raise ValueError("Unexpected fan service transaction count or failure")
    (left, right), = re.findall(rf"^smc-fans: fan0_millirpm=(\d+) fan1_millirpm=(\d+) "
                             rf"flags=1 sample_us=\d+ samples={pairs}$", text, re.M)
    if not re.search(r"^pro112-unified: .* stopped=1$", text, re.M):
        raise ValueError("Missing SMC handback")
    result = dict(flags=flags, fan_pairs=pairs, final_millirpm=[int(left), int(right)])
    if values:
        result["samples"] = samples
    if desktop:
        result["desktop"] = extra
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--values", action="store_true")
    mode.add_argument("--desktop", action="store_true")
    args = parser.parse_args()
    print(json.dumps(analyze(args.log.read_text(), values=args.values, desktop=args.desktop), indent=2))
