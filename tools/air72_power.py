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


def verify_gpu_policy(log):
    changes = [s for s in log.splitlines() if s.startswith("intel-idle-change:")]
    engines = [s for s in log.splitlines() if s.startswith("intel-idle-engine:")]
    if len(changes) != 1 or not re.fullmatch(
            r"intel-idle-change: v=1 captured=31 attempted=31 verified=31 persisted=0 returned=0 "
            r"apply_end=[1-9]\d* restore_begin=0 restore_end=0 closed=0", changes[0]):
        raise ValueError("Missing boot idle policy")
    if len(engines) != 5:
        raise ValueError("Missing engine configuration")
    for n, line in enumerate(engines):
        if not re.fullmatch(rf"intel-idle-engine: v=1 n={n} saved=0x0*40 applied=0x0*a "
                            r"at_return=0(?:x0+)? restored=0(?:x0+)?", line):
            raise ValueError("Unexpected engine configuration")


def verify_home(log):
    """Check a single interactive Air7,2 session with the regular scheduler."""
    verify_gpu_policy(log)
    if re.search(r"^(?:air72-(?:guard|park|power|rc6|idle)|ap-owner):", log, re.M):
        raise ValueError("Unexpected diagnostic session")

    def fields(tag):
        rows = [s for s in log.splitlines() if s.startswith(tag + ":")]
        if len(rows) != 1:
            raise ValueError("Missing or duplicate " + tag)
        pairs = [part.split("=", 1) for part in rows[0].split()[1:]]
        values = {k: int(v, 0) for k, v in pairs}
        if len(values) != len(pairs) or any(v < 0 for v in values.values()):
            raise ValueError("Invalid " + tag)
        return values

    desk = fields("intel-desktop")
    frames, tiles = desk.get("frames", 0), desk.get("tiles", 0)
    if (frames < 3 or not 2*1356 <= tiles <= 1356*frames or
            desk != dict(v=1, step=9, sessions=1, frames=frames, retired=frames+1,
                         tiles=tiles, stores=5936, invalidations=2, front=2,
                         bound=0, active=0, fault=0, released=1)):
        raise ValueError("Incomplete Air7,2 desktop handback")
    pace = fields("intel-desktop-pace")
    if (pace.get("polling") != 0 or pace.get("fallback") != 0 or
            pace.get("slow", 0) < 2 or pace.get("fast", 0) < 1 or
            pace["fast"] + pace["slow"] != frames+1):
        raise ValueError("Incomplete paced presentation")
    motion = fields("desktop-motion")
    if not all(0 < motion.get(k, 0) <= frames for k in ("cursor_frames", "drag_frames")):
        raise ValueError("Missing interactive window movement")
    return dict(frames=frames, drag_frames=motion["drag_frames"], retired=frames+1)


def rc6_residency(ticks, duration):
    # Distinct clocks can disagree near full residency. Keep the nominal
    # ratio for diagnosis without reporting an impossible percentage.
    nominal = ticks*12800//duration
    return dict(rc6_nominal_bp=nominal, rc6_bp=nominal if ticks*128 <= duration*100 else None)


def verify_rc6(log, rows):
    verify_gpu_policy(log)
    lines = [s for s in log.splitlines() if s.startswith("air72-rc6:")]
    if len(lines) != 9 or lines[-1] != "air72-rc6: installed=1 verified=31 edges=8":
        raise ValueError("Missing GPU measurement")
    previous = 0
    for edge, line in enumerate(lines[:-1]):
        m = re.fullmatch(r"air72-rc6: edge=(\d) before=(\d{1,20}) after=(\d{1,20}) ticks=(\d{1,10}) ack=0", line)
        if not m:
            raise ValueError("Invalid RC6 sample")
        i, before, after, ticks = map(int, m.groups())
        if i != edge or before <= previous or not 0 <= after-before <= 1000 or ticks >= 0xffffffff:
            raise ValueError("Invalid RC6 counter or timing")
        previous = after
        if edge % 2 == 0:
            begin, counter = before, ticks
            continue
        row = rows[edge//2]
        duration = after-begin
        delta = (ticks-counter) & 0xffffffff
        # Broadwell nominal 1.28 us per tick. Preserve wrap, reject resets
        # and physically inconsistent spans even when the endpoints look valid.
        if abs(duration-row["us"]) > 100000 or delta*1280 > duration*1010:
            raise ValueError("Inconsistent GPU residency")
        row.update(rc6_us=duration, rc6_ticks=delta, **rc6_residency(delta, duration))


def compare(log, *, park=False, idle=False, rc6=False):
    idle = idle or rc6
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
    if rc6:
        verify_rc6(log, rows)
    elif any(s.startswith("air72-rc6:") for s in log.splitlines()):
        raise ValueError("GPU comparison requires RC6 verification")
    # Compare total joules over total measured time. Preserve each window
    # and traffic counts so a workload change or warmup trend stays visible.
    def summary(pair):
        def total(field):
            return sum(row[field] for row in pair)
        result = dict(package_mw=round(total("uj") * 1000 / total("energy_us")),
                    polls_per_s=round(total("polls") * 1e6 / total("us"), 2),
                    switches_per_s=round(total("switches") * 1e6 / total("us"), 2),
                    packets=total("packets"), beacons=total("beacons"))
        if rc6:
            result.update(rc6_residency(total("rc6_ticks"), total("rc6_us")))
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
    mode.add_argument("--rc6", action="store_true")
    mode.add_argument("--home", action="store_true", help="verify interactive desktop graphics and handback")
    args = parser.parse_args()
    log = args.log.read_text(errors="replace")
    result = {"home": verify_home(log)} if args.home else compare(log, park=args.park, idle=args.idle, rc6=args.rc6)
    for mode, counters in result.items():
        print(mode, counters)
