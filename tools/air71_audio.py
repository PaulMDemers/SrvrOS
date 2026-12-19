"""Early C7s observer only. Quiet control bits do not grant D3 ownership."""
import re
from intel_joint import joint_capture, ENDPOINT


def pch_samples(lines):
    if len(lines) != 3 or lines[0] != "air71-audio: v=1 pch=216 command=6 pm=8 pcm=0 samples=2 retired=1 writes=0":
        raise ValueError("PCH identity, ownership or mapping handback")
    keys = "us cap ctrl wake irq corb rirb position streams run reset interrupts".split()
    samples = []
    for n, line in enumerate(lines[1:]):
        match = re.fullmatch(f"air71-audio: n={n} " + " ".join(k + r"=([0-9]{1,20})" for k in keys), line)
        if not match:
            raise ValueError("PCH sample layout")
        s = dict(zip(keys, map(int, match.groups())))
        if not 0 < s["us"] < 2**64 or any(s[k] >= 2**width-1 for k, width in
                zip(keys[1:], (16, 32, 16, 32, 8, 8, 32))):
            raise ValueError("Invalid PCH register")
        cap = s["cap"]
        count = (cap >> 12) + ((cap >> 8) & 15) + ((cap >> 3) & 31)
        if not 1 <= count <= 30 or cap & 6 == 6:
            raise ValueError("Invalid stream capabilities")
        if s["ctrl"] & 1:
            if s["streams"] != count or max(s["run"], s["reset"], s["interrupts"]) >= 1 << count:
                raise ValueError("Stream control coverage")
            s["dma_enabled"] = bool(s["run"] or (s["corb"] | s["rirb"]) & 2 or s["position"] & 1)
        else:
            if any(s[k] for k in keys[3:]):
                raise ValueError("Unexpected controls while in reset")
            s["dma_enabled"] = None
        samples.append(s)
    a, b = samples
    if not 1000 <= b["us"] - a["us"] <= 20000:
        raise ValueError("PCH sampling interval")
    return dict(samples=samples, stable=all(a[k] == b[k] for k in keys[1:]),
                bus_master=True, pcm_owner=False, power_state="D0", d3_authorized=False)


def audio_result(data):
    def evidence(name):
        return [line for line in data[name].decode(errors="replace").splitlines()
                if line.startswith(("air71-audio:", "intel-ring-entry-hda:", "intel-ring-entry-owner:"))]
    lines = evidence("boot.log")
    if lines != evidence("exit.log"):
        raise ValueError("Audio records disagree")
    pch = [line for line in lines if line.startswith("air71-audio:")]
    if len(pch) == 1 and re.fullmatch(r"air71-audio: v=1 refused=[1-4] writes=0", pch[0]):
        return dict(complete=False, refusal=pch[0])
    audio = pch_samples(pch)
    joint = joint_capture("\n".join(lines).replace("intel-ring-entry-hda:", "intel-joint-hda:")
                          .replace("intel-ring-entry-owner:", "intel-joint-summary:"), subsystem=0x011a106b)
    if not joint:
        raise ValueError("Missing display audio lease")
    owner, phases = joint["summary"], joint["phases"]
    expected = dict(entry=1, admission=0, state=4, reason=0, pinned=0, retained=0,
                    hda_state=2, hda_reason=0, hda_complete=1, hda_phases=3, hda_checks=1,
                    hda_attempts=2, hda_writes=2, hda_pins=0, hda_retained=0,
                    root_maps=1, root_retired=1, borrows=4, returns=4, inspection=0)
    if any(owner[k] != v for k, v in expected.items()) or len(phases) != 4:
        raise ValueError("Incomplete display audio handback")
    if not 0 < owner["begin"] <= owner["hda_begin"] < owner["hda_end"] <= owner["end"] <= audio["samples"][0]["us"]:
        raise ValueError("Audio ownership timeline")
    last = owner["hda_begin"]
    for phase, command in zip(phases, (6, 2, 2, 6)):
        summary, endpoint = phase["summary"], phase["endpoint"]
        if (not phase["quiet"] or endpoint["command"] != command or
                any(endpoint[k] != phases[0]["endpoint"][k] for k in ENDPOINT if k != "command") or
                not last <= summary["begin"] < summary["end"] <= owner["hda_end"]):
            raise ValueError("Display audio activity or endpoint changed")
        last = summary["end"]
    return dict(complete=True, pch=audio, display=dict(quiet=True, power_state="D0",
                commands=[6, 2, 2, 6], lease_released=True, d3_authorized=False))


def pch_comparison(lines, cpu, latency):
    """Join verified command intervals with C7s waits, excluding guard time."""
    records = [line for line in lines if line.startswith("ap-pch:")]
    if len(records) != 17 or len(cpu) != 32:
        raise ValueError("Missing PCH brackets")
    match = re.fullmatch(r"ap-pch: v=1 stage=24 rounds=16 stores=2 safe=1 complete=1 "
                         r"us=(\d{1,6}),(\d{1,6}),(\d{1,6}),(\d{1,6})", records[0])
    if not match:
        raise ValueError("Incomplete PCH inhibit or restoration")
    begin, disable, restore, end = map(int, match.groups())
    points = latency["points"]
    if not (points[1]["us"][1] <= begin < disable < restore < end <= points[2]["us"][0]
            and restore-disable <= 150000 and end-begin <= 240000):
        raise ValueError("PCH controls outside phase")
    for point in points:
        devices = [d for d in point["devices"] if d["bdf"] == 216]
        if len(devices) != 1 or devices[0]["power_state"] or not devices[0]["bus_master"]:
            raise ValueError("PCH baseline or restored command changed")
    last = begin
    brackets = []
    for n, line in enumerate(records[1:], 9):
        row = cpu[n-1]
        command = 2 if 13 <= n <= 20 else 6
        m = re.fullmatch(rf"ap-pch: n={n} command={command} us=(\d{{1,6}}),(\d{{1,6}})", line)
        if not m or row["round"] != n or row["hint"] != 0x32:
            raise ValueError("Wrong PCH command or C7s round")
        a, b = map(int, m.groups())
        r = row["rc6"]
        if not (last <= a <= r["us"][0] < r["us"][3]+r["burst"][-1][0] <= b <= end and b-a <= 16000):
            raise ValueError("PCH command does not bracket idle")
        low, high = ((begin, disable) if n <= 12 else
                     (disable, restore) if n <= 20 else (restore, end))
        if not low <= a < b <= high:
            raise ValueError("PCH command overlaps transition")
        brackets.append(dict(round=n, command=command, us=[a, b]))
        last = b
    phases = {}
    for label, group in (("enabled", cpu[8:12]), ("inhibited", cpu[12:20]), ("restored", cpu[20:24])):
        sums = {k: sum(row[k] for row in group) for k in ("tsc", "tsc2", "c7_0", "c7_2", "p2", "p3", "p6", "p7")}
        percent = {k: round(100*sums[k]/sums["tsc2" if k == "c7_2" else "tsc"], 4)
                   for k in ("c7_0", "c7_2", "p2", "p3", "p6", "p7")}
        phases[label] = dict(rounds=len(group), totals=sums, percent=percent)
    return dict(brackets=brackets, inhibited_us=restore-disable, phases=phases, restored=True)


def link_result(data, audio):
    """Report pending events intact. A stable latch can still be pending."""
    def records(name):
        return [line for line in data[name].decode(errors="replace").splitlines()
                if line.startswith(("air71-audio:", "air71-link:"))]

    rows = records("boot.log")
    if len(rows) != 5 or rows != records("exit.log"):
        raise ValueError("Missing or conflicting PCH link receipts")
    fields = "pmc pmcsr state intsts icis corbsts rirbsts wp rp rwp ssync bases tags formats buffers status".split()
    widths = (16, 16, 16, 32, 16, 8, 8, 16, 16, 16, 32, 3, 8, 8, 8, 8)
    samples = []
    for n, a in enumerate(audio["samples"]):
        match = re.fullmatch(f"air71-link: n={n} " + " ".join(k + r"=([0-9]{1,10})" for k in fields),
                             rows[2*n+2])
        if not match or a["cap"] != 0x4401 or a["streams"] != 8 or not a["ctrl"] & 1:
            raise ValueError("PCH link layout or reset")
        s = dict(zip(fields, map(int, match.groups())))
        if (any(s[k] >= 1 << w for k, w in zip(fields, widths)) or s["pmcsr"] != 8 or
                not 1 <= s["pmc"] & 7 <= 3 or s["state"] & 0x8000 or s["intsts"] == 0xffffffff or
                s["icis"] == 65535 or max(s["corbsts"], s["rirbsts"]) == 255):
            raise ValueError("Invalid PCH link registers")
        s.update(pme_d3hot=bool(s["pmc"] & 0x4000), pme_enabled=bool(s["pmcsr"] & 256),
                 pme_pending=bool(s["pmcsr"] & 0x8000), enabled_events=a["wake"] & s["state"],
                 unsolicited_enabled=bool(a["ctrl"] & 256), busy=bool(s["icis"] & 1),
                 response_valid=bool(s["icis"] & 2))
        samples.append(s)
    return dict(samples=samples, stable=audio["stable"] and samples[0] == samples[1],
                codec_power="unknown", d3_authorized=False)


def response_result(data, pch, link):
    """IC and IR can outlive their issuer. Never infer current codec power."""
    def records(name):
        return [line for line in data[name].decode(errors="replace").splitlines()
                if line.startswith(("air71-link:", "air71-response:"))]

    rows = records("boot.log")
    if len(rows) != 4 or rows != records("exit.log"):
        raise ValueError("Missing or conflicting retained response records")
    fields = "corbsize rirbsize threshold observed command response".split()
    samples = []
    for n, (a, s) in enumerate(zip(pch["samples"], link["samples"])):
        match = re.fullmatch(f"air71-response: n={n} " + " ".join(k + r"=([0-9]{1,10})" for k in fields),
                             rows[2*n+1])
        if not match or not rows[2*n].startswith(f"air71-link: n={n} "):
            raise ValueError("Unpaired retained response")
        r = dict(zip(fields, map(int, match.groups())))
        if (r["corbsize"] != 0x42 or r["rirbsize"] != 0x42 or r["threshold"] > 255 or
                r["observed"] > 1 or max(r["command"], r["response"]) >= 2**32):
            raise ValueError("Unexpected PCH ring or response fields")
        if r["observed"]:
            if (s["icis"] != 2 or a["ctrl"] != 1 or a["corb"] or a["rirb"] or
                    a["dma_enabled"] or a["reset"]):
                raise ValueError("Response without idle valid status")
            cmd = r["command"]
            r.update(codec=cmd >> 28, node=(cmd >> 20) & 255,
                     verb12=(cmd >> 8) & 4095, payload8=cmd & 255)
        elif r["command"] or r["response"]:
            raise ValueError("Unobserved command or response")
        samples.append(r)
    stable = link["stable"] and samples[0] == samples[1]
    return dict(samples=samples, stable=stable, captured=bool(stable and samples[0]["observed"]),
                attribution="unknown", codec_power="unknown", d3_authorized=False)


def codec_result(data, link, response):
    """v12 live GET_POWER_STATE evidence, separate from the retained reply."""
    expected = dict(pmc=51267, pmcsr=8, state=1, intsts=0, icis=2, corbsts=0, rirbsts=1,
                    wp=186, rp=186, rwp=186, ssync=0, bases=3, tags=0, formats=0, buffers=0, status=0)
    if (not response["captured"] or not link["stable"] or
            any(s[k] != v for s in link["samples"] for k, v in expected.items()) or
            any((s["command"], s["response"], s["threshold"]) != (0xf0002, 0x100300, 0)
                for s in response["samples"])):
        raise ValueError("Unverified immediate command handover")
    rows = [[s for s in data[name].decode(errors="replace").splitlines()
             if s.startswith(("air71-codec:", "air71-power:"))] for name in ("boot.log", "exit.log")]
    if (rows[0] != rows[1] or len(rows[0]) != 25 or rows[0][0] !=
            "air71-codec: v=1 stage=4 gets=90 stores=270 retired=1 complete=1 d3=0"):
        raise ValueError("Incomplete or conflicting CS4208 query")
    nodes = []
    for n, line in enumerate(rows[0][1:], 1):
        match = re.fullmatch(f"air71-power: node={n} " + r"first=([0-9]{1,4}) second=([0-9]{1,4})", line)
        if not match:
            raise ValueError("Malformed CS4208 power record")
        samples = []
        for raw in map(int, match.groups()):
            if raw & ~0x6ff or (raw & 15) > 4 or (raw >> 4 & 15) > 4:
                raise ValueError("Invalid CS4208 power response")
            samples.append(dict(raw=raw, requested=raw & 15, actual=raw >> 4 & 15,
                                clock_stop_ok=bool(raw & 512), settings_reset=bool(raw & 1024)))
        nodes.append(dict(node=n, samples=samples, stable=samples[0] == samples[1]))
    return dict(afg=nodes[0], widgets=nodes[1:], stable=all(n["stable"] for n in nodes),
                d3_authorized=False)


def route_result(data, *, restart=False):
    """v13 compares actual readbacks. Never interpret latched bits as new events."""
    rows = [[s for s in data[name].decode(errors="replace").splitlines()
             if s.startswith("air71-route")] for name in ("boot.log", "exit.log")]
    if rows[0] != rows[1] or len(rows[0]) != 109:
        raise ValueError("Missing or conflicting route records")
    images = []
    # Each of the three inventories has three identity/revision brackets.
    commands = 3 * (3 * 3 + 8) + 3  # plus the independent tag bracket
    for p in range(3):
        head = re.fullmatch(f"air71-route-wake: p={p} ctrl=8,1,0,1,0,0,1 gpio=" +
                            r"([0-9]{1,10}(?:,[0-9]{1,10}){7})", rows[0][36*p])
        if not head:
            raise ValueError("Wake state or inventory order changed")
        values = list(map(int, head[1].split(",")))
        if values[0] >= 0xffffffff or max(values[1:]) > 255 or values[7] & 64:
            raise ValueError("Invalid GPIO or AFG controls")
        gpio = dict(zip("caps data enable direction wake unsolicited sticky afg_unsol".split(), values))
        nodes = []
        for n in range(2, 37):
            m = re.fullmatch(f"air71-route: p={p} n={n} d=" +
                             r"([0-9]{1,10}(?:,[0-9]{1,10}){14})", rows[0][p*36+n-1])
            if not m:
                raise ValueError("Invalid route order or width")
            raw = list(map(int, m[1].split(",")))
            cap, count, conn, sel, pc, config, pin, sense, unsol, stream, fmt, out, *amps = raw
            kind = (cap >> 20) & 15
            inputs = max(count, 1) if cap & 2 else 0
            links = [(conn >> (8*i)) & 255 for i in range(min(count, 3))]
            if (max(raw) >= 0xffffffff or (n <= 15 and kind > 1) or (16 <= n <= 34 and kind != 4)
                    or count > 3 or bool(count) != bool(cap & 256) or (not count and conn)
                    or any(not 2 <= x <= 36 for x in links) or sel >= max(1, count)
                    or pin > 255 or (kind != 4 and (pc or config or pin or sense))
                    or (sense and not pc & 4) or unsol & ~0xbf or (unsol and not cap & 128)
                    or stream > 255 or fmt > 65535 or (kind > 1 and (stream or fmt))
                    or (out and not cap & 4) or any(amps[inputs:])
                    or max([out]+amps) > (65535 if cap & 1 else 255)):
                raise ValueError("Inconsistent route capabilities or controls")
            commands += (1 + 2*bool(count) + (count > 1) + 3*(kind == 4) + bool(pc & 4)
                         + bool(cap & 128) + 2*(kind < 2) + (inputs + bool(cap & 4))*(1 + (cap & 1)))
            nodes.append(dict(node=n, caps=cap, connections=links, raw_list=conn, select=sel,
                              selected=links[sel] if count else None, pin_caps=pc, config=config,
                              pin=pin, sense=sense, unsolicited=bool(unsol & 128), tag=unsol & 63,
                              stream=stream, format=fmt, output_amp=out, input_amps=amps[:inputs]))
        images.append(dict(gpio=gpio, nodes=nodes))
    match = re.fullmatch(r"air71-routes: v=(?:1|2 rechecks=([0-9]{1,2})) passes=3 batches=10 commands=([0-9]{1,4}) stores=([0-9]{1,5}) "
                         r"sets=([012]) tag=(0|62) returned=0 same=([01]) verified=([01]) d3=0", rows[0][-1])
    if not match:
        raise ValueError("Missing route handback")
    total, stores, sets, tag, same, verified = map(int, match.groups()[1:])
    target = images[0]["nodes"][17-2]
    eligible = (images[0] == images[1] and target["caps"] == 0x400581 and not target["unsolicited"]
                and not target["tag"] and target["connections"] == [2] and target["pin_caps"] == 0x54
                and target["config"] >> 30 == 2 and not target["sense"] & 0x80000000)
    extra = {}
    allowed = {0, 1} if not sets else {1+sets*2}
    if match[1] is not None:
        rechecks = int(match[1])
        # Bind the two pre-write images to the native firmware rows.
        expected = {
            2: [0xd043d,0,0,0,0,0,0,0,0,0,0,0xffff,0,0,0],
            16: [0x40058d,1,2,0,0x1c,0x002b4020,0,0,0,0,0,0xc2c2,0,0,0],
            17: [0x400581,1,2,0,0x54,0x400000f0,0,0,0,0,0,0,0,0,0],
            18: [0x400501,1,3,0,0x50,0x90100110,0x40,0,0,0,0,0,0,0,0],
        }
        native = images[0] == images[1] and all(
            rows[0][n-1] == f"air71-route: p=0 n={n} d=" + ",".join(map(str, words))
            for n, words in expected.items())
        if rechecks > 29 or (rechecks and not native):
            raise ValueError("Recheck without matching native audio routes")
        eligible = native and rechecks == 29
        allowed = {rechecks + sets*2 + int(restart and verified)}
        extra = dict(rechecks=rechecks, native_match=native)
    if (same != (images[0] == images[1] == images[2]) or stores != total*3 or
            tag != (62 if sets == 2 else 0) or (sets and not eligible) or
            total-commands not in allowed or
            (verified and (sets != 2 or not same))):
        raise ValueError("Unverified tag change, counts or inventory comparison")
    return dict(baseline=images[0], changed=[] if same else images[1:], stable=bool(same),
                sets=sets, tag=tag, restored=bool(verified), d3_authorized=False, **extra)


def restart_result(data):
    """Require both logs and the independent post-restore codec inventory."""
    rows = [[s for s in data[name].splitlines() if s.startswith(b"air71-restart")]
            for name in ("boot.log", "exit.log")]
    if len(rows[0]) != 1 or rows[0] != rows[1]:
        raise ValueError("Missing or conflicting restart evidence")
    match = re.fullmatch(rb"air71-restart: v=1 cmd=6,2,0,2,6 writes=4 checks=5 us=([0-9]{4}) retained=62", rows[0][0])
    if not match or int(match[1]) < 1100:
        raise ValueError("Invalid restart sequence or duration")
    routes = route_result(data, restart=True)
    if not routes["restored"] or routes.get("rechecks") != 29:
        raise ValueError("Missing verified native tag restoration")
    return dict(command=[6, 2, 0, 2, 6], elapsed_us=int(match[1]), tag_retained=62,
                restored=True, d3_authorized=False)


def widget_timing(data, settle_us):
    rows = [[s for s in data[name].splitlines() if s.startswith(b"air71-settle")]
            for name in ("boot.log", "exit.log")]
    if rows[0] != rows[1] or not 3 <= len(rows[0]) <= 32:
        raise ValueError("Missing or conflicting widget timing")
    nodes = {n: [] for n in (2, 6, 7)}
    ready = {}
    previous = settle_us
    stable = 0
    for i, row in enumerate(rows[0]):
        if stable == 3 or not re.fullmatch(rb"air71-settle: i=%d( [0-9]{1,5},[0-9]{1,5},(0|48)){3}" % i, row):
            raise ValueError("Unexpected widget round")
        for n, field in zip(nodes, row.split()[2:]):
            start, end, raw = map(int, field.split(b","))
            if not previous <= start <= end < 100000 or (raw and n in ready):
                raise ValueError("Widget time or power regressed")
            if not raw and n not in ready:
                ready[n] = dict(last_d3=nodes[n][-1][:2] if nodes[n] else None,
                                first_d0=[start, end])
            nodes[n].append([start, end, raw])
            previous = end
        if len(ready) == 3:
            stable += 1
        previous += 1000
    if stable != 3:
        raise ValueError("Missing consecutive D0 confirmation")
    return dict(rounds=len(rows[0]), samples=nodes, recovery=ready, confirmed_us=end)


def crst_result(data, *, timed=False):
    """Accept only a complete terminal reset with two verified inventories."""
    restart_result(data)
    def capture(name):
        return [s for s in data[name].splitlines()
                if s.startswith((b"air71-crst", b"air71-power:", b"air71-routes:"))]
    rows = capture("boot.log")
    if rows != capture("exit.log") or len(rows) not in (50, 51):
        raise ValueError("Incomplete or conflicting link reset evidence")
    receipt = re.fullmatch(
        rb"air71-crst: v=1 stage=8 cmd=2 low=(\d{4}) settle=(\d{4}) state=1,0,1 "
        rb"commands=(\d{1,4}) sets=([01]) before=([01]) after=0 last=983042 reply=1049344", rows[-1])
    if not receipt:
        raise ValueError("Unverified reset, wake reconciliation or route restoration")
    low, settle, commands, sets, before = map(int, receipt.groups())
    timing = widget_timing(data, settle) if timed else None
    if timing:
        if timing["rounds"] > 3 and sets:
            raise ValueError("Unexpected format write after transient power")
        commands -= 3 * timing["rounds"]
    # The v14 count includes 54 bracket/GPIO reads and 34 tag operations.
    # v15 performs 54 power/identity reads, two GPIO and widget scans
    # and six optional commands for the single format restoration.
    prior = re.search(rb" commands=(\d+) ", rows[24])
    if (not prior or low < 1100 or settle < 2000 or before != sets or
            (commands-70-6*sets)*3 != 2*(int(prior[1])-88)):
        raise ValueError("Invalid reset timing or command count")
    expected = [b"air71-crst-diff: n=3 field=10 old=16401 new=0"] if sets else []
    if rows[25:-25] != expected:
        raise ValueError("Unexpected codec settings loss")
    if sets:
        dac = route_result(data, restart=True)["baseline"]["nodes"][1]
        if (dac["caps"], dac["stream"], dac["format"], dac["output_amp"]) != (0xd043d, 0, 0x4011, 0x8080):
            raise ValueError("Unverified speaker converter")
    reset_flags = []
    for n, line in enumerate(rows[-25:-1], 1):
        base = re.fullmatch(b"air71-power: node=%d first=\\d+ second=(\\d+)" % n, rows[n-1])
        m = re.fullmatch(b"air71-crst-power: n=%d raw=(\\d+) final=(\\d+)" % n, line)
        if not base or not m:
            raise ValueError("Missing link power comparison")
        raw, final = map(int, m.groups())
        if raw & ~0x4ff or (raw & 255) != final or final != int(base[1]):
            raise ValueError("Power state changed after link reset")
        if raw & 1024:
            reset_flags.append(n)
    return dict(low_us=low, settle_us=settle, sdin0=[1, 0, 1], bus_master=False,
                settings_reset=reset_flags, format_writes=sets, restored=True, d3_authorized=False,
                **({"widget_timing": timing} if timing else {}))


def audio_progress(data):
    """Logged sequence, independent of the user's physical observations."""
    rows = [[s for s in data[name].splitlines() if s.startswith(b"Audio 8")]
            for name in ("boot.log", "exit.log")]
    if rows[0] != rows[1] or len(rows[0]) != 9:
        raise ValueError("Missing or conflicting audio progress")
    steps = [80, 81, 82, 83, 84, 85, 86, 87, 89]
    for row, step in zip(rows[0], steps):
        if not row.startswith(b"Audio %d  " % step) or len(row) > 63:
            raise ValueError("Invalid or unordered audio progress")
    return steps


def ack_wait_samples(data):
    def capture(name):
        return [s for s in data[name].splitlines()
                if s.startswith((b"air71-ackwait", b"SDIN0 samples", b"  +"))]
    rows = capture("boot.log")
    if rows != capture("exit.log"):
        raise ValueError("Conflicting acknowledgement timing")
    if rows == [b"air71-ackwait: v=1 samples=0 settled=0"]:
        return []
    if len(rows) != 8 or rows[:2] != [b"air71-ackwait: v=1 samples=6 settled=1",
                                      b"SDIN0 samples after readback: complete"]:
        raise ValueError("Incomplete acknowledgement timing")
    samples = []
    for row, target in zip(rows[2:], (100, 250, 500, 1000, 2000, 4000)):
        match = re.fullmatch(rb"  \+(\d{1,4})\.\.(\d{1,4}) us  STATESTS=0", row)
        if not match:
            raise ValueError("Unexpected SDIN0 status during settling")
        start, end = map(int, match.groups())
        if not target <= start <= end <= 5000 or (not samples and end > 500) or (
                samples and start <= samples[-1][1]):
            raise ValueError("Invalid SDIN0 observation window")
        samples.append([start, end])
    return samples


def reset_stage2(data, low_us, *, bounded=False):
    """Require the actual latch samples in both copies of a completed run."""
    samples = ack_wait_samples(data) if bounded else []
    immediate = int(bool(samples))
    expected = [f"air71-s2: check=0 observed=0 low_us={low_us}".encode(),
                b"STATESTS before=1 ack=1 after=%d release=0" % immediate]
    for name in ("boot.log", "exit.log"):
        rows = [s for s in data[name].splitlines() if s.startswith((b"air71-s2:", b"STATESTS "))]
        if rows != expected or not 1100 <= low_us < 10000:
            raise ValueError("Incomplete or conflicting stage 2 checks")
    return dict(before=1, acknowledged=True, after=immediate, before_release=0, low_us=low_us,
                **({"clear_intervals_us": samples} if bounded else {}))


def preack_result(data, low_us, *, bounded=False):
    """v16 must prove the cleared latch on both sides of reset assertion."""
    result = reset_stage2(data, low_us, bounded=bounded)
    for name in ("boot.log", "exit.log"):
        rows = [s for s in data[name].splitlines() if s.startswith(b"air71-preack")]
        if rows != [b"air71-preack: high=0 held=0"]:
            raise ValueError("Missing pre-reset or reset-low SDIN0 clearance")
    return dict(**result, before_assertion=0, during_reset=0)


def d3_result(data, low_us, *, coordinated=False):
    """Validate the PMCSR sequence and outer brackets for either D3 profile."""
    def capture(name):
        return [s for s in data[name].splitlines() if s.startswith((b"air71-d3", b"D3hot "))]
    rows = capture("boot.log")
    if (rows != capture("exit.log") or len(rows) != 5 or
            rows[0] != b"D3hot  Guarded audio power cycle, then D0 recovery"):
        raise ValueError("Missing or conflicting D3hot evidence")
    header = re.fullmatch(rb"air71-d3: phase=6 stores=2 pm=8 cmd=2 in=(\d{5}) out=(\d{5}) held=(\d{5})", rows[1])
    if not header:
        raise ValueError("Unverified D0 or decode restoration")
    entry, leave, held = map(int, header.groups())
    if not (12000 <= entry < 20000 and 12000 <= leave < 20000):
        raise ValueError("Invalid power transition quiet time")
    windows = []
    for i, pm in enumerate((8, 11, 8)):
        match = re.fullmatch(f"air71-d3-window: i={i} pm={pm} ".encode() +
                             rb"us=(\d{5}) tsc=(\d{8}) c2=(\d{1,8}) c3=(\d{1,8})", rows[i+2])
        if not match:
            raise ValueError("Invalid D3hot window sequence")
        us, tsc, c2, c3 = map(int, match.groups())
        if not (10000 <= us < 15000 and us*1400 <= tsc <= us*1800 and c2+c3 <= tsc):
            raise ValueError("Invalid D3hot package counters")
        windows.append(dict(pmcsr=pm, us=us, tsc=tsc, package_c2=c2, package_c3=c3))
    if held < low_us + entry + leave + sum(w["us"] for w in windows):
        raise ValueError("Reset duration shorter than D3hot sequence")
    result = dict(bsp_awake=not coordinated, windows=windows, entry_us=entry, return_us=leave,
                reset_hold_us=held, controller_d0=True, dma_enabled=False)
    if coordinated:
        result["coordinated"] = d3_idle_result(data, windows)
    return result


def d3_idle_result(data, windows):
    """Only the nested MWAIT intervals measure coordinated residency."""
    def capture(name):
        return [s for s in data[name].splitlines() if s.startswith(b"air71-coord")]
    rows = capture("boot.log")
    if rows != capture("exit.log") or len(rows) != 4 or len(windows) != 3:
        raise ValueError("Missing or conflicting coordinated D3 evidence")
    head = re.fullmatch(rb"air71-coord: v=1 n=3 period=(\d{5}) delivered=36 irqs=36 edges=3 "
                        rb"gap=(\d{6,7}) post=(\d{6,7}) clean=1 pass=1", rows[0])
    if not head:
        raise ValueError("Incomplete second timer or RTC handback")
    period, gap, post = map(int, head.groups())
    if not 58000 <= period <= 67000 or not 990000 <= gap <= 1010000 or not 990000 <= post <= 1010000:
        raise ValueError("Invalid independent wake timing")
    samples = []
    previous = 0
    for i, outer in enumerate(windows):
        row = re.fullmatch(f"air71-coord-row: seq={33+i} hint=50 ".encode() +
                           rb"age=(\d{1,6}) us=(\d{4,5}) tick=1 backup=0 peers=1 pass=1 "
                           rb"tsc=(\d{8}) tsc2=(\d{8}) c7a=(\d{1,8}) c7b=(\d{1,8}) "
                           rb"p2=(\d{1,8}) p3=(\d{1,8}) p6=(\d{1,8}) p7=(\d{1,8})", rows[i+1])
        if not row:
            raise ValueError("Missing or failed coordinated wait")
        age, us, tsc, peer, a, b, c2, c3, c6, c7 = map(int, row.groups())
        if not (previous <= age < 400000 and 9000 <= us <= 11000 and us <= outer["us"]
                and us*1450 <= tsc <= us*1750 and tsc <= outer["tsc"]
                and tsc*9 <= peer*10 <= tsc*11 and a <= tsc and b <= peer
                and c2+c3+c6+c7 <= tsc and c2 <= outer["package_c2"] and c3 <= outer["package_c3"]
                and outer["package_c2"]-c2 + outer["package_c3"]-c3 <= outer["tsc"]-tsc):
            raise ValueError("Coordinated counters outside D3 window")
        previous = age + us + 12000
        samples.append(dict(pmcsr=outer["pmcsr"], age_us=age, us=us, tsc=tsc, peer_tsc=peer,
                            core_c7=[a, b], package_c2=c2, package_c3=c3, package_c6=c6, package_c7=c7,
                            c2_percent=100*c2/tsc, c3_percent=100*c3/tsc))
    return dict(period=period, gap_us=gap, post_us=post, waits=samples)
