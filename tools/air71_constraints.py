"""Air7,1 observer. Advertised latency and link configuration are not residency."""
import re

# Five physical connections, including the two hops to the Thunderbolt NHI.
PAIRS = {"camera": (225, 512), "wifi": (226, 768), "nvme": (229, 1024),
         "thunderbolt": (228, 1280), "nhi": (1536, 1792)}
BRIDGES = {224, 225, 226, 228, 229, 1280, 1536, 1560, 1568, 1576, 1584}


def numbers(pattern, line):
    match = re.fullmatch(pattern, line)
    if not match:
        raise ValueError("Malformed Air7,1 constraint evidence")
    values = tuple(map(int, match.groups()))
    if max(values) >= 0xffffffff:
        raise ValueError("Invalid constraint register")
    return values


def port(line, sample):
    bdf, device, cap, link, buses = numbers(
        r"air71-pcie: bdf=(\d{1,4}) dev=(\d{1,10}) cap=(\d{1,10}) link=(\d{1,10}) buses=(\d{1,8})", line)
    width = link >> 20 & 63
    speed = link >> 16 & 15
    if (bdf != sample["bdf"] or link & 3 != sample["aspm"] or link >> 16 == 65535
            or not cap & 15 or not cap >> 4 & 63 or width > (cap >> 4 & 63)
            or speed > (cap & 15) or buses > 0xffffff):
        raise ValueError("Inconsistent PCIe link or capability")
    if bdf in BRIDGES:
        if buses & 255 != bdf >> 8 or not 0 < (buses >> 8 & 255) <= buses >> 16:
            raise ValueError("Unexpected PCI bridge routing")
    elif buses:
        raise ValueError("Endpoint reported a bridge")
    return dict(**sample, link_registers=[device, cap, link, buses], speed=speed, width=width,
                training=bool(link & 1 << 27), active=bool(link & 1 << 29) if cap & 1 << 20 else None,
                clock_pm_supported=bool(cap & 1 << 18), clock_pm_enabled=bool(link & 256),
                common_clock=bool(link & 64), l1_supported=bool(cap & 2048),
                l1_enabled=bool(link & 2), l1_exit_code=cap >> 15 & 7,
                acceptable_l1_code=device >> 9 & 7 if bdf not in BRIDGES else None)


def pair(ports, ends):
    a, b = (ports[k] for k in ends)
    if (a["link_registers"][3] >> 8 & 255) != b["bdf"] >> 8:
        raise ValueError("Unexpected downstream bus")
    # Compare the two advertised exit bounds against the leaf's L1
    # tolerance. Linux drivers/pci/pcie/aspm.c accounts for one extra
    # microsecond per intervening switch. Code 7 has no finite bound.
    switch = ends == PAIRS["thunderbolt"]
    leaf = ports[1792] if switch else b
    exit_code = max(a["l1_exit_code"], b["l1_exit_code"])
    allowed = leaf["acceptable_l1_code"]
    limit = None if allowed == 7 else 1 << allowed
    bound = None if exit_code == 7 else (1 << exit_code) + int(switch)
    return dict(ends=list(ends), exit_bound_us=bound, endpoint_limit_us=limit,
                exceeds_limit=None if bound is None or limit is None else bound > limit, l1_supported=a["l1_supported"] and b["l1_supported"],
                l1_enabled=a["l1_enabled"] and b["l1_enabled"],
                matched=bool(a["width"] and a["speed"] and a["width"] == b["width"]
                             and a["speed"] == b["speed"] and not a["training"] and not b["training"]
                             and a["active"] is not False))


def well_snapshot(rows, n):
    vga, audio, *ddi = numbers(
        rf"air71-well: n={n} vga=(\d+) audio=(\d+) ddi=(\d+),(\d+),(\d+),(\d+),(\d+) writes=0", rows[0])
    match = re.fullmatch(rf"air71-well-irq: n={n} b=(\d+),(\d+),(\d+),(\d+) c=(\d+),(\d+),(\d+),(\d+)", rows[1])
    if not match:
        raise ValueError("Missing display well IRQ state")
    raw = list(map(int, match.groups()))
    if any(v > 0xffffffff or (v == 0xffffffff and i not in (1, 5)) for i, v in enumerate(raw)):
        raise ValueError("Invalid display well IRQ state")
    irq = {pipe: dict(zip(("isr", "imr", "iir", "ier"), raw[i:i+4])) for pipe, i in (("B", 0), ("C", 4))}
    return dict(vga=vga, audio=audio, ddi=ddi, irq=irq, vga_disabled=bool(vga >> 31),
                audio_output_bits=audio & 0x444, enabled_ports=[p for p, v in zip("ABCDE", ddi) if v >> 31],
                irq_quiet=all(raw[i:i+4] == [0, 0xffffffff, 0, 0] for i in (0, 4)), writes=0)


def constraints_result(data, latency, require_wm=False, require_well=False):
    tags = ("air71-pcie:", "air71-pipe:", "air71-panel-power:", "air71-wm:", "air71-well", "ap-latency:")
    def capture(name):
        return [s for s in data[name].decode(errors="replace").splitlines() if s.startswith(tags)]
    rows = capture("boot.log")
    if rows != capture("exit.log"):
        raise ValueError("Conflicting Air7,1 constraint evidence")
    rows = [s for s in rows if not s.startswith("ap-latency:")]
    wm = require_wm or any(s.startswith("air71-wm:") for s in rows)
    well = require_well or any(s.startswith("air71-well") for s in rows)
    stride = 4 if well else 2 if wm else 1
    if (well and not wm) or len(rows) != 64+2*stride or not latency or len(latency["points"]) != 4:
        raise ValueError("Incomplete Air7,1 constraint samples")
    points = []
    for i, sample in enumerate(latency["points"]):
        frame, plane = numbers(rf"air71-pipe: after={sample['after']} frame=(\d{{1,10}}) plane=(\d{{1,10}})",
                               rows[16*i])
        if plane != 0x98000400 or len(sample["devices"]) != 17:
            raise ValueError("Unexpected Air7,1 panel or device count")
        ports = {dev["bdf"]: port(rows[16*i+j], dev)
                 for j, dev in enumerate(sample["devices"][2:], 1)}
        links = {name: pair(ports, ends) for name, ends in PAIRS.items()}
        delta = (frame - points[-1]["frame"]) & 0xffffffff if points else None
        points.append(dict(after=sample["after"], us=sample["us"], frame=frame, frame_delta=delta,
                           ports=list(ports.values()), links=links))
    panel = []
    for n, line in enumerate(rows[64::stride]):
        values = numbers(rf"air71-panel-power: n={n} us=(\d{{1,5}}) wells=" +
                         r"(\d+),(\d+),(\d+),(\d+) lp=(\d+),(\d+),(\d+) psr=(\d+),(\d+) retired=" + ("6" if well else "3"), line)
        us, wells, lp, ctl, status = values[0], values[1:5], values[5:8], values[8], values[9]
        if us >= 50000 or (n and us < panel[0]["us"] + 20000) or not all(w & 1 << 30 for w in wells):
            raise ValueError("Invalid display power or sampling time")
        panel.append(dict(us=us, wells=wells, requests=[bool(w >> 31) for w in wells],
                          watermarks=lp, enabled=[bool(w >> 31) for w in lp],
                          psr_control=ctl, psr_status=status, psr_enabled=bool(ctl >> 31),
                          psr_state=status >> 29))
        if wm:
            values = numbers(rf"air71-wm: n={n} wm0=(\d+),(\d+),(\d+) sprite=(\d+),(\d+),(\d+) misc=(\d+)",
                             rows[65+stride*n])
            panel[-1]["watermark_config"] = dict(
                wm0=[dict(primary=v >> 16, sprite=(v >> 8) & 255, cursor=v & 255) for v in values[:3]],
                lp_sprite=[v & 2047 for v in values[3:6]], misc=values[6],
                partition_5_6=bool(values[6] & 1), raw=values,
                well_requests=dict(zip(("bios", "driver", "kvmr", "debug"), panel[-1]["requests"])))
        if well:
            panel[-1]["dependencies"] = well_snapshot(rows[66+stride*n:68+stride*n], n)
    if wm and panel[0]["watermark_config"] != panel[1]["watermark_config"]:
        raise ValueError("Unstable Air7,1 watermark configuration")
    result = dict(boundaries=points, post_handback=panel, live_ltr="unknown", link_residency="unknown")
    if well:
        result["dependencies_stable"] = panel[0]["dependencies"] == panel[1]["dependencies"]
        result["well_release_tested"] = False
    return result


def transfer_result(data, constraints):
    expected = "air71-transfer: v=1 states=1,3,2,3,1 writes=4 restored=1 verified=1 pass=1"
    for name in ("boot.log", "exit.log"):
        rows = data[name].decode(errors="replace").splitlines()
        if [s for s in rows if s.startswith("air71-transfer:")] != [expected]:
            raise ValueError("Missing or unverified display request transfer")
        if not any(s.startswith("air71-well-irq: n=1 ") for s in rows[:rows.index(expected)]):
            raise ValueError("Transfer before display dependency checks")
    if not constraints.get("dependencies_stable") or len(constraints["post_handback"]) != 2:
        raise ValueError("Unstable display dependencies before transfer")
    for panel in constraints["post_handback"]:
        deps = panel["dependencies"]
        if (tuple(panel["wells"]) != (0xc0000000,) + (0x40000000,)*3 or tuple(panel["watermarks"]) != (0,)*3
                or tuple(panel["watermark_config"]["raw"]) != (7895096,)*3 + (0,)*4
                or panel["psr_control"] or panel["psr_status"] or not deps["irq_quiet"]
                or deps["vga"] != 2147494144 or deps["audio"] or deps["ddi"] != [2147483665, 0, 0, 0, 128]):
            raise ValueError("Unexpected initial display state for request transfer")
    return dict(requests=["bios", "both", "driver", "both", "bios"], writes=4,
                restored=True, dependencies_verified=True, power_down_tested=False)


def marker_result(data):
    """Require matching painted waits bracketing both operations and the clear."""
    def capture(name):
        return [s for s in data[name].decode(errors="replace").splitlines()
                if s.startswith(("air71-marker:", "air71-control:", "air71-transfer:"))]

    rows = capture("boot.log")
    if rows != capture("exit.log") or len(rows) != 9 or rows[2] != (
            "air71-control: states=1,1,1,1,1 writes=0 verified=1 pass=1") or rows[5] != (
            "air71-transfer: v=1 states=1,3,2,3,1 writes=4 restored=1 verified=1 pass=1"):
        raise ValueError("Incomplete or conflicting display comparison")
    stages = []
    previous = 0
    for n, (index, seconds) in enumerate(zip((0, 1, 3, 4, 6, 7, 8), (6, 2, 2, 2, 2, 3, 2))):
        start, end, painted = numbers(rf"air71-marker: step={n} start=(\d+) end=(\d+) painted=(\d+)", rows[index])
        if start < previous or not painted or not seconds*1000000 <= end-start <= seconds*1000000+500000:
            raise ValueError("Invalid display checkpoint timing or paint")
        if n in (2, 4) and start-previous < 20100:
            raise ValueError("Short display verification interval")
        stages.append(dict(step=n, start_us=start, end_us=end, cells=painted))
        previous = end
    return dict(checkpoints=stages, control_writes=0, transfer_writes=4, visual_continuity="operator required")


def gate_audio_result(data):
    """Powered control and transfer only. A quiet link still needs recovery."""
    marker_result(data)

    def rows(name):
        return [s for s in data[name].decode(errors="replace").splitlines()
                if s.startswith(("air71-gate-hda:", "air71-marker:", "air71-control:", "air71-transfer:"))]

    log = rows("boot.log")
    if log != rows("exit.log") or len(log) != 13:
        raise ValueError("Incomplete or conflicting display audio samples")
    fields = ("wake", "state", "global", "irq", "sync", "corb", "rirb", "icis")
    pattern = " ".join(name + r"=(\d+)" for name in fields)
    samples = []
    for n, index in enumerate((2, 3, 7, 8)):
        values = numbers(rf"air71-gate-hda: n={n} cmd=6 pm=0 gctl=1 {pattern} "
                         r"sd=(\d+),(\d+),(\d+) samples=2 retired=1 off=0", log[index])
        if any(v >= (1 << bits)-1 for v, bits in zip(values, (16, 16, 16, 32, 32, 8, 8, 16, 8, 8, 8))):
            raise ValueError("Invalid display audio status")
        samples.append(values)
    if len(set(samples)) != 1:
        raise ValueError("Display audio state changed across comparison")
    sample = dict(zip(fields, samples[0]))
    sample["stream_status"] = list(samples[0][8:])
    return dict(status=sample, snapshots=4, passes=8, command=6, gctl=1, power_down_tested=False,
                blockers=["bus mastering enabled", "link out of reset", "recovery unverified"])


def display_reply_result(data):
    """Inspect controller latches. Equality cannot prove who submitted a verb."""
    gate = gate_audio_result(data)
    if gate["status"] != dict({"global": 0}, wake=0, state=1, irq=0, sync=0, corb=0, rirb=0,
                               icis=2, stream_status=[0, 0, 0]):
        raise ValueError("Unexpected display link or immediate status")

    def rows(name):
        return [s for s in data[name].decode(errors="replace").splitlines()
                if s.startswith(("air71-gate-hda:", "air71-display-reply:"))]

    log = rows("boot.log")
    if log != rows("exit.log") or len(log) != 8:
        raise ValueError("Incomplete or conflicting display reply evidence")
    samples = []
    for n in range(4):
        if not log[2*n].startswith(f"air71-gate-hda: n={n} "):
            raise ValueError("Misplaced display reply")
        values = numbers(rf"air71-display-reply: n={n} command=(\d+) response=(\d+) "
                         r"sizes=(\d+),(\d+) threshold=(\d+) reads=4 ack=0 reset=0", log[2*n+1])
        if max(values[2:4]) >= 255 or values[4] >= 65535:
            raise ValueError("Invalid display link context")
        samples.append(values)
    if len(set(samples)) != 1:
        raise ValueError("Display reply or ring configuration changed")
    command, response, corb, rirb, threshold = samples[0]
    # Compare only exact root queries against this unit's Ubuntu HDMI codec.
    reference = {0x000f0000: ("vendor_id", 0x80862808), 0x000f0002: ("revision_id", 0x100000)}
    query, expected = reference.get(command, (None, None))
    return dict(command=command, response=response, codec=command >> 28, node=(command >> 20) & 255,
                verb12=(command >> 8) & 4095, payload8=command & 255, root_query=query,
                matches_reference=expected == response, attribution="unknown", pairs=16,
                corb_size=corb, rirb_size=rirb, threshold=threshold, reset_tested=False,
                recovery_verified=False, power_down_tested=False)


def display_vendor_result(data):
    """Only the v20 fixed vendor GET after the powered transfer."""
    prior = display_reply_result(data)
    if (prior["command"], prior["response"], prior["corb_size"], prior["rirb_size"],
            prior["threshold"]) != (0x878100, 0, 66, 66, 0):
        raise ValueError("Unexpected inherited HDMI transaction")

    def rows(name):
        return [s for s in data[name].decode(errors="replace").splitlines()
                if s.startswith(("air71-marker:", "air71-hdmi:"))]

    log = rows("boot.log")
    if log != rows("exit.log") or len(log) != 8:
        raise ValueError("Incomplete or conflicting HDMI query")
    value, elapsed = numbers(
        r"air71-hdmi: v=1 pci=6,2,6 prior=8880384 ack=1 get=9404672 response=(\d+) us=(\d+) "
        r"valid=1 state=1 wake=0 maps=5 retired=5 reset=0 set=0 restored=1", log[5])
    if elapsed >= 5000:
        raise ValueError("Late HDMI response")
    return dict(command=0x008f8100, response=value, extra_pins_converters=bool(value & 1),
                dp12_features=bool(value & 2), other_bits=value & ~3, elapsed_us=elapsed,
                pci_command=[6, 2, 6], pci_restored=True, retained_get=True,
                wake_acknowledged=False, link_reset=False, power_down_tested=False)


def hdmi_widgets_result(data, *, hwake=False, hreset=False, hmark=False, h04=False, hprof=False, joined=False, wpulse=False):
    """Reconstruct each pass from the advertised topology, independently of the kernel."""
    prior = display_reply_result(data)
    if (prior["command"], prior["response"], prior["corb_size"], prior["rirb_size"],
            prior["threshold"]) != (0x878100, 0, 66, 66, 0):
        raise ValueError("Unexpected inherited HDMI state")

    def rows(name):
        return [s for s in data[name].decode(errors="replace").splitlines()
                if s.startswith(("air71-marker:", "air71-hdmi:", "air71-hget:",
                                 "air71-htag:", "air71-sdin:", "air71-hreset:", "air71-hmark:", "air71-h04:", "air71-hprof:", "air71-wpulse:"))]

    log = rows("boot.log")
    if log != rows("exit.log") or not 10 <= len(log) <= 152:
        raise ValueError("Missing or conflicting HDMI capture")
    evidence = {}
    if wpulse:
        if not (joined and hprof and h04 and hmark and hreset) or len(log) != 149:
            raise ValueError("Missing physical well pulse or recovery records")
        before, after, down, up, us, tsc, c2, c3 = numbers(
            r"air71-wpulse: v=1 active=1 routes=2 frames=(\d+),(\d+) states=1,3,2,0,2,3,1 "
            r"edges=2 off=1 on=1 restored=1 down_us=(\d+) up_us=(\d+) us=(\d+) "
            r"tsc=(\d+) c2=(\d+) c3=(\d+)", log[-29])
        if (max(before, after) >= 0xffffffff or not 1 <= (after-before) % 2**32 <= 6
                or max(down, up) >= 1000 or not 500 <= us < 1000
                or not 1400 * us <= tsc <= 1800 * us or c2 + c3 > tsc):
            raise ValueError("Invalid well power timing, scanout or package counters")
        evidence["well_pulse"] = dict(frames=[before, after], off_verified=True, restored=True,
                                      down_us=down, up_us=up, sample_us=us, tsc=tsc, c2=c2, c3=c3,
                                      coordinated=False, active_bsp=True)
        del log[-29]
    if joined and not hprof:
        raise ValueError("Missing HDMI ownership profile")
    if hprof:
        if not h04 or len(log) != 148:
            raise ValueError("Missing HDMI profile")
        boundary = "joined=104 " if joined else ""
        setup, first, tag, second, wake, guards, cost, reserve, admit, recovered, returned = numbers(
            r"air71-hprof: setup=(\d+) first=(\d+) tag=(\d+) second=(\d+) wake=(\d+) "
            rf"guards=(\d+) guard_us=(\d+) pairs=226 {boundary}reserve=(\d+) admit=(\d+) "
            r"recovered=(\d+) returned=(\d+)", log[-28])
        if (not 0 < setup < first < tag < second < wake < admit < 45000
                or reserve != (11000 if wpulse else 8000) + 2 * max(first - setup, second - tag)
                or admit + reserve >= 75000 or not admit < recovered < 75000
                or not recovered < returned < 100000 or not guards or cost > returned):
            raise ValueError("Invalid HDMI recovery budget or handback")
        evidence["profile"] = dict(setup_us=setup, first_us=first-setup, tag_us=tag-first,
                                   second_us=second-tag, wake_us=wake-second, guards=guards,
                                   guard_us=cost, paired=226, reserve_us=reserve, admit_us=admit,
                                   recovered_us=recovered, returned_us=returned)
        if joined:
            evidence["profile"]["joined"] = 104
        del log[-28]
    if h04:
        if not hmark or len(log) != 147:
            raise ValueError("Missing HDMI preparation checkpoints")
        times = [numbers(rf"air71-h04: n={n} elapsed_us=(\d+)", row)[0]
                 for n, row in enumerate(log[-27:-6], 1)]
        paint, gate = numbers(r"air71-h04: count=21 paint_us=(\d+) gate_us=(\d+)", log[-6])
        if (times != sorted(times) or not 4000 <= times[0] <= times[-1] <= gate < 45000
                or paint > gate - times[0]):
            raise ValueError("Invalid H04 timing or reset admission")
        if hprof and (times[0] < wake or admit < gate):
            raise ValueError("HDMI profile outside H04 interval")
        evidence["preparation"] = dict(elapsed_us=times, paint_us=paint, gate_us=gate)
        del log[-27:-5]
    if hmark:
        if not hreset or len(log) != 125 or log[-5] != "air71-hmark: v=1 steps=13":
            raise ValueError("Missing or incomplete HDMI owner checkpoints")
        evidence["owner_checkpoints"] = 13
        del log[-5]
    hwake = hwake or hreset
    if hwake:
        if len(log) != (124 if hreset else 67) or log[-6 if hreset else -5] != "air71-htag: commands=4 tag=62 restored=0 enable=0":
            raise ValueError("Missing disabled HDMI tag round trip")
        immediate, elapsed = numbers(
            r"air71-sdin: before=1 ack=1 immediate=([01]) final=0 reasserted=0 us=(\d+)", log[-5 if hreset else -4])
        if hreset:
            low, settle, cmd = numbers(
                r"air71-hreset: phase=9 edges=2 low=(\d+) settle=(\d+) presence=1 first_cmd=(\d+) icis=0", log[-4])
            if not 1100 <= low < 10000 or not 2000 <= settle < 10000 or cmd not in (0, 0x8f8100):
                raise ValueError("Invalid display link reset timing or retained command")
            if wpulse and low < 1100 + us + down + up:
                raise ValueError("Power pulse exceeds link reset interval")
            maps = 7 if wpulse else 6
            longest, = numbers(
                r"air71-hdmi: v=4 pci=6,2,6 reads=115 icis_ack=116 max_us=(\d+) complete=1 "
                rf"valid=1 state=1 wake=0 maps={maps} retired={maps} reset=1 sets=2 restored=1", log[-3])
            evidence.update(low_us=low, settle_us=settle, first_cmd=cmd, presence_retained=True)
        else:
            longest, = numbers(
                r"air71-hdmi: v=3 pci=6,2,6 reads=59 icis_ack=61 max_us=(\d+) complete=1 "
                r"valid=1 wake=0 maps=5 retired=5 reset=0 sets=2 restored=1", log[-3])
        if hprof and (wake-second < elapsed or recovered-admit < low+settle+1000):
            raise ValueError("HDMI profile too short for recorded delays")
        if h04 and times[0] < elapsed:
            raise ValueError("H04 precedes completion of the wake observation")
        if not 4000 <= elapsed < 10000 or longest >= 5000:
            raise ValueError("Invalid HDMI acknowledgement or command interval")
        count = 113 if hreset else 57  # Two additional tag readbacks are reported separately.
        evidence.update(tag_sequence=[0, 62, 0], sets=2, state_immediate=immediate,
                        state_final=int(hreset), observation_us=elapsed, state_writes=1)
    else:
        count, ack, longest = numbers(
            r"air71-hdmi: v=2 pci=6,2,6 gets=(\d+) ack=(\d+) max_us=(\d+) complete=1 "
            r"valid=1 state=1 wake=0 maps=5 retired=5 reset=0 set=0 restored=1", log[-3])
        if count != ack or count != len(log)-8 or longest >= 5000:
            raise ValueError("Invalid HDMI command count or deadline")
    index = 0

    def read(node, op):
        nonlocal index
        if index >= count:
            raise ValueError("Short HDMI pass")
        value, = numbers(rf"air71-hget: i={index} cmd={(node << 20) | op} value=(\d+)", log[5+index])
        index += 1
        return value

    def scan():
        vendor, rev, root = read(0, 0xf0000), read(0, 0xf0002), read(0, 0xf0004)
        func, span = read(1, 0xf0005), read(1, 0xf0004)
        if ((vendor, rev, root) != (0x80862808, 0x100000, 0x10001) or func & 127 != 1
                or span != 0x20002):
            raise ValueError("Wrong HDMI codec or node range")
        caps = {n: read(n, 0xf0009) for n in (2, 3)}
        if ({(v >> 20) & 15 for v in caps.values()} != {0, 4}
                or not all(v & 0x200 for v in caps.values())):
            raise ValueError("Expected one digital output and one digital pin")
        group = dict(function=func, nodes=span, subsystem=read(1, 0xf2000))
        widgets = {1: group}
        for n in (1, 2, 3):
            if n == 1:
                item, cap = group, 0x400 | (func & 128)
            else:
                cap = caps[n]
                kind = (cap >> 20) & 15
                widgets[n] = item = dict(caps=cap, role="converter" if kind == 0 else "pin")
            if cap & 0x400:
                item["supported_power"] = read(n, 0xf000f)
                power = read(n, 0xf0500)
                item.update(power=power, requested=power & 15, actual=(power >> 4) & 15,
                            power_error=bool(power & 256))
            if cap & 128:
                events = read(n, 0xf0800)
                item.update(unsolicited=events, enabled=bool(events & 128), tag=events & 63)
            if n == 1:
                continue
            if kind == 0:
                item.update(stream_channel=read(n, 0xf0600), fmt=read(n, 0xa0000), digital=read(n, 0xf0d00))
                continue
            pin = read(n, 0xf000c)
            item.update(pin_caps=pin, default=read(n, 0xf1c00), control=read(n, 0xf0700))
            if pin & 4:
                item["sense"] = read(n, 0xf0900)
            if cap & 4:
                item["amp"] = [read(n, 0xba000)]
                if cap & 1:
                    item["amp"].append(read(n, 0xb8000))
            if cap & 0x100:
                item["connections"] = read(n, 0xf000e)
                if item["connections"] & 127:
                    item.update(first_list=read(n, 0xf0200), selected=read(n, 0xf0100))
        return dict(vendor=vendor, revision=rev, widgets=widgets)

    if read(8, 0xf8100):
        raise ValueError("Unexpected HDMI vendor configuration")
    first = scan()
    if hwake and read(3, 0xf0800) != 0:
        raise ValueError("Unexpected initial HDMI event tag")
    second = scan()
    if hwake:
        baseline = (0x80862808, 0x100000, 0x10001, 1, 0x20002, 0x6611, 0x40778d,
                    0x80860101, 0xc0000009, 0x233, 0x80000009, 0x33, 0, 0x31,
                    0x800001, 0x80000009, 0x33, 0, 0x9000094, 0x18560010, 0x40,
                    0, 0, 0x80, 1, 2, 0)
        if first != second or tuple(int(row.split("value=")[1]) for row in log[6:33]) != baseline:
            raise ValueError("HDMI configuration differs from the qualified snapshot")
    if any(first["widgets"][n]["caps"] != second["widgets"][n]["caps"] for n in (2, 3)):
        raise ValueError("HDMI capabilities changed between passes")
    passes = [first, second]
    if hreset:
        if index != 56 or read(8, 0xf8100) or read(8, 0xf8100):
            raise ValueError("Unexpected vendor configuration across display link reset")
        passes.extend([scan(), scan()])
        if any(snapshot != first for snapshot in passes[2:]):
            raise ValueError("Display audio configuration changed across reset")
    if read(8, 0xf8100) or index != count:
        raise ValueError("Invalid final HDMI vendor query")
    return dict(passes=passes, stable=first == second, gets=count + 2 * hwake, longest_us=longest,
                pci_restored=True, retained_get=True, wake_acknowledged=hwake, reset_tested=hreset, **evidence)
