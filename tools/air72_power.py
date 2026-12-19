"""Compare matched connected idle windows. No network identities or payloads."""
import argparse
from pathlib import Path
import re

FIELDS = ("phase adaptive samples us energy_us uj polls packets beacons ticks idle switches active_mhz "
          "core_c3plus_bp pkg_c2_bp pkg_c3_bp").split()
PARK_ROW = re.compile(r"air72-park: phase=([0-3]) apic=2 tsc=(\d{1,20}) c3=(\d{1,20}) "
                      r"attempts=(\d{1,7}),(\d{1,7}),(\d{1,7})")


def verify_idle(log, rows):
    guards = [s for s in log.splitlines() if s.startswith("air72-guard:")]
    lines = [s for s in log.splitlines() if s.startswith("air72-idle:")]
    guard = re.compile(r"air72-guard: mode=native dry_us=(\d+) rounds=64 peak_us=(\d+) "
                       r"total_us=(\d+) early=(\d+) fired=0 passed=1")
    if len(guards) != 1 or len(lines) != 4 or not (match := guard.fullmatch(guards[0])):
        raise ValueError("Incomplete boot processor wake evidence")
    dry, peak, total, early = map(int, match.groups())
    if not 2900 <= dry <= 6000 or not 0 < peak < 16000 or not peak <= total <= peak*64 or early > 16:
        raise ValueError("Invalid timer wake proof")
    for i, (line, row) in enumerate(zip(lines, rows)):
        match = re.fullmatch(r"air72-idle: phase=(\d+) hlt=(\d+) attempts=(\d+) pending=(\d+) "
                             r"total_us=(\d+) peak_us=(\d+)", line)
        if not match:
            raise ValueError("Missing idle window")
        phase, hlt, attempts, pending, total, peak = map(int, match.groups())
        if row["boot_c3"]:
            valid = (1000 <= pending <= attempts <= 8192 and 0 < peak <= 20000 and
                     peak <= total <= min(row["us"]+100000, attempts*peak) and
                     pending <= row["ticks"]+2)
        else:
            valid = hlt >= 1000 and not (attempts or pending or total or peak)
        if phase != i or not valid:
            raise ValueError(f"Inconsistent boot core window {i}")
        row.update(hlt=hlt, boot_attempts=attempts, pending=pending, wait_us=total, peak_us=peak)


def verify_park(log, rows, idle):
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
                any(n > 1000000 or bool(n) != (idle or bool(row["park_c3"])) for n in attempts)):
            raise ValueError(f"Inconsistent secondary core window {i}")
        row.update(peer_tsc=tsc, peer_c3=core, attempts=attempts, peer_c3_bp=core*10000//tsc)


def compare(log, *, park=False, idle=False):
    if idle and park:
        raise ValueError("Select one comparison")
    policy = "boot_c3" if idle else "park_c3" if park else "adaptive"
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
    if park or idle:
        verify_park(log, rows, idle)
    if idle:
        verify_idle(log, rows)
    # Compare total joules over total measured time. Preserve each window
    # and traffic counts so a workload change or warmup trend stays visible.
    def summary(pair):
        def total(field):
            return sum(row[field] for row in pair)
        result = dict(package_mw=round(total("uj") * 1000 / total("energy_us")),
                    polls_per_s=round(total("polls") * 1e6 / total("us"), 2),
                    switches_per_s=round(total("switches") * 1e6 / total("us"), 2),
                    packets=total("packets"), beacons=total("beacons"))
        if idle:
            result.update(boot_c3plus_bp=total("core_c3plus_bp")//2,
                          pkg_c2_bp=total("pkg_c2_bp")//2, pkg_c3_bp=total("pkg_c3_bp")//2,
                          boot_attempts=total("boot_attempts"), timer_pending=total("pending"))
        if park or idle:
            result["peer_c3_bp"] = total("peer_c3")*10000//total("peer_tsc")
        return result
    return {"baseline": summary([rows[0], rows[3]]), policy: summary(rows[1:3]), "windows": rows}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--park", action="store_true")
    mode.add_argument("--idle", action="store_true")
    args = parser.parse_args()
    result = compare(args.log.read_text(errors="replace"), park=args.park, idle=args.idle)
    for mode, counters in result.items():
        print(mode, counters)
