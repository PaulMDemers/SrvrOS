"""Check one collected Air Home exit snapshot against the staged release."""
import argparse
from pathlib import Path
import re


# Expected readbacks from a verified Air initialization. Policy and FCE
# include hardware-maintained bits that differ from the command payload.
MAC_READBACK = {
    "route": (0x03ff0223, 0x41201),
    "policy": (0x7f1020, 0xa2090, 0x47d01f0f, 0x13),
    "protect": (0x7f40003, 0x7f42004, 0x1742004, 0x3f42084),
    "contention": (0x1742004, 0x3f42084, 0x583f, 0xffff20),
    "txsw": (0x601, 0x40000, 0, 0),
    "beacon": (0xf8f0e8e0, 0x6f77d0c8),
    "vht": (0xe3f42004, 0xe3f42084, 0xe3f42104, 0xedcba980),
    "buffer": (0x1fbf1f1f, 0xfe9f, 0x77723c1f, 0),
    "fce": (5, 0x03ff0223),
    "ampdu": (0xaaa99887, 0x03ff0223),
}


RF_REGISTERS = (*range(1, 16), 19, 20, 21, *range(23, 39), *range(64, 74))
RF_WRITES = bytes.fromhex("01 11 73 30 00 41 00 00 00 0c 00 00 00 00 00 20 22 12 00 33 00 00 "
                          "00 00 00 00 00 00 00 00 00 00 00 2f 00 80 01 04 00 08 08 40 d0 93")


# Independent reconstruction of the Air band, bandwidth and PA inventory.
CHANNEL_REGS = (0x13c8, 0x13a0, 0x518, 0x13a8, 0x13b4, 0x80050000, 0x80060000) + tuple(
    0x80000000 | (bank << 16) | reg for bank, reg in (
        (0,17), (7,6), (7,7), (7,8), (7,58), (7,59), (7,60), (7,76), (7,77),
        (0,16), (0,18), (0,39), (6,12), (6,17), (6,24), (6,39), (6,42), (6,127),
        (7,5), (7,9), (7,70), (7,71), (7,78), (7,79), (6,45), *((6,n) for n in range(50,60))))
CHANNEL_IDLE = (0, 0, 1, 0x6c6c6c6c, 0xc9540000, 0, 0,
                0, 16, 16, 0, 16, 16, 138, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 18, 0, 0, 0) + (0,)*11
CHANNEL_G20 = (0x50007, 0x3e0002, 1, 0x63707400, 0x89040000, 0x45, 0x44,
               0, 64, 64, 3, 64, 64, 170, 64, 64, 32, 0, 0x36, 0x55, 0, 0x21, 0x32, 0xeb,
               0x84, 64, 0, 0, 0, 0, 0, 0x33, 2, 2, 8, 8, 10, 10, 5, 5, 2, 2)


def check_channel(records, result):
    if len(records) != 42:
        raise ValueError(f"warm channel inventory stopped after {len(records)} of 42 words")
    before = tuple(int(r.get("before", "-1"), 0) for r in records)
    expected = list(CHANNEL_G20)
    for start, end in ((19, 24), (31, 42)):
        if not before[start]:
            expected[start:end] = CHANNEL_IDLE[start:end]
    for i, row in enumerate(records):
        if (row.get("index") != str(i) or int(row.get("address", "-1"), 0) != CHANNEL_REGS[i] or
                int(row.get("idle", "-1"), 0) != CHANNEL_IDLE[i] or before[i] != expected[i]):
            raise ValueError(f"unexpected warm channel word {i} at {CHANNEL_REGS[i]:#x}, read {before[i]:#x}")
    changes = [i for i,v in enumerate(before) if v != CHANNEL_IDLE[i]]
    counts = dict(sampled=42, verified=42, complete=1, writes=len(changes),
                  commands=74 + 3*sum(i >= 5 for i in changes))
    if any(result.get(k) != str(v) for k,v in counts.items()):
        raise ValueError(f"warm channel setup incomplete or inconsistent, writes {result.get('writes')}, "
                         f"verified {result.get('verified')}, commands {result.get('commands')}")


class PartialRun(ValueError):
    """A verified subset of the attended checklist."""


class ReconnectedAtExit(PartialRun):
    """Both connections passed, but the second retired when Home closed."""


class OneCycle(PartialRun):
    """First connection passed, but there is no second connection to verify."""


def analyze(text, release):
    return _analyze(text, release, auto=False)


def analyze_auto(text, release):
    """Check a warm, credential-free discovery run. Return the firmware path."""
    return _analyze(text, release, auto=True)


def _analyze(text, release, auto):
    if not re.fullmatch("[0-9a-f]{16}", release):
        raise ValueError("invalid release")
    if auto:
        session = text
        if "desktop-home: starting deskd" in text or "Password: " in text:
            raise ValueError("unexpected interactive session")
    else:
        # A reopened desktop may retain the earlier run in its snapshot.
        _, start, session = text.rpartition("desktop-home: starting deskd;")
        if not start or "desktop-home: returned complete=yes" not in session:
            raise ValueError("incomplete Home session")
    lines = session.splitlines()
    options = [line.split() for line in lines if line.startswith("desktop-home: options=")]
    profile = "srvros.usb-network=edimax5" + ("-auto" if auto else "")
    if (len(options) != 1 or [v for v in options[0] if v.startswith("srvros.desktop-release=")] !=
            ["srvros.desktop-release=" + release] or
            [v for v in options[0] if v.startswith("srvros.usb-network=")] != [profile]):
        raise ValueError("wrong release or network profile")

    def rows(tag):
        return [dict(re.findall(r"(\w+)=(-?\w+)", line)) for line in lines if line.startswith(tag + ": ")]

    def require(row, **expected):
        for field, value in expected.items():
            if row.get(field) != str(value):
                raise ValueError(f"expected {field}={value}, got {row.get(field, 'missing')}")

    def one(tag):
        records = rows(tag)
        if len(records) != 1:
            raise ValueError(f"expected one {tag} record, got {len(records)}")
        return records[0]

    if auto:
        result = one("air-edimax-auto-result")
        require(result, available=1, parked=1)
        if any(rows(tag) for tag in ("wifi-ui-command", "wifi-stream5-keys", "air-edimax-data",
                                     "wifi-encrypted5", "wifi-desktop5-connection", "air-edimax-rejected")):
            raise ValueError("unexpected network command or key exchange")
    mode = "cold"  # Early releases recorded only the upload counters.
    if rows("air-edimax-start"):
        startup = one("air-edimax-start")
        mode = startup.get("mode")
        steps = {"cold": 1, "resident": 8, "reload": 9}
        if mode not in steps:
            detail = ""
            if rows("wifi-firmware-progress"):
                progress = one("wifi-firmware-progress")
                register = int(progress.get("last_register", "-1"), 0)
                value = int(progress.get("last_value", "-1"), 0)
                if register >= 0 and value >= 0:
                    detail = f", last read {register:#x}={value:#x}"
                    if startup.get("step") == "55" and (register, value) == (0x1004, 0x7003):
                        detail += ", CSR and BBP still in reset, MCU not sampled after pulse"
            raise ValueError(f"Edimax startup refused at step {startup.get('step')}{detail}")
        require(startup, step=steps[mode])
        if int(startup.get("mcu", "-1"), 0) != int(mode != "cold"):
            raise ValueError("unexpected MCU state")
    if auto:
        require(result, prepared=1)
    warm = mode == "resident"
    reuse = bool(rows("air-edimax-reuse"))
    channel = reuse and one("air-edimax-reuse").get("version") == "2"
    if not channel and (rows("air-edimax-channel") or rows("air-edimax-channel-value")):
        raise ValueError("unexpected warm channel takeover")
    if reuse:
        if not warm or rows("air-edimax-wlan") or rows("air-edimax-mac-reset"):
            raise ValueError("conflicting WLAN reset and firmware reuse evidence")
        require(one("air-edimax-reuse"), version=2 if channel else 1, wlan_reset=0, rf_reset=0, loader_reset=0)
        if (int(startup.get("mac", "-1"), 0) not in (0, 0x20) or
                int(startup.get("wpdma", "-1"), 0) != 0x30 or
                int(startup.get("usb", "-1"), 0) != 0xc00000 or
                int(startup.get("status", "-1"), 0) & 3):
            raise ValueError("unexpected MAC or DMA state on firmware reuse")
    if rows("air-edimax-mac-reset") or (auto and mode != "cold" and not reuse):
        mac = one("air-edimax-mac-reset")
        require(mac, sampled=1, mcu_sampled=1)
        control = int(mac.get("before", "-1"), 0)
        released = control == 0x7003
        require(mac, attempted=int(released))
        if (control not in (0, 0x20, 0x7003) or
                int(mac.get("disabled", "-1"), 0) != (0x20 if released else control) or
                not rows("air-edimax-wlan")):
            raise ValueError("invalid post-pulse MAC reset or disabled readback")
    if rows("air-edimax-wlan") or mode == "reload":
        pulse = one("air-edimax-wlan")
        require(pulse, edges=2, pulsed=1)
        before = int(pulse["before"], 0)
        clock_word = int(pulse["clocks"], 0)
        if (mode == "cold" or before not in (0xff000003, 0xff000013) or
                int(pulse["released"], 0) != before or not 0 <= clock_word < 0xffffffff or
                clock_word & 0xc00000 != 0xc00000 or int(pulse["asic"], 0) != 0x76100002 or
                int(pulse["mac_id"], 0) != 0x76502000 or int(pulse["mcu_after"], 0) != int(warm)):
            raise ValueError("unverified WLAN reset or unstable MCU")
    require(one("wifi-firmware-progress"), prepared=int(not warm), reset=int(not warm), upload=int(not warm))
    require(one("wifi-firmware"), result=0, chunks=0 if warm else 6, mac_disabled=1, quarantined=0)

    if reuse or rows("wifi-mcu-capture"):
        capture = one("wifi-mcu-capture")
        if capture.get("validated") != "1":
            raise ValueError(f"MCU reply failed before clock setup (sent {capture.get('sent')}, "
                             f"received {capture.get('received')}, completion {capture.get('cc')})")
        require(capture, sent=16, received=16, decoded=1, sequence=1, event=0,
                reported_length=8, mac_disabled=1, failed=0)
        require(one("wifi-radio-reset"), result=0, released=1, prepared=1)
    clock = one("wifi-clock")
    before = int(clock.get("pbf_before", "-1"), 0)
    if clock.get("complete") != "1":
        raise ValueError(f"Packet-buffer clock check stopped with status {clock.get('status')} "
                         f"at {before:#x}, before network selection")
    retained = warm and before == 0x80c00
    written = int(not retained)
    require(clock, status=0, reads=6, write_attempted=written, submitted=written, written=written)
    if (before != (0x80c00 if retained else 0x80000) or int(clock.get("pbf_after", "-1"), 0) != 0x80c00 or
            any(int(clock.get(f"mac_{when}", "-1"), 0) or int(clock.get(f"status_{when}", "-1"), 0) & 3
                for when in ("before", "after"))):
        raise ValueError("unverified packet-buffer clocks or active MAC")

    if warm:
        for name, target in MAC_READBACK.items():
            tag = "wifi-mac-" + name
            group = one(tag)
            if group.get("complete") != "1":
                values = [hex(int(r["before"], 0)) for r in rows(tag + "-value") if "before" in r]
                raise ValueError(f"Resident {tag} stopped with status {group.get('status')}, "
                                 f"submitted={group.get('submitted')}, before={','.join(values)}")
            require(group, status=0, attempted=1, submitted=1, batches_attempted=1, batches_completed=1,
                    ack_mask=1, reads=4 + 2*len(target))
            for boundary in ("before", "after"):
                if (int(group.get("mac_" + boundary, "-1"), 0) != 0 or
                        int(group.get("core_" + boundary, "-1"), 0) != 0xf000f200):
                    raise ValueError(f"invalid resident {tag} MAC or core {boundary} command")
            data = rows(tag + "-value")
            if [r.get("index") for r in data] != [str(i) for i in range(len(target))]:
                raise ValueError(f"missing or unordered resident {tag} readback")
            before = tuple(int(r.get("before", "-1"), 0) for r in data)
            after = tuple(int(r.get("after", "-1"), 0) for r in data)
            if after != target:
                raise ValueError(f"unverified resident {tag} readback")
            if name == "route":
                valid = before in ((0x03ff0233, 0x41040), target)
            elif name == "fce":
                valid = before == target
            elif name == "ampdu":
                valid = before in ((0xffffffff, 0x03ff0223), target)
            else:
                valid = all(0 <= value < 0xffffffff for value in before)
            if not valid:
                raise ValueError(f"invalid resident {tag} starting values")
        for tag in ("wifi-mac-fixed", "wifi-mac-board"):
            require(one(tag), status=0, complete=1, verified=4, writes=4, submitted=32, reads=28)

        require(one("wifi-ant-snapshot"), status=0, complete=1, reads=11, submitted=11, writes=0)
        snapshot = rows("wifi-ant-snapshot-value")
        antenna = rows("wifi-ant-init-value")
        indices = [str(i) for i in range(5)]
        if any([r.get("index") for r in group] != indices for group in (snapshot, antenna)):
            raise ValueError("incomplete antenna snapshot or readback")
        prior = tuple(int(r["value"], 0) for r in snapshot)
        fields, setup = one("wifi-ant-fields"), one("wifi-ant-init")
        if fields.get("complete") != "1" or setup.get("complete") != "1":
            values = ",".join(map(hex, prior))
            raise ValueError(f"Resident antenna setup stopped with snapshot={values}, "
                             f"field transfers={fields.get('submitted')}, writes={setup.get('writes')}")
        require(fields, status=0, valid=1, blocks=2, failed=0, guard_errors=0)
        require(setup, status=0, verified=5, writes=5, submitted=40, reads=35, guard_errors=0)
        wlan, combo, cfg, coex0, coex3 = prior
        if (wlan not in (0xff000003, 0xff000013) or combo >> 16 not in (0xc0, 0xe0) or
                cfg != 0x33ffef or coex0 not in (0x6f008847, 0x6f008843) or coex3 not in (1, 0x19)):
            raise ValueError("unexpected antenna controller state")
        expected = (wlan, (combo & 0xffff0000) | 0x7ff, cfg, 0x6f008843, 0x19)
        if (tuple(int(r["before"], 0) for r in antenna) != prior or
                tuple(int(r["after"], 0) for r in antenna) != expected):
            raise ValueError("antenna snapshot changed or readback lost clock state")

        probe = one("wifi-rf-probe")
        require(probe, status=0, complete=1, reply_valid=1, received=16, bank=0, reg=22, writes=0)
        trim = int(probe.get("value", "-1"), 0)
        if trim not in (0, 0x44):
            raise ValueError(f"unexpected starting frequency trim {trim:#x}")
        table = one("wifi-rf-table")
        require(table, status=0, complete=1, operations=616, submitted=616, reads=528,
                exchanges=88, acks=44, observed=44)
        values = rows("wifi-rf-table-value")
        if len(values) != 44:
            raise ValueError("missing central RF readbacks")
        triplet = tuple(int(r["observed"], 0) for r in values[4:7])
        # RF0:6 bits 3:1 carry the closed-loop calibration code. Keep the
        # actual byte for mismatch accounting. Legacy reset logs stay exact.
        r5, r6, r7 = triplet
        retained_rf = triplet == (0x47, 0x39, 1)
        if reuse:
            retained_rf = (r5, r7) in ((0x47, 1), (0x48, 0)) and (r6 & ~0x0e) == 0x31
            baseline = one("air-edimax-idle")
            if baseline.get("complete") != "1":
                raise ValueError(f"warm idle setup stopped after {baseline.get('writes')} writes and "
                                 f"{baseline.get('verified')} final readbacks")
            require(baseline, attempted=1, writes=11, verified=11)
            if not retained_rf:
                raise ValueError("unexpected RF profile on resident takeover")
        bank = one("wifi-rf-bank5")
        if bank.get("complete") != "1":
            raise ValueError(f"RF bank 5 stopped after {bank.get('submitted')} transfers, "
                             f"RF0:5..7={','.join(map(hex, triplet))}, trim={trim:#x}")
        if not reuse and not rows("air-edimax-wlan"):
            raise ValueError("missing resident WLAN reset evidence")
        if retained_rf:
            tail = rows("wifi-mac-tail-value")
            addresses = (0x13b0, 0x1314, 0x1318, 0x131c, 0x1320, 0x1324, 0x13d4, 0x13d8, 0x13dc)
            power = [(int(r["address"], 0), int(r["value"], 0)) for r in tail if int(r["address"], 0) in addresses]
            expected_power = (0x2f2f1b1b,) + (0,)*8
            if reuse:
                expected_power = (0x2f2f0505, 0x3d3d3f3f, 0x3d3d3c3f, 0x3f3f3c3f, 0x3d3d3f3f,
                                  0x3c3f, 0x3c003c, 0x3c3c003f, 0x3c3c003c)
                if [int(r["value"], 0) for r in tail if int(r["address"], 0) == 0x208] != [0x30]:
                    raise ValueError("missing inherited DMA snapshot")
            if trim != 0x44 or power != list(zip(addresses, expected_power)):
                raise ValueError("retained RF without verified trim and transmit-power baseline")
        elif triplet != (0, 0, 0):
            raise ValueError("unknown central RF readback")
        mask = sum(1 << i for i, v in enumerate(triplet, 4) if v != RF_WRITES[i])
        require(table, equal=len(RF_WRITES) - mask.bit_count())
        if int(table["mismatch_mask"], 0) != mask:
            raise ValueError("incorrect central RF mismatch mask")
        for i, row in enumerate(values):
            expected = triplet[i-4] if 4 <= i <= 6 else RF_WRITES[i]
            require(row, index=i, expected=RF_WRITES[i], observed=expected)
            if int(row["address"], 0) != 0x80000000 + RF_REGISTERS[i]:
                raise ValueError("incorrect central RF address")
        if channel:
            check_channel(rows("air-edimax-channel-value"), one("air-edimax-channel"))
        if channel or rows("wifi-5ghz-band"):
            band = one("wifi-5ghz-band")
            if band.get("complete") != "1":
                prior = rows("wifi-5ghz-prereq-value")
                detail = ", ".join(hex(int(r["value"], 0)) for r in prior)
                raise ValueError(f"5 GHz band setup stopped in phase {band.get('phase')} after "
                                 f"{band.get('operations')} operations, initial settings [{detail}]")
            require(band, status=0, restored=1, phase=7, operations=2507, network_out=0)
        require(one("wifi-trim5-fields"), status=0, valid=1, blocks=2, failed=0)
        require(one("wifi-trim5"), status=0, complete=1, valid=1, restored=int(trim == 0),
                operations=3767, submitted=3767, trim=68)
        if trim:
            front = [r for r in rows("wifi-frontend-value") if r.get("index") == "41"]
            if len(front) != 1 or int(front[0]["address"], 0) != 0x80000016 or int(front[0]["value"], 0) != trim:
                raise ValueError("frequency trim changed after initial RF probe")
            require(one("wifi-trim5-takeover"), initial=68, normalized=1, final=0)
        elif rows("wifi-trim5-takeover"):
            raise ValueError("unexpected trim takeover")

    if auto:
        if mode == "cold":
            raise ValueError("cold firmware startup cannot verify a warm restart")
        for line in lines:
            if line.startswith("wifi-") and " status=" in line and "complete=0" in line.split():
                raise ValueError("radio stopped at " + line[:150])
        require(one("wifi-eapol5"), complete=1, eapol_tx=0, keys=0, authenticated=0)
        require(one("wifi-join5"), ok=1, exchange=1, assoc=1, leave=1, unsafe=0,
                restored=1, authenticated=0, ip_data=0)
        require(one("wifi-desktop-reconnect5-final"), version=1, complete=0, connections=0,
                disconnects=0, provider_retired=0, return_safe=1)
        require(one("wifi-desktop5-final"), started=1, connected=0, requested_disconnect=0,
                retired=0, return_safe=1)
        require(result, published=1, visible=1, return_safe=1)
        return mode

    if rows("air-edimax-rejected"):
        rejected = one("air-edimax-rejected")
        require(rejected, dma_retired=1)
        require(one("air-edimax-abort"), parent=1, return_safe=1)
        stages = (("auth", "authentication"), ("assoc", "association"), ("m1", "WPA2 message 1"),
                  ("m2", "WPA2 message 2"), ("m3", "WPA2 message 3"))
        if any(rejected.get(key) not in ("0", "1") for key, _ in stages):
            raise ValueError("incomplete handshake evidence")
        stage = next((name for key, name in stages if rejected[key] == "0"), "key installation")
        raise ValueError(f"Connect {rejected.get('generation', '?')} stopped at {stage}. "
                         "USB transfers retired. Inspect wifi-handshake5-response for details.")
    if rows("air-edimax-dhcp-abort"):
        abort = one("air-edimax-dhcp-abort")
        require(abort, dma_retired=1)
        require(one("wifi-desktop-reconnect5-final"), complete=0, provider_retired=1, return_safe=1)
        reason = {"3": "timed out", "4": "hit the polling limit", "9": "received a NAK"}.get(abort.get("reason"))
        if not reason or abort.get("generation") not in ("1", "2") or abort.get("retries") not in ("0", "1"):
            raise ValueError("incomplete DHCP failure evidence")
        raise ValueError(f"Connect {abort['generation']} stopped after WPA2. DHCP {reason} "
                         f"with {abort['retries']} request retries. USB transfers and provider retired.")
    checks = rows("air-edimax-data")
    closed = rows("wifi-desktop5-connection")
    count = len(checks)
    if count not in (1, 2) or len(closed) != count:
        raise ValueError(f"found {len(checks)} network checks and {len(closed)} retirements")
    commands = [(r.get("role"), r.get("action"), r.get("result"), r.get("generation"))
                for r in rows("wifi-ui-command")]
    expected = [("settings", action, "0", str(i)) for i in range(1, count+1)
                for action in ("connect", "disconnect")]
    at_exit = count == 2 and commands == expected[:-1]
    if at_exit:
        # A missing command alone is ambiguous. Require the desktop exit to
        # fall between the second data check and its terminal cleanup.
        order = [line.split(":", 1)[0] for line in lines if line.startswith(
            ("air-edimax-data: ", "deskd: exited ", "wifi-desktop5-connection: "))]
        if order != ["air-edimax-data", "wifi-desktop5-connection", "air-edimax-data",
                     "deskd", "wifi-desktop5-connection"]:
            raise ValueError("no evidence of Home exit during the second connection")
        require(one("wifi-desktop5-final"), started=1, connected=1, requested_disconnect=0, return_safe=1)
    elif commands != expected:
        raise ValueError("unexpected or missing Wi-Fi commands")
    keys, stacks, encrypted = rows("wifi-stream5-keys"), rows("wifi-stack5"), rows("wifi-encrypted5")
    if not all(len(records) == count for records in (keys, stacks, encrypted)):
        raise ValueError("incomplete WPA2 or transfer retirement evidence")
    epoch = token = 0
    for i, (check, close) in enumerate(zip(checks, closed), 1):
        if int(check.get("epoch", 0)) <= epoch or int(close.get("token", 0)) <= token:
            raise ValueError("connection identity reused")
        epoch, token = int(check["epoch"]), int(close["token"])
        require(check, version=1, dhcp=1, gateway_ping=1, dns=1)
        require(close, version=1, generation=i, epoch=epoch, disconnected=int(not (at_exit and i == 2)), retired=1)
        require(keys[i-1], auth=1, assoc=1, m1=1, m2=1, m3=1, m4=1, activated=1, erased=1,
                leave=1, unsafe=0, installs=1)
        require(encrypted[i-1], version=2, epoch=epoch, keys_erased=1, retired=1)
        require(stacks[i-1], restored=1, retired=1, empty=1, faults=0, provider_faults=0,
                pending=0, dropped=0, enqueued=token, submitted=token, completed=token)
    full = int(count == 2 and not at_exit)
    require(one("wifi-desktop-reconnect5-final"), version=1, complete=full, connections=count,
            disconnects=count-int(at_exit), provider_retired=1, return_safe=1)
    if full:
        # Two individually valid sets of counters cannot prove that the
        # first connection retired before Settings started the second.
        cycle = ["wifi-ui-command", "air-edimax-data", "wifi-ui-command",
                 "wifi-encrypted5", "wifi-stream5-keys", "wifi-stack5", "wifi-desktop5-connection"]
        sequence = cycle * 2 + ["wifi-desktop-reconnect5-final", "wifi-desktop5-final"]
        tags = set(sequence)
        observed = [tag for line in lines if (tag := line.partition(": ")[0]) in tags]
        if observed != sequence:
            raise ValueError("Wi-Fi connection, disconnect and retirement records out of order or missing")
        require(one("wifi-desktop5-final"), started=1, connected=1, requested_disconnect=1,
                retired=1, return_safe=1)
    summaries = [r for r in rows("air-edimax") if "prepared" in r]
    if len(summaries) != 1:
        raise ValueError("missing or duplicate Air network summary")
    require(summaries[0], prepared=1, launched=1, two_cycles=full, return_safe=1)
    display = one("intel-desktop")
    require(display, v=1, step=9, sessions=1, fault=0, active=0, bound=0, released=1)
    require(one("intel-desktop-pace"), fallback=0)
    frames = int(display.get("frames", 0))
    if frames < 1 or int(display.get("retired", 0)) != frames + 1:
        raise ValueError("missing native presentation or handback")
    if at_exit:
        raise ReconnectedAtExit(f"Two WPA2, DHCP, gateway and DNS connections passed. "
                                f"No second Disconnect command was recorded. Home exit retired the "
                                f"connection and restored the display after {frames} frames.")
    if count == 1:
        raise OneCycle(f"One DHCP, gateway and DNS cycle passed with clean disconnect "
                       f"and display handback after {frames} frames. No second Connect request.")
    return frames


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--release", required=True)
    args = parser.parse_args()
    try:
        text = args.log.read_text(errors="replace")
        if "srvros.usb-network=edimax5-auto" in text:
            mode = analyze_auto(text, args.release)
            print(f"Air Edimax {args.release} passed warm discovery ({mode}). No WPA2 connection tested.")
            raise SystemExit(0)
        frames = analyze(text, args.release)
    except PartialRun as partial:
        parser.exit(2, f"Air Edimax partial. {partial}\n")
    except (ValueError, OSError) as error:
        parser.exit(1, f"Air Edimax incomplete ({error})\n")
    print(f"Air Edimax {args.release} passed two DHCP, gateway and DNS cycles, "
          f"provider retirement and native display handback after {frames} frames")
