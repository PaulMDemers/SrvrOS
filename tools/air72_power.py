"""Compare matched connected idle windows. No network identities or payloads."""
import argparse
from pathlib import Path
import re

FIELDS = ("phase adaptive samples us energy_us uj polls packets beacons ticks idle switches active_mhz "
          "core_c3plus_bp pkg_c2_bp pkg_c3_bp").split()
PARK_ROW = re.compile(r"air72-park: phase=([0-3]) apic=2 tsc=(\d{1,20}) c3=(\d{1,20}) "
                      r"attempts=(\d{1,7}),(\d{1,7}),(\d{1,7})")


def verify_park(log, rows):
    from hardware_ap_owner import _parse_owner
    owner = _parse_owner(log, 0x306d4)
    lines = [line for line in log.splitlines() if line.startswith("air72-park:")]
    if (not owner or owner["mode"] != "native" or len(lines) != 5 or
            lines[-1] != "air72-park: mode=native edges=8 config=1032 complete=1"):
        raise ValueError("Missing native secondary CPU retirement or incomplete comparison")
    for i, row in enumerate(rows):
        match = PARK_ROW.fullmatch(lines[i])
        if not match:
            raise ValueError("Missing secondary core counter window")
        phase, tsc, core, *attempts = map(int, match.groups())
        # The reference Air has a 2.2 GHz invariant TSC. Compare the
        # independent APIC 2 bracket to the controller's elapsed time.
        if (phase != i or core > tsc or not 2150*row["us"] <= tsc <= 2250*row["us"] or
                any(n > 1000000 or bool(n) != bool(row["park_c3"]) for n in attempts)):
            raise ValueError(f"Inconsistent secondary core window {i}")
        row.update(peer_tsc=tsc, peer_c3=core, attempts=attempts, peer_c3_bp=core*10000//tsc)


def compare(log, *, park=False):
    policy = "park_c3" if park else "adaptive"
    fields = [policy if k == "adaptive" else k for k in FIELDS]
    pattern = re.compile("air72-power: " + " ".join(k + r"=([0-9]{1,20})" for k in fields))
    lines = [line for line in log.splitlines() if line.startswith("air72-power:")]
    if len(lines) != 5 or lines[-1] != "air72-power: windows=4 invalid=0":
        raise ValueError("Incomplete connected power comparison")
    rows = []
    for index, line in enumerate(lines[:-1]):
        match = pattern.fullmatch(line)
        if not match:
            raise ValueError("Invalid connected power counters")
        row = dict(zip(fields, map(int, match.groups())))
        if (row["phase"] != index or row[policy] != int(index in (1, 2)) or
                row["samples"] != 25 or not 20000000 <= row["energy_us"] <= 37500000 or
                abs(row["us"] - row["energy_us"]) > 300000 or
                not 0 < row["active_mhz"] <= 6000 or
                not 0 < row["uj"] <= row["energy_us"] * 100 or
                not 0 < row["polls"] <= row["switches"] or
                not 0 <= row["idle"] <= row["ticks"] or not row["ticks"] or
                row["core_c3plus_bp"] > 10000 or row["pkg_c2_bp"] + row["pkg_c3_bp"] > 10000):
            raise ValueError(f"Inconsistent connected power window {index}")
        rows.append(row)
    if park:
        verify_park(log, rows)
    # Compare total joules over total measured time. Preserve each window
    # and traffic counts so a workload change or warmup trend stays visible.
    def summary(pair):
        def total(field):
            return sum(row[field] for row in pair)
        result = dict(package_mw=round(total("uj") * 1000 / total("energy_us")),
                    polls_per_s=round(total("polls") * 1e6 / total("us"), 2),
                    switches_per_s=round(total("switches") * 1e6 / total("us"), 2),
                    packets=total("packets"), beacons=total("beacons"))
        if park:
            result["peer_c3_bp"] = total("peer_c3")*10000//total("peer_tsc")
        return result
    return {"baseline": summary([rows[0], rows[3]]), policy: summary(rows[1:3]), "windows": rows}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--park", action="store_true")
    args = parser.parse_args()
    result = compare(args.log.read_text(errors="replace"), park=args.park)
    for mode, counters in result.items():
        print(mode, counters)
