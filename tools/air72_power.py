"""Compare matched connected idle windows. No network identities or payloads."""
import argparse
from pathlib import Path
import re

FIELDS = ("phase adaptive samples us energy_us uj polls packets beacons ticks idle switches active_mhz "
          "core_c3plus_bp pkg_c2_bp pkg_c3_bp").split()
ROW = re.compile("air72-power: " + " ".join(k + r"=([0-9]{1,20})" for k in FIELDS))


def compare(log):
    lines = [line for line in log.splitlines() if line.startswith("air72-power:")]
    if len(lines) != 5 or lines[-1] != "air72-power: windows=4 invalid=0":
        raise ValueError("Incomplete connected power comparison")
    rows = []
    for index, line in enumerate(lines[:-1]):
        match = ROW.fullmatch(line)
        if not match:
            raise ValueError("Invalid connected power counters")
        row = dict(zip(FIELDS, map(int, match.groups())))
        if (row["phase"] != index or row["adaptive"] != int(index in (1, 2)) or
                row["samples"] != 25 or not 20000000 <= row["energy_us"] <= 37500000 or
                abs(row["us"] - row["energy_us"]) > 300000 or
                not 0 < row["active_mhz"] <= 6000 or
                not 0 < row["uj"] <= row["energy_us"] * 100 or
                not 0 < row["polls"] <= row["switches"] or
                not 0 <= row["idle"] <= row["ticks"] or not row["ticks"] or
                row["core_c3plus_bp"] > 10000 or row["pkg_c2_bp"] + row["pkg_c3_bp"] > 10000):
            raise ValueError(f"Inconsistent connected power window {index}")
        rows.append(row)
    # Compare total joules over total measured time. Preserve each window
    # and traffic counts so a workload change or warmup trend stays visible.
    def summary(pair):
        def total(field):
            return sum(row[field] for row in pair)
        return dict(package_mw=round(total("uj") * 1000 / total("energy_us")),
                    polls_per_s=round(total("polls") * 1e6 / total("us"), 2),
                    switches_per_s=round(total("switches") * 1e6 / total("us"), 2),
                    packets=total("packets"), beacons=total("beacons"))
    return dict(baseline=summary([rows[0], rows[3]]), adaptive=summary(rows[1:3]), windows=rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    result = compare(parser.parse_args().log.read_text(errors="replace"))
    for mode, counters in result.items():
        print(mode, counters)
