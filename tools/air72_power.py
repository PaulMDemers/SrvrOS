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


def verify_battery_transition(log):
    """Require the SMC worker and desktop to have both observed the AC cycle."""
    def one(tag, pattern):
        lines = [s for s in log.splitlines() if s.startswith(tag + ":")]
        if len(lines) != 1 or not (m := re.fullmatch(tag + ": " + pattern, lines[0])):
            raise ValueError("Missing or invalid " + tag)
        return tuple(map(int, m.groups()))

    ac, battery, attempts, rejected = one("air72-battery",
        r"started=1 stopped=1 ac=(\d+) battery=(\d+) phase=3 attempts=(\d+) rejected=(\d+) error=0 fault=0")
    reads, first, last, changes = one("desktop-battery-source",
        r"reads=(\d+) first_gen=(\d+) last_gen=(\d+) first_ac=1 last_ac=1 changes=(\d+)")
    if (ac+battery+rejected != attempts or not 0 < first < last <= attempts or
            changes < 2 or changes % 2 or changes >= reads or last-first < changes or
            battery < changes//2 or ac <= changes//2):
        raise ValueError("Inconsistent AC cycle or desktop generations")
    return dict(ac_samples=ac, battery_samples=battery, rejected=rejected,
                desktop_reads=reads, source_changes=changes)


def verify_s3_events(rows, inventory, arm):
    """Check the raw mode/enable snapshots independently of the kernel verdict."""
    start = re.fullmatch(
        r"air72-events-start: route=1 pic=(0x[0-9a-f]+) low=(0x[0-9a-f]+) high=(0x[0-9a-f]+) "
        r"control=(0x[0-9a-f]+) fixed=(0x[0-9a-f]+) gpe0=(0x[0-9a-f]+) gpe1=(0x[0-9a-f]+) ec=(0x[0-9a-f]+)", rows[0])
    active = re.fullmatch(
        r"air72-events-active: entered=1 control=(0x[0-9a-f]+) fixed=(0x[0-9a-f]+) "
        r"gpe0=(0x[0-9a-f]+) gpe1=(0x[0-9a-f]+) read=1 open=1 ac=1 ewlo=([01]) "
        r"toggle=1 stable=1 phase=0 error=0", rows[1])
    final = re.fullmatch(
        r"air72-events-final: exited=1 control=(0x[0-9a-f]+) fixed=(0x[0-9a-f]+) "
        r"gpe0=(0x[0-9a-f]+) gpe1=(0x[0-9a-f]+) repair=([01]) route=1 facs_same=1 restored=1", rows[2])
    if not start or not active or not final or rows[3] != "air72-events: tables=1 pass=1 sleep=0":
        raise ValueError("Incomplete Air ACPI event round trip")
    pic, low, high, control, fixed, gpe0, gpe1, ec = (int(x, 0) for x in start.groups())
    sci, enabled, active0, active1, ewlo = (int(x, 0) for x in active.groups())
    legacy, restored, final0, final1, repair = (int(x, 0) for x in final.groups())
    if (inventory["facs"] != 0x8ad06000 or inventory["pm1"] or inventory["lid_status"] or
            inventory["lid_enable"] or inventory["ec_enable"] or control or legacy or sci != 1 or
            pic > 0xffff or not pic & 0x200 or max(low, high) > 0xffffffff or low & 0x15000 != 0x10000 or
            fixed not in (0, 0x100) or enabled not in (0, 0x100) or restored != fixed or
            (repair and (fixed or enabled != 0x100)) or ec > 255 or ec & 0x53 or
            max(gpe0, gpe1) >= 1 << 64 or gpe1 & ((1 << 48) | (1 << 14)) or
            (gpe0, gpe1) != (active0, active1) or (gpe0, gpe1) != (final0, final1)):
        raise ValueError("Inconsistent Air ACPI event snapshots")
    if arm and (pic, low, high, fixed, enabled, gpe0, gpe1, ewlo) != (
            0xffff, 0x10000, 0, 0, 0x100, 0, 0x0004004000000000, 0):
        raise ValueError("Lid arming requires the measured Air rollback profile")
    return dict(acpi_restored=True, fixed_repaired=bool(repair), lid_open=True, ac=True,
                ewlo=ewlo, lid_gpe_restored=True, gpe0=gpe0, gpe1=gpe1)


def verify_s3_workspace(log, usb=(), controller=(), reader=()):
    """Check USB independently, even when the firmware check stops before arming."""
    mounts = [line for line in log.splitlines() if line.startswith((
        "workspace: ready at ", "workspace: unmounted", "air72-s3-usb:", "xhci-sleep",
        "xhci-state", "xhci-reader", "xhci-reset", "workspace-log: durable snapshot=boot.log",
        "workspace-log: snapshot=exit.log"))]
    tickets = [line for line in mounts if line.startswith("air72-s3-usb:")]
    start = re.fullmatch(r"air72-s3-usb: revoked=1 generation=([1-9][0-9]*)", tickets[0]) if len(tickets) == 2 else None
    if not start or int(start[1]) >= (1 << 64) - 1:
        raise ValueError("Missing workspace suspension ticket")
    ready = "workspace: ready at /work/srvros-work"
    recovery = [*controller[:1], usb[0], *reader, *controller[1:], usb[1]] if usb else []
    expected = [ready, "workspace-log: durable snapshot=boot.log", "workspace: unmounted; USB writes disabled",
                tickets[0], *recovery, ready, f"air72-s3-usb: held=1 reopened=1 generation={start[1]}",
                "workspace-log: snapshot=exit.log"]
    if any(" monotonic_us=" not in line for line in mounts if line.startswith("workspace-log:")) or [
            line.split(" monotonic_us=", 1)[0] if line.startswith("workspace-log:") else line
            for line in mounts] != expected:
        raise ValueError("USB recovery checkpoints or workspace generation changed")
    return int(start[1])


def _arm_success(cycle):
    return (f"air72-arm: cycle={cycle} ready=1 wrote=1 checked=1 paired=1 "
            "cleared=1 retry=0 restored=1 poisoned=0 pass=1")


def verify_s3_arm(log, rows, generation):
    if len(rows) != 12:
        raise ValueError("Missing or duplicate wake arming records")
    for cycle in (1, 2):
        if rows[5+cycle] != _arm_success(cycle):
            raise ValueError("Failed or out-of-order lid arming cycle")
    if not (rows[0].startswith("air72-s3-usb: revoked=") and rows[-1].startswith("air72-s3-usb: held=") and
            log.index(rows[0]) < log.index(rows[6]) < log.index(rows[7]) <
            log.rfind("workspace: ready at /work/srvros-work")):
        raise ValueError("Arming outside workspace suspension")
    return dict(arm_cycles=2, workspace_generation=generation, reopened=True)


def verify_workspace_link(log):
    """Bind the early storage record to the matching checked Air root port."""
    media = [line for line in log.splitlines() if line.startswith("xhci-media")]
    if len(media) != 1:
        raise ValueError("Missing or duplicate workspace link")
    match = re.fullmatch(r"xhci-media: port=(1|2|12|13) speed=([34]) packet=(512|1024)/\3", media[0])
    if not match:
        raise ValueError("Malformed workspace link")
    port, speed, packet = map(int, match.groups())
    if (speed, packet) != ((3, 512) if port <= 2 else (4, 1024)):
        raise ValueError("Workspace protocol and port disagree")
    prefix = f"xhci: workspace-port={port} "
    checked = [line for line in log.splitlines() if line.startswith(prefix)]
    link = re.fullmatch(r"xhci: workspace-port=\d+ discovered=(0x[0-9a-f]+) checked=(0x[0-9a-f]+) ready=1",
                        checked[0]) if len(checked) == 1 else None
    mount = log.find("workspace: ready at /work/srvros-work")
    if not link or not log.index(checked[0]) < log.index(media[0]) < mount:
        raise ValueError("Missing early workspace port check")
    discovered, live = (int(value, 16) for value in link.groups())
    # Require an enabled, powered U0 link. Only SuperSpeed discovery
    # can consume inherited warm/port reset completion flags.
    reset_changes = (1 << 19 | 1 << 21) if speed == 4 else 0
    port_mask = 0x80be3fff  # Warm reset, changes except PLC, speed and link bits.
    if (max(discovered, live) > 0xffffffff or (live & port_mask) != (speed << 10 | 0x203) or
            (discovered & ~reset_changes) != live):
        raise ValueError("Inconsistent workspace port state")
    return dict(workspace_port=port, workspace_speed_id=speed, bulk_packet_bytes=packet)


def verify_irq_rehearsal(log, lines, before, after):
    if len(lines) != 8 or not log.index(before) < log.index(lines[0]) < log.index(lines[-1]) < log.index(after):
        raise ValueError("Missing or misplaced interrupt rehearsal")
    fields, *lines = lines
    observed = {"gnvs": False}
    if fields != "air72-fields: gnvs=0":
        sample = re.fullmatch(
            r"air72-fields: gnvs=1 osys=(0x[0-9a-f]+) p80d=(0x[0-9a-f]+) lids=(\d+) pwrs=(\d+) "
            r"tcnt=(\d+) igdm=([01]) clid=(0x[0-9a-f]+)", fields)
        if not sample:
            raise ValueError("Invalid firmware observation")
        values = tuple(int(v, 0) for v in sample.groups())
        if any(v >= 1 << bits for v, bits in zip(values, (16, 32, 8, 8, 8, 1, 32))) or (not values[5] and values[6]):
            raise ValueError("Inconsistent firmware observation")
        observed = dict(zip(("osys", "p80d", "lids", "pwrs", "tcnt", "igdm", "clid"), values), gnvs=True)
        if not observed["igdm"]:
            observed.pop("clid")
    route = (r" dr6=(0x[0-9a-f]{16}) dr7=(0x[0-9a-f]{16}) pic_mask=0x000000000000ffff"
             r" tpr=0x0000000000000000 lint0=(0x[0-9a-f]{16}) lint1=(0x[0-9a-f]{16}) routing=1")
    states = []
    for pos, phase in ((0, "awake-before"), (2, "awake-paused"), (3, "restored")):
        match = re.fullmatch("s3-interrupts: phase=" + phase + route, lines[pos])
        if not match or int(match[2], 16) & 0x20ff:
            raise ValueError("Invalid interrupt capture")
        states.append(match.groups())
    ticks = re.fullmatch(r"s3-interrupts: timer_delivered=1 ticks=([1-9][0-9]*)", lines[5])
    if (len(set(states)) != 1 or not ticks or int(ticks[1]) < 2 or
            lines[1] != "s3-irq: parked=1 ready=1 stopped=1" or
            lines[4] != "s3-interrupts: pic_restored=1 lapic_restored=1 timer_restored=1 debug_restored=1" or
            lines[6] != "s3-irq: unparked=1 pass=1 sleep=0"):
        raise ValueError("Failed interrupt or timer restoration")
    return dict(timer_ticks=int(ticks[1]), interrupts_restored=True, firmware_fields=observed)


AIR_STEPS = ("Stopping USB", "Checking memory and PCI", "Preparing wake sources", "Parking the timer",
             "Checking the wake vector", "Restoring wake sources", "Restarting the timer", "Rebuilding USB",
             "Reopening workspace")


def check_window_stop(log):
    stops = [row for row in log.splitlines() if row.startswith("air72-window-stop")]
    if not stops:
        return
    pattern = (r"air72-window-stop: fn=[01245] offset=0x[0-9a-f]{16} "
               r"reason=(?:count|identity|unstable|command|changed|invalid|ranges) "
               r"first=0x[0-9a-f]{16} last=0x[0-9a-f]{16} sleep=0")
    if len(stops) != 1 or not re.fullmatch(pattern, stops[0]):
        raise ValueError("Malformed or repeated Air bridge refusal")
    raise ValueError("Refused before S3. " + stops[0])


def _reader_policy(lines):
    indexes = [i for i, line in enumerate(lines) if line.startswith("air72-reader")]
    version = next((v for v in (4, 3) if f"air72-signal: pci-detail={v}" in lines), 2)
    if not indexes:
        if version >= 3:
            raise ValueError("Air PCI signal marker requires reader policy")
        return 0
    i = indexes[0]
    if len(indexes) != 1 or lines[i:i+3] != [
            "air72-reader-policy: port=14 csc=1" + (" prc=1" if version >= 3 else ""),
            f"air72-signal: pci-detail={version}",
            "air72-entry: reset=1 signal=1 attended=1 revision=47 sleep=0"]:
        raise ValueError("Invalid or misplaced Air reader policy")
    return version


WITHDRAW_POLICY = "air72-withdraw-policy: roots=0x4040"


def _withdraw_policy(lines, version):
    markers = [i for i, row in enumerate(lines) if row.startswith("air72-withdraw-policy")]
    if not markers:
        return False
    i = markers[0]
    if (version != 4 or len(markers) != 1 or lines[i:i+2] !=
            [WITHDRAW_POLICY, "air72-reader-policy: port=14 csc=1 prc=1"]):
        raise ValueError("Invalid Air PCI withdrawal policy")
    return True


def verify_entry_start(log):
    """Verify pre-entry evidence independently of any post-wake report."""
    check_window_stop(log)
    lines = log.splitlines()
    rows = [s for s in lines if s.startswith("air72-entry")]
    pattern = r"air72-entry: reset=1 signal=1 attended=1(?: revision=([2-9]|[12][0-9]|3[0-9]|4[0-7]))? sleep=0"
    match = re.fullmatch(pattern, rows[0]) if len(rows) == 1 else None
    if not match:
        raise ValueError("Missing attended Air S3 readiness")
    revision = int(match[1] or 1)
    signal = [i for i, line in enumerate(lines) if line.startswith("air72-signal")]
    marker = re.fullmatch(r"air72-signal: pci-detail=([1234])", lines[signal[0]]) if signal else None
    if signal and (revision != 47 or signal != [lines.index(rows[0]) - 1] or not marker):
        raise ValueError("Invalid or misplaced Air PCI signal marker")
    baseline = [line for line in log.splitlines() if line.startswith("air72-usb-base")]
    if revision >= 10:
        fields = "header hcs1 hcs2 hcs3 hcc db rt".split()
        pattern = "air72-usb-base: match=1" + "".join(f" {key}=0x([0-9a-f]{{16}})" for key in fields)
        caps = re.fullmatch(pattern, baseline[0]) if len(baseline) == 1 else None
        if not caps or not log.find("PHYSICAL S3 TEST") < log.index(baseline[0]) < log.index(rows[0]):
            raise ValueError("Missing or misplaced Air USB register baseline")
        header, hcs1, hcs2, hcs3, hcc, db, rt = words = [int(v, 16) for v in caps.groups()]
        if (max(words) >= 0xffffffff or header >> 16 != 0x100 or header & 3 or (header & 255) < 32
                or hcs1 >> 24 != 15 or hcs1 & 255 != 32 or not 0 < db < 65536 or not 0 < rt < 65536):
            raise ValueError("Unexpected Air USB register baseline")
    elif baseline:
        raise ValueError("Unversioned Air USB register baseline")
    legacy = [line for line in log.splitlines() if line.startswith("air72-usb-legacy")]
    if revision >= 11:
        pattern = r"air72-usb-legacy: offset=0x([0-9a-f]{16}) id=0x([0-9a-f]{16}) owned=1 quiet=1"
        handoff = re.fullmatch(pattern, legacy[0]) if len(legacy) == 1 else None
        if not handoff or not log.index(baseline[0]) < log.index(legacy[0]) < log.index(rows[0]):
            raise ValueError("Missing or misplaced Air USB legacy ownership")
        offset, cap = (int(v, 16) for v in handoff.groups())
        if ((header, hcs1, hcs2, hcc, db, rt) != (0x1000080, 0xf000820, 0x84000054, 0x200077c1, 0x3000, 0x2000)
                or not 0x8000 <= offset <= 0x8ff8 or offset & 3 or cap > 0xffff or cap & 255 != 1 or cap >> 8 == 1):
            raise ValueError("Unexpected Air USB reset baseline")
    elif legacy:
        raise ValueError("Unexpected Air USB legacy ownership")
    ports = [line for line in log.splitlines() if line.startswith("air72-root-bus")]
    if revision >= 13:
        fields = ("route", "command", "io", "mem", "pref")
        if revision >= 15:
            fields += ("pref_base_hi", "pref_limit_hi", "io_hi")
        pattern = "air72-root-bus: fn=([01245])" + "".join(f" {key}=0x([0-9a-f]{{16}})" for key in fields)
        covered = set()
        previous = log.index(legacy[0])
        if len(ports) != 5:
            raise ValueError("Missing or duplicate Air root ports")
        for fn, line in zip("01245", ports):
            port = re.fullmatch(pattern, line)
            if not port or port[1] != fn or not previous < log.index(line) < log.index(rows[0]):
                raise ValueError("Unexpected or misplaced Air root port")
            previous = log.index(line)
            route, command, io, mem, pref, *upper = (int(v, 16) for v in port.groups()[1:])
            if revision == 15 and max(route, mem, pref, *upper) >= 0xffffffff:
                raise ValueError("Invalid Air bridge window")
            if revision >= 16:
                base_hi, limit_hi, io_hi = upper
                closed = pref == 0x1fff1 and limit_hi == 0
                if (io == 0xffff or max(route, mem, pref, limit_hi, io_hi) >= 0xffffffff
                        or base_hi > 0xffffffff or (base_hi == 0xffffffff and not closed)):
                    raise ValueError("Invalid Air bridge window")
            if max(route, mem, pref) > 0xffffffff or command >= 0xffff or io > 0xffff:
                raise ValueError("Invalid Air bridge register")
            route &= 0xffffff  # Preserve the secondary latency timer separately.
            if not route:
                continue
            first, last = (route >> 8) & 255, route >> 16
            buses = range(first, last + 1)
            if route & 255 or not 0 < first <= last or not covered.isdisjoint(buses):
                raise ValueError("Invalid Air root bus route")
            covered.update(buses)
        if not covered.issuperset(range(2, 8)):
            raise ValueError("Incomplete Air root bus coverage")
    elif ports:
        raise ValueError("Unexpected Air root ports")
    nhi = [line for line in log.splitlines() if line.startswith("air72-thunderbolt")]
    if revision >= 17:
        ready = re.fullmatch(r"air72-thunderbolt: switch=0x0{15}7 command=0x0{15}7 "
                             r"polls=([1-9][0-9]{0,2}) ready=1 sleep=0", nhi[0]) if len(nhi)==1 else None
        if not ready or int(ready[1]) > 251 or not previous < log.index(nhi[0]) < log.index(rows[0]):
            raise ValueError("Missing or invalid Thunderbolt readiness")
    elif nhi:
        raise ValueError("Unexpected Thunderbolt readiness")
    command = [line for line in log.splitlines() if line.startswith("air72-command")]
    if revision >= 18:
        mode = " read_only=1" if revision >= 19 else ""
        if revision == 20:
            mode += " workspace=1"
        if revision >= 21:
            mode = " workspace=1 receipt=1"
        if (command != [f"air72-command: direct=1 fresh=1{mode} sleep=0"] or
                not log.index(nhi[0]) < log.index(command[0]) < log.index(rows[0])):
            raise ValueError("Missing or invalid Air USB command preparation")
    elif command:
        raise ValueError("Unexpected Air USB command preparation")
    if any(s in log for s in ("air72-s3:", "air72-step:", "air72-source-stop:", "air72-reset:", "air72-pre-reset",
                              "air72-root-image", "s3-dispatch:", "s3-vector:",
                              "air72-controller:", "air72-notice:", "air72-watch:", "air72-policy: preparation refused",
                              "workspace-log: snapshot=exit.log", "exception:", "deskd: opening")):
        raise ValueError("Unexpected activity during Air S3 startup")
    plan = verify_air_plan(log)
    if not (0 <= log.find("storage: RAM-only mode; AHCI disabled") <
            log.find("Checking sleep resources") < log.index(plan) < log.find("PHYSICAL S3 TEST") <
            log.index(rows[0]) < log.find("workspace-log: snapshot=boot.log ")):
        raise ValueError("Misplaced Air S3 readiness")
    result = dict(**verify_workspace_link(log), pts_delay_us=verify_air_methods(log),
                  revision=revision, ready=True, sleep_verified=False, wake_verified=False)
    if marker:
        result["pci_detail"] = int(marker[1])
    policy = _reader_policy(lines)
    if any(row.startswith("air72-withdraw") and row != WITHDRAW_POLICY for row in lines):
        raise ValueError("Unexpected Air PCI withdrawal at startup")
    if _withdraw_policy(lines, policy):
        result["withdraw_policy"] = True
    if policy:
        result["reader_csc"] = True
        if policy >= 3:
            result["reader_prc"] = True
    return result


def _smc_sample(rows, phase):
    prefix = f"air72-smc-{phase}: "
    records = [r for r in rows if r.startswith(prefix)]
    sample = re.fullmatch(prefix + r"epoch=([1-9]\d*) generation=([1-9]\d*) fan=([1-9]\d*) lid=([1-9]\d*)",
                          records[0]) if len(records) == 1 else None
    if not sample or int(sample[4]) < 2 or any(int(v) >= 1 << 64 for v in sample.groups()):
        raise ValueError("Invalid Air SMC sample at " + phase)
    return rows.index(records[0]), tuple(map(int, sample.groups()))


def _wifi_lease(rows, epoch, lower, upper):
    # The controller emits address and retirement summaries at disconnect.
    addresses = [r for r in rows if r.startswith("air-bcm4360: address_epoch=")]
    leases = [r for r in rows if r.startswith("air-bcm4360: lease_epoch=")]
    if (len(addresses) != 1 or len(leases) != 1 or
            not lower < rows.index(addresses[0]) < rows.index(leases[0]) < upper):
        raise ValueError(f"Missing or conflicting DHCP and radio retirement for lease {epoch}")
    # DHCP receives are counted in bootstrap_rx (delivered). The packet
    # worker can stay idle for the rest of a fully configured connection.
    address = re.fullmatch(f"air-bcm4360: address_epoch={epoch} " +
                           r"discover=([1-9]\d*) offer=1 request=([1-9]\d*) ack=1 delivered=(\d+) end=1 elapsed_us=\d+",
                           addresses[0])
    lease = re.fullmatch(f"air-bcm4360: lease_epoch={epoch} " +
                         r"worker=1 cleared=1 scrubbed=1 erased=1 tx=([1-9]\d*) rx=\d+ syn=\d+ fin=\d+ unmaps=[1-9]\d*",
                         leases[0])
    if not address or int(address[3]) < 2:
        raise ValueError(f"Incomplete DHCP exchange for lease {epoch}")
    if not lease or int(lease[1]) < int(address[1]) + int(address[2]):
        raise ValueError(f"Invalid radio retirement for lease {epoch}")


def verify_wake_receipt(startup, report, session):
    """The parked receipt alone cannot prove normal task dispatch."""
    header = startup.decode(errors="replace")
    entry = verify_entry_start(header)
    revision = entry["revision"]
    if not 21 <= revision <= 47 or not report.startswith(startup):
        raise ValueError("Wake receipt does not continue this boot")
    directory = f"workspace-log: directory=/work/srvros-work/Logs/{session} periodic_seconds=10"
    if (not re.fullmatch(r"session-[0-9a-f]{16}-[0-9a-f]{2}", session) or
            [row for row in header.splitlines() if row.startswith("workspace-log: directory=")] != [directory] or
            header.count("workspace-log: snapshot=boot.log ") != 1 or not startup.endswith(b"\n") or
            "air72-wake:" in header or "s3-receipt:" in header):
        raise ValueError("Wrong wake receipt session")
    return _wake_cycle(startup, report, session, entry, 1)


# Ordered exactly as the Air root inventory, excluding the host bridge,
# xHCI and LPC. No downstream function can be a root repair target.
AIR_ROOT_BDF = {
    1: "00:02.0", 2: "00:03.0", 4: "00:15.0", 5: "00:15.4", 6: "00:16.0", 7: "00:1b.0",
    8: "00:1c.0", 9: "00:1c.1", 10: "00:1c.2", 11: "00:1c.4", 12: "00:1c.5",
    14: "00:1f.3", 15: "00:1f.6",
}


def _root_images(rows, required):
    positions = [i for i, row in enumerate(rows) if row.startswith("air72-root-image")]
    if not required:
        if positions:
            raise ValueError("Unexpected Air PCI root image")
        return None
    # These are the original firmware values recorded before withdrawing
    # permissions. The later air72-resume-device data has already changed.
    samples = [i for i, row in enumerate(rows) if row.startswith("air72-pre-reset")]
    if len(samples) != 1 or positions != list(range(samples[0] - len(AIR_ROOT_BDF), samples[0])):
        raise ValueError("Missing or misplaced Air PCI root image")
    images = []
    word = r"0x([0-9a-f]{16})"
    for index, pos in zip(AIR_ROOT_BDF, positions):
        bridge = 8 <= index <= 12
        pattern = (f"air72-root-image: index={index} parked={word} live={word} words=" +
                   ",".join([word] * (9 if bridge else 6)))
        match = re.fullmatch(pattern, rows[pos])
        if not match:
            raise ValueError("Malformed or misordered Air PCI root image")
        parked, live, *words = (int(value, 16) for value in match.groups())
        # Bridge word 3 excludes secondary status. The upper prefetch
        # base (word 6) alone can legitimately read as all ones.
        if (max(parked, live) >= 0xffff or (bridge and words[3] >= 0xffff) or
                any(v > 0xffffffff or (v == 0xffffffff and not (bridge and k == 6))
                    for k, v in enumerate(words))):
            raise ValueError("Invalid Air PCI root image register")
        images.append(dict(index=index, parked=parked, live=live, words=words))
    return images


def _withdrawal(rows, required, images=None, first=None):
    positions = [i for i, row in enumerate(rows) if row.startswith("air72-withdraw")]
    if not required:
        if positions:
            raise ValueError("Unexpected Air PCI withdrawal")
        return None
    following = "air72-root-image:" if images is not None else "air72-pre-reset:"
    names = ("verified", "repeated", "mei", "smbus")
    pattern = "air72-withdraw:" + "".join(f" {name}=0x([0-9a-f]{{16}})" for name in names)
    match = re.fullmatch(pattern, rows[positions[0]]) if len(positions) == 1 else None
    if not match or positions[0]+1 != next((i for i, row in enumerate(rows) if row.startswith(following)), None):
        raise ValueError("Missing or misplaced Air PCI withdrawal")
    verified, repeated, mei, smbus = values = tuple(int(v, 16) for v in match.groups())
    if verified & ~0x4040 or repeated & ~verified or max(mei, smbus) >= 0xffffffff:
        raise ValueError("Invalid Air PCI withdrawal mask or BAR")
    result = dict(zip(names, values))
    if images is not None:
        # A verified bit binds the cached BAR to the exact first firmware image.
        by_index = {item["index"]: item for item in images}
        if (repeated or
                (verified & 0x40 and (mei != 0xc161b104 or by_index[6] != dict(
                    index=6, parked=6, live=6, words=[0xfed1b004, 0, 0, 0, 0, 0]))) or
                (verified & 0x4000 and (smbus != 0xc161b004 or by_index[14] != dict(
                    index=14, parked=3, live=1, words=[4, 0, 0, 0, 0xefa1, 0])))):
            raise ValueError("Air PCI withdrawal disagrees with first firmware image")
    elif first is None or any(result[key] != first[key] for key in ("verified", "mei", "smbus")):
        raise ValueError("Air PCI withdrawal baseline changed")
    return result


def _pre_reset(rows, version):
    samples = [i for i, line in enumerate(rows) if line.startswith("air72-pre-reset")]
    if version not in (3, 4):
        if samples:
            raise ValueError("Unexpected Air pre-reset sample")
        return None
    sample = re.fullmatch(r"air72-pre-reset: power=0x([0-9a-f]{16}) reader=0x([0-9a-f]{16}) stable=([01])",
                          rows[samples[0]]) if len(samples) == 1 else None
    if not sample or [i for i, line in enumerate(rows) if line.startswith("air72-reset")] != [samples[0]+1]:
        raise ValueError("Missing or misplaced Air pre-reset sample")
    # This is raw PORTSC after firmware wake, independent of the parked link.
    power, reader, stable = int(sample[1], 16), int(sample[2], 16), sample[3] == "1"
    if power > 31 or reader > 0xffffffff or (stable and reader == 0xffffffff):
        raise ValueError("Invalid Air pre-reset sample")
    return dict(power=power, reader=reader, stable=stable)


def _wake_cycle(startup, report, session, entry, cycle, first_withdrawal=None):
    revision = entry["revision"]
    repeat = cycle == 2
    if not report.startswith(startup):
        raise ValueError("Wake receipt lost its source checkpoint")
    body = report[len(startup):].decode(errors="replace")
    rows = body.splitlines()
    expected = f"s3-receipt: startup_bytes={len(startup)} parked=1 inspected=1 reopened=1"
    wake = [row for row in rows if row.startswith("air72-wake:")]
    match = re.fullmatch(f"air72-wake: revision={revision} " r"pm1=(0x[0-9a-f]{16}) lid=(0x[0-9a-f]{16}) "
                         r"context=1 vector_retired=1 timer=1 usb=1 workspace=1", wake[0]) if len(wake)==1 else None
    if (not match or not body.endswith(expected+"\n") or body.count("s3-receipt:") != 1 or
            "air72-source-stop:" in body or "workspace-log: snapshot=" in body or
            "air72-entry:" in body or "air72-signal:" in body or (not repeat and "air72-reader" in body)):
        raise ValueError("Missing or conflicting Air wake evidence")
    pm1, lid = (int(value, 16) for value in match.groups())
    if not (pm1 < 0xffff and pm1 & 0x8100 == 0x8100 and lid < 0xff and not lid & 1):
        raise ValueError("Missing fresh power-button wake status")
    steps = [f"air72-step: {i} {label}" for i, label in enumerate(AIR_STEPS[:5], 1)]
    order = ["workspace: unmounted; USB writes disabled", steps[0],
             "xhci-sleep: idle=1 halted=1 master_off=1 stopped=3 u3=1", *steps[1:],
             wake[0], "workspace: ready at /work/srvros-work", expected]
    if ([row for row in rows if row.startswith("air72-step:")] != steps or
            [row for row in rows if row in order] != order):
        raise ValueError("Invalid park, wake or workspace ordering")
    if revision >= 24:
        owners = [r for r in rows if r.startswith("air72-home-park:")]
        claim = re.fullmatch(r"air72-home-park: pid=([1-9]\d*) frozen=1", owners[0]) if len(owners)==1 else None
        display = [r for r in rows if r.startswith("air72-display-park:")]
        if (not claim or display != [f"air72-display-park: pid={claim[1]} owner=1 disk=1 blank=1 retained=1"]
                or not rows.index(owners[0]) < rows.index(order[0]) < rows.index(display[0]) < rows.index(steps[0])):
            raise ValueError("Missing or inconsistent Home display lease before USB halt")
    if revision >= 36:
        parked = [r for r in rows if r.startswith("air72-audio-park:")]
        if (parked != ["air72-audio-park: quiet=1"] or
                not rows.index(owners[0]) < rows.index(parked[0]) < rows.index(order[0])):
            raise ValueError("Missing audio fence before USB park")
    if revision >= 37:
        held_at, _ = _smc_sample(rows, "park")
        if (not rows.index(owners[0]) < held_at < rows.index(parked[0]) or
                any(r.startswith("air72-smc-fresh:") for r in rows)):
            raise ValueError("Misordered Air SMC hold")
    if revision >= 38:
        # deskd caches SRV_LIGHT_ACTIVE before it starts processing input.
        profile = "air72-home: services=1 hotplug=0 smc=1"
        keys = "air72-hotkeys: panel=1 keyboard=1 volume=1"
        setup = [r for r in rows if r.startswith(("air72-home:", "air72-hotkeys:"))]
        if setup != ([] if repeat else [profile, keys]) or (not repeat and rows.index(keys) >= rows.index(owners[0])):
            raise ValueError("Missing or late Air Home hotkey setup")
    result = dict(session=session, pm1=hex(pm1), lid=hex(lid), wake_verified=True,
                  workspace_reopened=True, receipt_bytes=len(report))
    resets = [i for i, line in enumerate(rows) if line.startswith("air72-reset")]
    if entry.get("pci_detail") in (2, 3, 4):
        waits = re.fullmatch(r"air72-reset: waits_10ms=(0|[1-9][0-9]{0,3})",
                             rows[resets[0]]) if len(resets) == 1 else None
        if not waits or resets[0] + 1 != rows.index(wake[0]) or int(waits[1]) > (1000 if repeat else 100):
            raise ValueError("Missing or invalid Air xHCI reset wait count")
        result["reset_waits_10ms"] = int(waits[1])
    elif resets:
        raise ValueError("Unexpected Air xHCI reset wait count")
    sample = _pre_reset(rows, entry.get("pci_detail"))
    if sample is not None:
        result["pre_reset"] = sample
    images = _root_images(rows, not repeat and entry.get("pci_detail") == 4)
    if images is not None:
        result["root_images"] = images
    withdrawal = _withdrawal(rows, entry.get("withdraw_policy"), images, first_withdrawal)
    if withdrawal is not None:
        result["withdrawal"] = withdrawal
    if revision >= 44:
        check = "air72-check: sleep requested" + (f" cycle={cycle}" if revision >= 45 else "")
        if ([r for r in rows if r.startswith("air72-check:")] != [check] or
                rows.index(check) >= rows.index(owners[0])):
            raise ValueError("Missing automatic Home sleep request")
        result["workspace_port"] = entry["workspace_port"]
    if revision >= 43:
        levels = [r for r in rows if r.startswith("air72-keyboard-")]
        match = re.fullmatch(r"air72-keyboard-park: level=(-2|0|[1-9]\d{0,2}) dark=1", levels[0]) if len(levels)==1 else None
        if not match or int(match[1]) > 255 or not held_at < rows.index(levels[0]) < rows.index(parked[0]):
            raise ValueError("Missing or inconsistent keyboard light park")
        result["keyboard_level"] = int(match[1])
    if revision >= 39:
        attached = "air72-input-start: keyboard_trackpad=1"
        park = [r for r in rows if r.startswith("air72-input-park:")]
        stopped = re.fullmatch(r"air72-input-park: worker=1 stopped=1 keyboard=(\d+) trackpad=(\d+)",
                               park[0]) if len(park)==1 else None
        if (not stopped or [r for r in rows if r.startswith("air72-input-start:")] != ([] if repeat else [attached])
                or (not repeat and not rows.index(attached) < rows.index(profile))
                or not rows.index(parked[0]) < rows.index(park[0]) < rows.index(order[0])):
            raise ValueError("Missing or misordered Air keyboard and trackpad retirement")
        result["input_before"] = dict(keyboard=int(stopped[1]), trackpad=int(stopped[2]))
    if revision >= 40:
        base = rows.index(check) if revision >= 45 else rows.index(keys)
        linked = f"air72-wifi-sleep: epoch={cycle} connected=1 auto=1"
        fence = f"air72-wifi-park: epoch={cycle} worker_idle=1 dma_idle=1 pool_blank=1"
        if ([r for r in rows if r.startswith(("air72-wifi-", "air72-link:"))] != [linked, fence]
                or not base < rows.index(linked) < rows.index(fence) < rows.index(owners[0])):
            raise ValueError("Air radio did not park before Home")
        if revision >= 41:
            request = f"air72-sleep-request: source=menu epoch={cycle}"
            if ([r for r in rows if r.startswith("air72-sleep-request:")] != [request]
                    or not base < rows.index(request) < rows.index(linked)):
                raise ValueError("Missing or misordered Home Sleep request")
            result["sleep_requested"] = True
        _wifi_lease(rows, cycle, rows.index(linked), rows.index(fence))
        result["wifi_parked"] = True
    if revision >= 42:
        peers = [r for r in rows if r.startswith("xhci-air72:")]
        state = [r for r in rows if r.startswith("xhci-state:")]
        lan = peers == ["xhci-air72: lan_port=12 deferred=1"]
        if repeat:
            rearm = f"air72-rearm: pid={claim[1]} ready=1"
            held = "air72-retained: dma=1 acpi=1 paths=1 usb=1"
            if (peers or state != ["xhci-state: ports=2 stopped=4 saved=1"] or
                    [r for r in rows if r.startswith("air72-retained:")] != [held] or
                    [r for r in rows if r.startswith("air72-rearm:")] != [rearm] or
                    not rows.index(park[0]) < rows.index(held) < rows.index(rearm) < rows.index(order[0]) or
                    not rows.index(steps[0]) < rows.index(state[0]) < rows.index(order[2])):
                raise ValueError("Invalid second USB park or retained ownership")
        elif (not lan and peers != ["xhci-air72: lan_port=0 deferred=0"] or
                lan and entry["workspace_port"] != 13 or
                state != [f"xhci-state: ports={5 if lan else 4} stopped={7 if lan else 6} saved=1"] or
                not rows.index(peers[0]) < rows.index(attached) < rows.index(steps[0]) <
                    rows.index(state[0]) < rows.index(order[2])):
            raise ValueError("Conflicting Air USB topology or endpoint retirement")
        result["ethernet_deferred"] = lan
    if revision >= 30:
        watched = [r for r in rows if r.startswith("air72-watch:")]
        notices = [r for r in rows if r.startswith("air72-notice:")]
        watch = re.fullmatch(r"air72-watch: interrupted=(0|[1-9]|1[0-9]|2[0-5]) code=(0x[0-9a-f]{1,16}) fresh=25",
                             watched[0]) if len(watched) == 1 else None
        controller = "air72-controller: begin=1 gn28=0 gn46=0 ecss=0 sleep=0"
        if not watch or rows.count(controller) != 1 or not (
                rows.index(steps[2]) < rows.index(watched[0]) < rows.index(controller) < rows.index(steps[3])):
            raise ValueError("Missing fresh Air wake-source window")
        sample, code = int(watch[1]), int(watch[2], 16)
        passive = (0, 0x10, 0x40, 0xce, 0xd0)
        if sample:
            if (code not in passive or
                    notices != [f"air72-notice: sample={sample} code={watch[2]}"] or
                    not rows.index(steps[2]) < rows.index(notices[0]) < rows.index(watched[0])):
                raise ValueError("Unexpected Air EC notification")
        elif notices:
            # The retained owner may spend its one query before sampling.
            # Arm 1 must have returned cleanly and all 25 samples must be fresh.
            early = re.fullmatch(r"air72-notice: phase=before-fields retained=1 code=(0x[0-9a-f]{16})",
                                 notices[0]) if len(notices) == 1 else None
            arm = _arm_success(1)
            if (revision != 47 or not repeat or not early or int(early[1], 16) not in passive or code or
                    [r for r in rows if r.startswith("air72-arm:")] != [arm] or
                    not rows.index(steps[2]) < rows.index(arm) < rows.index(notices[0]) < rows.index(watched[0])):
                raise ValueError("Unexpected early Air EC notification")
            result["early_ec_notification"] = hex(int(early[1], 16))
        elif code:
            raise ValueError("Conflicting Air EC notification")
        result.update(interrupted_sample=sample, ec_notification=hex(code) if sample else None, fresh_samples=25)
    if revision >= 25:
        def marker(prefix, pattern):
            found = [row for row in rows if row.startswith(prefix)]
            m = re.fullmatch(pattern, found[0][len(prefix):]) if len(found)==1 else None
            if not m or not rows.index(steps[-1]) < rows.index(found[0]) < rows.index(wake[0]):
                raise ValueError("Missing or conflicting wake evidence at " + prefix)
            return m, rows.index(found[0])

        sci, route_at = marker("air72-sci: ", r"quiet=([01]) changed=([01]) route=([01])"
                               + r" pic=(0x[0-9a-f]{16}) low=(0x[0-9a-f]{16}) high=(0x[0-9a-f]{16})"
                               + r" fixed=(0x[0-9a-f]{16}) control=(0x[0-9a-f]{16})")
        state, parked_at = marker("air72-dispatch: ", r"sources=([01]) cpu=([01]) paused=1 parked=1")
        quiet, changed, route = map(int, sci.groups()[:3])
        pic, low, high, fixed, control = (int(value,16) for value in sci.groups()[3:])
        sources, ready = map(int, state.groups())
        if (route_at >= parked_at or not ready <= sources <= route <= quiet or changed > quiet or
                (quiet and (pic != 0xffff or fixed != 0x100 or control != 1 or low & 0x15000 != 0x10000 or
                            changed != int((low, high) != (0x10000, 0))))):
            raise ValueError("Conflicting SCI or CPU evidence")
        sci_at = route_at
        if revision >= 26:
            sample, checked_at = marker("air72-sci-readback: ", r"checked=([01]) low=(0x[0-9a-f]{16}) high=(0x[0-9a-f]{16})")
            checked = int(sample[1])
            if (not route_at < checked_at < parked_at or sources > checked or
                    (checked and (int(sample[2],16), int(sample[3],16)) != (0x10000,0)) or
                    (route and (low > 0x1ffff or high > 0xffffffff or high & 0xffff))):
                raise ValueError("Conflicting SCI readback")
            result.update(sci_checked=bool(checked))
            route_at = checked_at
        if revision >= 34:
            cache, at = marker("air72-mtrr: ", r"before=0x0*(c00|c06) saved=0x0*c06 variable=0x([0-9a-f]+) "
                               r"fixed=0x([0-9a-f]+) changed=([01]) verified=1")
            variable, fixed_mask = int(cache[2], 16), int(cache[3], 16)
            cache_changed = cache[4] == "1"
            if (not at < sci_at or cache_changed != (cache[1] == "c00") or
                    variable > 0x3ff or fixed_mask > 0x7ff or (not cache_changed and (variable or fixed_mask))):
                raise ValueError("Conflicting Air memory type restoration")
            result.update(mtrr_restored=cache_changed, variable_mask=variable, fixed_mask=fixed_mask)
        result.update(sci_changed=bool(changed), sci_route=bool(route),
                      sources_restored=bool(sources), cpu_ready=bool(ready))
        if ready:
            _, tick_at = marker("s3-interrupts: timer_delivered=", r"1 ticks=(?:[2-9]|[1-9][0-9]+)")
            _, clock_at = marker("s3-runtime: ", r"clock=1 interrupts=1 ticks=1")
            if not route_at < tick_at < clock_at < parked_at:
                raise ValueError("Runtime clock out of sequence")
    return result


HOME_STAGES = ("return.log", "devices.log", "panel.log", "input.log", "services.log", "link.log")


SECOND_WAKE = "00000002-wake.log"
SECOND_PARK = "00000002-park.log"
SECOND_STAGES = (SECOND_PARK, SECOND_WAKE) + tuple("00000002-" + name for name in HOME_STAGES)


def _park_reader(receipt, row, policy):
    match = re.fullmatch(rb"air72-reader: port=14 before=(0x[0-9a-f]{16}) csc=([01]) (?:prc=([01]) )?"
                         rb"after=(0x[0-9a-f]{16}) verified=1", row)
    if not match or (match[3] is not None) != (policy >= 3):
        raise ValueError("Missing or invalid Air reader report")
    before, csc, prc, after = int(match[1], 16), match[2] == b"1", match[3] == b"1", int(match[4], 16)
    # The retained desktop has no new USB inventory. Bind the decision
    # to the workspace and deferred Ethernet in the first receipt.
    lan = [line for line in receipt.splitlines() if line.startswith("xhci-air72:")]
    port = verify_workspace_link(receipt)["workspace_port"]
    if lan != ["xhci-air72: lan_port=0 deferred=0"] and not (
            port == 13 and lan == ["xhci-air72: lan_port=12 deferred=1"]):
        raise ValueError("Unknown first-wake Air reader topology")
    eligible = port == 13 and lan == ["xhci-air72: lan_port=0 deferred=0"] and before in (0x201343, 0x220340)
    mask = (1 << 17) | ((1 << 21) if policy >= 3 else 0)
    if (not valid_isolated_reader(before) or csc != eligible or prc != (eligible and policy >= 3) or
            after != (before & ~mask if eligible else before)):
        raise ValueError("Inconsistent Air reader state or change acknowledgement")
    result = dict(port=14, before=before, csc=csc, after=after, verified=True)
    if policy >= 3:
        result["prc"] = prc
    return result


def verify_home_progress(receipt, stages, final=None):
    return verify_home_checkpoints(receipt, stages, final)[0]


def verify_home_checkpoints(receipt, stages, final=None):
    """Return the ordered progress markers and any verified second-park reader sample."""
    header = receipt.decode(errors="replace")
    lines = header.splitlines()
    policy = _reader_policy(lines)
    withdraw = _withdraw_policy(lines, policy)
    if withdraw:
        lines.remove(WITHDRAW_POLICY)
    baseline = _withdrawal(lines, withdraw, _root_images(lines, True) if withdraw else None)
    reader = None
    first = {name: data for name, data in stages.items() if name in HOME_STAGES}
    markers = _home_progress(receipt, first, final)
    if len(first) == len(stages):
        return markers, reader
    revision = re.search(rb"^air72-wake: revision=4([567]) ", receipt, re.M)
    if not revision or "link.log" not in first or set(stages) - set(HOME_STAGES + SECOND_STAGES):
        raise ValueError("Unexpected second resume checkpoint")
    previous = first["link.log"]
    if revision[1] == b"7":
        parked = stages.get(SECOND_PARK, b"")
        rows = parked[len(previous):].splitlines()
        repeat = rb"air72-repeat: peers=1 windows=1 checked=2 bus=0 pm=0x[0-9a-f]+ ec=0x[0-9a-f]+"
        count = 4 if policy else 3
        if (not parked.startswith(previous) or not parked.endswith(b"\n") or len(rows) <= count or
                rows.count(b"air72-check: sleep requested cycle=2") != 1 or
                any(row.startswith((b"air72-repeat", b"air72-reader", b"air72-retained", b"air72-rearm"))
                    for row in rows[:-count]) or
                not re.fullmatch(repeat, rows[-count]) or rows[-2] != b"air72-retained: dma=1 acpi=1 paths=1 usb=1" or
                not re.fullmatch(rb"air72-rearm: pid=[1-9][0-9]* ready=1", rows[-1]) or
                any(row.startswith((b"air72-wake:", b"air72-display-park:", b"air72-step:", b"air72-pre-reset",
                                    b"air72-root-image", b"air72-withdraw")) for row in rows) or
                (final is not None and not final.startswith(parked))):
            raise ValueError("Missing or invalid second sleep preparation")
        if policy:
            reader = _park_reader(header, rows[-3], policy)
        previous = parked
        if len(stages) == len(first) + 1:
            return markers + [rows[-1].decode()], reader
    elif SECOND_PARK in stages:
        raise ValueError("Unexpected second sleep preparation")
    second = stages.get(SECOND_WAKE, b"")
    if (not second.startswith(previous) or len(second) == len(previous) or
            b"air72-reader" in second[len(previous):] or b"air72-root-image" in second[len(previous):]):
        raise ValueError("Second wake does not continue the suspended session")
    rows = second[len(previous):].decode(errors="replace").splitlines()
    _pre_reset(rows, policy)
    _withdrawal(rows, withdraw, first=baseline)
    later = {name: stages["00000002-"+name] for name in HOME_STAGES if "00000002-"+name in stages}
    return markers + _home_progress(second, later, final), reader


def _home_progress(receipt, stages, final=None):
    """Validate the available immutable post-wake prefixes, including refusals."""
    ends = (rb"air72-s3: kernel_resumed=1 scheduler=1 workspace=1",
            rb"air72-pci-return: ready=[01]", rb"air72-home-wake: pid=[1-9][0-9]* front=[01]",
            rb"air72-input: keyboard_trackpad=[01]",
            rb"air72-home-resume: pid=[1-9][0-9]* smc=[01] audio=[0-9]+ codec=0x[0-9a-f]+ subsystem=0x[0-9a-f]+ radio_waiting=[01]",
            rb"air72-link: worker=1 connected=1")
    if (set(stages) != set(HOME_STAGES[:len(stages)]) or
            (len(stages) > 4 and not re.search(rb"^air72-wake: revision=(?:3[4-9]|4[0-7]) ", receipt, re.M))):
        raise ValueError("Gap in Home recovery checkpoints")
    previous = receipt
    markers = []
    for name, pattern in zip(HOME_STAGES, ends):
        if name not in stages:
            break
        data = stages[name]
        rows = data[len(previous):].splitlines()
        if any(row.startswith((b"air72-reader", b"air72-pre-reset", b"air72-root-image", b"air72-withdraw")) for row in rows):
            raise ValueError("Misplaced Air wake diagnostic in " + name)
        # The connected worker and Home may log between its notification
        # and the foreground snapshot. Only this checkpoint permits a tail.
        if name == "link.log":
            rows = [row for row in rows if row.startswith(b"air72-link:")]
            if len(rows) != 1:
                raise ValueError("Missing or conflicting Air link marker")
        if not data.startswith(previous) or not rows or not data.endswith(b"\n") or not re.fullmatch(pattern, rows[-1]):
            raise ValueError("Invalid recovery checkpoint " + name)
        markers.append(rows[-1].decode())
        previous = data
    if final is not None and not final.startswith(previous):
        raise ValueError("Exit does not continue the last recovery checkpoint")
    return markers


def verify_kernel_return(startup, receipt, final, session, stages=None):
    """Bind normal execution to the exact parked image from this boot."""
    proof = verify_wake_receipt(startup, receipt, session)
    if not proof.get("cpu_ready", True):
        raise ValueError("Cannot resume Home after a failed CPU handoff")
    revision = verify_entry_start(startup.decode(errors="replace"))["revision"]
    if not 22 <= revision <= 47 or not final.startswith(receipt):
        raise ValueError("Kernel return does not continue the suspended session")
    if revision >= 45:
        markers, reader = verify_home_checkpoints(receipt, stages or {}, final)
        if len(markers) != 12:
            raise ValueError("Incomplete double wake")
        entry = verify_entry_start(startup.decode(errors="replace"))
        link, second = stages["link.log"], stages[SECOND_WAKE]
        resumed = _wake_cycle(link, second, session, entry, 2, proof.get("withdrawal"))
        if not resumed.get("cpu_ready"):
            raise ValueError("Incomplete second CPU handoff")
        park = second[len(link):].decode(errors="replace")
        progress = [row for row in park.splitlines() if row.startswith("air72-home-continue:")]
        if (len(progress) != 1 or not park.index("air72-wifi-park:") < park.index(progress[0]) <
                park.index("air72-home-park:")):
            raise ValueError("Missing presentation between sleeps")
        first = _kernel_cycle(startup, receipt, link, session, revision, proof, progress[0])
        resumed["ethernet_deferred"] = proof["ethernet_deferred"]
        result = _kernel_cycle(link, second, final, session, revision, resumed, None,
                               proof["input_before"]["trackpad"])
        _, held = _smc_sample(park.splitlines(), "park")
        if (first["pid"] != result["pid"] or held[0] != first["smc_samples"]["epoch"] or
                held[1] < first["smc_samples"]["generation"]):
            raise ValueError("Home or sensor generation changed between cycles")
        first.pop("automatic")  # Only the final return has an exit acknowledgement.
        if "early_ec_notification" in resumed:
            result["early_ec_notification"] = resumed["early_ec_notification"]
        if reader is not None:
            result["reader"] = reader
        return dict(result, cycles=2, first_wake=first)
    if revision >= 27 and (not stages or len(verify_home_progress(receipt, stages, final)) < (5 if revision >= 34 else 4)):
        raise ValueError("Incomplete Home recovery checkpoints")
    return _kernel_cycle(startup, receipt, final, session, revision, proof)


def _kernel_cycle(startup, receipt, final, session, revision, proof, continuation=None, earlier_reports=0):
    tail = final[len(receipt):].decode(errors="replace")
    rows = tail.splitlines()
    required = ["air72-input: keyboard_trackpad=1", "workspace: ready at /work/srvros-work",
                f"s3-workspace: same_task=1 generation={4 if revision >= 45 and not continuation else 2} mounted=1",
                "air72-s3: kernel_resumed=1 scheduler=1 workspace=1"]
    if revision >= 27:
        required = required[1:] + required[:1]
    ticks = [r for r in rows if r.startswith("s3-interrupts: timer_delivered=")]
    if (len(ticks) != 1 or not re.fullmatch(r"s3-interrupts: timer_delivered=1 ticks=(?:[2-9]|[1-9][0-9]+)", ticks[0])
            or [r for r in rows if r in required or r.startswith(("s3-workspace:", "air72-s3:", "air72-input:", "s3-interrupts: timer_delivered="))] != ticks + required
            or (not continuation and not rows[-1].startswith("workspace-log: snapshot=exit.log ")) or not tail.endswith("\n")
            or any(s in tail for s in ("air72-home-park:", "air72-display-park:", "air72-sci:",
                                       "air72-sci-readback:", "air72-dispatch:", "s3-runtime:", "air72-wake:",
                                       "s3-receipt:", "air72-step:", "air72-notice:", "air72-watch:",
                                       "air72-reset:", "air72-pre-reset", "air72-signal:", "air72-reader",
                                       "air72-root-image", "air72-withdraw", "exception:", "xhci-sleep: failed="))):
        raise ValueError("Missing or conflicting Air kernel continuation")
    result = dict(session=session, timer=True, scheduler=True, workspace=True, keyboard_trackpad_queued=True, desktop=False)
    for key in ("reset_waits_10ms", "pre_reset", "root_images", "withdrawal"):
        if key in proof:
            result[key] = proof[key]
    if revision >= 42:
        if any(r.startswith(("xhci-air72:", "xhci-state: ports=")) for r in rows):
            raise ValueError("Unexpected Air topology replay after wake")
        result["ethernet_deferred"] = proof["ethernet_deferred"]
    if revision >= 44:
        result.update(verify_resumed_hardware(rows, proof["workspace_port"], 3 if revision >= 45 else 2))
    if revision >= 23:
        result.update(verify_home_return(receipt[len(startup):].decode(errors="replace"), rows, revision,
                                         proof.get("input_before"), proof.get("keyboard_level"),
                                         continuation, earlier_reports))
    return result


def verify_resumed_hardware(rows, disk, generation=2):
    """Report missing peers separately from the status of the resumed desktop."""
    def read(prefix, pattern):
        matches = [r for r in rows if r.startswith(prefix)]
        match = re.fullmatch(pattern, matches[0][len(prefix):]) if len(matches) == 1 else None
        if not match:
            raise ValueError("Missing or ambiguous Air resume record at " + prefix)
        return rows.index(matches[0]), [int(v, 16) for v in match.groups()]

    pci, values = read("air72-resume-pci: ", r"missing=0x([a-f0-9]+) bars=0x([a-f0-9]+) "
                       r"windows=0x([a-f0-9]+) commands=0x([a-f0-9]+)")
    usb, (connected, enabled) = read("air72-resume-usb: ", f"slots=2 disk={disk} input=5 " +
                                     r"connected=0x([a-f0-9]+) enabled=0x([a-f0-9]+)")
    ack = f"air72-check: reconnected generation={generation}"
    checks = [r for r in rows if r.startswith("air72-check:")]
    if (checks not in ([], [ack]) or
            not rows.index("air72-s3: kernel_resumed=1 scheduler=1 workspace=1") < pci <
            rows.index("air72-pci-return: ready=1") < usb < rows.index("air72-input: keyboard_trackpad=1") <
            rows.index("air72-link: worker=1 connected=1") < (rows.index(ack) if checks else len(rows))):
        raise ValueError("Misordered resumed devices or automatic exit")
    required = 1 << (disk-1) | 1 << 4
    if (any(mask >> 26 for mask in values) or (connected | enabled) >> 15 or
            connected & enabled & required != required):
        raise ValueError("Invalid resumed USB slots or PCI mask")
    return dict(automatic=bool(checks), pci_delta=dict(zip(("missing", "bars", "windows", "commands"),values)),
                usb_connected=hex(connected), usb_enabled=hex(enabled))


def verify_home_return(before, rows, revision, input_before=None, keyboard_level=None,
                       continuation=None, earlier_reports=0):
    """Require the original compositor, a fresh flip and both panel CRCs."""
    def once(lines, prefix, pattern):
        matches = [r for r in lines if r.startswith(prefix)]
        row = re.fullmatch(pattern, matches[0][len(prefix):]) if len(matches) == 1 else None
        if not row:
            raise ValueError("Incomplete Home resume at " + prefix)
        return row, lines.index(matches[0])

    pre = before.splitlines()
    parked, start = once(pre, "air72-home-park: ", r"pid=([1-9]\d*) frozen=1")
    if start >= pre.index("air72-step: 1 Stopping USB"):
        raise ValueError("Home parked too late")
    pid = parked[1]
    _, pci = once(rows, "air72-devices: ", "routes=1 graphics=1 wlan=1 hda=1")
    _, wifi = once(rows, "air72-wlan: ", "silicon=1 master=0")
    _, display = once(rows, "air72-panel: ", r"step=8 baseline=1 stage=8 well=\d+ offset=0x[0-9a-f]+ value=0x[0-9a-f]+ "
                      r"shutdown=0 source=0 register=0x[0-9a-f]+ word=0x[0-9a-f]+ link=0 frames=[4-8] crc=2 retained=0")
    _, front = once(rows, "air72-home-wake: ", f"pid={pid} front=1")
    allowed = "(106b7e00|10134208)" if revision >= 33 else "(106b7e00)"
    services, ready = once(rows, "air72-home-resume: ", f"pid={pid} smc=([01]) audio=2 "
                           f"codec=0x0*10134208 subsystem=0x0*{allowed} radio_waiting=1")
    if continuation:
        end, _ = once([continuation], "air72-home-continue: ", f"pid={pid} " + r"before=(\d+) after=(\d+)")
        audio = len(rows)
        if any(row.startswith(("air72-home-exit:", "air72-home-shutdown:", "air72-check:")) for row in rows):
            raise ValueError("Unexpected Home exit between sleeps")
    else:
        sound, audio = once(rows, "air72-home-shutdown: ", r"media_closed=1 audio_quiet=1 state=2 codec=0x0*10134208 "
                            rf"subsystem=0x0*{services[2]} caps=11 tests=(\d+) completed=\1 error=0")
        radio, down = once(rows, "air-bcm4360: home_started=", r"1 published=1 connect=[01] connected=([01]) "
                           r"disconnect=[01] closed=1 exited=1 removed=1")
        end, exit_at = once(rows, "air72-home-exit: ", f"pid={pid} " + r"before=(\d+) after=(\d+) clean=1")
    frames = int(end[2]) - int(end[1])
    if revision >= 27:
        _, devices = once(rows, "air72-pci-return: ", "ready=1")
        attach = rows.index("air72-input: keyboard_trackpad=1")
        order = pci < devices < display < front < attach < wifi < ready
        if revision >= 31:
            detail, checked = once(rows, "air72-radio: ", r"pages=520 reset=0x([0-9a-f]+) "
                                   r"chip=0x0*15034360 erom=0x0*1810a000 layout=1")
            if (not attach < checked < wifi or int(detail[1], 16) > 31 or
                    any(r.startswith("air72-radio-stop:") for r in rows)):
                raise ValueError("Invalid Air radio recovery")
            if revision >= 32:
                window, captured = once(rows, "air72-radio-window: ",
                                        r"primary=0x([0-9a-f]+) saved=0x([0-9a-f]+)")
                primary, saved = (int(v, 16) for v in window.groups())
                changed = primary != saved
                if (not attach < captured < checked or not 0 <= saved < 0xffffffff or
                        changed != bool(int(detail[1], 16) & 1) or
                        (changed and primary not in (0, 0x18000000, 0x1810a000) and
                         (primary, saved) != (0x18003000, 0x18001000))):
                    raise ValueError("Unexpected Air radio window transition")
                if revision >= 33:
                    ctl, at = once(rows, "air72-radio-control: ",
                                   r"before=0x([0-9a-f]+) saved=0x([0-9a-f]+) after=0x([0-9a-f]+)")
                    live, original, restored = (int(v, 16) for v in ctl.groups())
                    if (not captured < at < checked or max(live, original) >= 0x6000 or
                            (live ^ original) & ~0x7c10 or restored != original or
                            any(r.startswith("air72-radio-refused:") for r in rows)):
                        raise ValueError("Unexpected Air PCIe Device Control transition")
        if revision >= 28:
            pwm, at = once(rows, "air72-pwm: ", r"before=0x0*(24|4) control=0x([0-9a-f]+) "
                           r"data=0x([0-9a-f]+) after=0x0*24 writes=([045]) complete=1 retained=0")
            control, data = int(pwm[2], 16), int(pwm[3], 16)
            if pwm[4] == "0":
                valid = pwm[1] == "24" and control == 0xc0000000 and data == 0x0ad90000
            else:
                valid = (int(pwm[4]) == (5 if pwm[1] == "4" else 4) and
                         control in (0, 0x40000000) and data in (0, 0x0ad90000))
            if not valid or not devices < at < display:
                raise ValueError("Invalid Air backlight clock recovery")
            if revision >= 46:
                repeat = int(continuation is None)
                prior = "c0000000" if repeat else "40000000"
                _, well = once(rows, "air72-well: ", f"repeat={repeat} before=0x0*{prior} "
                               f"requested={1-repeat} after=0x0*c0000000")
                if not devices < well < at:
                    raise ValueError("Misordered Air display power well report")
            if revision >= 29:
                regs, sampled = once(rows, "air72-panel-reset: ", r"vga=0x[0-9a-f]+ clock=0x0*e0000000 "
                                     r"buffer=0x([0-9a-f]+) transport=0x([0-9a-f]+) mask=0x([0-9a-f]+) "
                                     r"table=0 index=0 expected=0x0+ observed=0x0+")
                ddi, trained = once(rows, "air72-ddi: ", r"saved=0x([0-9a-f]+) lanes=0x([0-9a-f]+) "
                                    r"reset=([01]) trained=0x([0-9a-f]+) panel=6 stage=9 aux=0x[0-9a-f]+ "
                                    r"address=0x[0-9a-f]+ attempts=[1-9][0-9]* status=0x[0-9a-f]+ "
                                    r"crc0=0x([0-9a-f]+) crc1=0x([0-9a-f]+) reference=0x([0-9a-f]+)")
                idle, transport, mask = (int(v, 16) for v in regs.groups())
                saved, lanes, reset, enabled, first, second, reference = (int(v, 16) for v in ddi.groups())
                if (not at < sampled < trained < display or lanes != saved & 0x10010 or
                        any(v & 0x8001009e != 0x80000000 | lanes for v in (saved, enabled)) or
                        not 0 < reference < 0xffffffff or first != reference or second != reference or
                        (reset and (not lanes or idle != 0x81 or transport or mask != 0xffffffff)) or
                        (not reset and idle & 0x80010090 != 0x80 | lanes)):
                    raise ValueError("Invalid Air lane or frame recovery")
    else:
        order = pci < wifi < display < front < ready
    if not (rows.index("air72-s3: kernel_resumed=1 scheduler=1 workspace=1") < pci and order and
            ready < audio and (continuation or audio < down < exit_at) and int(end[1]) and frames > 0):
        raise ValueError("Home did not present again in the same session")
    costs = {}
    if revision >= 36:
        _, restored = once(rows, "air72-audio-restore: ", "retained=1")
        if not wifi < restored < ready or any(r.startswith("air72-audio-park:") for r in rows):
            raise ValueError("Misordered audio recovery")
        costs["audio_retained"] = True
    if revision >= 37:
        _, prior = _smc_sample(pre, "park")
        fresh_at, fresh = _smc_sample(rows, "fresh")
        if (not restored < fresh_at < ready or services[1] != "1" or
                fresh[0] != prior[0] + 1 or fresh[1] <= prior[1] or
                any(r.startswith("air72-smc-park:") for r in rows)):
            raise ValueError("Stale or misordered Air SMC recovery")
        costs["smc_samples"] = dict(epoch=fresh[0], generation=fresh[1], fan=fresh[2], lid=fresh[3])
    if revision >= 43:
        levels = [r for r in rows if r.startswith("air72-keyboard-")]
        if (levels != [f"air72-keyboard-wake: level={keyboard_level} restored=1"] or
                not fresh_at < rows.index(levels[0]) < ready):
            raise ValueError("Wrong or incomplete keyboard light restore")
        costs["keyboard_level"] = keyboard_level
    if revision >= 38:
        if any(r.startswith(("air72-home:", "air72-hotkeys:")) for r in rows):
            raise ValueError("Air Home profile restarted after wake")
        # A successful resume can be unattended at the keyboard. Report only
        # accepted function keys during the resumed desktop's lifetime.
        presses = {"panel": [], "keyboard": [], "volume": []}
        for row in rows[ready+1:audio]:
            if match := re.fullmatch(r"air72-light: key=(F[12]) percent=\d+", row):
                presses["panel"].append(match[1])
            elif match := re.fullmatch(r"air72-keys: received (F[56]) result=\d+", row):
                presses["keyboard"].append(match[1])
            elif match := re.fullmatch(r"air72-audio: (F1[012]) volume=\d+ result=0", row):
                presses["volume"].append(match[1])
        costs["hotkeys"] = presses
    if revision >= 39:
        if not input_before or any(r.startswith(("air72-input-start:", "air72-input-park:")) for r in rows):
            raise ValueError("Conflicting Air input lifetime")
        costs["input_before"] = input_before
    if revision >= 40:
        _, link = once(rows, "air72-link: ", "worker=1 connected=1")
        if not ready < link or any(r.startswith(("air72-wifi-", "air72-sleep-request:")) for r in rows):
            raise ValueError("Unexpected Wi-Fi state after resume")
        costs["wifi_reconnected"] = True
    if revision >= 40 and not continuation:
        epoch = 3 if revision >= 45 else 2
        _, closed = once(rows, "air-bcm4360: exit_connected=", f"1 epoch={epoch} stopped=1 cleared=1 retired=1")
        _, saved = once(rows, "air-bcm4360: profiles=", rf"[1-9]\d* saves=0 forgets=0 scans=[1-9]\d* auto={epoch} losses=0 error=0")
        _, reconnect = once(rows, "air-bcm4360: reconnect_first=", f"1 epoch={epoch} complete=1 same_worker=1")
        _, completed = once(rows, "air-bcm4360-result: ", "match=1 phase=home-complete retired=1 ready=1")
        if (not ready < link < closed < audio < down < saved < reconnect < exit_at < completed
                or radio[1] != "1"):
            raise ValueError("Air saved Wi-Fi reconnect did not complete")
        _wifi_lease(rows, epoch, link, closed)
    if revision >= 34:
        for phase, lines, lower, upper in (("before", pre, start, pre.index("air72-step: 1 Stopping USB")),
                                           ("wake", rows, devices, display)):
            measured, index = once(lines, "air72-cost: ", f"phase={phase} cache=1 sample=1 "
                                   r"cr0=0x0*80010033 pat=0x0*10500070406 def=0x0*c06 "
                                   r"target=0x[0-9a-f]+ status=0x[0-9a-f]+ modulation=0x[0-9a-f]+ "
                                   r"smi=\d+ delta=\d+ math_us=(\d+) memory_us=(\d+) clock_us=(\d+)")
            if not lower < index < upper:
                raise ValueError("Misordered Air CPU cost sample")
            costs[phase + "_us"] = dict(zip(("math", "memory", "clock"), map(int, measured.groups())))
    if continuation:
        return dict(desktop=True, pid=int(pid), frames_after_wake=frames, panel_crc=True, **costs)
    if revision >= 35:
        service, pointer_at = once(rows, "air72-trackpad: ",
                                   r"waits=(\d+) scans=(\d+) uploads=(\d+) blocked=(\d+) served=(\d+) "
                                   r"during_wait=(\d+) pairs=(\d+) rearmed=(\d+) longest_us=(\d+)")
        capture, reports_at = once(rows, "trackpad-capture: reports=",
                                   r"(\d+) contact_reports=\d+ button_reports=\d+ malformed=0 errors=0")
        waits, scans, uploads, blocked, served, during, pairs, rearmed, longest = map(int, service.groups())
        # Presentation counters span both slots. The USB exit summary
        # describes only the fresh slot created after controller reset.
        available = earlier_reports + int(capture[1]) + (input_before["trackpad"] if input_before else 0)
        if (not audio < reports_at < pointer_at < down or waits > 16 * int(end[2]) or
                served + blocked > waits + scans + uploads or served > available or
                during > min(waits, served) or pairs > served or rearmed != served):
            raise ValueError("Inconsistent Air trackpad service")
        costs["trackpad"] = dict(reports=int(capture[1]), served=served, during_wait=during,
                                 rearmed=rearmed, longest_us=longest, exercised=bool(during))
    return dict(desktop=True, pid=int(pid), frames_after_wake=frames, panel_crc=True, **costs,
                smc=services[1]=="1", audio_ready=True, audio_tests=int(sound[1]),
                wifi_published=True, wifi_connected=radio[1]=="1")


PCI_DETAILS = {
    (1, 1): "xHCI reset refused by initial checks",
    (1, 2): "xHCI legacy capability or ownership check failed",
    (1, 3): "xHCI BIOS handoff failed",
    (1, 4): "xHCI legacy SMI isolation failed",
    (2, 2): "invalid PCI bus plan or unsupported bridge BARs",
    (2, 3): "unsupported PCI command or active bridge during bus change",
    (2, 4): "PCI command withdrawal or readback failed",
    (3, 1): "unsupported endpoint BAR layout",
    (3, 2): "unsupported bridge I/O or memory encoding",
    (3, 3): "bridge prefetch layout or replay failed",
    (3, 4): "PCI root image, write or readback failed",
    (4, 1): "xHCI reset timed out or reset wait failed",
    (4, 2): "xHCI post-reset verification failed",
    (4, 3): "xHCI bindings remained after reset",
    (4, 4): "new decode or bus master permission on a displaced PCI BAR or window",
}

PCI_DETAILS_V2 = {
    **PCI_DETAILS,
    (4, 1): "xHCI HCRST still set at the poll limit (100 × 10 ms on first wake, 1000 × 10 ms on retained wake)",
    (5, 1): "xHCI initial 1 ms quiet delay failed",
    (5, 2): "xHCI 10 ms polling delay failed",
    (5, 3): "xHCI USBCMD read returned all ones",
    (5, 4): "xHCI USBCMD returned an unexpected nonzero value other than HCRST or all ones",
}

PCI_DETAILS_V3 = {
    **PCI_DETAILS_V2,
    (4, 1): "xHCI HCRST still set at the poll limit on first wake or with stable matching "
            "power and port 14 link fields on retained wake",
    (6, 1): "xHCI HCRST timed out on retained wake with different CLK2 or AX15",
    (6, 2): "xHCI HCRST timed out on retained wake with matching CLK2 and AX15 but different SWAI or SAIP",
    (6, 3): "xHCI HCRST timed out on retained wake with matching power and different port 14 link fields (mask 0x3fe3)",
    (6, 4): "xHCI HCRST timed out on retained wake with missing or unstable pre-reset comparison",
}


PCI_DETAILS_V4 = {
    **PCI_DETAILS_V3,
    (4, 4): "new decode or bus master permission on a displaced PCI BAR or window on first wake "
            "or without a valid first-wake comparison",
}


def _root_access_observation(counts):
    groups = counts[:4]
    if (len(counts) not in (4, 8) or (len(counts) == 8 and counts[4:] != groups) or
            any(type(n) is not int for n in counts) or not all(1 <= n <= 5 for n in groups[1:])):
        raise ValueError("Incomplete or conflicting Air PCI root access signal")
    a, b, c, d = groups
    index, mask = divmod(25 * (b - 1) + 5 * (c - 1) + (d - 1), 7)
    if index not in AIR_ROOT_BDF:
        raise ValueError("Invalid Air PCI root access index")
    added = mask + 1
    names = ((1, "I/O decode"), (2, "memory decode"), (4, "bus master"))
    permissions = ", ".join(name for bit, name in names if bit & added)
    comparison = "match" if a == 5 else "differ from"
    meaning = (f"retained wake PCI root index {index} ({AIR_ROOT_BDF[index]}) gained {permissions} "
               f"(mask {added:#x}) relative to park. Command and resource words {comparison} "
               "the first firmware return before command withdrawal")
    return dict(short=groups, long_end=True, repeat_confirmed=len(counts) == 8, meaning=meaning,
                root_index=index, added=added, matches_first=a == 5)


def wake_observation(revision, count, second=None, *repeat, pci_detail=False):
    """Interpret operator counts independently of wake receipt validation."""
    # Earlier callers pass True for version 1. Unmarked boots pass False.
    if pci_detail is not False and (revision != 47 or pci_detail not in (1, 2, 3, 4)):
        raise ValueError("Unexpected Air PCI signal format")
    if pci_detail == 4 and count in (5, 6):
        return _root_access_observation((count, second, *repeat))
    # The same revision also shipped with a two-group signal. Only a
    # marked boot can distinguish a detail from a conflicting repeat.
    if pci_detail and (count, second) == (2, 1):
        if not repeat:
            return dict(wake_observation(revision, count, second), detail=None)
        detail = repeat[:2]
        groups = (count, second, *detail)
        meanings = {1: PCI_DETAILS, 2: PCI_DETAILS_V2, 3: PCI_DETAILS_V3, 4: PCI_DETAILS_V4}[pci_detail]
        if detail not in meanings or (repeat[2:] and repeat[2:] != groups):
            raise ValueError("Invalid Air PCI detail or conflicting signal repeat")
        return dict(short=groups, detail=detail, long_end=True, meaning=meanings[detail],
                    repeat_confirmed=bool(repeat[2:]))
    if repeat and (not 12 <= revision <= 47 or repeat != (count, second)):
        raise ValueError("Incomplete or conflicting Air signal repeat")
    if 4 <= revision <= 47:
        groups = {
            1: ("context or source ownership", "unexpected PM1 control", "SCI enable readback", "lid enable"),
            2: ("EC busy", "EC initial read", "EC sleep state", "EC wake byte"),
            3: ("LPC GPIO decode", "GPIO state", "runtime enables", "event acknowledgement"),
            4: ("PCI comparison failed", "PCI comparison passed"),
        }
        if revision == 5:
            groups[3] = ("LPC GPIO decode", "GPIO state", "GPE isolation", "event acknowledgement")
            groups[4] = ("PCI commands changed", "PCI comparison passed",
                         "fixed event enable", "PCI layout or access failed")
        if revision == 6:
            groups = {
                1: ("context or ownership", "PM1 control or lid", "EC or GPIO", "wake events"),
                2: ("USB identity or power", "USB command", "USB address", "USB BAR write failed"),
                3: ("root decode conflict", "USB decode failed", "USB layout failed", "USB halt failed"),
                4: ("USB halted, PCI commands changed", "USB halted, PCI matched",
                    "USB halted, root layout changed", "USB halted, downstream layout changed"),
            }
        if revision == 7:
            survey = ("PCI commands changed", "PCI matched", "root layout or access", "downstream layout or access")
            groups = {
                1: ("early wake or cleanup", "USB identity or power", "unsupported USB command", "USB fence failed"),
                2: ("USB address or assignment", "root conflict or USB decode", "USB layout failed", "USB halt failed"),
                3: tuple("USB halted, master already off, " + item for item in survey),
                4: tuple("USB halted, master revoked, " + item for item in survey),
            }
        if revision in (8, 9):
            groups = {
                1: ("early wake or cleanup", "USB identity or power", "unsupported USB command", "invalid USB BAR"),
                2: ("root identity or access", "active endpoint changed", "active bridge changed", "USB fence failed"),
                3: ("USB assignment failed", "USB decode failed", "USB layout failed", "USB halt failed"),
                4: ("USB halted, PCI commands changed", "USB halted, PCI matched",
                    "USB halted, root layout or access", "USB halted, downstream layout or access"),
            }
        if revision == 9:
            groups[2] = ("root identity, access or unsupported layout", "endpoint overlaps USB",
                         "bridge window invalid or overlaps USB", "USB fence failed")
        if revision == 10:
            groups = {
                1: ("early wake or cleanup", "USB identity, power, command or BAR", "root routes", "USB fence or decode"),
                2: ("driver state or PCI ownership", "blank or inaccessible registers",
                    "header or port geometry", "controller not ready"),
                3: ("nonzero command", "status or unstable registers", "USB halted, latency changed",
                    "USB halted, other capabilities changed"),
                4: ("USB halted, PCI commands changed", "USB halted, PCI matched",
                    "USB halted, root layout or access", "USB halted, downstream layout or access"),
            }
        if revision == 11:
            groups = {
                1: ("early wake or cleanup", "USB identity, power, command or BAR", "root routes", "USB fence or decode"),
                2: ("halt or layout check", "legacy capability mismatch", "BIOS handoff", "SMI or ownership guard"),
                3: ("reset timeout or command", "post-reset controller check", "stale bindings", "post-reset root check"),
                4: ("USB reset, root resources matched", "USB reset, endpoint BARs changed",
                    "USB reset, bridge resources changed", "USB reset, both resource classes changed"),
            }
        if revision >= 12:
            groups = {
                1: ("early wake or cleanup", "USB identity, power, command or BAR", "root routes", "USB fence or decode"),
                2: ("halt or layout check", "USB handoff or reset", "unsafe root bus route", "root write or readback"),
                3: ("endpoint BARs remain changed", "bridge resources remain changed",
                    "both resource classes remain changed", "unstable or inaccessible root image"),
                4: ("root resources matched without repair", "restored endpoint BARs",
                    "restored bridge resources", "restored endpoint BARs and bridge resources"),
            }
        if revision >= 13:
            groups[2] = ("USB layout, handoff or reset", "invalid bus plan or unsupported bridge BARs",
                         "changed nonempty route with unsupported command", "empty route with unsupported command")
            groups[3] = groups[3][:3] + ("root image, write or readback failed",)
        if revision >= 14:
            groups[2] = groups[2][:2] + ("unsupported root command or active bus change",
                                         "root command withdrawal or readback failed")
            groups[3] = ("unsupported endpoint BAR layout", "unsupported bridge window layout",
                         "unsupported endpoint and bridge layouts", "root image, write or readback failed")
        if revision >= 15:
            groups[3] = ("unsupported endpoint BAR layout", "unsupported bridge I/O or memory encoding",
                         "bridge prefetch layout or replay failed", "root image, write or readback failed")
        if revision == 17:
            groups[4] = ("PCI verified, timer prerequisites failed", "PCI verified, interrupt restore failed",
                         "PCI verified, isolated delivery or shutdown failed", "PCI verified, isolated timer delivered")
        if revision == 18:
            groups[2] = groups[2][:3] + ("PCI resource repair or readback failed",)
            groups[3] = ("timer prerequisites failed", "interrupt restore or delivery failed",
                         "controller halt, DMA withdrawal or final verification failed",
                         "DMA, USB decode or root prerequisite failed")
            groups[4] = ("fresh controller bindings failed", "controller start failed",
                         "command completion or ring check failed", "isolated USB command completed and halted")
        if revision >= 19:
            groups[2] = ("controller reset or root repair failed", "timer check failed",
                         "DMA or root prerequisite failed", "halt, DMA withdrawal or final checks failed")
            groups[3] = ("controller bindings or start failed", "command completion or DMA check failed",
                         "workspace port recovery failed", "device addressing or descriptor read failed")
            groups[4] = ("descriptor, serial or link mismatch", "bulk endpoint setup failed",
                         "read, geometry, sector or final device checks failed",
                         "workspace sector matched, controller halted")
        if revision == 20:
            groups[4] = ("descriptor, serial or link mismatch", "endpoint setup or sector check failed",
                         "read-only workspace inspection or retirement failed",
                         "workspace marker matched, unmounted and USB halted")
        if revision >= 21:
            groups[3] = groups[3][:2] + ("port, address or descriptor recovery failed",
                                         "wake receipt write, close or readback failed")
            groups[4] = ("descriptor, serial or link mismatch", "endpoint setup or sector check failed",
                         "read-only workspace or session mismatch",
                         "wake receipt read back, unmounted and USB halted")
        if revision >= 22:
            groups[2] = (groups[2][0], "timer or kernel dispatch failed", *groups[2][2:])
            groups[4] = groups[4][:3]  # no success signal after normal dispatch
        if revision >= 25:
            groups[4] += ("disk adoption or final timer handoff failed",)
        if count not in groups or second is None or not 1 <= second <= len(groups[count]):
            raise ValueError(f"Expected two complete Air revision {revision} signal groups")
        result = dict(short=(count, second), long_end=True, meaning=groups[count][second-1])
        if revision >= 12:
            result["repeat_confirmed"] = bool(repeat)
        return result
    if second is not None:
        raise ValueError("Unexpected second signal group")
    meanings = {
        2: ("partial context", "wake with ambiguous source", "power-button CPU return"),
        3: ("wake or page retirement incomplete", "controller cleanup incomplete",
            "wake events incomplete", "PCI comparison failed", "PCI comparison passed"),
    }
    if revision not in meanings or not 1 <= count <= len(meanings[revision]):
        raise ValueError("Invalid complete signal for this Air trial")
    return dict(short=count, long_end=True, meaning=meanings[revision][count-1])


def verify_dispatch(log, result):
    rows = [s for s in log.splitlines() if s.startswith(("s3-dispatch", "air72-resources"))]
    if len(rows) != 2 or rows[1] != "air72-resources: functions=26 bridges=11 stable=1 sleep=0":
        raise ValueError("Missing CPU return or PCI resource verification")
    match = re.fullmatch(r"s3-dispatch: private=(0x[0-9a-f]{1,16}) observed=(0x[0-9a-f]{1,16}) "
                         r"kernel=(0x[0-9a-f]{1,16}) pm1=0x0{0,15}1 lid=0x0{1,16} returned=1 sleep=0", rows[0])
    if not match or not (0 <= log.find("air72-step: 5 ") < log.index(rows[0]) < log.find("s3-vector:") <
                         log.find("air72-step: 7 ") < log.index(rows[1]) < log.find("s3-interrupts: phase=awake-paused")):
        raise ValueError("Invalid CPU return or misplaced PCI check")
    root, live, kernel = (int(s, 16) for s in match.groups())
    if (not 0 < root <= 0xffffffff or root % 4096 or root != live or kernel != result["root"] or
            root in (kernel, result["low"], result["facs"] & ~4095)):
        raise ValueError("Wrong wake return address space")
    return dict(dispatch_root=root, cpu_returned=True, pci_bridges_checked=11)


def verify_controller_window(log):
    rows = [line for line in log.splitlines() if line.startswith("air72-controller")]
    if len(rows) != 2 or rows[0] != "air72-controller: begin=1 gn28=0 gn46=0 ecss=0 sleep=0":
        raise ValueError("Missing or repeated physical controller interval. " + " ".join(rows)[:320])
    result = re.fullmatch(r"air72-controller: delay_us=([1-4][0-9]{5}) sent=1 before=3 visit=1 after=3 "
                          r"cleared=1 retry=0 final=0 pads=1 unsafe=0 pass=1 sleep=0", rows[1])
    if not result:
        raise ValueError("Controller handback failed. " + rows[1][:300])
    if not (0 <= log.find("air72-arm: cycle=1") < log.index(rows[0]) < log.find("air72-step: 4 ") <
            log.find("s3-vector:") < log.find("air72-interval:") < log.index(rows[1]) < log.find("air72-sources:")):
        raise ValueError("Controller interval did not bracket the armed vector")
    return int(result[1])


def verify_air_methods(log):
    rows = [line for line in log.splitlines() if line.startswith(("air72-methods", "air72-policy",
                                                                  "air72-mirrors", "air72-trace: console"))]
    methods = re.fullmatch(r"air72-methods: private=1 ready=1 pts=1 delay_us=([0-9]{6,7}) wak=1 ended=1 "
                           r"removed=1 ec=13 io=10 stores=28 sleep=0", rows[0]) if rows else None
    if not methods or not 100000 <= int(methods[1]) < 5000000:
        raise ValueError("Missing or failed private Air sleep methods. " + " ".join(rows)[:380])
    if len(rows) < 3 or not rows[1].startswith("air72-policy:") or rows[2] != (
            "air72-mirrors: methods=1 gpio_same=1 nvs_same=1 clid_same=1"):
        raise ValueError("Unverified Air firmware handback. " + " ".join(rows)[:380])
    verify_air_plan(log)
    if len(rows) != 4:
        raise ValueError("Repeated Air method or mirror record")
    return int(methods[1])


def verify_air_plan(log):
    check_window_stop(log)
    rows = [line for line in log.splitlines() if line.startswith(("air72-policy", "air72-trace: console"))]
    policy = "air72-policy: private=1 irq=1 darwin=1 s3=1 lid=1 usb=1 closed=1"
    if not rows or rows[0] != policy:
        raise ValueError("Missing private Air firmware preparation. " + " ".join(rows)[:250])
    if len(rows) < 2 or not rows[1].startswith("air72-trace: console="):
        raise ValueError("Private policy passed but no console plan was recorded. " + " ".join(rows[1:])[:160])
    plan = re.fullmatch(r"air72-trace: console=1 osys_same=([01]) fixed=0x([0-9a-f]{1,16})", rows[1])
    if not plan:
        raise ValueError("Malformed Air preparation record")
    if plan[1] != "1":
        raise ValueError("Physical OSYS changed during private evaluation. " + rows[1])
    if int(plan[2], 16):
        raise ValueError("PM1 wake enables already set. " + rows[1])
    if len(rows) != 2:
        for row in log.splitlines():
            if re.fullmatch(r"air72-thunderbolt: switch=0x[0-9a-f]{16} command=0x[0-9a-f]{16} "
                            r"polls=[0-9]{1,3} ready=0 sleep=0", row):
                raise ValueError("Thunderbolt unavailable before USB shutdown. " + row)
        raise ValueError("Repeated or refused preparation. " + " ".join(rows)[:250])
    return rows[1]


def verify_air_progress(log):
    plan = verify_air_plan(log)
    rows = [line for line in log.splitlines() if line.startswith(("air72-trace", "air72-step"))]
    steps = [f"air72-step: {i} {name}" for i, name in enumerate(AIR_STEPS, 1)]
    if (len(rows) != 11 or rows[0] != plan or rows[1:-1] != steps or
            rows[-1] != "air72-trace: stage=9 complete=1"):
        raise ValueError("Incomplete Air console trace. " + " ".join(rows)[-380:])
    anchors = ("air72-s3-usb: revoked=", "xhci-sleep: idle=", "air72-fields:", "air72-arm: cycle=1",
               "s3-irq: parked=", "s3-vector:", "air72-events: tables=", "air72-pci: count=",
               "xhci-sleep: held=")
    ends = ("xhci-state: ports=", "air72-s3-memory:", "air72-events-start:", "s3-interrupts: phase=awake-before",
            "s3-vector:", "air72-interval:", "s3-interrupts: phase=awake-paused", "xhci-reset:", rows[-1])
    if not (log.index(rows[0]) < log.find("workspace-log: durable snapshot=boot.log ") < log.find(anchors[0]) and
            log.index(rows[-1]) < log.rfind("workspace: ready at /work/srvros-work")):
        raise ValueError("Console plan or completion outside workspace transaction")
    for left, step, right in zip(anchors, steps, ends):
        if not 0 <= log.find(left) < log.index(step) < log.find(right):
            raise ValueError("Misplaced Air checkpoint " + step)


def verify_joined_interval(log, required, prepared):
    intervals = [line for line in log.splitlines() if line.startswith("air72-interval")]
    if not required and not intervals:
        return False
    if intervals != ["air72-interval: before=1 live=1 checks=4 vector_ok=1 sleep=0"]:
        detail = [line for line in log.splitlines() if line.startswith(
            ("air72-interval", "air72-arm:", "air72-sources:", "air72-events:", "s3-irq:", "s3-vector:"))]
        raise ValueError("Missing combined wake interval or failed live check. " + " ".join(detail)[-800:])
    # The vector row is emitted after withdrawal and before source rollback.
    sequence = ("air72-peers: acquired=", "air72-gpio:", "air72-igdm:", "air72-fields:",
                "s3-interrupts: phase=awake-before", "s3-irq: parked=", "air72-events-start:",
                "air72-connect:", "air72-arm: cycle=1", "s3-vector:", "air72-interval:",
                "air72-sources:", "air72-arm: cycle=2", "air72-ecss:", "air72-events-active:",
                "air72-events-final:", "air72-events: tables=", "s3-interrupts: phase=awake-paused",
                "s3-interrupts: phase=restored", "s3-interrupts: pic_restored=",
                "s3-interrupts: timer_delivered=", "s3-irq: unparked=", "air72-peer: bus=2")
    if prepared:
        # Timer pause now follows the first arm and the 25-sample wait.
        sequence = sequence[:4] + sequence[6:9] + sequence[4:6] + sequence[9:]
    observed = [next(key for key in sequence if line.startswith(key))
                for line in log.splitlines() if line.startswith(sequence)]
    if observed != list(sequence):
        raise ValueError("Out-of-order combined wake interval")
    return True


def verify_vector(log, lines, result):
    """Check the firmware samples in either the sequential or combined rehearsal."""
    if len(lines) != 4:
        raise ValueError("Missing or duplicate wake vector or firmware samples")
    if result.get("joined_interval"):
        # verify_joined_interval already required exact ordering.
        gpio_row, igdm_row, vector_row, ecss = lines
    else:
        ecss, gpio_row, igdm_row, vector_row = lines
        if not (log.index("air72-events: tables=1") < log.index(gpio_row) < log.index(igdm_row) <
                log.index("air72-fields:") < log.index(vector_row) < log.index("s3-interrupts: phase=awake-before")):
            raise ValueError("Misplaced wake vector or firmware samples")
    if (ecss != "air72-ecss: before=0 after=0 idle=1" or
            not log.index("air72-arm: cycle=2") < log.index(ecss) < log.index("air72-events-active:")):
        raise ValueError("Missing or misplaced ECSS sample")
    gpio = re.fullmatch(r"air72-gpio: base=(0x[0-9a-f]+) control=(0x[0-9a-f]+) enabled=([01]) stable=([01]) "
                        r"pad28=(0x[0-9a-f]+) pad46=(0x[0-9a-f]+)", gpio_row)
    igdm = re.fullmatch(r"air72-igdm: aslb=(0x[0-9a-f]+) asls=(0x[0-9a-f]+) mapped=([01])", igdm_row)
    vector = re.fullmatch(r"s3-vector: low=(0x[0-9a-f]+) published=1 checked=1 withdrawn=1 "
                          r"retired=1 facs_same=1 sleep=0", vector_row)
    if not gpio or not igdm or not vector or int(vector[1], 16) != result["low"] or result["facs"] != 0x8ad06000:
        raise ValueError("Invalid Air wake vector rehearsal")
    base, ctrl, enabled, stable, a, b = (int(v, 0) for v in gpio.groups())
    aslb, asls, mapped = (int(v, 0) for v in igdm.groups())
    if (max(base, aslb, asls) > 0xffffffff or max(ctrl, a, b) > 255 or
            enabled != (base == 0x801 and ctrl != 255 and bool(ctrl & 16)) or
            (not enabled and (stable or a or b)) or mapped != result["firmware_fields"].get("igdm") or
            (mapped and not aslb == asls == 0x8ad03190)):
        raise ValueError("Inconsistent firmware decode or graphics mapping")
    return dict(vector_restored=True, ecss_idle=True, graphics=dict(aslb=aslb, asls=asls, mapped=bool(mapped)),
                gpio=dict(base=base, control=ctrl, stable=bool(stable), pad28=a if enabled else None,
                          pad46=b if enabled else None))


def verify_lid_route(log, lines, signal, before, after, fresh):
    """Keep an attended observation separate from proof of a fresh wake event."""
    if len(lines) != 6:
        raise ValueError("Missing or duplicate lid route samples")
    cursor = log.index("*** CLOSE THE LID NOW ***")
    samples = {}
    for line, phase in zip(lines, ("initial", "closed", "armed", "open", "settled")):
        fields = re.fullmatch(rf"air72-route: phase={phase} pm1=(0x[0-9a-f]+) gpe0=(0x[0-9a-f]+) "
                              r"gpe1=(0x[0-9a-f]+) sci=([01])", line)
        if not fields or log.index(line) <= cursor:
            raise ValueError("Missing or misplaced lid route phase")
        cursor = log.index(line)
        pm1, low, high, sci = (int(value, 0) for value in fields.groups())
        lid_byte = (high >> 48) & 255
        status = pm1 | (lid_byte << 16)
        if (pm1 >= 0xffff or max(low, high) >= 1 << 64 or lid_byte == 255 or
                (phase in ("initial", "closed", "armed") and lid_byte & 1) or
                (phase == "closed" and status != before) or (phase == "open" and status != after)):
            raise ValueError("Invalid or inconsistent lid route status")
        samples[phase] = dict(pm1=pm1, gpe0=low, gpe1=high, ec=bool(high & (1 << 14)), sci=bool(sci))
    late = not fresh and bool(samples["settled"]["gpe1"] & (1 << 48))
    if (lines[-1] != f"air72-route: captured=1 observed=1 signal={fresh} late={int(late)} sleep=0" or
            not cursor < log.index(lines[-1]) < log.index(signal)):
        raise ValueError("Inconsistent lid route summary")
    return dict(samples=samples, late=late)


def valid_isolated_reader(state):
    faults = (1 << 31) | (1 << 23) | (1 << 20) | (1 << 4) | (1 << 3)
    if state > 0xffffffff or state & faults:
        return False
    return state & 0x3e00 == 0x1200 if state & 1 else not state & 2


def verify_resume_links(log, rows, link, isolated, reader_status, reset, controller):
    if len(rows) != 2 or len(controller) != 2:
        raise ValueError("Missing paired post-reset USB samples")
    start = log.find("air72-pci: count=") if "air72-pci: count=" in log else log.find("s3-irq: unparked=")
    if not (0 <= start < log.index(rows[0]) < log.index(isolated) < log.index(reset) <
            log.index(rows[1]) < log.index(controller[1])):
        raise ValueError("Misplaced post-reset USB samples")
    port, speed = link["workspace_port"], link["workspace_speed_id"]
    result = {}
    for phase, line in zip(("address", "read"), rows):
        sample = re.fullmatch(rf"xhci: resume-links phase={phase} disk={port} speed={speed} "
                              r"live=(0x[0-9a-f]{1,16}) first=(0x[0-9a-f]{1,16}) reader=(0x[0-9a-f]{1,16}) "
                              r"attempts=0 polls=(\d{1,4}) stable=5(?: training=(0x[0-9a-f]{1,16}))?", line)
        if not sample:
            raise ValueError("Malformed USB link sample")
        live, first, last = (int(v, 16) for v in sample.groups()[:3])
        polls = int(sample[4])
        if sample[5]:
            training = int(sample[5], 16)
            # Poll 251 was still in PR. The earliest stable run ends at poll 256.
            if training > 0xffffffff or training & 0x80903e1b != 0x1211 or not 256 <= polls <= 1001:
                raise ValueError("Invalid reader training extension")
        elif not 5 <= polls <= 251:
            raise ValueError("Missing reader training evidence or invalid poll count")
        if (live > 0xffffffff or live & 0x80be3ffb != speed << 10 | 0x203 or
                first > 0xffffffff or first & 0x900008 or
                (first & 1 and (first >> 10) & 15 not in (0, 4)) or
                not valid_isolated_reader(last) or
                (polls == 5 and first != last) or (phase == "address" and last != reader_status)):
            raise ValueError("Unsafe or inconsistent USB link sample")
        result[phase] = dict(disk_portsc=live, reader_first=first, reader_last=last, polls=polls)
        if sample[5]:
            result[phase]["training"] = training
    return result


def verify_air_peers(log, devices, joined):
    checks = 5 if joined else 3
    lines = [line for line in log.splitlines() if line.startswith("air72-peer")]
    if (len(devices) != 26 or len(lines) != 6 or not re.fullmatch(
            r"air72-peers: acquired=1 checked=2 attempted=0x0{0,15}b verified=0x0{0,15}b bus=0", lines[0])
            or lines[-1] != f"air72-peers: held=1 checked={checks} restored=1 bus=0 sleep=0"):
        raise ValueError("Incomplete PCIe pause or rollback. " + " ".join(lines)[:480])
    positions = [log.index(line) for line in lines]
    if not (0 <= log.find("s3-rehearsal:") < positions[0] < log.find("air72-events-start:") <
            log.find("air72-sources:") < log.find("s3-irq: unparked=1 pass=1 sleep=0") <
            positions[1] < positions[-1] < log.find("air72-pci:")):
        raise ValueError("Misplaced PCIe pause or rollback")
    peers = ((2, 0x157014e4, 0x480, 6, 2), (3, 0x43a014e4, 0x280, 6, 2),
             (4, 0xa801144d, 0x106, 6, 6), (7, 0x156a8086, 0x880, 7, 3))
    results = []
    for line, (bus, identity, kind, original, held) in zip(lines[1:-1], peers):
        match = re.fullmatch(rf"air72-peer: bus={bus} cap=(0x[0-9a-f]{{1,16}}) status=(0x[0-9a-f]{{1,16}}) "
                             rf"expected=0x0{{0,15}}{held}", line)
        if not match or devices.get(bus << 8) != (identity, kind, original):
            raise ValueError("Unexpected PCIe endpoint or command")
        cap, status = (int(v, 16) for v in match.groups())
        if not 0x40 <= cap <= 0xf4 or cap & 3 or status > 0xffff or status & 0x26:
            raise ValueError("Invalid PCIe capability, error or pending transaction")
        results.append(dict(bus=bus, express=cap, status=status, paused=held != original))
    return results


def verify_wake_pci(log, lines, peers=False, joined=False):
    count = re.findall(r"^pci: devices=(\d+) config=ecam$", log, re.M)
    if (len(count) != 1 or not 1 <= int(count[0]) <= 128 or len(lines) != int(count[0])+1 or
            lines[-1] != f"air72-pci: count={count[0]} sleep=0"):
        raise ValueError("Incomplete wake PCI inventory")
    start = log.find("s3-irq: unparked=1 pass=1 sleep=0")
    end = log.find("xhci-reset:")
    devices = {}
    for index, line in enumerate(lines[:-1]):
        match = re.fullmatch(rf"air72-pci: index={index} bdf=(0x[0-9a-f]+) id=(0x[0-9a-f]+) "
                             r"class=(0x[0-9a-f]+) before=(0x[0-9a-f]+) after=(0x[0-9a-f]+) valid=1", line)
        if not match or not 0 <= start < log.index(line) < end:
            raise ValueError("Invalid or misplaced wake PCI sample")
        start = log.index(line)
        bdf, identity, kind, before, after = (int(v, 16) for v in match.groups())
        if (max(bdf, kind) > 0xffff or bdf in devices or identity > 0xffffffff or
                (identity & 0xffff) in (0, 0xffff) or before >= 0xffff or before != after):
            raise ValueError("Unstable or duplicate PCI function during wake check")
        devices[bdf] = (identity, kind, before)
    if not (start < log.index(lines[-1]) < end and
            devices.get(0xa0, ())[:2] == (0x9cb18086, 0x0c03) and devices[0xa0][2] & 6 == 2 and
            devices.get(0x10, ())[:2] == (0x16268086, 0x0300)):
        raise ValueError("Missing Air GPU or halted USB controller")
    result = dict(pcie_peers=verify_air_peers(log, devices, joined), joined_interval=joined) if peers else {}
    return dict(**result, pci_functions=len(devices), bus_master_enabled=[
        f"{bdf>>8:02x}:{(bdf>>3)&31:02x}.{bdf&7} {identity&65535:04x}:{identity>>16:04x}"
        for bdf, (identity, _, command) in devices.items() if command & 4])


def verify_s3_inventory(log, *, rehearsal=False, event_check=False, arm=False, xhci=False, state=False, irq=False,
                        vector=False, connect=False, reset=False, lid=False, route=False, wake=False, isolate=False,
                        peers=False, joined=False, prepared=False, methods=False, controller_trial=False, return_trial=False):
    """Require an exact match to the staged inventory or awake rehearsal."""
    if any(token in log for token in ("air72-entry:", "air-bcm4360-result:", "Attaching the driver", "deskd: opening",
                                      "air72-sleep:", "exception:", "s3-fixture:", "s3-private:", "air72-aml:")):
        raise ValueError("Unexpected activity during sleep inventory")
    if return_trial:
        controller_trial = True
    elif any(line.startswith(("s3-dispatch", "air72-resources")) for line in log.splitlines()):
        raise ValueError("Unexpected wake dispatch")
    if controller_trial:
        methods = True
    elif any(line.startswith("air72-controller") for line in log.splitlines()):
        raise ValueError("Unexpected physical controller interval")
    if methods or any(line.startswith(("air72-methods", "air72-mirrors")) for line in log.splitlines()):
        if not (methods or prepared or joined or peers):
            raise ValueError("Unexpected Air preparation")
        methods = prepared = True
        delay = verify_air_methods(log)
    if any(line.startswith(("air72-policy", "air72-trace", "air72-step")) for line in log.splitlines()):
        if not (prepared or joined or peers):
            raise ValueError("Unexpected Air preparation")
        prepared = True
    joined = joined or prepared
    peers = peers or joined
    if peers:
        wake = isolate = True
        # A refused acquisition deliberately skips the EC and timer work.
        # Preserve its cause instead of reporting missing wake samples.
        failed = re.search(r"^air72-peers: acquired=0 checked=([012]) attempted=(0x[0-9a-f]+) "
                           r"verified=(0x[0-9a-f]+) bus=(\d+)$", log, re.M)
        if failed:
            phase = ("preflight", "command change", "hold")[int(failed[1])]
            bus = int(failed[4])
            name = {0: "inventory or xHCI", 2: "camera", 3: "Wi-Fi", 4: "SSD", 7: "Thunderbolt"}.get(bus, "unknown")
            endpoint = next((row for row in log.splitlines() if row.startswith(f"air72-peer: bus={bus} ")), "")
            rollback = next((row for row in log.splitlines() if row.startswith("air72-peers: held=")), "")
            raise ValueError(f"PCIe {phase} refused for {name}. {failed[0]} {endpoint[:128]} {rollback[:128]}")
    elif any(line.startswith(("air72-peer", "air72-interval")) for line in log.splitlines()):
        raise ValueError("Unexpected PCIe pause")
    if controller_trial:
        controller_delay = verify_controller_window(log)
    if prepared:
        verify_air_progress(log)
    joined = peers and verify_joined_interval(log, joined, prepared)
    rows = [line for line in log.splitlines() if line.startswith(("air72-s3", "s3-rehearsal", "air72-events", "air72-arm"))]
    usb = [line for line in log.splitlines() if line.startswith("xhci-sleep")]
    controller = [line for line in log.splitlines() if line.startswith("xhci-state")]
    reader = [line for line in log.splitlines() if line.startswith(("xhci-reader", "xhci-reset"))]
    signal = [line for line in log.splitlines() if line.startswith("air72-lid")]
    routes = [line for line in log.splitlines() if line.startswith("air72-route")]
    if routes and not route:
        raise ValueError("Unexpected lid route survey")
    lid = lid or route
    if signal and not lid:
        raise ValueError("Unexpected attended lid test")
    pci = [line for line in log.splitlines() if line.startswith("air72-pci")]
    if "air72-source-stop:" in log:
        raise ValueError("Wake-source sampling stopped before completion")
    sources = [line for line in log.splitlines() if line.startswith("air72-sources")]
    if wake:
        if lid or "CLOSE THE LID NOW" in log or len(sources) != 1:
            raise ValueError("Missing or conflicting wake-source rehearsal")
        sample = re.fullmatch(r"air72-sources: before=(0x[0-9a-f]{1,16}) ack=([01]) after=0x0{0,15}1 "
                              r"paired=1 samples=25 final=0x0{0,15}1 restored=1 pass=1 sleep=0", sources[0])
        if not sample or int(sample[1], 16) != (1 | int(sample[2]) << 15):
            raise ValueError("Invalid wake-source baseline, sampling or rollback. " + sources[0][:200])
        baseline = int(sample[1], 16)
    elif sources or pci:
        raise ValueError("Unexpected wake-source rehearsal")
    if lid or wake:
        reset = True
    offline = [line for line in log.splitlines() if line.startswith("xhci: offline-reader")]
    isolated = [line for line in log.splitlines() if line.startswith("xhci: isolated-reader")]
    if isolate and not isolated:
        raise ValueError("Missing isolated SD reader evidence")
    if isolated:
        match = re.fullmatch(r"xhci: isolated-reader port=14 portsc=(0x[0-9a-f]{1,16}) attempts=0 slot=0", isolated[0])
        start = log.find("s3-irq: unparked=1 pass=1 sleep=0")
        if (not reset or offline or len(isolated) != 1 or not match or not reader or
                not 0 <= start < log.index(isolated[0]) < log.index(reader[0]) or
                (wake and (not pci or log.index(pci[-1]) > log.index(isolated[0])))):
            raise ValueError("Inconsistent isolated SD reader evidence")
        portsc = int(match[1], 16)
        if not valid_isolated_reader(portsc):
            raise ValueError("Invalid isolated SD reader port status")
    resumed = 3 if offline or isolated else 4
    if offline and (not reset or len(offline) != 1 or not re.fullmatch(
            r"xhci: offline-reader port=14 portsc=0x0{0,10}2002e0 polls=2000 slot=0", offline[0]) or
            not reader or not 0 <= log.find("air72-events: tables=") < log.index(offline[0]) < log.index(reader[0])):
        raise ValueError("Missing or inconsistent offline SD reader evidence")
    if reset:
        connect = True
        link = verify_workspace_link(log)
        if reader != [f"xhci-reset: halted=1 cleared=1 fresh=1 devices={resumed} "
                      f"port={link['workspace_port']} speed={link['workspace_speed_id']} "
                      "serial=1 descriptors=1 geometry=1 sector=1"]:
            raise ValueError("Missing or inconsistent USB controller rebuild")
    paired = [line for line in log.splitlines() if line.startswith("xhci: resume-links")]
    if paired and not isolated:
        raise ValueError("Unexpected paired USB samples")
    if paired or peers:
        resume_links = verify_resume_links(log, paired, link, isolated[0], portsc, reader[0], controller)
    retrain = [line for line in log.splitlines() if line.startswith("xhci: reset-reader")]
    if retrain:
        match = re.fullmatch(r"xhci: reset-reader port=14 prior=(0x[0-9a-f]+) start=(0x[0-9a-f]+) "
                             r"final=(0x[0-9a-f]+) trained=1", retrain[0])
        if (offline or isolated or not reset or len(retrain) != 1 or not match or not
                log.find("air72-events: tables=") < log.index(retrain[0]) < log.index(reader[0])):
            raise ValueError("Unexpected or failed SD reader retraining")
        prior, start, final = (int(value, 16) for value in match.groups())
        # Connected, enabled and powered in SuperSpeed U0. Allow PLC only.
        link_bits = (1 << 31) | (0xfe0000 & ~(1 << 22)) | 0x3ffb
        if max(prior, start, final) > 0xffffffff or final & link_bits != 0x1203:
            raise ValueError("Invalid post-reset SD reader link")
    interrupts = [line for line in log.splitlines() if line.startswith(("air72-fields", "s3-irq", "s3-interrupts"))]
    samples = [line for line in log.splitlines() if line.startswith(("s3-vector", "air72-ecss", "air72-gpio", "air72-igdm"))]
    connection = [line for line in log.splitlines() if line.startswith("air72-connect")]
    if connection and not (connect or vector or irq or state):
        raise ValueError("Unexpected EC connection")
    vector = vector or connect or bool(connection)
    if samples and not (state or irq or vector):
        raise ValueError("Unexpected firmware samples")
    irq = irq or vector or bool(samples)
    state = state or irq
    if state:
        xhci = True
        if controller != ["xhci-state: ports=4 stopped=6 saved=1",
                          f"xhci-state: restored={int(not reset)} command_ring=1 resumed={resumed}"]:
            raise ValueError("Missing native controller state save or restore")
        if not reset and reader not in (["xhci-reader: port=14 readdressed=0"], ["xhci-reader: port=14 readdressed=1"]):
            raise ValueError("Missing or failed SD reader resume")
    elif controller or reader or interrupts:
        raise ValueError("Unexpected controller state operation")
    if xhci:
        if usb != ["xhci-sleep: idle=1 halted=1 master_off=1 stopped=3 u3=1",
                   "xhci-sleep: held=1 master_restored=1 running=1 noop=1 u0=1 sector_match=1"]:
            raise ValueError("Missing or failed xHCI halt and restart")
        generation = verify_s3_workspace(log, usb, controller, reader)
        if lid:
            if len(signal)!=1:
                raise ValueError("Missing or duplicate attended lid observation. USB recovered.")
            edge = re.fullmatch(r"air72-lid: closed=1 down=(\d+) paired=1 opened=1 up=(\d+) early=0 "
                                r"before=(0x[0-9a-f]+) after=(0x[0-9a-f]+) cleared=1 retry=0 restored=1 pass=([01]) sleep=0",
                                signal[0])
            if not edge:
                raise ValueError("Lid signal unconfirmed. USB recovered. " + signal[0][:220])
            down, up, before, after, fresh = (int(value, 0) for value in edge.groups())
            if (not 5 <= down <= 2250 or not 25 <= up <= 1500 or before >= 0xff0000 or after >= 0xff0000 or
                    before & (1<<16) or fresh != bool(after & (1<<16)) or (not fresh and not route) or
                    (before&65535)==65535 or (after&65535)==65535 or
                    log.count("*** CLOSE THE LID NOW ***")!=1 or not
                    log.find("air72-ecss: before=0") < log.find("*** CLOSE THE LID NOW ***") <
                    log.index(signal[0]) < log.find("air72-events-active:")):
                raise ValueError("Inconsistent lid wake timing, order or status")
            if route:
                routing = verify_lid_route(log, routes, signal[0], before, after, fresh)
        if connect or connection:
            if len(connection) != 1:
                raise ValueError("Missing or duplicate EC connection. USB recovered.")
            match = re.fullmatch(r"air72-connect: initial=([05]) confirm=\1 requested=([01]) completed=\2 "
                                 r"readback=0 verified=1 poisoned=0", connection[0])
            if not match or int(match[2]) != (match[1] == "5"):
                raise ValueError("Failed or inconsistent EC initialization. " + connection[0][:140] + ". USB recovered.")
            initial = int(match[1])
        for sample in samples:
            if sample.startswith("air72-ecss:") and sample != "air72-ecss: before=0 after=0 idle=1":
                # The native checker initializes both samples to 255 and
                # rejects that byte. An absent read is not an observed state.
                detail = sample.removeprefix("air72-ecss: ").replace("=255", "=unavailable")
                raise ValueError("ECSS check failed during wake arming. " + detail[:96] + ". USB recovered.")
        if len(rows) != 12:
            raise ValueError("Missing or failed Air wake arming or workspace recovery")
        if wake and not log.index(rows[6]) < log.index(sources[0]) < log.index(rows[7]):
            raise ValueError("Wake-source rehearsal outside second arm cycle")
        if (connect or connection) and not log.index(rows[5]) < log.index(connection[0]) < log.index(rows[6]):
            raise ValueError("Misplaced EC connection")
        if not (log.index(rows[0]) < log.index(usb[0]) < log.index(rows[1]) and
                log.index(rows[-2]) < log.index(usb[1]) < log.rfind("workspace: ready at /work/srvros-work")):
            raise ValueError("USB controller did not stay halted across wake arming")
        if state and not (log.index(rows[0]) < log.index(controller[0]) < log.index(usb[0]) and
                          log.index(rows[-2]) < log.index(reader[0]) < log.index(controller[1]) < log.index(usb[1])):
            raise ValueError("Out-of-order controller state operations")
        if irq or interrupts:
            irq_result = verify_irq_rehearsal(log, interrupts, rows[4] if joined else rows[-2], reader[0])
        arm = True
    elif usb:
        raise ValueError("Unexpected xHCI test")
    if arm:
        arming = verify_s3_arm(log, rows, generation if xhci else verify_s3_workspace(log))
        rows = rows[1:6] + rows[8:-1]
        event_check = True
    if len(rows) != (8 if event_check else 4 if rehearsal else 3):
        raise ValueError("Missing, refused or repeated Air sleep inventory")
    memory = re.fullmatch(
        r"air72-s3-memory: facs=(0x[0-9a-f]+) nvs=([01]) mapped=([01]) layout=([01]) clear=([01]) "
        r"low=(0x[0-9a-f]+) root=(0x[0-9a-f]+) sole=([01]) cpu=([01])", rows[0])
    events = re.fullmatch(
        r"air72-s3-events: pm1=(0x[0-9a-f]+) lid_status=([01]) lid_enable=([01]) ec_enable=([01])", rows[1])
    verdict = re.fullmatch(r"air72-s3: inventory=1 context=([01]) sleep=0", rows[2])
    if not memory or not events or not verdict:
        raise ValueError("Invalid Air sleep inventory")
    facs, nvs, mapped, layout, clear, low, root, sole, cpu = (int(x,0) for x in memory.groups())
    pm1, lid_status, lid_enable, ec_enable = (int(x,0) for x in events.groups())
    context = bool(clear and low and cpu and sole and 0 < root <= 0xffffffff)
    if (not 0 < facs <= 0xffffffff or facs % 64 or not nvs >= mapped >= layout >= clear or
            low % 4096 or low >= 0xa0000 or root % 4096 or root >= 1 << 64 or
            pm1 > 0xffff or context != int(verdict[1])):
        raise ValueError("Inconsistent Air sleep inventory")
    result = dict(facs=facs, nvs=nvs, mapped=mapped, layout=layout, clear=clear, low=low, root=root,
                sole=sole, cpu=cpu, context=context, pm1=pm1, lid_status=lid_status, lid_enable=lid_enable,
                ec_enable=ec_enable, sleep=False)
    if rehearsal or event_check:
        trial = re.fullmatch(
            r"s3-rehearsal: low=(0x[0-9a-f]+) private=(0x[0-9a-f]+) kernel=(0x[0-9a-f]+) "
            r"bytes=([1-9][0-9]*) readback=1 retired=1 facs_same=1 sleep=0", rows[3])
        if not trial or not context or pm1 & (1 << 13):
            raise ValueError("Missing or failed wake page rehearsal")
        page, temporary, kernel, size = (int(x, 0) for x in trial.groups())
        if (page != low or kernel != root or temporary % 4096 or not 0 < temporary <= 0xffffffff
                or len({low, root, temporary, facs & ~4095}) != 4 or size > 4096):
            raise ValueError("Inconsistent wake page rehearsal")
        result.update(private_root=temporary, image_bytes=size, readback=True, retired=True, facs_same=True)
    if event_check:
        result["events"] = verify_s3_events(rows[4:], result, arm)
    if arm:
        result.update(arming)
    if xhci:
        result.update(xhci_restarted=True, endpoints_stopped=3, link_resumed=True, sector_match=True)
    if state:
        result.update(controller_restored=not reset, controller_reset=reset, root_links=4, endpoints_stopped=6,
                      reader_readdressed=not (offline or isolated) if reset else reader[0].endswith("=1"))
        if reset:
            result.update(reader_retrained=bool(retrain), reader_offline=bool(offline),
                          reader_isolated=bool(isolated), resumed_devices=resumed)
            if isolated:
                result["reader_portsc"] = portsc
                if paired:
                    result["resume_links"] = resume_links
        if irq or interrupts:
            result.update(irq_result)
            if wake:
                result.update(verify_wake_pci(log, pci, peers, joined))
                if prepared:
                    result.update(private_policy=True, console_trace=True, steps=len(AIR_STEPS))
                    if methods:
                        result.update(private_methods=True, pts_delay_us=delay, mirrors_unchanged=True)
                result.update(wake_baseline=baseline, wake_acknowledged=bool(baseline & 0x8000),
                              wake_samples=25, wake_sources_restored=True)
            if lid:
                result.update(lid_signal=bool(fresh), close_samples=down, reopen_samples=up,
                              status_closed=before, status_open=after)
                if route:
                    result.update(lid_route=routing)
            result.update(verify_workspace_link(log))
            if vector or samples:
                result.update(verify_vector(log, samples, result))
                if controller_trial:
                    if return_trial:
                        result.update(verify_dispatch(log, result))
                    pads = result["gpio"]
                    if not pads["stable"] or pads["pad28"] != 0 or pads["pad46"] != 0:
                        raise ValueError("Unexpected GPIO baseline for physical controller interval")
                    result.update(controller_delay_us=controller_delay, ecss_restored=True, gn46_restored=True)
                if connect or connection:
                    result.update(ecss_initial=initial, ecss_initialized=initial == 5)
    return result


def _lid_returns(log, *, sustained=False):
    """Validate each sensor-driven return, including the asynchronous repaint."""
    events = [s for s in log.splitlines() if s.startswith((
        "air72-lid:", "air72-sleep:", "air72-wake:", "air72-standby:", "deskd: Home awake", "deskd: desktop resumed"))]
    cycles = []
    last_sample = 0
    pid = None

    def take(pattern):
        if events:
            match = re.fullmatch(pattern, events.pop(0))
            if match:
                return tuple(map(int, match.groups()))
        raise ValueError("Missing or unexpected lid event")

    measured = sustained or any(s.startswith("air72-standby:") for s in events)
    opened = r"air72-lid: open=1 sample=(\d+)"
    rearmed = None
    while events or rearmed is not None:
        baseline, = take(opened) if rearmed is None else (rearmed,)
        rearmed = None
        if baseline <= last_sample:
            raise ValueError("Stale lid baseline")
        if not events:
            break
        number, start, level = take(r"air72-sleep: cycle=(\d+) closed=1 sample=(\d+) blank=1 keyboard=(-?\d+)")
        wake, end, us, hlt, returns = take(
            r"air72-wake: cycle=(\d+) opened=1 sample=(\d+) elapsed_us=(\d+) lit=1 keys=1 hlt=(\d+) returns=(\d+)")
        power = {}
        if measured:
            receipt, ac, battery, samples, mw = take(
                r"air72-standby: cycle=(\d+) escape=0 ac=(\d+) battery=(\d+) discharging=(\d+) mean_mw=(\d+)")
            if receipt != number or samples > battery or (mw > 0) != (samples > 0):
                raise ValueError("Invalid standby gauge data")
            power = dict(ac=ac, battery=battery, discharging=samples, mean_mw=mw)
        ui, = take(r"deskd: Home awake cycle=(\d+) connected=1")
        # A kernel poll can re-arm before the asynchronous redraw log.
        # Keep the next open in sequence and require its sample to advance.
        if events and re.fullmatch(opened, events[0]):
            rearmed, = take(opened)
        resumed, = take(r"deskd: desktop resumed pid=(\d+)")
        # CPU0 may still be in the IRQ that ended the last HLT when
        # the compositor stops the audit. Only one return can be pending.
        if (not len(cycles)+1 == number == wake == ui or not baseline < start < end or
                us < 1000000 or (not measured and us >= 30000000) or not returns or hlt - returns not in (0, 1) or
                not resumed or pid not in (None, resumed) or not -2 <= level <= 255):
            raise ValueError("Incomplete connected idle or desktop restore")
        last_sample, pid = end, resumed
        cycles.append(dict(elapsed_us=us, keyboard=level, hlt=hlt, returns=returns, **power))
    return dict(pid=pid, cycles=cycles)


def verify_sleep(log, *, sustained=False):
    """Require two complete, ordered, sensor-driven returns in the same desktop."""
    result = _lid_returns(log, sustained=sustained)
    cycles = result["cycles"]
    if len(cycles) < 2:
        raise ValueError("Need two complete lid cycles")
    if sustained:
        first, second = cycles[:2]
        if (first["ac"] < 1 or first["battery"] or first["keyboard"] <= 0 or
                second["elapsed_us"] <= 30000000 or second["ac"] or
                second["discharging"] < 10 or second["keyboard"] != first["keyboard"]):
            raise ValueError("Need a lit keyboard, an AC cycle, then sustained battery idle")
    return result


def verify_home(log, *, battery=False, dim=False, services=False):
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
    # Each connected-idle park switches to the original plane and back,
    # unbinding and rebinding both 1,484-page surfaces. Older backlight-only
    # captures predate the Air trackpad service counters and have one bind pair.
    parks = 0
    if re.search(r"^air72-sleep:", log, re.M):
        cycles = _lid_returns(log)["cycles"]
        if desk.get("invalidations") != 2 or re.search(r"^air72-trackpad:", log, re.M):
            parks = len(cycles)
    retired = frames + 1 + 2*parks
    invalidations = 2 + 2*parks
    if (frames < 3 or not 2*1356 <= tiles <= 1356*frames or
            desk != dict(v=1, step=9, sessions=1, frames=frames, retired=retired,
                         tiles=tiles, stores=2968*invalidations, invalidations=invalidations, front=2,
                         bound=0, active=0, fault=0, released=1)):
        raise ValueError("Incomplete Air7,2 desktop handback")
    pace = fields("intel-desktop-pace")
    if (pace.get("polling") != 0 or pace.get("fallback") != 0 or
            pace.get("slow", 0) < invalidations or pace.get("fast", 0) < 1 or
            pace["fast"] + pace["slow"] != retired or
            (parks and (pace.get("masks") != invalidations or pace.get("acks") != retired))):
        raise ValueError("Incomplete paced presentation")
    motion = fields("desktop-motion")
    minimum = 0 if battery or dim or services else 1
    if not all(minimum <= motion.get(k, -1) <= frames for k in ("cursor_frames", "drag_frames")):
        raise ValueError("Missing interactive window movement")
    result = dict(frames=frames, drag_frames=motion["drag_frames"], retired=retired)
    if services:
        if fields("air72-home") != dict(services=1, hotplug=1, smc=1):
            raise ValueError("Missing Air7,2 Home services")
        shutdown = fields("air72-home-shutdown")
        if (any(shutdown.get(k) != v for k, v in
                dict(media_closed=1, audio_quiet=1, state=2, codec=0x10134208,
                     subsystem=0x106b7e00, caps=11, error=0).items()) or
                shutdown.get("tests", -1) != shutdown.get("completed")):
            raise ValueError("Incomplete media or audio shutdown")
        sensors = fields("air72-home-sensors")
        if (sensors.get("cpu") != 2 or sensors.get("fan") != 3 or sensors.get("count") != 1
                or not sensors.get("cpu_samples") or not sensors.get("fan_samples")):
            raise ValueError("Missing CPU or fan sampling")
        keys = fields("air72-home-light")
        if ("peak" not in keys or keys.get("keyboard") != 1 or keys.get("attributes") != 0x50 or
                keys.get("errors") != 0 or keys.get("level") != 0):
            raise ValueError("Keyboard light unavailable or still active")
        panel = fields("air72-brightness")
        if ("changes" not in panel or panel.get("errors") != 0 or panel.get("selected") != 0 or
                panel.get("returned") != int(bool(panel.get("changes"))) or
                (panel.get("changes") and not 139 <= panel.get("initial", 0) <= 2777)):
            raise ValueError("Unverified display brightness handback")
        gauge = fields("air72-battery")
        source = fields("desktop-battery-source")
        attempts = gauge.get("attempts", 0)
        if (gauge.get("started") != 1 or gauge.get("stopped") != 1 or gauge.get("error") != 0 or
                gauge.get("fault") != 0 or not source.get("reads") or
                sum(gauge.get(k, 0) for k in ("ac", "battery", "rejected")) != attempts or
                not 0 < source.get("first_gen", 0) < source.get("last_gen", 0) <= attempts):
            raise ValueError("Missing fresh Home battery samples")
        # A clean shutdown alone does not prove that a user exercised the controls.
        result.update(tones=shutdown["completed"], brightness_changes=panel["changes"],
                      keyboard_peak=keys["peak"], fan_samples=sensors["fan_samples"],
                      cpu_samples=sensors["cpu_samples"], desktop_reads=source["reads"])
        usb = re.findall(r"^usb-hotplug: totals safe=(\d+) keyboards=(\d+) mice_xy=(\d+)$", log, re.M)
        result.update(zip(("safe_removals", "keyboards", "mice_xy"), map(int, usb[-1] if usb else (0,0,0))))
        result["wheel_both_ways"] = bool(re.search(
            r"^usb-hotplug: wheel slot=\d+ width=\d+ up=1 down=1$", log, re.M))
        result["volume_keys"] = re.findall(r"^air72-audio: (F1[012]) volume=\d+ result=0$", log, re.M)
        result["jack_routes"] = re.findall(
            r"^audio-jack: present=[01] output=([01]) playback_stopped=[01] ok=1$", log, re.M)
        result["sensor_panel"] = "desktools: settings-sensors " in log
        result["light_keys"] = {k:sensors.get(k, 0) for k in ("dim", "raise", "kbd_dim", "kbd_raise")}
    if battery or dim:
        result.update(verify_battery_transition(log))
    if dim:
        light = fields("air72-backlight")
        saved, dims = light.get("saved", 0), light.get("dims", 0)
        if (not 139 < saved <= 2777 or not dims or result["battery_samples"] < 30 or
                light != dict(saved=saved, lower=max(139, saved//2), dims=dims, restores=dims,
                              refused=0, pending=0, handback=0)):
            raise ValueError("Incomplete on-battery dim and live restore")
        timer = fields("desktop-battery-dim")
        if (timer.get("dims") != dims or timer.get("shortest_us", 0) < 60_000_000 or
                not 0 < timer.get("input_restores", 0) <= dims):
            raise ValueError("Missing desktop idle interval or input restore on battery")
        result.update(light)
        result.update(timer)
    return result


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


def discharge_power(log, windows, *, panel=False):
    """Average pack power over the same four intervals as the package counter."""
    verify_gpu_policy(log)
    def records(tag, expression):
        matches = []
        for line in log.splitlines():
            if line.startswith(tag + ":"):
                row = re.fullmatch(tag + ": " + expression, line)
                if not row:
                    raise ValueError(f"Malformed {tag} record")
                matches.append(tuple(map(int, row.groups())))
        return matches

    final = records("air72-pack-result", r"started=1 stopped=1 rows=(\d+) overflow=0 "
                    r"attempts=(\d+) rejected=(\d+) error=0")
    spans = records("air72-pack-window", r"phase=(\d) start=(\d+) end=(\d+)")
    points = records("air72-pack", r"gen=(\d+) start=(\d+) end=(\d+) ac=([01]) uv=(\d+) "
                     r"ua=(-?\d+) uah=(\d+) soc=(\d+)")
    if len(final) != 1 or len(spans) != 4 or not 2 <= len(points) == final[0][0] <= 128:
        raise ValueError("Incomplete discharge run")
    if panel:
        interval = records("desktop-panel-trial", r"start=(\d+) dim_begin=(\d+) dim_end=(\d+) "
                           r"restore_begin=(\d+) restore_end=(\d+) invalid=0")
        duty = records("air72-backlight", r"saved=(\d+) lower=(\d+) dims=1 restores=1 "
                       r"refused=0 pending=0 handback=0")
        if len(interval) != 1 or len(duty) != 1:
            raise ValueError("Missing panel timing or hardware readback")
        saved, lower = duty[0]
        origin, dim, dim_done, restore, restored = interval[0]
        if (not 139 < saved <= 2777 or lower != max(139, saved//2) or
                not 0 < origin < origin+20_000_000 <= spans[0][1] or
                not origin+64_000_000 <= dim <= dim_done <= origin+65_000_000 or
                not origin+133_000_000 <= restore <= restored <= origin+134_000_000 or
                spans[3][2] >= origin+180_000_000):
            raise ValueError("Unexpected PWM duty or panel schedule")
        # More than one full SMC sample interval on each side, including
        # the interpolation points outside each clipped integration window.
        for i, begin, end in ((0, dim, dim_done), (2, restore, restored)):
            if spans[i][2]+5_000_000 > begin or end+5_000_000 > spans[i+1][1]:
                raise ValueError("Panel change too close to a measurement window")
    _, attempts, rejected = final[0]
    if attempts < len(points)+rejected or attempts < points[-1][0]:
        raise ValueError("Invalid sampling totals")
    last_end = last_gen = 0
    for gen, start, end, _, uv, ua, charge, soc in points:
        if (not last_end < start <= end <= start+1000000 or gen <= last_gen or
                not 6000000 <= uv <= 16000000 or abs(ua) > 32767000 or
                not 0 < charge < 65535000 or not 0 <= soc <= 100):
            raise ValueError("Invalid battery sample")
        last_end, last_gen = end, gen

    # Require a continuous discharge across all windows and intervening
    # settles. Permit AC transitions outside this bracket during startup.
    first, last = spans[0][1], spans[-1][2]
    begin = max((n for n,p in enumerate(points) if p[2] <= first), default=-1)
    finish = next((n for n,p in enumerate(points) if p[1] >= last), -1)
    if begin < 0 or finish <= begin:
        raise ValueError("Missing battery samples around measurement")
    used = points[begin:finish+1]
    for n, (gen, start, end, ac, uv, ua, charge, soc) in enumerate(used):
        if ac or ua >= 0 or (n and (gen != used[n-1][0]+1 or end-used[n-1][2] > 4000000)):
            raise ValueError("AC present, non-discharge current or missing sample")

    samples = [((p[1]+p[2])//2, -p[4]*p[5]) for p in used]
    total = previous = 0
    areas = []
    for index, (phase, start, end) in enumerate(spans):
        row = windows[index]
        if phase != index or start <= previous or end-start != row["us"]:
            raise ValueError("Inconsistent discharge window")
        # Linear interpolation at each clipped boundary, then integrate
        # voltage times signed current. Exclude time between windows.
        area = 0
        for (t, a), (u, b) in zip(samples, samples[1:]):
            left, right = max(start, t), min(end, u)
            if left < right:
                mean = a + (b-a)*(left+right-2*t)/(2*(u-t))
                area += mean*(right-left)
        row["battery_mw"] = round(area/row["us"]/1e9)
        previous = end
        total += area
        areas.append(area)
    result = dict(battery_mw=round(total/sum(w["us"] for w in windows)/1e9),
                  battery_samples=len(samples), first_soc=used[0][7], last_soc=used[-1][7])
    if panel:
        for label, indices, duty in (("original", (0, 3), saved), ("dimmed", (1, 2), lower)):
            length = sum(windows[i]["us"] for i in indices)
            result[label] = dict(duty=duty, battery_mw=round(sum(areas[i] for i in indices)/length/1e9))
        result["battery_difference_mw"] = result["original"]["battery_mw"] - result["dimmed"]["battery_mw"]
    return result


def compare(log, *, park=False, idle=False, rc6=False, discharge=False, panel=False):
    discharge = discharge or panel
    if discharge and re.search(r"^(desktop-panel-trial|air72-backlight):", log, re.M):
        panel = True
    idle = idle or rc6
    if (idle and park) or (discharge and (idle or park)):
        raise ValueError("Select one comparison")
    if not discharge and any(s.startswith("air72-pack") for s in log.splitlines()):
        raise ValueError("Select the discharge profile")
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
        if (row["phase"] != index or row[policy] != int(not discharge and index in (1, 2)) or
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
    if discharge:
        report = {**summary(rows), **discharge_power(log, rows, panel=panel)}
        if panel:
            report["original"].update(summary([rows[0], rows[3]]))
            report["dimmed"].update(summary(rows[1:3]))
        return {"discharge": report, "windows": rows}
    return {"baseline": summary([rows[0], rows[3]]), policy: summary(rows[1:3]), "windows": rows}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--park", action="store_true")
    mode.add_argument("--idle", action="store_true")
    mode.add_argument("--rc6", action="store_true")
    mode.add_argument("--discharge", action="store_true")
    mode.add_argument("--panel", action="store_true", help="require a paired backlight discharge run")
    mode.add_argument("--home", action="store_true", help="verify interactive desktop graphics and handback")
    mode.add_argument("--battery", action="store_true", help="verify ordinary Home AC to battery to AC")
    mode.add_argument("--s3-entry", action="store_true", help="verify attended S3 startup only, requires boot.log")
    mode.add_argument("--s3-return", action="store_true", help="verify awake CPU return and PCI resources")
    mode.add_argument("--s3-controller", action="store_true", help="require physical ECSS and GN46 preparation and rollback")
    mode.add_argument("--s3-methods", action="store_true", help="require private Air firmware transition and hardware handback")
    mode.add_argument("--s3-prepared", action="store_true", help="require private Darwin policy, delayed timer pause and console checkpoints")
    mode.add_argument("--s3-joined", action="store_true", help="require vector checks inside the armed interval")
    mode.add_argument("--s3-peers", action="store_true", help="verify awake PCIe pause and restore")
    mode.add_argument("--s3-wake", action="store_true", help="verify isolated awake lid and power button sources")
    mode.add_argument("--s3-route", action="store_true", help="verify awake lid route samples and USB rebuild")
    mode.add_argument("--s3-lid", action="store_true", help="require the attended lid signal and USB rebuild")
    mode.add_argument("--s3-reset", action="store_true", help="require EC initialization and a full USB rebuild")
    mode.add_argument("--s3-connect", action="store_true", help="require Air ECSS initialization before wake vector checks")
    mode.add_argument("--s3-vector", action="store_true", help="require awake wake vector publication and withdrawal")
    mode.add_argument("--s3-irq", action="store_true", help="require the parked interrupt and timer rehearsal")
    mode.add_argument("--s3-state", action="store_true", help="verify Air xHCI save and restore across lid arming")
    mode.add_argument("--s3-xhci", action="store_true", help="verify USB halt and restart across lid arming")
    mode.add_argument("--s3-arm", action="store_true", help="verify lid arming cycles and workspace reopening")
    mode.add_argument("--s3-events", action="store_true", help="verify ACPI mode and lid event rollback")
    mode.add_argument("--s3-rehearse", action="store_true", help="verify the awake Air wake page rehearsal")
    mode.add_argument("--s3-inventory", action="store_true", help="verify the read-only Air sleep resource check")
    mode.add_argument("--standby", action="store_true", help="require AC then sustained battery idle")
    mode.add_argument("--sleep", action="store_true", help="verify attended Air7,2 connected idle and wake")
    mode.add_argument("--services", action="store_true", help="verify ordinary Home device lifecycle")
    mode.add_argument("--dim", action="store_true", help="verify battery idle dim and live restore")
    parser.add_argument("--wake-log", type=Path, help="verify the matching wake.log")
    parser.add_argument("--resume-log", type=Path, help="verify normal scheduling and remount in exit.log")
    parser.add_argument("--short-before-long", type=int, metavar="N", action="append",
                        help="one count per long light, two groups from revision 4 or four for a "
                             "2,1 PCI detail signal on marked boots. The third group may reach five "
                             "for pci-detail=2 or six from pci-detail=3. A leading five or six on "
                             "pci-detail=4 starts a four-count PCI root access signal. Optionally include the full second "
                             "copy from revision 12")
    args = parser.parse_args()
    if args.short_before_long is not None and not args.s3_entry:
        parser.error("--short-before-long requires --s3-entry")
    if args.resume_log and not args.wake_log:
        parser.error("--resume-log requires --wake-log")
    if args.wake_log and not args.s3_entry:
        parser.error("--wake-log requires --s3-entry")
    log = args.log.read_text(errors="replace")
    if args.s3_entry:
        result = {"startup": verify_entry_start(log)}
        if args.wake_log:
            receipt = args.wake_log.read_bytes()
            result["receipt"] = verify_wake_receipt(args.log.read_bytes(), receipt, args.log.parent.name)
            stages = {}
            if result["startup"]["revision"] >= 27:
                for name in HOME_STAGES + SECOND_STAGES:
                    path = args.log.parent / name
                    if path.is_file():
                        stages[name] = path.read_bytes()
                result["progress"], reader = verify_home_checkpoints(receipt, stages)
                if reader is not None:
                    result["reader"] = reader
            if args.resume_log:
                result["continuation"] = verify_kernel_return(args.log.read_bytes(), receipt,
                                                            args.resume_log.read_bytes(), args.log.parent.name, stages)
        if args.short_before_long is not None:
            result["operator"] = wake_observation(result["startup"]["revision"], *args.short_before_long,
                                                  pci_detail=result["startup"].get("pci_detail", False))
    elif (args.s3_inventory or args.s3_rehearse or args.s3_events or args.s3_arm or args.s3_xhci or
            args.s3_state or args.s3_irq or args.s3_vector or args.s3_connect or args.s3_reset or
            args.s3_lid or args.s3_route or args.s3_wake or args.s3_peers or args.s3_joined or args.s3_prepared or args.s3_methods or args.s3_controller or args.s3_return):
        result = {"inventory": verify_s3_inventory(
            log, rehearsal=args.s3_rehearse, event_check=args.s3_events, arm=args.s3_arm,
            xhci=args.s3_xhci, state=args.s3_state, irq=args.s3_irq, vector=args.s3_vector,
            connect=args.s3_connect, reset=args.s3_reset, lid=args.s3_lid, route=args.s3_route, wake=args.s3_wake,
            peers=args.s3_peers, joined=args.s3_joined, prepared=args.s3_prepared, methods=args.s3_methods,
            controller_trial=args.s3_controller, return_trial=args.s3_return)}
    elif args.sleep or args.standby:
        result = {"home": verify_home(log,services=True,battery=args.standby),
                  "sleep": verify_sleep(log,sustained=args.standby)}
    elif args.home or args.battery or args.dim or args.services:
        result = {"home": verify_home(log, battery=args.battery, dim=args.dim, services=args.services)}
    else:
        result = compare(log, park=args.park, idle=args.idle, rc6=args.rc6, discharge=args.discharge, panel=args.panel)
    for mode, counters in result.items():
        print(mode, counters)
